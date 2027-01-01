/* Bluetooth headphones that take sound as fast as it plays, behind a stream that behaves like that of alsa-lib: it starts when it is full or
 * when it is told to, and one that ran dry takes nothing until it is prepared again. Built as a library, like the firmware's libasound. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int fake_alsa_ran_dry, fake_alsa_prepared; /* set to 1 it runs dry at once */
int fake_alsa_gone, fake_alsa_late, fake_alsa_open, fake_alsa_opens, fake_alsa_asked; /* the last: how often somebody wanted to open it */
int fake_alsa_dry, fake_alsa_starts; /* how often it ran dry by itself, and how often it began to run */
int fake_alsa_extra_ms;              /* what the headphones hold themselves, and tell */
long long fake_alsa_frames;
int fake_alsa_peak, fake_alsa_last; /* the loudest sample since it was set to 0, and the last one of music: its number says where in the song it is */
char fake_alsa_name[100];
const char *fake_alsa_ways; /* the file with the address that is connected, as the stand-in for bt.sh keeps it; NULL: whoever is asked for */
static enum { SETUP = 1, PREPARED, RUNNING, XRUN } state;
static unsigned int rate, size;
static long long sent; /* since it was prepared */
static double began;   /* to run */
static double clock_s(void) { static double by; if (by == 0) by = getenv("RIMAKATA_PELAN") ? atof(getenv("RIMAKATA_PELAN")) : 1; /* as now_ms */ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (t.tv_sec + t.tv_nsec / 1e9) / by; }
static void go(void) { state = RUNNING; began = clock_s(); ++fake_alsa_starts; }

static long long left(void)
{
    if (fake_alsa_ran_dry) state = XRUN;
    if (state != RUNNING) return state == XRUN ? 0 : sent;
    long long n = sent - (long long)((clock_s() - began) * rate);
    if (n > 0) return n;
    state = XRUN; ++fake_alsa_dry; return 0;
}

/* RULE, seen on the Disc with 1.12.0: headphones that are let go take no more sound at once, and the program that lets them go ends a second
 * or two later. */
static int away(const char *name)
{
    char there[18] = "";
    FILE *f = fake_alsa_ways ? fopen(fake_alsa_ways, "re") : NULL;
    if (f) { if (!fgets(there, sizeof(there), f)) there[0] = '\0'; fclose(f); }
    return fake_alsa_gone || (fake_alsa_ways && (strlen(there) != 17 || !strstr(name, there)));
}

int snd_pcm_open(void **pcm, const char *name, int stream, int mode)
{
    if (stream || mode || fake_alsa_open) abort();
    ++fake_alsa_asked;
    if (away(name)) return -ENODEV;
    if (fake_alsa_late > 0) { --fake_alsa_late; return -EBUSY; }
    strncpy(fake_alsa_name, name, 99); fake_alsa_open = 1; ++fake_alsa_opens; *pcm = &sent; return 0;
}
int snd_pcm_set_params(void *pcm, int format, int access, unsigned int channels, unsigned int r, int resample, unsigned int us)
{
    if (pcm != &sent || format != 10 || access != 3 || channels != 2 || !resample) abort();
    rate = r; size = (unsigned int)((long long)r * us / 1000000); sent = 0; state = PREPARED; return 0;
}
int snd_pcm_get_params(void *pcm, unsigned long *buffer, unsigned long *period) { if (pcm != &sent || !fake_alsa_open) abort(); *buffer = size; *period = size / 4; return 0; }
int snd_pcm_state(void *pcm) { if (pcm != &sent || !fake_alsa_open) abort(); left(); return state; }
int snd_pcm_start(void *pcm) { if (pcm != &sent || !fake_alsa_open) abort(); if (state != PREPARED) return -EBADFD; go(); return 0; }
long snd_pcm_avail_update(void *pcm) { if (pcm != &sent || !fake_alsa_open) abort(); if (away(fake_alsa_name)) return -ENODEV; long long n = left(); return state == XRUN ? -EPIPE : (long)(size - n); }
long snd_pcm_writei(void *pcm, const void *data, unsigned long n)
{
    if (pcm != &sent || !fake_alsa_open) abort();
    const int32_t *in = data;
    if (away(fake_alsa_name)) return -ENODEV;
    for (unsigned long done = 0; done < n;) {
        if (fake_alsa_gone) return -ENODEV;
        long long room = size - left();
        if (state == XRUN) return done ? (long)done : -EPIPE;
        if (room <= 0) { usleep(1000); continue; }
        unsigned long part = n - done < (unsigned long)room ? n - done : (unsigned long)room;
        for (unsigned long i = done * 2; i < (done + part) * 2; ++i) if (abs(in[i] / 65536) > fake_alsa_peak) fake_alsa_peak = abs(in[i] / 65536);
        for (unsigned long i = done * 2; i < (done + part) * 2; ++i) if (in[i]) fake_alsa_last = in[i];
        sent += (long long)part; fake_alsa_frames += (long long)part; done += part;
        if (state == PREPARED && sent >= size) go();
    }
    return (long)n;
}
int snd_pcm_delay(void *pcm, long *n) { if (pcm != &sent) abort(); long long l = left(); if (fake_alsa_gone || state == XRUN) return fake_alsa_gone ? -ENODEV : -EPIPE; *n = (long)(l + (long long)rate * fake_alsa_extra_ms / 1000); return 0; }
int snd_pcm_prepare(void *pcm) { if (pcm != &sent || !fake_alsa_open) abort(); if (away(fake_alsa_name)) return -ENODEV; fake_alsa_ran_dry = 0; ++fake_alsa_prepared; sent = 0; state = PREPARED; return 0; }
int snd_pcm_drop(void *pcm) { if (pcm != &sent) abort(); sent = 0; state = SETUP; return 0; }
int snd_pcm_close(void *pcm) { if (pcm != &sent || !fake_alsa_open) abort(); fake_alsa_open = 0; return 0; }
