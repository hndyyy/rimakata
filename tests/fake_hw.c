#include "fake_hw.h"

#include <asoundlib.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "disc_hw.h"

fake_hw hw = {.screen = 60, .touch = 1};
#define RULE(x) do { if (!(x)) { fflush(stdout); fprintf(stderr, "SDK rule broken: %s (%s)\n", #x, __func__); abort(); } } while (0)

struct disc_hw_audio { unsigned int rate; int powered, muted; };
struct pcm { int usb, fd; struct pcm_config c; unsigned int size; int running, ready, dead; long long written, played; double since; };
static struct disc_hw_audio dac;
static struct pcm *the_pcm;
static int dac_open;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* As on the Disc: the library opens the card without closing it to other programs, and the kernel lets nobody in until all that have it open have let go. */
static int take_card(void)
{
    static int card = -1; char path[40];
    if (card < 0) card = memfd_create("pcm", MFD_CLOEXEC);
    snprintf(path, sizeof(path), "/proc/self/fd/%d", card); int fd = open(path, O_RDWR); RULE(fd >= 0); while (flock(fd, LOCK_EX)) RULE(errno == EINTR); return fd;
}

static double clock_s(void) { static double by; if (by == 0) by = getenv("RIMAKATA_PELAN") ? atof(getenv("RIMAKATA_PELAN")) : 1; /* as now_ms */ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (t.tv_sec + t.tv_nsec / 1e9) / by; }

void fake_reset(void)
{
    int *heard = hw.heard; long long room = hw.heard_room;
    memset(&hw, 0, sizeof(hw));
    hw.screen = 60; hw.touch = 1; hw.heard = heard; hw.heard_room = room;
}

int disc_hw_audio_open(disc_hw_audio **a, unsigned int rate)
{
    RULE(!dac_open && !the_pcm);
    if (hw.dac_open_fails > 0) { --hw.dac_open_fails; return -EIO; }
    dac = (struct disc_hw_audio){.rate = rate, .powered = 1, .muted = 1};
    dac_open = 1; hw.dac_opens++; hw.dac_powered = 1; *a = &dac;
    return 0;
}
void disc_hw_audio_close(disc_hw_audio *a) { if (!a) return; RULE(dac_open && !the_pcm); dac_open = 0; hw.dac_powered = 0; }
int disc_hw_audio_set_rate(disc_hw_audio *a, unsigned int r) { RULE(!the_pcm); if (!a->powered) return -EHOSTDOWN; a->rate = r; return 0; }
int disc_hw_audio_set_attenuation(disc_hw_audio *a, unsigned int l, unsigned int r)
{ RULE(l <= 255 && r <= 255); if (!a->powered) return -EHOSTDOWN; hw.percent_left = (int)l; hw.percent_right = (int)r; return 0; }
int disc_hw_audio_set_filter(disc_hw_audio *a, disc_hw_dac_filter f) { (void)a; hw.filter = (int)f; return 0; }
int disc_hw_audio_set_dre(disc_hw_audio *a, int e) { (void)a; hw.dre = e; return 0; }
int disc_hw_audio_set_mute(disc_hw_audio *a, int m) { if (!a->powered) return -EHOSTDOWN; a->muted = m; return 0; }
int disc_hw_audio_set_power(disc_hw_audio *a, int p) { RULE(!the_pcm); if (p && !a->powered) a->muted = 1; a->powered = p; hw.dac_powered = p; return 0; }

int disc_hw_backlight_get(unsigned int *p) { *p = (unsigned int)hw.screen; return 0; }
/* At one percent nobody can make out what is on it. */
static int light(unsigned int p) { bool up = hw.screen <= 1 && p > 1; hw.screen = (int)p; hw.screen_changes++; if (up && hw.on_light) hw.on_light(); return 0; }
int disc_hw_backlight_set(unsigned int p) { RULE(hw.screen > 0); return light(p); }
int disc_hw_screen_set(unsigned int p) { return light(p); }
int disc_hw_touch_set_awake(int a) { if (hw.touch_fails > 0) { --hw.touch_fails; return -EIO; } hw.touch = a; return 0; }
int disc_hw_battery_current_raw(int *c) { *c = -120; return 0; }
int disc_hw_battery_voltage_uv(int *v) { *v = 3900000; return 0; }
int disc_hw_battery_temperature_decic(int *t) { *t = 301; return 0; }

DIR *opendir(const char *path) { if (hw.on_folder) hw.on_folder(); if (hw.shuts && strstr(path, hw.shuts)) { errno = EIO; return NULL; } int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC); return fd < 0 ? NULL : fdopendir(fd); }
/* The kernel gives no error for it: the folder just seems to end, or to have less in it. */
struct dirent *readdir(DIR *d)
{
    static struct dirent *(*real)(DIR *); if (!real) *(void **)&real = dlsym(RTLD_NEXT, sizeof(void *) == 4 ? "readdir64" : "readdir");
    struct dirent *e; do e = real(d); while (e && hw.hides && strstr(e->d_name, hw.hides)); return e;
}
pid_t waitpid(pid_t p, int *status, int how) { if (hw.child_stays && how == WNOHANG) return 0; return (pid_t)syscall(SYS_wait4, p, status, how, NULL); }

/* Only the trace waits like this for the card. */
int fdatasync(int fd) { usleep((useconds_t)hw.card_ms * 1000); return (int)syscall(SYS_fdatasync, fd); }

/* The card has FAT, and this is how the kernel of the Disc writes it (4.4, fs/fat). A rename by itself is only a plan: that the old name is gone is written along
 * with the folder, the entry under the new name along with the file it leads to, and the space of the file that was there before is given back as soon as nobody has
 * that open, which the card may learn at any time. So for the files of an update and for the playlists, whose fresh ones end with ".baru": the old one is held until the card knows the
 * new one, each is settled before the next, and never do two names lie on the card for the same space, or clearing one away would take the other along. And if the
 * kernel has begun to write that entry by itself just before, the fsync of the file doesn't wait for it: only syncing the whole card does. */
static struct { ino_t old, now; bool gone, there; } plan;
static struct { ino_t file; off_t size; } synced[32]; static unsigned int syncs; /* what fsync was asked for last, and how much was in it then */
static bool wholly_on_the_card(const struct stat *s) { for (int i = 0; i < 32; ++i) if (synced[i].file == s->st_ino && synced[i].size == s->st_size) return true; return false; }
static bool held(ino_t file)
{
    bool yes = false; DIR *d = opendir("/proc/self/fd");
    for (struct dirent *e; d && (e = readdir(d));) { struct stat s; yes |= e->d_name[0] != '.' && fstat(atoi(e->d_name), &s) == 0 && s.st_ino == file && !s.st_nlink; }
    if (d) closedir(d);
    return yes;
}
#define THE_OLD_FILE_IS_HELD (!plan.old || held(plan.old))
static const char *name_on_card(const char *to, char *out, size_t size)
{
    snprintf(out, size, "%s", to); char *name = strrchr(out, '/'); if (!hw.card_capitals || !name) return to;
    *name = '\0'; DIR *d = opendir(out); *name = '/'; for (struct dirent *e; d && (e = readdir(d));) if (!strcasecmp(e->d_name, name + 1)) strcpy(name + 1, e->d_name); if (d) closedir(d); return out;
}
int rename(const char *from, const char *to)
{
    if (strstr(from, "/app/")) usleep((useconds_t)hw.card_ms * 1000); /* this waits for the card like all that is written */
    char real[1200]; to = name_on_card(to, real, sizeof(real));
    size_t n = strlen(from); struct stat was = {0}, is = {0}; if (n < 5 || strcmp(from + n - 5, ".baru")) return (int)syscall(SYS_rename, from, to);
    bool the_one_before_is_on_the_card = !plan.now; stat(to, &was); stat(from, &is); int r = (int)syscall(SYS_rename, from, to); if (r) return r;
    hw.put_in_place++; RULE(wholly_on_the_card(&is));
    RULE(the_one_before_is_on_the_card); plan.old = was.st_ino; plan.now = is.st_ino; plan.gone = plan.there = false; RULE(THE_OLD_FILE_IS_HELD); return 0;
}
int fsync(int fd)
{
    struct stat s = {0}; usleep((useconds_t)hw.crash_ms * 1000); bool known = fstat(fd, &s) == 0;
    if (known && S_ISREG(s.st_mode)) { unsigned int at = __atomic_fetch_add(&syncs, 1, __ATOMIC_RELAXED) % 32; synced[at].file = s.st_ino; synced[at].size = s.st_size; }
    if (plan.now && known) {
        bool the_old_name_is_gone = plan.gone; RULE(THE_OLD_FILE_IS_HELD);
        if (S_ISDIR(s.st_mode)) plan.gone = true;
        else if (s.st_ino == plan.now) { RULE(the_old_name_is_gone); plan.there = true; if (hw.card_fails == 1) { plan.now = 0; errno = EIO; return -1; } }
    }
    return (int)syscall(SYS_fsync, fd);
}
int syncfs(int fd)
{
    if (plan.now) { bool the_new_name_was_written_first = plan.there; RULE(THE_OLD_FILE_IS_HELD); RULE(the_new_name_was_written_first); plan.now = 0; if (hw.card_fails == 2) { errno = EIO; return -1; } }
    return (int)syscall(SYS_syncfs, fd);
}
/* The first time, a FAT is counted from its beginning to its end. */
int statfs(const char *path, struct statfs *s)
{
    int inner = strstr(path, "/data") != NULL; long long all = hw.space[inner][0]; static atomic_int waiting; hw.space_asked++; if (++waiting > hw.space_at_once) hw.space_at_once = waiting; usleep((useconds_t)hw.space_ms * 1000); --waiting;
    if (all == -1) { errno = EIO; return -1; }
    memset(s, 0, sizeof(*s)); s->f_type = all == -2 ? 0x01021994 : 0x4d44; s->f_bsize = s->f_frsize = all == -2 ? 4096 : 32768;
    if (all == -2) { s->f_blocks = 10000; s->f_bfree = s->f_bavail = 9000; return 0; }
    s->f_blocks = (fsblkcnt_t)(all / 32768); s->f_bfree = s->f_bavail = (fsblkcnt_t)(hw.space[inner][1] / 32768); return 0;
}

bool fake_card_settled(void) { bool all = !plan.now; plan.now = 0; return all; }

static int key_pipe[2] = {-1, -1};
int disc_hw_keys_open(void) { if (pipe2(key_pipe, O_CLOEXEC)) return -errno; fcntl(key_pipe[0], F_SETFL, O_NONBLOCK); return key_pipe[0]; }
int disc_hw_keys_read(int fd, unsigned int *code, int *value)
{ int k[2]; ssize_t n = read(fd, k, sizeof(k)); if (n < 0) return -errno; if (n != sizeof(k)) return -ENODEV; *code = (unsigned int)k[0]; *value = k[1]; return 1; }
void fake_key(int code, int value) { int k[2] = {code, value}; if (write(key_pipe[1], k, sizeof(k)) < 0) abort(); }
disc_hw_key disc_hw_key_from_code(unsigned int code)
{ static const unsigned char t[] = {2, 4, 3, 0, 0, 0, 0, 0, 0, 1, 0, 0, 3, 4, 1, 1, 4, 3, 2, 2}; return code - 250 < 20 ? t[code - 250] : 0; }

static void advance(struct pcm *p)
{
    if (!p->running) return;
    double rate = p->c.rate * (hw.speed ? hw.speed : 1);
    long long due = (long long)((clock_s() - p->since) * rate);
    if (due > p->written - p->played) { due = p->written - p->played; if (p->written) { p->running = 0; hw.underruns++; } }
    if (due > 0) { p->played += due; p->since += (double)due / rate; if (!p->dead) hw.frames += due; else hw.silent += due; }
}
/* What was heard is stored at write time and trimmed on stop. */
static long long heard_at;
struct pcm *pcm_open(unsigned int card, unsigned int dev, unsigned int flags, const struct pcm_config *c)
{
    int bytes = c->format == PCM_FORMAT_S32_LE ? 4 : c->format == PCM_FORMAT_S24_3LE ? 3 : c->format == PCM_FORMAT_S16_LE ? 2 : 0;
    RULE(!the_pcm && flags == PCM_OUT && c->channels == 2 && bytes);
    RULE(card ? (int)card == hw.usb_card && dev == 0 && !(dac_open && dac.powered) : dev == 3 && bytes == 4 && dac_open && dac.powered && dac.rate == c->rate);
    struct pcm *p = calloc(1, sizeof(*p)); p->fd = take_card();
    if (card) {
        p->usb = bytes; p->c = *c; p->size = c->period_size * c->period_count;
        p->ready = !hw.usb_gone && bytes <= hw.usb_most_bytes && (int)c->rate <= hw.usb_most_rate && p->size * bytes * 2 <= 1 << 20;
        hw.usb_format = bytes; the_pcm = p; heard_at = hw.frames;
        if (p->ready) hw.pcm_opens++;
        return p;
    }
    p->c = *c; p->size = c->period_size * c->period_count; p->ready = 1;
    if (hw.pcm_open_fails > 0) { --hw.pcm_open_fails; p->ready = 0; }
    if (hw.max_period && (int)c->period_size > hw.max_period) p->ready = 0;
    if (hw.only_rate && hw.only_rate != (int)c->rate) p->ready = 0;
    the_pcm = p; hw.pcm_opens++; heard_at = hw.frames;
    return p;
}
int pcm_close(struct pcm *p) { RULE(p == the_pcm); pthread_mutex_lock(&lock); advance(p); the_pcm = NULL; pthread_mutex_unlock(&lock); close(p->fd); free(p); return 0; }
int pcm_is_ready(const struct pcm *p) { return p->ready; }
unsigned int pcm_get_buffer_size(const struct pcm *p) { return p->size; }
const char *pcm_get_error(const struct pcm *p) { (void)p; return "pretend failure"; }
int pcm_writei(struct pcm *p, const void *data, unsigned int n)
{
    RULE(p == the_pcm && p->ready);
    if (hw.write_fails > 0) { --hw.write_fails; return -EIO; }
    if (p->usb && hw.usb_gone) return -ENODEV;
    if (!p->usb && dac.muted) p->dead = 1;
    if (hw.runaway) { p->written += n; p->played += n; return p->written == n ? 0 : (int)n; }
    int first = p->written == 0;
    const int *in = data; const unsigned char *raw = data;
    for (unsigned int done = 0; done < n;) {
        advance(p);
        long long room = p->size - (p->written - p->played);
        if (room <= 0) { usleep(1000); continue; }
        unsigned int k = n - done < room ? n - done : (unsigned int)room;
        for (unsigned int i = 0; i < k; ++i, ++heard_at)
            if (!p->dead && heard_at < hw.heard_room) {
                unsigned int v = (unsigned int)in[p->usb ? 0 : (done + i) * 2];
                if (p->usb) { v = 0; for (int k = 0; k < p->usb; ++k) v |= (unsigned int)raw[(done + i) * 2 * p->usb + k] << (32 - p->usb * 8 + k * 8); }
                hw.heard[heard_at] = (int)v;
            }
        p->written += k; done += k;
        if (!p->running && p->written - p->played >= p->c.start_threshold) { p->running = 1; p->since = clock_s(); }
    }
    return first ? 0 : (int)n;
}
/* Seen on a real Disc: after a stop the same PCM takes everything without an error, but nothing is heard. */
int pcm_stop(struct pcm *p) { RULE(p == the_pcm); advance(p); p->dead = 1; p->running = 0; p->written = p->played = 0; heard_at = hw.frames; return 0; }
/* As the kernel does it: what was passed on already stays so, and a stream that ran dry gives nothing. */
long fake_take_back(struct pcm *p, unsigned long n)
{
    RULE(p == the_pcm && p->ready && p->usb && n);
    if (hw.keeps_all) return -EINVAL;
    advance(p);
    if (!p->running) return -EPIPE;
    if ((long long)n > p->written - p->played) n = (unsigned long)(p->written - p->played);
    if (hw.edge) { long long from = p->written - (long long)n, to = from + ((hw.edge - 6 - from % hw.edge) + hw.edge) % hw.edge; if (to < p->written) n = (unsigned long)(p->written - to); }
    p->written -= (long long)n; heard_at -= (long long)n; hw.taken_back++;
    return (long)n;
}
int pcm_get_file_descriptor(const struct pcm *p) { return p->fd; }
long pcm_get_delay(struct pcm *p) { advance(p); if (hw.no_delay) return -1; return (long)(p->written - p->played); }
