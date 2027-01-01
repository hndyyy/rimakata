#ifndef RK_STARS_H
#define RK_STARS_H

#include "library.h"

/* How good a song is thought to be: one to five stars. It stays on the Disc, without the names of the songs, next to what
 * plays_of knows about them. Songs that were never rated are not stars_get-ed in any list. */
#define STARS_MOST 5

void stars_start(const char *path);
void stars_stop(void);
/* 0: not rated, or rated with no stars any more. */
int stars_get(const char *song);
/* 0 to STARS_MOST; 0 forgets it. */
void stars_set(const char *song, int stars);
/* The songs with at least `least` stars, the best first; of two alike the one that was rated last comes first. Caller frees. */
int *stars_tracks(const library *lib, int least, int *count);
/* How many songs have at least that many stars. */
int stars_count(int least);

#endif
