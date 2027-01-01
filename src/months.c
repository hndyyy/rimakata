#include "months.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "clock.h"
#include "util.h"

#define MOST_SONGS 1000 /* in a month; then the one that was heard least makes room, but still counts for the whole */
#define NEVER -1

typedef struct {
    uint64_t song;
    int64_t ms;
    int plays;
} heard;
typedef struct {
    int month, plays, count;
    int64_t ms;
    heard songs[MOST_SONGS];
} month_data;

static char folder[500];               /* empty: not started */
static month_data now = {.month = NEVER}; /* the one that music is counted for */
static bool unread;                    /* it has a file that couldn't be read: that is better than what this visit knows, and stays */
static bool unsaved, joined;           /* joined: what was heard while nobody knew the day is in it, but is still in a file of its own */

static int month_now(void)
{
    struct tm t;
    return clock_local(&t) ? (t.tm_year + 1900) * 12 + t.tm_mon : 0;
}

static const char *file_of(int month, char out[600])
{
    snprintf(out, 600, "%s/%04d-%02d", folder, month / 12, month ? month % 12 + 1 : 0);
    return out;
}

/* What a file with this name is for, or NEVER: not one of these. */
static int month_named(const char *name)
{
    int year = 0, month = 0;
    if (strlen(name) != 7 || strspn(name, "0123456789") != 4 || name[4] != '-' || strspn(name + 5, "0123456789") != 2)
        return NEVER;
    sscanf(name, "%4d-%2d", &year, &month);
    return year >= 2020 && month >= 1 && month <= 12 ? year * 12 + month - 1 : year || month ? NEVER : 0;
}

/* The first row tells what the month was in all. */
static bool read_sum(const char *row, int *seconds, int *plays)
{
    return sscanf(row, "semua %9d %9d", seconds, plays) == 2 && *seconds >= 0 && *plays >= 0;
}

/* False when there is a file that couldn't be read. One with nonsense in it is as good as none. */
static bool read_month(int month, month_data *d)
{
    errno = 0;
    char path[600], *data = read_file(file_of(month, path), 100000, NULL), *row = data;
    bool fine = data || !errno || errno == ENOENT;
    int seconds, plays;
    memset(d, 0, sizeof(*d));
    d->month = month;
    if (data && read_sum(data, &seconds, &plays)) {
        d->ms = seconds * 1000LL;
        d->plays = plays;
        while (d->count < MOST_SONGS && (row = strchr(row, '\n'))) {
            unsigned long long song;
            if (sscanf(++row, "%16llx %9d %9d", &song, &plays, &seconds) == 3 && seconds >= 0 && plays >= 0)
                d->songs[d->count++] = (heard){.song = song, .ms = seconds * 1000LL, .plays = plays};
        }
    }
    free(data);
    if (!fine)
        note("%s not read", path);
    return fine;
}

static void save(void)
{
    if (unread)
        return;
    char path[600], *data = NULL;
    size_t length = 0;
    FILE *f = open_memstream(&data, &length);
    if (!f)
        return;
    fprintf(f, "semua %d %d\n", (int)(now.ms / 1000), now.plays);
    for (int i = 0; i < now.count; ++i)
        fprintf(f, "%016llx %d %d\n", (unsigned long long)now.songs[i].song, now.songs[i].plays, (int)(now.songs[i].ms / 1000));
    if (fclose(f) == 0 && write_file(file_of(now.month, path), data, length)) {
        unsaved = false;
        if (joined)
            unlink(file_of(0, path));
        joined = false;
    }
    free(data);
}

static void add(uint64_t song, int64_t ms, int plays)
{
    heard *h = NULL;
    for (int i = 0; i < now.count; ++i) {
        heard *one = &now.songs[i];
        if (one->song == song) {
            h = one;
            break;
        }
        if (!h || one->plays < h->plays || (one->plays == h->plays && one->ms < h->ms))
            h = one;
    }
    if (!h || h->song != song) {
        if (now.count < MOST_SONGS)
            h = &now.songs[now.count++];
        *h = (heard){.song = song};
    }
    h->ms += ms;
    h->plays += plays;
}

static int compare_month(const void *pa, const void *pb)
{
    const int *a = pa, *b = pb;
    return !*a || !*b ? (*a > *b) - (*a < *b) : (*a < *b) - (*a > *b); /* of an unknown day: that was just now */
}

/* The months that have a file, the latest first. Returns how many of them are in out. */
static int find_files(int *out, int most)
{
    int n = 0;
    DIR *d = opendir(folder);
    for (struct dirent *e; d && n < most && (e = readdir(d));)
        if (month_named(e->d_name) != NEVER)
            out[n++] = month_named(e->d_name);
    if (d)
        closedir(d);
    qsort(out, (size_t)n, sizeof(*out), compare_month);
    return n;
}

/* The oldest go, and the month that begins has no file yet. Counted by files, not by the date: a server that tells a wrong year once
 * doesn't cost all that was before. */
static void forget_oldest(void)
{
    char path[600];
    int all[64], n = find_files(all, 64), kept = MONTHS_KEPT - 1 + (n && !all[0]);
    for (int i = 0; i < n; ++i)
        kept += all[i] == now.month;
    for (int i = kept; i < n; ++i)
        if (all[i] != now.month)
            unlink(file_of(all[i], path));
}

/* Goes on with the month that it is by now. What was heard before anyone knew the day goes along. */
static void turn(void)
{
    int month = month_now();
    if (!month || month == now.month)
        return;
    if (now.month) {
        if (unsaved)
            save();
        unread = !read_month(month, &now);
        unsaved = joined = false;
    } else {
        month_data *before = malloc(sizeof(*before));
        if (!before)
            return;
        *before = now;
        bool whole = !unread;
        unread = !read_month(month, &now);
        for (int i = 0; i < before->count; ++i)
            add(before->songs[i].song, before->songs[i].ms, before->songs[i].plays);
        now.ms += before->ms;
        now.plays += before->plays;
        unsaved = before->ms || before->plays;
        joined = whole && unsaved;
        free(before);
        if (unsaved)
            save();
    }
    forget_oldest();
}

void months_start(const char *where)
{
    months_stop();
    snprintf(folder, sizeof(folder), "%s", where);
    make_dirs(folder);
    unread = !read_month(0, &now);
    turn();
}

void months_stop(void)
{
    if (folder[0] && unsaved)
        save();
    folder[0] = '\0';
    now.month = NEVER;
    unread = unsaved = joined = false;
}

void months_heard(const char *song, int ms, bool once)
{
    if (!folder[0] || (ms <= 0 && !once))
        return;
    turn();
    ms = ms < 0 ? 0 : ms;
    add(hash_text(song), ms, once);
    now.ms += ms;
    now.plays += once;
    unsaved = true;
    if (once)
        save();
}

int months_list(month_sum *out, int most)
{
    if (!folder[0])
        return 0;
    turn();
    int all[64], n = find_files(all, 63), count = 0, known = 0;
    while (known < n && all[known] != now.month)
        ++known;
    if (known == n) { /* nothing of it is written yet */
        all[n++] = now.month;
        qsort(all, (size_t)n, sizeof(*all), compare_month);
    }
    for (int i = 0; i < n && count < most; ++i) {
        month_sum one = {.month = all[i], .seconds = (int)(now.ms / 1000), .plays = now.plays};
        if (all[i] != now.month) {
            char path[600], row[80] = "";
            FILE *f = fopen(file_of(all[i], path), "re");
            bool said = f && fgets(row, sizeof(row), f) && read_sum(row, &one.seconds, &one.plays);
            if (f)
                fclose(f);
            if (!said || (!all[i] && joined))
                continue;
        }
        if (one.seconds || one.plays)
            out[count++] = one;
    }
    return count;
}

static int compare_song(const void *pa, const void *pb)
{
    const heard *a = pa, *b = pb;
    return (a->song > b->song) - (a->song < b->song);
}

/* Keeps the best few, the best first. */
static void rank(month_best *list, int *count, const month_best *it, bool by_time)
{
    int at = *count;
    for (; at > 0; --at) {
        const month_best *is = &list[at - 1];
        int more = by_time ? it->seconds - is->seconds : it->plays - is->plays, then = by_time ? it->plays - is->plays : it->seconds - is->seconds;
        if (more < 0 || (!more && then <= 0))
            break;
    }
    if (at >= MONTH_TOP)
        return;
    if (*count < MONTH_TOP)
        ++*count;
    memmove(&list[at + 1], &list[at], sizeof(*list) * (size_t)(*count - 1 - at));
    list[at] = *it;
}

/* What a month (or a whole year) was, from the numbers it holds. */
static void report_fill(month_data *d, int month, const library *lib, month_report *out)
{
    out->sum = (month_sum){.month = month, .seconds = (int)(d->ms / 1000), .plays = d->plays};
    qsort(d->songs, (size_t)d->count, sizeof(*d->songs), compare_song);
    /* Only what was heard, as a small collection of its own. */
    library few = {.tracks = malloc(sizeof(track) * (size_t)(d->count + 1))};
    struct {
        int track;
        const heard *h;
    } *is = malloc(sizeof(*is) * (size_t)(d->count + 1));
    for (int i = 0; lib && is && few.tracks && i < lib->track_count && few.track_count < d->count; ++i) {
        heard key = {.song = hash_text(lib->tracks[i].path)};
        const heard *h = bsearch(&key, d->songs, (size_t)d->count, sizeof(key), compare_song);
        if (!h)
            continue;
        is[few.track_count].track = i;
        is[few.track_count].h = h;
        few.tracks[few.track_count++] = lib->tracks[i];
        month_best one = {.track = i, .seconds = (int)(h->ms / 1000), .plays = h->plays};
        if (h->plays)
            rank(out->songs, &out->song_count, &one, false);
    }
    groups g = library_groups(&few, BY_ARTIST);
    for (int i = 0; i < g.count; ++i) {
        month_best one = {0};
        int64_t ms = 0, most = -1;
        for (int k = 0; k < g.list[i].count; ++k) {
            const heard *h = is[g.list[i].tracks[k]].h;
            ms += h->ms;
            one.plays += h->plays;
            if (h->ms > most) {
                most = h->ms;
                one.track = is[g.list[i].tracks[k]].track;
            }
        }
        one.seconds = (int)(ms / 1000);
        snprintf(one.name, sizeof(one.name), "%s", g.list[i].name);
        if (*one.name && one.seconds)
            rank(out->artists, &out->artist_count, &one, true);
    }
    groups_free(&g);
    free(few.tracks);
    free(is);
}

bool months_report(int month, const library *lib, month_report *out)
{
    memset(out, 0, sizeof(*out));
    if (!folder[0])
        return false;
    turn();
    month_data *d = malloc(sizeof(*d));
    if (d && month == now.month)
        *d = now;
    else if (d)
        read_month(month, d);
    if (!d || !(d->ms / 1000 || d->plays)) {
        free(d);
        return false;
    }
    report_fill(d, month, lib, out);
    free(d);
    return true;
}

/* Puts one month's numbers into the year. A song that was heard in two months is counted once, with both. */
static void year_add(month_data *d, const month_data *one)
{
    d->ms += one->ms;
    d->plays += one->plays;
    for (int i = 0; i < one->count; ++i) {
        heard *h = NULL;
        for (int k = 0; k < d->count && !h; ++k)
            if (d->songs[k].song == one->songs[i].song)
                h = &d->songs[k];
        if (!h) {
            if (d->count == MOST_SONGS) /* the year holds the same as a month: enough to name the best */
                continue;
            h = &d->songs[d->count++];
            *h = (heard){.song = one->songs[i].song};
        }
        h->ms += one->songs[i].ms;
        h->plays += one->songs[i].plays;
    }
}

/* The whole year, as the month it would be if there were such a page. month of the report: year * 12. */
bool months_year(int year, const library *lib, month_report *out)
{
    memset(out, 0, sizeof(*out));
    if (!folder[0] || year < 1)
        return false;
    turn();
    month_data *d = calloc(1, sizeof(*d)), *one = malloc(sizeof(*one));
    if (!d || !one) {
        free(d);
        free(one);
        return false;
    }
    for (int m = 0; m < 12; ++m) {
        int month = year * 12 + m;
        bool fine = true;
        if (month == now.month)
            *one = now;
        else
            fine = read_month(month, one);
        if (fine)
            year_add(d, one);
    }
    free(one);
    if (!(d->ms / 1000 || d->plays)) {
        free(d);
        return false;
    }
    report_fill(d, year * 12, lib, out);
    free(d);
    return true;
}
