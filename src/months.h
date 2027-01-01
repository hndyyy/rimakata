#ifndef RK_MONTHS_H
#define RK_MONTHS_H

#include "library.h"

/* What was heard in each month: how long, and how often each song. It stays on the Disc, and without the names of the songs.
 * A month is year * 12 + 0 to 11. 0 is the time in which nobody knew what day it was: it goes to the month in which the clock is
 * right again. */
#define MONTHS_KEPT 13
#define MONTH_TOP 3 /* so many are named */

typedef struct {
    int month, seconds, plays; /* also of songs that are no longer on the card */
} month_sum;

typedef struct {
    char name[200]; /* of an artist */
    int track;      /* of an artist the song that was heard most */
    int seconds, plays;
} month_best;

typedef struct {
    month_sum sum;
    month_best songs[MONTH_TOP], artists[MONTH_TOP];
    int song_count, artist_count;
} month_report;

/* folder: one file for each month. */
void months_start(const char *folder);
void months_stop(void);
/* So much more of the song was heard. once: now it counts as heard once more; only then something is written. */
void months_heard(const char *song, int ms, bool once);
/* Those with something in them, the latest first. Returns how many. */
int months_list(month_sum *out, int most);
/* False when there is nothing about it. lib may be NULL: then nobody is named. */
bool months_report(int month, const library *lib, month_report *out);
/* The whole year at once, as one month: out->sum.month is year * 12. False when nothing was heard in it. */
bool months_year(int year, const library *lib, month_report *out);

#endif
