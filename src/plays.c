#include "plays.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

#include "store.h"
#include "util.h"

/* Once so much was heard, every count is halved. So what is liked now needn't catch up with what was liked years ago, and never
 * are there more songs in here than this. */
#define MOST_PLAYS 1000

typedef struct {
    uint64_t song;
    int count;
    unsigned int last; /* the higher, the later it was heard */
    time_t last_time;  /* when it was last heard, in seconds since 1970; 0: never or unknown */
} heard;

static heard songs[MOST_PLAYS];
static int song_count, total;
static unsigned int latest;
static char file[600]; /* empty: not started */
static char csv[600];  /* dimainkan.csv next to the plays file */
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

static void log_play(uint64_t song, int count)
{
    if (!csv[0])
        return;
    FILE *f = fopen(csv, "a");
    if (f) {
        fprintf(f, "%lld,%016llx,%d\n", (long long)time(NULL), (unsigned long long)song, count);
        fclose(f);
    }
}

void plays_start(const char *path)
{
    plays_stop();
    snprintf(file, sizeof(file), "%s", path);
    char dir[600];
    path_dir(dir, sizeof(dir), file);
    snprintf(csv, sizeof(csv), "%s/dimainkan.csv", dir);
    errno = 0;
    char *data = read_file(file, 200000, NULL);
    unread = !data && errno && errno != ENOENT;
    if (unread)
        note("%s not read", file);
    for (char *row = data; row && *row && song_count < MOST_PLAYS;) {
        unsigned long long song;
        heard h = {0};
        long long t = 0;
        if (sscanf(row, "%16llx %4d %9u %lld", &song, &h.count, &h.last, &t) >= 3 && h.count > 0 && h.count <= MOST_PLAYS && !find(song)) {
            h.song = song;
            h.last_time = (time_t)t;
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
    csv[0] = '\0';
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
        fprintf(f, "%016llx %d %u %lld\n", (unsigned long long)songs[i].song, songs[i].count, songs[i].last, (long long)songs[i].last_time);
    if (fclose(f) == 0)
        write_file(file, data, length);
    free(data);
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
    h->last_time = time(NULL);
    save();
    log_play(h->song, h->count);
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

static int compare_cold(const void *pa, const void *pb)
{
    const found *a = pa, *b = pb;
    /* Least recently heard first; never heard before all. */
    long long at = (long long)a->h.last_time, bt = (long long)b->h.last_time;
    if (at != bt)
        return at < bt ? -1 : 1;
    return a->h.count - b->h.count;
}

int *plays_cold(const library *lib, int days, int most, int *count)
{
    *count = 0;
    if (!lib || !file[0])
        return NULL;
    time_t cutoff = time(NULL) - (time_t)days * 86400;
    found *all = malloc(sizeof(*all) * (size_t)(lib->track_count + 1));
    int *out = malloc(sizeof(int) * (size_t)(lib->track_count + 1));
    int n = 0;
    for (int i = 0; all && out && i < lib->track_count; ++i) {
        const heard *h = find(hash_text(lib->tracks[i].path));
        if (!h || h->last_time <= cutoff)
            all[n++] = (found){.h = h ? *h : (heard){0}, .track = i};
    }
    if (all && out && n) {
        qsort(all, (size_t)n, sizeof(*all), compare_cold);
        while (*count < n && *count < most) {
            out[*count] = all[*count].track;
            ++*count;
        }
    }
    free(all);
    return out;
}
