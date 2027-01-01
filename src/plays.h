#ifndef RK_PLAYS_H
#define RK_PLAYS_H

#include "library.h"

/* How often each song was heard. It stays on the Disc, and without the names of the songs. */
void plays_start(const char *path);
void plays_stop(void);
/* The song was heard once more. */
void plays_count(const char *song);
/* The songs that were heard most often, and of two alike the one that was heard last; caller frees.
 * since, when not 0: what was heard after that moment comes first, one after the other. So whoever began with that list at that
 * moment and opens the app again goes on with the songs that are still to come. */
int *plays_tracks(const library *lib, int most, unsigned int since, int *count);
/* This moment, as a number that grows with every song that was heard. */
unsigned int plays_now(void);
/* The songs that weren't heard for at least that many days, and those that never were; in the order of the collection, at most
 * `most` of them, for a list that fills itself. When the clock isn't known, only those that never were. Caller frees. */
int *plays_cold(const library *lib, int days, int most, int *count);

#endif
