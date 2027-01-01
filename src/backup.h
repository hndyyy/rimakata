#ifndef RK_BACKUP_H
#define RK_BACKUP_H

#include <stdbool.h>

/* Everything that the app remembers about the collection, in one file: the settings, what was heard, the months, the stars,
 * the lyric timings and the queue. It is made to be copied to a computer and put back after a card was changed or the app
 * was begun anew. The songs themselves are not in it. */
bool backup_make(const char *data, const char *out);
/* Puts back what is in such a file. *count: how many files were written. Rimakata has to be started again afterwards, so
 * that what it holds in memory doesn't write over it. */
bool backup_restore(const char *data, const char *in, int *count);

#endif
