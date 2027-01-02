#ifndef RK_CLOCK_H
#define RK_CLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "zone.h"

/* The time of day. The Disc may begin in 2020 when it is switched on, and its clock isn't this app's to set. But who answers on
 * the internet says what time it is, and that is kept next to it. Nothing is asked for this alone. */

/* The Disc's own clock can't be right: it is earlier than this version. */
bool clock_lost(void);
/* path: where it is kept until the Disc is switched off, so it is still known when the app is opened again. */
void clock_start(const char *path);
/* ms since the Disc was switched on, also while it slept. */
int64_t clock_awake(void);
/* The head of an answer, from a server that has proved who it is, and when it began to come in. */
void clock_hear(const char *head, int64_t came);
/* Seconds since 1970, or 0 while nobody knows. */
int64_t clock_now(void);
/* Where the listener is; NULL, as at first: where the Disc says it is. For the thread of the screen, as all that follows. */
void clock_zone(const zone *z);
/* The same where the listener is, as day and time. False while nobody knows. */
bool clock_local(struct tm *here);
/* And there; NULL: where the Disc says it is. */
bool clock_there(const zone *z, struct tm *there);
/* How far the Disc's own zone is ahead of Greenwich, in minutes. False when it has none. */
bool clock_disc(int *minutes);

#endif
