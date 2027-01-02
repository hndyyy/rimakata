#ifndef RK_RATE_H
#define RK_RATE_H

#include <stdbool.h>
#include <stdint.h>

/* From one sample rate to another, for Bluetooth headphones: those take only one, and to begin anew for every song that has another they
 * need two seconds. Two sides, one sound at a time, all from one thread. What can be heard, up to 20 kHz, stays as it is: whatever is
 * added to it is more than 90 dB softer. */
#define RATE_MOST 2048 /* frames that may go in at once */
/* Begins anew, with these two. False: there is no memory for it. */
bool rate_set(unsigned int from, unsigned int to);
/* Begins anew with the same two, as after a jump. */
void rate_reset(void);
/* So many frames may go in when no more than these may come out. */
int rate_room(int out);
/* Returns how many came out: a frame does as soon as the thousandth of a second behind it is known. */
int rate_run(const int32_t *in, int count, int32_t *out);
/* Nothing follows: the rest of what went in. */
int rate_end(int32_t *out);
void rate_free(void);

#endif
