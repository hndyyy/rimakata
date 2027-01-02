#ifndef RK_TRANSLATE_H
#define RK_TRANSLATE_H

#include <stdbool.h>

#include "http.h"
#include "lrc.h"
#include "text.h"

/* Timed lyrics in the language of the listener, by MyMemory, for who has allowed it. That is free, but only for so many letters
 * a day. So nothing is sent that nobody asked for, and nothing twice: what came is kept, and the next time it is there at once. */
typedef enum {
    TRANSLATE_IDLE,    /* something isn't translated yet, and it can be fetched */
    TRANSLATE_OWN,     /* the song is in that language already */
    TRANSLATE_BUSY,    /* it is being fetched, or waits for its turn */
    TRANSLATE_DONE,
    TRANSLATE_NONE,    /* it was asked for, and nothing useful came */
    TRANSLATE_USED_UP, /* no more today */
    TRANSLATE_OFFLINE, /* this and the next one are only ends: it can be tried again */
    TRANSLATE_SERVER,
} translate_state;

/* After lyrics_start, whose thread does the asking; and the end after lyrics_stop. server may be NULL: then nobody is asked. */
void translate_start(const http_server *server, void (*changed)(void));
void translate_stop(void);
/* Is a song in this language already? Only when that is plain to see. */
bool translate_speaks(const lrc *words, language to);
/* The words on the page, and the language wanted for them. NULL: none. What is fetched for other songs goes on. */
void translate_song(const lrc *words, language to);
/* What is missing for them is fetched, behind what was asked for before, whatever is on the page by then. False: there is nothing to fetch. */
bool translate_fetch(void);
/* Not for them after all. Only the request under way is still finished, and what came stays. */
void translate_leave(void);
/* For nobody any more. */
void translate_drop(void);
/* Puts what there is beside those words, which are the ones of translate_song, and takes away what is there for another language.
 * False when nothing has changed since the last time. */
bool translate_give(lrc *words);
translate_state translate_get(void);
/* How the fetching for them ended, once. TRANSLATE_IDLE: there is nothing to tell. */
translate_state translate_ended(void);
/* How much of what may be sent in a day is left, in percent. Less than 0: nobody knows, because nobody knows what day it is. */
int translate_left(void);
/* In how many seconds there is a new share; 0 while nobody knows. */
int translate_renews(void);
/* Nobody knows what day it is, and the last share that is known of was used up: the first answer will tell. */
bool translate_unsure(void);

#endif
