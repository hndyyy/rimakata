#include "plays.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "store.h"
#include "util.h"

/* Everything that was heard, in the order it was heard, for whoever wants to look at it on a computer. It is not read by the app
 * itself, so it is only ever added to; when it gets big the old one is kept as "dimainkan-lama.csv". */
#define LOG_MOST (8 << 20)

/* Once so much was heard, every count is halved. So what is liked now needn't catch up with what was liked years ago, and never
 * are there more songs in here than this. */
#define MOST_PLAYS 1000

typedef struct {
    uint64_t song;
    int count;
    unsigned int last; /* the higher, the later it was heard */
    int64_t at;        /* when that was, in seconds since 1970; 0 when the clock wasn't known */
} heard;

static heard songs[MOST_PLAYS];
static int song_count, total;
static unsigned int latest;
static char file[600]; /* empty: not started */
static char log_file[600]; /* empty: nobody wants the log */
static bool unread;    /* it is there but couldn't be read: then it stays as it is */

static void halve(void)
{
    int kept = 0;
    total = 0;
    for (int i = 0; i < song_count; ++i) {
        songs[i].count /= 2;
        total += songs[i].count;
        if (songs[i].count)
            songs[kept++] = songs[i];
    }
    song_count = kept;
}

static heard *find(uint64_t song)
{
    for (int i = 0; i < song_count; ++i)
        if (songs[i].song == song)
            return &songs[i];
    return NULL;
}

void plays_start(const char *path)
{
    plays_stop();
    snprintf(file, sizeof(file), "%s", path);
    /* The log lies next to the counts, which are all that the app itself reads. */
    snprintf(log_file, sizeof(log_file), "%s", path);
    char *cut = strrchr(log_file, '/');
    if (cut && (size_t)(cut - log_file) + 14 < sizeof(log_file))
        snprintf(cut + 1, sizeof(log_file) - (size_t)(cut - log_file) - 1, "dimainkan.csv");
    else
        log_file[0] = '\0';
    errno = 0;
    char *data = read_file(file, 200000, NULL);
    unread = !data && errno && errno != ENOENT;
    if (unread)
        note("%s not read", file);
    for (char *row = data; row && *row && song_count < MOST_PLAYS;) {
        unsigned long long song;
        heard h = {0};
        long long at = 0;
        /* A second number came with 1.13.0; older files have only the three. */
        if (sscanf(row, "%16llx %4d %9u %18lld", &song, &h.count, &h.last, &at) >= 3 && h.count > 0 && h.count <= MOST_PLAYS && !find(song)) {
            h.song = song;
            h.at = at > 0 ? at : 0;
            songs[song_count++] = h;
            total += h.count;
            latest = h.last > latest ? h.last : latest;
        }
        row = strchr(row, '\n');
        if (row)
            ++row;
    }
    free(data);
}

void plays_stop(void)
{
    song_count = total = 0;
    latest = 0;
    file[0] = '\0';
    log_file[0] = '\0';
    unread = false;
}

static void save(void)
{
    if (unread)
        return;
    char *data = NULL;
    size_t length = 0;
    FILE *f = open_memstream(&data, &length);
    if (!f)
        return;
    for (int i = 0; i < song_count; ++i)
        fprintf(f, "%016llx %d %u %lld\n", (unsigned long long)songs[i].song, songs[i].count, songs[i].last, (long long)songs[i].at);
    if (fclose(f) == 0)
        write_file(file, data, length);
    free(data);
}

/* One line for each song that was heard, with the time it was counted. A name may hold a comma, so it stands in quotes. */
static void log_one(const char *song)
{
    if (!log_file[0] || !store_roomy())
        return;
    struct stat size;
    if (stat(log_file, &size) == 0 && size.st_size > LOG_MOST) {
        char old[700];
        snprintf(old, sizeof(old), "%s", log_file);
        char *ext = strrchr(old, '.');
        if (ext && (size_t)(ext - old) + 12 < sizeof(old))
            snprintf(ext, sizeof(old) - (size_t)(ext - old), "-lama.csv");
        else
            return;
        if (file_exists(old))
            unlink(old);
        if (rename(log_file, old))
            return;
    }
    FILE *f = fopen(log_file, "a");
    if (!f)
        return;
    time_t now = time(NULL);
    fprintf(f, "%lld,\"", (long long)(now > 0 ? now : 0));
    for (const char *p = song; *p; ++p) {
        if (*p == '"')
            fputc('"', f);
        fputc(*p, f);
    }
    fprintf(f, "\"\n");
    fflush(f);
    fclose(f);
}

void plays_count(const char *song)
{
    if (!file[0])
        return;
    while (total >= MOST_PLAYS)
        halve();
    heard *h = find(hash_text(song));
    if (!h) {
        h = &songs[song_count++];
        *h = (heard){.song = hash_text(song)};
    }
    ++h->count;
    ++total;
    h->last = ++latest;
    time_t now = time(NULL);
    h->at = now > 0 ? (int64_t)now : h->at;
    save();
    log_one(song);
}

unsigned int plays_now(void)
{
    return latest;
}

static unsigned int began; /* for compare_heard */
static int compare_heard(const void *pa, const void *pb)
{
    const heard *a = pa, *b = pb;
    bool x = began && a->last > began, y = began && b->last > began;
    if (x || y)
        return x && y ? (a->last > b->last) - (a->last < b->last) : y - x;
    return a->count != b->count ? b->count - a->count : (a->last < b->last) - (a->last > b->last);
}

/* The songs that haven't been heard for so long that they may be forgotten, and those that never were. They keep the order of
 * the collection, so an album stays together. Caller frees. */
int *plays_cold(const library *lib, int days, int most, int *count)
{
    *count = 0;
    if (!lib || days <= 0 || most <= 0)
        return NULL;
    time_t clock_now = time(NULL);
    int64_t cutoff = clock_now > 0 ? (int64_t)clock_now - (int64_t)days * 86400 : 0;
    int *out = malloc(sizeof(int) * (size_t)most);
    for (int i = 0; out && i < lib->track_count && *count < most; ++i) {
        const heard *h = find(hash_text(lib->tracks[i].path));
        if (!h || (cutoff && h->at && h->at < cutoff))
            out[(*count)++] = i;
    }
    return out;
}

typedef struct {
    heard h;
    int track;
} found;

int *plays_tracks(const library *lib, int most, unsigned int since, int *count)
{
    *count = 0;
    began = since;
    int n = 0;
    found *all = malloc(sizeof(*all) * (size_t)(song_count + 1));
    int *out = malloc(sizeof(int) * (size_t)(song_count + 1));
    for (int i = 0; all && lib && i < lib->track_count && n < song_count; ++i) {
        const heard *h = find(hash_text(lib->tracks[i].path));
        if (h)
            all[n++] = (found){.h = *h, .track = i};
    }
    if (all && out && n) {
        qsort(all, (size_t)n, sizeof(*all), compare_heard); /* what is compared comes first in it */
        while (*count < n && *count < most) {
            out[*count] = all[*count].track;
            ++*count;
        }
    }
    free(all);
    return out;
}
