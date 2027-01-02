#include "audio_out.h"

#include <asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "disc_hw.h"
#include "guard.h"
#include "port.h"
#include "util.h"

static disc_hw_audio *dac;
static struct pcm *pcm;
static unsigned int pcm_rate, buffer_frames, start_frames;
static uint64_t sent, began; /* frames since the PCM was opened; when it started to play */
static uint64_t matched;     /* when both were last compared with the driver */
static bool asleep, told;
static atomic_int volume = 40, applied = -1, far_volume = 50, usb_volume = 25;
static atomic_int usb_bytes; /* of a sample, when pcm is a USB DAC */
static bool far_told;
static double far_peak; /* the loudest sent to the headphones since they were opened, for the trace */
static ao_tuning tuning = {0, -1, -1};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* Bluetooth goes through the firmware's alsa-lib and its BlueALSA plug-in. The SDK has no header for it, and it is only
 * loaded when somebody wears such headphones. */
const char *ao_alsa_library = "libasound.so.2";
static struct {
    void *library;
    int (*open)(void **pcm, const char *name, int stream, int mode);
    int (*set_params)(void *pcm, int format, int access, unsigned int channels, unsigned int rate, int resample, unsigned int latency_us);
    long (*writei)(void *pcm, const void *frames, unsigned long count);
    int (*delay)(void *pcm, long *frames);
    int (*prepare)(void *pcm);
    int (*drop)(void *pcm);
    int (*close)(void *pcm);
    /* Not missed when they aren't there. */
    int (*get_params)(void *pcm, unsigned long *buffer, unsigned long *period);
    long (*avail)(void *pcm);
    int (*state)(void *pcm);
    int (*start)(void *pcm);
} alsa;
static void *remote; /* open instead of pcm */
static unsigned int own_rate;     /* the one the headphones take; 0: they didn't say */
static unsigned long remote_size; /* of its buffer, in frames; 0: unknown */
static unsigned int rested;       /* frames of silence that were sent after the music */
static bool only_rested;          /* and there was no music before */
static pthread_mutex_t route_lock = PTHREAD_MUTEX_INITIALIZER;
static char route[18];
static bool route_changed;
static unsigned int routes, opened, arrived; /* how often it changed, for which of them the sound was opened, and for which of them the player knows it */

/* DAC attenuation in half decibels, larger is quieter, 255 is silent. Every percent changes something, and always about as
 * much: 0.6 dB. The last fifth goes a little faster, up to all the DAC can give. */
static unsigned int attenuation(int percent)
{
    if (percent <= 0)
        return 255;
    if (percent >= 100)
        return 0;
    unsigned int down = (unsigned int)(100 - percent);
    return down <= 20 ? (down * 9 + 2) / 5 : 12 + (down * 6 + 2) / 5;
}

/* Up to 1.3.0 the steps were those of the SDK's example: next to nothing between 10 and 60. */
int ao_volume_before_14(int percent)
{
    static const unsigned char steps[] = {255, 92, 88, 84, 80, 76, 72, 54, 36, 18, 0};
    if (percent <= 0)
        return 0;
    if (percent >= 100)
        return 100;
    unsigned int low = steps[percent / 10], high = steps[percent / 10 + 1];
    unsigned int then = percent < 10 ? 92 + (unsigned int)(10 - percent) * 3 : low - (low - high) * (unsigned int)(percent % 10) / 10;
    int now = 100;
    while (now > 1 && attenuation(now) < then)
        --now;
    return now;
}

static int apply_volume(void)
{
    int percent = volume;
    unsigned int code = attenuation(percent), left = code, right = code;
    /* As the Disc does it: only the other side gets quieter. */
    if (tuning.balance > 0)
        left += (unsigned int)tuning.balance;
    else
        right += (unsigned int)-tuning.balance;
    applied = percent;
    return disc_hw_audio_set_attenuation(dac, left > 255 ? 255 : left, right > 255 ? 255 : right);
}

void ao_set_volume(int percent)
{
    volume = percent;
    /* Bluetooth can hold the lock for a while; ao_open looks at the volume again when it is done. */
    if (pthread_mutex_trylock(&lock))
        return;
    if (dac && !asleep)
        apply_volume();
    pthread_mutex_unlock(&lock);
}

void ao_set_far_volume(int percent)
{
    far_volume = percent;
}

void ao_set_usb_volume(int percent)
{
    usb_volume = percent;
}

/* What the DAC makes of the numbers is unknown, so every rise is slow enough to react to, and a new cable starts in silence.
 * Softer is there in a moment, only not from one sample to the next: that would tick. */
#define USB_RISE_DB 15 /* a second */
#define USB_FALL_DB 2400
static atomic_bool usb_fresh = true;
static bool usb_told;    /* how loud it is, once for each start */
static double usb_peak;
static float usb_now;

/* What waits in the driver has the volume of up to half a second ago. So it is kept here as it was before that, and a new
 * volume is worked into it once more: the driver gives back what it hasn't passed on yet. */
#define STRETCH 32  /* frames that share one note of their volume */
#define AHEAD_MS 70 /* the next to be played is left alone */
#define AGAIN_MS 60 /* a finger on the volume moves faster than this */
static struct {
    int32_t *frames; /* a ring, like the driver's */
    float *levels;
    unsigned int size, next, count; /* in frames; size is a multiple of STRETCH */
    float want;      /* the volume that all of it is made for */
    uint64_t at;     /* when that was last changed */
    bool refused, told;
} kept;

/* tinyalsa leaves the card open to every program that is started meanwhile, and nobody can open it again before that has ended. */
static struct pcm *open_card(unsigned int card, unsigned int device, struct pcm_config *config)
{
    struct pcm *p = pcm_open(card, device, PCM_OUT, config);
    if (p && pcm_is_ready(p))
        fcntl(pcm_get_file_descriptor(p), F_SETFD, FD_CLOEXEC);
    return p;
}

/* tinyalsa has no name for it. Returns how many frames came back. */
static long take_back(struct pcm *p, unsigned long frames)
{
    snd_pcm_uframes_t n = frames;
    return ioctl(pcm_get_file_descriptor(p), SNDRV_PCM_IOCTL_REWIND, &n) < 0 ? -errno : (long)n;
}
long (*ao_take_back)(struct pcm *p, unsigned long frames) = take_back;

static void keep_none(void)
{
    free(kept.frames);
    free(kept.levels);
    memset(&kept, 0, sizeof(kept));
}

/* Without the memory for it, a new volume just takes as long as what waits. */
static void keep_as_much(unsigned int frames)
{
    keep_none();
    kept.size = (frames / STRETCH + 2) * STRETCH;
    kept.frames = malloc(kept.size * 2 * sizeof(int32_t));
    kept.levels = calloc(kept.size / STRETCH, sizeof(float));
    if (!kept.frames || !kept.levels)
        keep_none();
}

static void keep_levels(unsigned int at, unsigned int count, float from, float to)
{
    for (unsigned int i = (STRETCH - at % STRETCH) % STRETCH; i < count; i += STRETCH)
        kept.levels[(at + i) % kept.size / STRETCH] = from + (to - from) * (float)i / (float)count;
}

static void keep_frames(const int32_t *frames, unsigned int count, float from, float to)
{
    if (!kept.frames || count > kept.size)
        return;
    unsigned int first = kept.size - kept.next < count ? kept.size - kept.next : count;
    memcpy(kept.frames + kept.next * 2, frames, first * 2 * sizeof(int32_t));
    memcpy(kept.frames, frames + first * 2, (count - first) * 2 * sizeof(int32_t));
    keep_levels(kept.next, count, from, to);
    kept.next = (kept.next + count) % kept.size;
    kept.count = kept.count + count < kept.size ? kept.count + count : kept.size;
}

static atomic_bool tuned; /* the DAC knows the filter and DRE */

void ao_tune(const ao_tuning *t)
{
    tuning = *t;
    tuned = false;
    tuning.balance = tuning.balance > 20 ? 20 : tuning.balance < -20 ? -20 : tuning.balance;
}

void ao_route(const char *address)
{
    pthread_mutex_lock(&route_lock);
    if (strcmp(route, address)) {
        route_changed = true;
        ++routes;
        usb_fresh = true;
    }
    snprintf(route, sizeof(route), "%s", address);
    pthread_mutex_unlock(&route_lock);
}

ao_kind ao_way(void)
{
    pthread_mutex_lock(&route_lock);
    ao_kind way = !route[0] ? AO_SOCKETS : strcmp(route, AO_USB) ? AO_WIRELESS : AO_CABLE;
    pthread_mutex_unlock(&route_lock);
    return way;
}

bool ao_wireless(void)
{
    return ao_way() == AO_WIRELESS;
}

void ao_arrive(void)
{
    pthread_mutex_lock(&route_lock);
    arrived = opened;
    pthread_mutex_unlock(&route_lock);
}

bool ao_arrived(void)
{
    pthread_mutex_lock(&route_lock);
    bool there = arrived == routes;
    pthread_mutex_unlock(&route_lock);
    return there;
}

static bool route_stays(void)
{
    pthread_mutex_lock(&route_lock);
    bool same = !route_changed;
    pthread_mutex_unlock(&route_lock);
    return same;
}

int ao_usb_bits(void)
{
    return usb_bytes * 8;
}

static int64_t waiting(void);

/* How loud the sound is that is being played at this moment. What waits behind it may have been made louder already, and is thrown away
 * with the stream: the next one begins where the ear is. */
static float level_heard(void)
{
    long waits = pcm_get_delay(pcm);
    if (waits < 0)
        waits = (long)waiting();
    if (!kept.frames || waits <= 0 || !kept.count)
        return usb_now;
    unsigned int back = waits > (long)kept.count ? kept.count : (unsigned int)waits;
    return kept.levels[(kept.next + kept.size - back) % kept.size / STRETCH];
}

/* A PCM that was stopped takes more sound without any error on the Disc, but nothing is heard. So stopping always
 * means closing, and each new start sets up the DAC and the PCM from scratch, as FiiO's example does. */
static void close_pcm(void)
{
    if (remote) {
        alsa.drop(remote);
        alsa.close(remote);
        remote = NULL;
        pcm_rate = 0;
        sent = 0;
        rested = 0;
    }
    if (!pcm)
        return;
    if (dac && !asleep && !usb_bytes)
        disc_hw_audio_set_mute(dac, 1);
    if (usb_bytes && sent)
        usb_now = level_heard();
    pcm_close(pcm);
    keep_none();
    usb_bytes = 0;
    pcm = NULL;
    pcm_rate = 0;
    sent = 0;
}

static bool prepare_dac(unsigned int rate)
{
    int result = 0;
    if (!dac) {
        guard_step("sound: opening the DAC at %u Hz", rate);
        result = disc_hw_audio_open(&dac, rate);
        if (result) {
            dac = NULL;
            note("DAC open at %u Hz: %s", rate, strerror(-result));
            return false;
        }
        asleep = false;
        tuned = false;
    }
    if (asleep) {
        result = disc_hw_audio_set_power(dac, 1);
        asleep = result != 0;
        tuned = false;
    }
    if (!result)
        result = disc_hw_audio_set_mute(dac, 1);
    if (!result)
        result = disc_hw_audio_set_rate(dac, rate);
    if (!result)
        result = apply_volume();
    if (!result) {
        /* Nice to have; the music doesn't depend on them. Once is enough as long as the DAC stays awake. */
        if (tuned)
            return true;
        guard_step("sound: filter %d, dre %d", tuning.filter, tuning.dre);
        tuned = true;
        if (tuning.filter >= 0 && tuning.filter <= 5 && disc_hw_audio_set_filter(dac, (disc_hw_dac_filter)tuning.filter))
            note("DAC filter %d was refused", tuning.filter);
        if (tuning.dre >= 0 && disc_hw_audio_set_dre(dac, tuning.dre != 0))
            note("DRE was refused");
        return true;
    }
    note("DAC setup at %u Hz: %s", rate, strerror(-result));
    disc_hw_audio_close(dac);
    dac = NULL;
    return false;
}

static bool open_pcm(unsigned int rate)
{
    /* Half a second in steps of 20 ms is known to work on the Disc; the others are for drivers that refuse it. */
    static const struct { unsigned int per_second, count, start; } shapes[] = {{50, 25, 4}, {10, 4, 1}, {50, 4, 1}};
    for (unsigned int i = 0; i < 3; ++i) {
        struct pcm_config config = {
            .channels = 2,
            .rate = rate,
            .period_size = rate / shapes[i].per_second,
            .period_count = shapes[i].count,
            .format = PCM_FORMAT_S32_LE,
            .start_threshold = rate / shapes[i].per_second * shapes[i].start,
        };
        guard_soon("sound: PCM at %u Hz", rate);
        pcm = open_card(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE, &config);
        if (pcm && pcm_is_ready(pcm)) {
            int result = disc_hw_audio_set_mute(dac, 0);
            if (result)
                note("DAC unmute: %s", strerror(-result));
            pcm_rate = rate;
            buffer_frames = pcm_get_buffer_size(pcm);
            start_frames = config.start_threshold;
            sent = 0;
            return result == 0;
        }
        note("PCM at %u Hz, period %u: %s", rate, config.period_size,
             pcm ? pcm_get_error(pcm) : "out of memory");
        if (pcm)
            pcm_close(pcm);
        pcm = NULL;
    }
    return false;
}

/* The kernel does the talking with the DAC. The best kind of sample it takes is tried first. */
static bool open_usb(unsigned int rate)
{
    static const struct { enum pcm_format format; int bytes; } kinds[] = {{PCM_FORMAT_S32_LE, 4}, {PCM_FORMAT_S24_3LE, 3}, {PCM_FORMAT_S16_LE, 2}};
    static const unsigned int counts[] = {25, 10, 4}; /* of 20 ms: high rates don't fit half a second into the driver */
    char name[60] = "", why[128] = "";
    int card = port_dac(name, sizeof(name));
    if (card < 0) {
        guard_soon("sound: no USB DAC");
        return false;
    }
    for (int i = 0; i < 9; ++i) {
        struct pcm_config config = {
            .channels = 2,
            .rate = rate,
            .period_size = rate / 50,
            .period_count = counts[i % 3],
            .format = kinds[i / 3].format,
            .start_threshold = rate / 50 * 4,
        };
        pcm = open_card((unsigned int)card, 0, &config);
        if (pcm && pcm_is_ready(pcm)) {
            usb_bytes = kinds[i / 3].bytes;
            usb_told = false;
            usb_peak = 0;
            pcm_rate = rate;
            buffer_frames = pcm_get_buffer_size(pcm);
            start_frames = config.start_threshold;
            sent = 0;
            keep_as_much(buffer_frames);
            guard_soon("sound: USB card %d %s at %u Hz, %d bit, buffer %u, volume %d", card, name, rate, usb_bytes * 8, buffer_frames, (int)usb_volume);
            return true;
        }
        snprintf(why, sizeof(why), "%s", pcm ? pcm_get_error(pcm) : "out of memory");
        if (pcm)
            pcm_close(pcm);
        pcm = NULL;
    }
    guard_soon("sound: USB card %d refused %u Hz: %s", card, rate, why);
    note("USB DAC at %u Hz: %s", rate, why);
    return false;
}

static bool load_alsa(void)
{
    if (alsa.library)
        return true;
    void *l = dlopen(ao_alsa_library, RTLD_NOW | RTLD_LOCAL);
    if (!l) {
        note("Bluetooth: %s", dlerror());
        guard_soon("sound: no libasound for Bluetooth");
        return false;
    }
    *(void **)&alsa.open = dlsym(l, "snd_pcm_open");
    *(void **)&alsa.set_params = dlsym(l, "snd_pcm_set_params");
    *(void **)&alsa.writei = dlsym(l, "snd_pcm_writei");
    *(void **)&alsa.delay = dlsym(l, "snd_pcm_delay");
    *(void **)&alsa.prepare = dlsym(l, "snd_pcm_prepare");
    *(void **)&alsa.drop = dlsym(l, "snd_pcm_drop");
    *(void **)&alsa.close = dlsym(l, "snd_pcm_close");
    if (!alsa.open || !alsa.set_params || !alsa.writei || !alsa.delay || !alsa.prepare || !alsa.drop || !alsa.close) {
        note("Bluetooth: libasound lacks something");
        dlclose(l);
        return false;
    }
    *(void **)&alsa.get_params = dlsym(l, "snd_pcm_get_params");
    *(void **)&alsa.avail = dlsym(l, "snd_pcm_avail_update");
    *(void **)&alsa.state = dlsym(l, "snd_pcm_state");
    *(void **)&alsa.start = dlsym(l, "snd_pcm_start");
    alsa.library = l;
    return true;
}

static bool open_remote(const char *address, unsigned int rate)
{
    enum { PLAYBACK = 0, INTERLEAVED = 3, S32_LE = 10 }; /* fixed numbers of alsa-lib */
    char name[90];
    int result = -1;
    if (!load_alsa())
        return false;
    snprintf(name, sizeof(name), "bluealsa:SRV=org.bluealsa,DEV=%s,PROFILE=a2dp", address);
    /* Right after connecting, the headphones need a moment before they take sound. */
    for (int i = 0; i < 10 && result < 0; ++i) {
        if (i)
            usleep(200000);
        if (i && !route_stays()) /* it belongs somewhere else by now */
            break;
        result = alsa.open(&remote, name, PLAYBACK, 0);
    }
    if (result < 0) {
        remote = NULL;
        note("Bluetooth sound: %s", strerror(-result));
        guard_soon("sound: Bluetooth didn't open: %s", strerror(-result));
        return false;
    }
    /* They have agreed on one sample rate when they were connected, and nobody says which. But every other one is refused as long as
     * it may not be changed on the way, so asking tells. With their own one the stream can stay open for songs of all rates. */
    static const unsigned int known[] = {48000, 44100, 96000, 88200};
    own_rate = 0;
    for (size_t i = 0; i < ARRAY_LEN(known) && !own_rate; ++i)
        if (alsa.set_params(remote, S32_LE, INTERLEAVED, 2, known[i], 0, 200000) >= 0)
            own_rate = known[i];
    if (!own_rate) { /* then alsa-lib does it, with a new stream for each rate */
        alsa.close(remote);
        remote = NULL;
        result = alsa.open(&remote, name, PLAYBACK, 0);
        if (result >= 0)
            result = alsa.set_params(remote, S32_LE, INTERLEAVED, 2, rate, 1, 200000);
        if (result < 0) {
            note("Bluetooth at %u Hz: %s", rate, strerror(-result));
            guard_soon("sound: Bluetooth refused %u Hz: %s", rate, strerror(-result));
            if (remote)
                alsa.close(remote);
            remote = NULL;
            return false;
        }
    }
    unsigned long period;
    if (!alsa.get_params || alsa.get_params(remote, &remote_size, &period) < 0)
        remote_size = 0;
    pcm_rate = own_rate ? own_rate : rate;
    buffer_frames = pcm_rate / 2;
    start_frames = 1;
    sent = 0;
    rested = 0;
    only_rested = true;
    far_peak = 0;
    far_told = false;
    guard_soon("sound: Bluetooth at %s%u Hz, volume %d", own_rate ? "their own rate, " : "", pcm_rate, (int)far_volume);
    return true;
}

bool ao_open(unsigned int rate)
{
    char address[sizeof(route)];
    pthread_mutex_lock(&lock);
    pthread_mutex_lock(&route_lock);
    bool ok = (remote || (pcm && (usb_bytes || !asleep))) && (pcm_rate == rate || ao_fixed()) && !route_changed;
    route_changed = false;
    unsigned int to = routes;
    memcpy(address, route, sizeof(address));
    pthread_mutex_unlock(&route_lock);
    if (!ok) {
        close_pcm();
        if (address[0]) {
            if (dac && !asleep) /* nobody listens at the sockets */
                asleep = disc_hw_audio_set_power(dac, 0) == 0;
            ok = strcmp(address, AO_USB) ? open_remote(address, rate) : open_usb(rate);
        } else /* A failed session is closed and built again once, as the SDK asks. */
            ok = (prepare_dac(rate) || prepare_dac(rate)) && open_pcm(rate);
        if (!ok)
            close_pcm();
    }
    if (ok) {
        pthread_mutex_lock(&route_lock);
        opened = to;
        pthread_mutex_unlock(&route_lock);
    }
    pthread_mutex_unlock(&lock);
    if (ok && !address[0] && applied != volume)
        ao_set_volume(volume);
    return ok;
}

unsigned int ao_rate(void)
{
    return pcm_rate;
}

bool ao_fixed(void)
{
    return remote && own_rate;
}

/* How much should be waiting, told by the clock: what was sent minus what had time to be played. */
static int64_t waiting(void)
{
    if (!sent || sent < start_frames)
        return (int64_t)sent;
    return (int64_t)sent - (int64_t)((now_ms() - began) * pcm_rate / 1000);
}

/* The Disc's DAC takes no part in Bluetooth and USB, so the volume is worked into the sound. Not with the steps of the DAC: those are made
 * for its strong output and left next to nothing here. Half the number is half as loud (10 dB), as BlueALSA counts it. */
/* The loudness goes evenly from one factor to the other. */
static void work_volume(const int32_t *frames, int32_t *quiet, unsigned int count, float from, float to)
{
    float left = 1, right = 1;
    if (tuning.balance > 0)
        left *= powf(10, -(float)tuning.balance / 40);
    else
        right *= powf(10, (float)tuning.balance / 40);
    for (unsigned int i = 0; i < count; ++i) {
        double level = from == to ? to : from + (double)(to - from) * i / count;
        quiet[i * 2] = (int32_t)(frames[i * 2] * level * left);
        quiet[i * 2 + 1] = (int32_t)(frames[i * 2 + 1] * level * right);
    }
}

/* At most 1024 frames, from the volume that is there towards the one that is wanted. */
static int send_usb(const int32_t *frames, unsigned int count, float want)
{
    static int32_t quiet[1024 * 2];
    int size = usb_bytes;
    float from = usb_now, spell = (float)count / (float)pcm_rate;
    float risen = fmaxf(from, 0.001f) * powf(10, USB_RISE_DB / 20.0f * spell), fallen = from * powf(10, -USB_FALL_DB / 20.0f * spell);
    usb_now = want > from ? fminf(risen, want) : fallen > 0.0003f ? fmaxf(fallen, want) : want;
    work_volume(frames, quiet, count, from, usb_now);
    for (unsigned int i = 0; i < count * 2 && !usb_told; ++i)
        usb_peak = fmax(usb_peak, fabs((double)quiet[i]));
    if (!usb_told && sent > pcm_rate * 4u) {
        usb_told = true;
        guard_soon("sound: USB took 4 s, loudest %.0f dB, volume %d", usb_peak > 0 ? 20 * log10(usb_peak / INT32_MAX) : -200.0, (int)usb_volume);
    }
    /* Fewer bits are the upper ones. Packed in place: what is written never overtakes what is read. */
    uint8_t *out = (uint8_t *)quiet;
    for (unsigned int i = 0; size < 4 && i < count * 2; ++i) {
        uint32_t v = (uint32_t)quiet[i] >> (32 - size * 8);
        for (int k = 0; k < size; ++k)
            *out++ = (uint8_t)(v >> k * 8);
    }
    uint64_t began_at = now_ms();
    int n = pcm_writei(pcm, quiet, count), stuck = (int)(now_ms() - began_at);
    if (stuck > 300)
        guard_soon("sound: the DAC was stuck for %d ms", stuck);
    if (n < 0) {
        usb_fresh = true;
        guard_soon("sound: USB stopped: %s", pcm_get_error(pcm));
    }
    return n == 0 ? (int)count : n;
}

/* Gives what waits the volume that is wanted now. Less than 0: the DAC takes nothing more. */
static int change_waiting(float want)
{
    uint64_t now = now_ms();
    if (!kept.frames || kept.refused || want == kept.want || now - kept.at < AGAIN_MS || sent < start_frames)
        return 0;
    kept.at = now;
    kept.want = want;
    long waits = pcm_get_delay(pcm), back = waits - (long)(pcm_rate * AHEAD_MS / 1000);
    if (back > (long)kept.count)
        back = kept.count;
    if (back < STRETCH) /* so little that the next frames bring it soon enough */
        return 0;
    back = ao_take_back(pcm, (unsigned long)back);
    if (back < 0) {
        kept.refused = back != -EPIPE; /* that one only says that it just ran dry */
        guard_soon("sound: USB gives nothing back: %s", strerror((int)-back));
        return 0;
    }
    unsigned int at = (kept.next + kept.size - (unsigned int)back) % kept.size;
    usb_now = kept.levels[at / STRETCH];
    if (!kept.told) {
        kept.told = true;
        guard_soon("sound: USB gave back %ld of %ld frames for a new volume", back, waits);
    }
    while (back > 0) {
        unsigned int count = back > 1024 ? 1024 : (unsigned int)back;
        if (count > kept.size - at)
            count = kept.size - at;
        float from = usb_now;
        int n = send_usb(kept.frames + at * 2, count, want);
        if (n < 0)
            return n;
        keep_levels(at, count, from, usb_now);
        at = (at + (unsigned int)n) % kept.size;
        back -= n;
    }
    return 0;
}

static int write_usb(const int32_t *frames, unsigned int count)
{
    int percent = usb_volume;
    float want = percent <= 0 ? 0 : percent >= 100 ? 1 : powf(10, (float)(percent - 100) * 0.03f);
    if (atomic_exchange(&usb_fresh, false))
        usb_now = 0;
    if (!sent) /* a new stream: only louder has to come slowly */
        usb_now = fminf(usb_now, want);
    if (sent < start_frames)
        kept.want = want;
    int n = change_waiting(want);
    if (n < 0)
        return n;
    if (count > 1024)
        count = 1024;
    float from = usb_now;
    n = send_usb(frames, count, want);
    if (n > 0)
        keep_frames(frames, (unsigned int)n, from, usb_now);
    return n;
}

static long write_remote(const int32_t *frames, unsigned int count)
{
    static int32_t quiet[1024 * 2];
    if (count > 1024)
        count = 1024;
    int percent = far_volume;
    float level = percent <= 0 ? 0 : percent >= 100 ? 1 : powf((float)percent / 100, 1.661f);
    work_volume(frames, quiet, count, level, level);
    for (unsigned int i = 0; i < count; ++i) {
        if (!far_told && fabs((double)quiet[i * 2]) > far_peak)
            far_peak = fabs((double)quiet[i * 2]);
    }
    if (!far_told && sent > pcm_rate * 5u) { /* tells a silent link from a song that is only quiet */
        far_told = true;
        guard_soon("sound: Bluetooth took 5 s, loudest %.0f dB", far_peak > 0 ? 20 * log10(far_peak / INT32_MAX) : -200.0);
    }
    long n = 0;
    /* The stream may need a moment to run. */
    for (int i = 0; i < 25; ++i) {
        n = alsa.writei(remote, quiet, count);
        if (n != -EPIPE && n != -EAGAIN)
            break;
        if (n == -EPIPE && i % 5 == 0) { /* it ran dry, and takes nothing more until it is made ready again */
            int ready = alsa.prepare(remote);
            guard_soon("sound: Bluetooth stream prepared again: %d", ready);
            if (ready == 0)
                continue;
        }
        usleep(20000);
    }
    if (n < 0) {
        note("Bluetooth write: %s", strerror((int)-n));
        guard_soon("sound: Bluetooth stopped: %s", strerror((int)-n));
    }
    return n == 0 ? -1 : n;
}

static long device_delay(void)
{
    long frames = -1;
    if (!remote)
        return pcm_get_delay(pcm);
    return alsa.delay(remote, &frames) < 0 ? -1 : frames;
}

/* The sound chip and the system don't count time in quite the same way. In hours of music without a break that adds up,
 * until sound seems to run dry or to go nowhere. So now and then the count is put right. */
#define MATCH_MS 10000
static void match_clocks(void)
{
    uint64_t now = now_ms();
    if (sent < start_frames || now - matched < MATCH_MS)
        return;
    matched = now;
    int64_t left = waiting(), says = device_delay();
    if (says > 0 && says <= (int64_t)buffer_frames)
        left = says;
    else if (left > (int64_t)buffer_frames)
        left = buffer_frames;
    if (left >= 0 && left <= (int64_t)sent)
        began = now - (sent - (uint64_t)left) * 1000 / pcm_rate;
}

static bool write_out(const int32_t *frames, unsigned int count)
{
    while ((pcm || remote) && count) {
        int n = remote ? (int)write_remote(frames, count) : usb_bytes ? write_usb(frames, count) : pcm_writei(pcm, frames, count);
        if (n < 0) {
            if (!remote)
                note("PCM write: %s", pcm_get_error(pcm));
            return false;
        }
        /* tinyalsa 1.1.1 returns 0 when the first blocking write took everything. */
        unsigned int took = n == 0 ? count : (unsigned int)n;
        if (took > count)
            return false;
        int64_t left = waiting();
        if (left < 0) { /* it ran dry in between: the clock starts again from here */
            int gap = (int)(-left * 1000 / pcm_rate);
            if (sent > start_frames && gap > 20)
                guard_soon("sound: ran dry for %d ms", gap);
            long there = remote ? device_delay() - (long)took : 0; /* while the headphones wake up, their buffer fills */
            sent = there > 0 && there <= (long)buffer_frames ? (uint64_t)there : 0;
            began = matched = now_ms();
        }
        if (sent < start_frames && sent + took >= start_frames)
            began = matched = now_ms();
        sent += took;
        match_clocks();
        frames += took * 2;
        count -= took;
        if (!told && sent > pcm_rate * 3u) { /* for the report: do driver and clock agree? */
            told = true;
            note("sound %u Hz, buffer %u, waiting: driver %ld, clock %lld", pcm_rate, buffer_frames, device_delay(), (long long)waiting());
        }
        /* Sound can't be played faster than the clock. When it seems so, it goes nowhere. */
        if (waiting() > (int64_t)buffer_frames + pcm_rate) {
            note("PCM runs ahead of the clock");
            return false;
        }
    }
    return pcm || remote;
}

bool ao_write(const int32_t *frames, unsigned int count)
{
    rested = 0;
    only_rested = false;
    return write_out(frames, count);
}

/* Of all that was sent, silence too. */
static long left_to_hear(void)
{
    long delay = device_delay();
    return delay > 0 ? delay : (long)waiting(); /* not every driver tells */
}

unsigned int ao_delay(void)
{
    if (!pcm && (!remote || only_rested))
        return 0;
    long delay = left_to_hear() - (long)rested; /* of the music, the silence behind it doesn't count */
    return delay <= 0 ? 0 : delay > (long)buffer_frames ? buffer_frames : (unsigned int)delay;
}

bool ao_begun(void)
{
    if (!remote)
        return pcm && sent >= start_frames;
    return left_to_hear() < (int64_t)sent; /* it begins when it is full, and the headphones hold some as well */
}

unsigned int ao_buffer(void)
{
    return pcm || remote ? buffer_frames : 0;
}

void ao_stop(void)
{
    pthread_mutex_lock(&lock);
    if (!remote || !route_stays())
        close_pcm();
    pthread_mutex_unlock(&lock);
}

/* What waits on this side. Some headphones tell how much they hold themselves as well: with that it would seem enough until it ran dry. */
static long remote_waits(void)
{
    long room = remote_size && alsa.avail ? alsa.avail(remote) : -ENOSYS;
    if (room == -EPIPE) /* dry */
        return 0;
    if (room >= 0)
        return (long)remote_size - room;
    long delay = device_delay();
    return delay > 0 ? delay : (long)waiting();
}

int ao_rest(void)
{
    enum { PIECE = 1024, PREPARED = 2 }; /* a fixed number of alsa-lib */
    static const int32_t nothing[PIECE * 2];
    if (!remote)
        return 0;
    bool ok = route_stays();
    long enough = pcm_rate / 7; /* most of its fifth of a second */
    if (remote_size && enough > (long)remote_size * 3 / 4)
        enough = (long)remote_size * 3 / 4;
    for (unsigned int i = 0; ok && i * PIECE < pcm_rate / 5 && remote_waits() < enough; ++i) {
        ok = write_out(nothing, PIECE);
        rested += PIECE;
    }
    if (ok && alsa.state && alsa.start && alsa.state(remote) == PREPARED) /* by itself it only starts when it is full */
        alsa.start(remote);
    if (ok)
        return 60;
    pthread_mutex_lock(&lock);
    close_pcm();
    pthread_mutex_unlock(&lock);
    return 0;
}

void ao_sleep(void)
{
    pthread_mutex_lock(&lock);
    close_pcm();
    if (dac && !asleep)
        asleep = disc_hw_audio_set_power(dac, 0) == 0;
    pthread_mutex_unlock(&lock);
}

void ao_close(void)
{
    pthread_mutex_lock(&lock);
    close_pcm();
    if (dac)
        disc_hw_audio_close(dac);
    dac = NULL;
    asleep = false;
    pthread_mutex_unlock(&lock);
}
