#include "stars.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* More than this and the ones that were rated longest ago make room. Nobody rates more than a shelf of songs. */
#define MOST_STARS 5000

typedef struct {
    uint64_t song;
    unsigned int when; /* the higher, the later it was rated */
    int stars;
} rated;

static rated list[MOST_STARS];
static int count;
static unsigned int latest;
static char file[600]; /* empty: not started */
static bool unread;    /* it is there but couldn't be read: then it stays as it is */

void stars_start(const char *path)
{
    stars_stop();
    snprintf(file, sizeof(file), "%s", path);
    errno = 0;
    char *data = read_file(file, 200000, NULL);
    unread = !data && errno && errno != ENOENT;
    if (unread)
        note("%s not read", file);
    for (char *row = data; row && *row && count < MOST_STARS;) {
        unsigned long long song;
        unsigned int when;
        int stars;
        if (sscanf(row, "%16llx %9u %d", &song, &when, &stars) == 3 && stars >= 1 && stars <= STARS_MOST) {
            list[count++] = (rated){.song = song, .when = when, .stars = stars};
            latest = when > latest ? when : latest;
        }
        row = strchr(row, '\n');
        if (row)
            ++row;
    }
    free(data);
}

void stars_stop(void)
{
    count = 0;
    latest = 0;
    file[0] = '\0';
    unread = false;
}

static rated *find(uint64_t song)
{
    for (int i = 0; i < count; ++i)
        if (list[i].song == song)
            return &list[i];
    return NULL;
}

int stars_get(const char *song)
{
    const rated *r = song && *song ? find(hash_text(song)) : NULL;
    return r ? r->stars : 0;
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
    for (int i = 0; i < count; ++i)
        fprintf(f, "%016llx %u %d\n", (unsigned long long)list[i].song, list[i].when, list[i].stars);
    if (fclose(f) == 0)
        write_file(file, data, length);
    free(data);
}

void stars_set(const char *song, int stars)
{
    if (!file[0] || !song || !*song)
        return;
    if (stars < 0)
        stars = 0;
    if (stars > STARS_MOST)
        stars = STARS_MOST;
    uint64_t key = hash_text(song);
    int kept = 0;
    for (int i = 0; i < count; ++i)
        if (list[i].song != key)
            list[kept++] = list[i];
    if (stars) {
        if (kept == MOST_STARS) { /* the one rated longest ago goes */
            int oldest = 0;
            for (int i = 1; i < kept; ++i)
                if (list[i].when < list[oldest].when)
                    oldest = i;
            memmove(list + oldest, list + oldest + 1, sizeof(rated) * (size_t)(kept - oldest - 1));
            --kept;
        }
        list[kept++] = (rated){.song = key, .when = ++latest, .stars = stars};
    }
    count = kept;
    save();
}

int stars_count(int least)
{
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (list[i].stars >= least)
            ++n;
    return n;
}

typedef struct {
    unsigned int when;
    int stars, track;
} choice;

/* The best first; of two alike the one that was rated last. */
static int compare_choice(const void *pa, const void *pb)
{
    const choice *a = pa, *b = pb;
    if (a->stars != b->stars)
        return b->stars - a->stars;
    return a->when > b->when ? -1 : a->when < b->when;
}

int *stars_tracks(const library *lib, int least, int *count_out)
{
    *count_out = 0;
    if (!lib || least < 1)
        return NULL;
    int n = 0;
    choice *all = malloc(sizeof(*all) * (size_t)(count + 1));
    for (int i = 0; all && i < lib->track_count; ++i) {
        const rated *r = find(hash_text(lib->tracks[i].path));
        if (r && r->stars >= least)
            all[n++] = (choice){.when = r->when, .stars = r->stars, .track = i};
    }
    int *out = n ? malloc(sizeof(int) * (size_t)n) : NULL;
    if (out) {
        qsort(all, (size_t)n, sizeof(*all), compare_choice);
        for (int i = 0; i < n; ++i)
            out[i] = all[i].track;
        *count_out = n;
    }
    free(all);
    return out;
}
