#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef RK_TEST
atomic_ullong time_skip; /* lets tests jump ahead */
#define SKIP time_skip
/* An emulator that can't keep up gets this many times as long for everything. */
static uint64_t slower(void)
{
    static atomic_int by;
    if (!by)
        by = getenv("RIMAKATA_PELAN") ? atoi(getenv("RIMAKATA_PELAN")) : 1;
    return (uint64_t)by;
}
#define SLOWER slower()
#else
#define SKIP 0
#define SLOWER 1
#endif

uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return ((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000) / SLOWER + SKIP;
}

uint64_t hash_text(const char *text)
{
    uint64_t h = 1469598103934665603ULL;
    for (; *text; ++text)
        h = (h ^ (unsigned char)*text) * 1099511628211ULL;
    return h;
}

char *read_file(const char *path, size_t max, size_t *length)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return NULL;
    struct stat st;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (uint64_t)st.st_size > max) {
        close(fd);
        return NULL;
    }
    size_t size = (size_t)st.st_size, used = 0;
    char *data = malloc(size + 1);
    while (data && used < size) {
        ssize_t n = read(fd, data + used, size - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            free(data);
            data = NULL;
        }
        if (n <= 0)
            break;
        used += (size_t)n;
    }
    close(fd);
    if (!data)
        return NULL;
    data[used] = '\0';
    if (length)
        *length = used;
    return data;
}

/* A new file with this in it, and nothing of it is only in memory any more. */
static bool write_new(const char *path, const void *data, size_t length)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    const char *p = data;
    size_t left = length;
    while (left) {
        ssize_t n = write(fd, p, left);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        p += n;
        left -= (size_t)n;
    }
    bool ok = left == 0 && fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

bool write_file(const char *path, const void *data, size_t length)
{
    char temp[1100];
    if ((size_t)snprintf(temp, sizeof(temp), "%s.tmp", path) >= sizeof(temp)) {
        errno = ENAMETOOLONG;
        return false;
    }
    bool ok = write_new(temp, data, length) && rename(temp, path) == 0;
    if (!ok) {
        int why = errno;
        unlink(temp);
        errno = why;
    }
    return ok;
}

bool write_on_card(const char *path, const void *data, size_t length)
{
    char fresh[1100];
    if ((size_t)snprintf(fresh, sizeof(fresh), "%s" FRESH, path) >= sizeof(fresh))
        return false;
    bool ok = write_new(fresh, data, length) && replace_on_card(fresh, path);
    if (!ok)
        unlink(fresh);
    return ok;
}

/* On the FAT of a card a rename writes nothing yet. The entry under the new name is written along with the file it leads to, and
 * the space of the file that was there before is given back once nobody has that open. So the old one is held until the card
 * knows the new one: whenever the power goes, there is a whole file under that name. The kernel may have begun with that entry
 * by itself, and then syncing the file doesn't wait for it, so at the end the whole card is synced. */
static bool settled(int fd)
{
    return fsync(fd) == 0 || errno == EINVAL;
}

bool replace_on_card(const char *from, const char *to)
{
    char dir[1100];
    path_dir(dir, sizeof(dir), to);
    int folder = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC), fresh = open(from, O_RDONLY | O_CLOEXEC), old = open(to, O_RDONLY | O_CLOEXEC);
    bool ok = folder >= 0 && fresh >= 0 && rename(from, to) == 0 && settled(folder) && settled(fresh) && syncfs(folder) == 0;
    if (old >= 0)
        close(old);
    if (fresh >= 0)
        close(fresh);
    if (folder >= 0)
        close(folder);
    return ok;
}

size_t whole_letters(const char *s, size_t most)
{
    size_t n = strnlen(s, most + 1);
    if (n > most)
        for (n = most; n && ((unsigned char)s[n] & 0xC0) == 0x80;)
            --n;
    return n;
}

void boot_name(char out[40])
{
    FILE *f = fopen("/proc/sys/kernel/random/boot_id", "re");
    if (!f || fscanf(f, "%39s", out) != 1)
        out[0] = '\0';
    if (f)
        fclose(f);
}

long process_age_ms(int pid)
{
    char path[40], text[600];
    size_t n = 0;
    snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    FILE *f = fopen(path, "re");
    if (f) {
        n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    text[n] = '\0';
    char *at = strrchr(text, ')'); /* the end of the second value, a name that may hold anything; the 22nd is wanted */
    for (int i = 2; at && i < 22; ++i)
        at = strchr(at + 1, ' ');
    struct timespec now;
    if (!at || clock_gettime(CLOCK_BOOTTIME, &now))
        return -1;
    long long began = strtoll(at, NULL, 10) * 1000 / sysconf(_SC_CLK_TCK), ms = now.tv_sec * 1000LL + now.tv_nsec / 1000000 - began;
    return ms < 0 ? 0 : (long)ms;
}

double memory_free(void)
{
    char text[2000];
    size_t n = 0;
    FILE *f = fopen("/proc/meminfo", "re");
    if (f) {
        n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
    }
    text[n] = '\0';
    const char *row = strstr(text, "MemAvailable:");
    double bytes = row ? strtod(row + 13, NULL) * 1024 : 0;
#ifdef RK_TEST
    /* The tests can be as small as the Disc: RIMAKATA_MEMORY is what is free besides this program, in MB. */
    const char *small = getenv("RIMAKATA_MEMORY");
    long pages = 0, used = 0;
    if (small && (f = fopen("/proc/self/statm", "re"))) {
        if (fscanf(f, "%ld %ld", &pages, &used) == 2)
            bytes = atof(small) * 1048576 - (double)used * 4096;
        fclose(f);
    }
#endif
    return bytes;
}

bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

bool make_dirs(const char *path)
{
    char buf[1024];
    if ((size_t)snprintf(buf, sizeof(buf), "%s", path) >= sizeof(buf))
        return false;
    for (char *p = buf + 1; *p; ++p) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(buf, 0700) < 0 && errno != EEXIST)
            return false;
        *p = '/';
    }
    return mkdir(buf, 0700) == 0 || errno == EEXIST;
}

char *text_dup(const char *text)
{
    return strdup(text ? text : "");
}

static int utf8_length(const unsigned char *s)
{
    int n = s[0] < 0x80 ? 1 : (s[0] & 0xE0) == 0xC0 && s[0] >= 0xC2 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3
            : (s[0] & 0xF8) == 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    for (int i = 1; i < n; ++i)
        if ((s[i] & 0xC0) != 0x80)
            return 0;
    if (n == 3 && ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F)))
        return 0;
    if (n == 4 && ((s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)))
        return 0;
    return n;
}

void text_clean(char *out, size_t size, const char *in)
{
    size_t used = 0;
    const unsigned char *s = (const unsigned char *)(in ? in : "");
    while (*s == ' ' || *s == '\t')
        ++s;
    while (*s) {
        int n = utf8_length(s);
        size_t need = n ? (size_t)n : 1;
        if (used + need >= size)
            break;
        if (n == 0)
            out[used++] = '?', ++s;
        else if (n == 1)
            out[used++] = *s < 0x20 || *s == 0x7F ? ' ' : (char)*s, ++s;
        else {
            memcpy(out + used, s, need);
            used += need;
            s += need;
        }
    }
    while (used && out[used - 1] == ' ')
        --used;
    out[used] = '\0';
}

static uint32_t next_char(const unsigned char **p)
{
    const unsigned char *s = *p;
    uint32_t c = *s++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more)
        c &= 0x3Fu >> more;
    while (more-- && (*s & 0xC0) == 0x80)
        c = c << 6 | (*s++ & 0x3F);
    *p = s;
    return c;
}

/* Base letters for U+00C0..U+024F and for U+1E00..U+1EFF, among them all of Vietnamese; '*' stays as it is. */
static const char base[] =
    "aaaaaaaceeeeiiiidnooooo*ouuuuytsaaaaaaaceeeeiiiidnooooo*ouuuuyty"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
    "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs"
    "********************************oo*************uu*******************dddlllnnnaaiioouuuuuuuuuu*aaaa****gg"
    "kkoooo**jdddgg**nnaa****aaaaeeeeiiiioooorrrruuuusstt**hh******aaeeooooooooyy****************************";
static const char base_more[] =
    "aabbbbbbccddddddddddeeeeeeeeeeffgghhhhhhhhhhiiiikkkkkkllllllllmmmmmmnnnnnnnnoooooooopppprrrrrrrrssssssss"
    "ssttttttttuuuuuuuuuuvvvvwwwwwwwwwwxxxxyyzzzzzzhtwyas****aaaaaaaaaaaaaaaaaaaaaaaaeeeeeeeeeeeeeeeeiiiioooo"
    "oooooooooooooooooooouuuuuuuuuuuuuuyyyyyyyy******";

void text_plain(char *out, size_t size, const char *in)
{
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)in;
    while (*p && n + 5 < size) {
        const unsigned char *from = p;
        uint32_t c = next_char(&p);
        if (c < 0x80)
            out[n++] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
        else if (c >= 0xC0 && c < 0x250 && base[c - 0xC0] != '*')
            out[n++] = base[c - 0xC0];
        else if (c >= 0x1E00 && c < 0x1F00 && base_more[c - 0x1E00] != '*')
            out[n++] = base_more[c - 0x1E00];
        else if (c >= 0x300 && c < 0x370)
            ; /* an accent of its own, after the letter it belongs to */
        else if (c == 0xD7 || c == 0xF7 || (c >= 0x2000 && c < 0x2070))
            out[n++] = c == 0x2013 || c == 0x2014 ? '-' : c == 0x2018 || c == 0x2019 ? '\'' : ' ';
        else if (c == 0xFF08 || c == 0xFF09)
            out[n++] = c == 0xFF08 ? '(' : ')';
        else {
            memcpy(out + n, from, (size_t)(p - from));
            n += (size_t)(p - from);
        }
    }
    out[n] = '\0';
}

const char *path_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

void path_dir(char *out, size_t size, const char *path)
{
    const char *name = path_name(path);
    size_t n = name > path ? (size_t)(name - path - 1) : 0;
    if (n >= size)
        n = size - 1;
    memcpy(out, path, n);
    out[n] = '\0';
}

void path_stem(char *out, size_t size, const char *path)
{
    snprintf(out, size, "%s", path);
    char *name = strrchr(out, '/');
    char *dot = strrchr(name ? name + 1 : out, '.');
    if (dot && dot != (name ? name + 1 : out))
        *dot = '\0';
}

bool has_ext(const char *path, const char *ext)
{
    const char *dot = strrchr(path_name(path), '.');
    return dot && strcasecmp(dot + 1, ext) == 0;
}

static char note_rows[60][400];
static int note_count;
static pthread_mutex_t note_lock = PTHREAD_MUTEX_INITIALIZER;

void note(const char *format, ...)
{
    char row[400];
    va_list list;
    va_start(list, format);
    vsnprintf(row, sizeof(row), format, list);
    va_end(list);
    pthread_mutex_lock(&note_lock);
    snprintf(note_rows[note_count++ % 60], sizeof(row), "%u %s", (unsigned int)(now_ms() / 1000), row);
    pthread_mutex_unlock(&note_lock);
    fprintf(stderr, "%s\n", row);
}

char *notes(void)
{
    char *out = malloc(sizeof(note_rows) + 100);
    size_t used = 0;
    if (!out)
        return NULL;
    out[0] = '\0';
    pthread_mutex_lock(&note_lock);
    for (int i = note_count > 60 ? note_count - 60 : 0; i < note_count; ++i)
        used += (size_t)sprintf(out + used, "%s\n", note_rows[i % 60]);
    pthread_mutex_unlock(&note_lock);
    return out;
}

int run_script(const char *script, const char *command, const char *argument, char *out, size_t size, int limit_ms, atomic_bool *stop)
{
    int pipes[2], most = (int)sysconf(_SC_OPEN_MAX);
    if (size)
        out[0] = '\0';
    if (most < 0 || most > 1024)
        most = 1024;
    if (pipe2(pipes, O_CLOEXEC))
        return -1;
    pid_t child = fork();
    if (child == 0) {
        setpgid(0, 0);
        int nothing = open("/dev/null", O_RDWR);
        dup2(nothing, 0);
        dup2(pipes[1], 1);
        /* Not every library keeps its files to this program. The sound card is one of them: what the script leaves running, for
         * the Wi-Fi, would have it open as well, and the next song would have to wait until that is over. */
        for (int fd = 3; fd < most; ++fd)
            close(fd);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        execl("/bin/sh", "sh", script, command, argument, (char *)NULL);
        _exit(127);
    }
    close(pipes[1]);
    if (child < 0) {
        close(pipes[0]);
        return -1;
    }
    setpgid(child, child);
    size_t used = 0;
    uint64_t end = now_ms() + (uint64_t)limit_ms;
    bool closed = false;
    while (!closed && now_ms() < end && !(stop && *stop)) {
        struct pollfd p = {.fd = pipes[0], .events = POLLIN};
        if (poll(&p, 1, 200) <= 0)
            continue;
        char spill[256];
        bool full = used + 1 >= size;
        ssize_t n = read(pipes[0], full ? spill : out + used, full ? sizeof(spill) : size - 1 - used);
        if (n <= 0)
            closed = true;
        else if (!full)
            used += (size_t)n;
    }
    close(pipes[0]);
    if (size)
        out[used] = '\0';
    if (!closed)
        kill(-child, SIGTERM);
    int status = 0;
    for (int i = 0; waitpid(child, &status, WNOHANG) == 0; ++i) {
        if (i == 150)
            kill(-child, SIGKILL);
        if (i == 200) /* the kernel holds it, for a card that doesn't answer for example: nobody can end it, and nobody waits for that */
            return -1;
        usleep(20000);
    }
    return closed && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int64_t days_since_1970(int year, int month, int day)
{
    int y = year - (month <= 2); /* counted in years that begin with March */
    return (int64_t)y * 365 + y / 4 - y / 100 + y / 400 + (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1 - 719468;
}

bool newer_version(const char *version, const char *than)
{
    int part[2][3];
    for (int i = 0; i < 2; ++i) {
        int end = 0;
        const char *s = i ? than : version;
        if (strspn(s, "0123456789.") != strlen(s) || sscanf(s, "%3d.%3d.%3d%n", &part[i][0], &part[i][1], &part[i][2], &end) != 3 || s[end])
            return false;
    }
    for (int k = 0; k < 3; ++k)
        if (part[0][k] != part[1][k])
            return part[0][k] > part[1][k];
    return false;
}
