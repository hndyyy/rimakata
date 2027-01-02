#include "plays.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* Once so much was heard, every count is halved. So what is liked now needn't catch up with what was liked years ago, and never
 * are there more songs in here than this. */
#define MOST_PLAYS 1000

typedef struct {
    uint64_t song;
    int count;
    unsigned int last; /* the higher, the later it was heard */
} heard;

static heard songs[MOST_PLAYS];
static int song_count, total;
static unsigned int latest;
static char file[600]; /* empty: not started */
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
    errno = 0;
    char *data = read_file(file, 200000, NULL);
    unread = !data && errno && errno != ENOENT;
    if (unread)
        note("%s not read", file);
    for (char *row = data; row && *row && song_count < MOST_PLAYS;) {
        unsigned long long song;
        heard h = {0};
        if (sscanf(row, "%16llx %4d %9u", &song, &h.count, &h.last) == 3 && h.count > 0 && h.count <= MOST_PLAYS && !find(song)) {
            h.song = song;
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
        fprintf(f, "%016llx %d %u\n", (unsigned long long)songs[i].song, songs[i].count, songs[i].last);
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
    save();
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
