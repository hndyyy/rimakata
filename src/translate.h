#ifndef RK_TRANSLATE_H
#define RK_TRANSLATE_H

#include <stdbool.h>

#include "http.h"
#include "lrc.h"
#include "text.h"

/* Timed lyrics in the language of the listener, by MyMemory, for who has allowed it. That is free, but only for so many letters
 * a day. So nothing is sent twice: what came is kept, and the next time it is there at once. */
typedef enum {
    TRANSLATE_IDLE,    /* there is something to translate, but nobody asks for it now */
    TRANSLATE_OWN,     /* the song is in that language already */
    TRANSLATE_BUSY,
    TRANSLATE_DONE,
    TRANSLATE_NONE,    /* it was asked for, and nothing useful came */
    TRANSLATE_USED_UP, /* no more today */
    TRANSLATE_OFFLINE,
    TRANSLATE_SERVER,
} translate_state;

/* After lyrics_start, whose thread does the asking; and the end after lyrics_stop. server may be NULL: then nobody is asked. */
void translate_start(const http_server *server, void (*changed)(void));
void translate_stop(void);
/* Is a song in this language already? Only when that is plain to see. */
bool translate_speaks(const lrc *words, language to);
/* The words on the page, and the language wanted for them. NULL: none. */
void translate_song(const lrc *words, language to);
/* May what is missing be asked for now? Can be called again and again. After a no, only the request under way is still finished. */
void translate_ask(bool may);
/* Somebody asks for it, or chose another network: what failed needn't wait any longer. */
void translate_retry(void);
/* There is a network, as was just seen. */
void translate_connected(void);
/* Puts what there is beside those words, which are the ones of translate_song, and takes away what is there for another language.
 * False when nothing has changed since the last time. */
bool translate_give(lrc *words);
translate_state translate_get(void);
/* How much of what may be sent in a day is left, in percent. */
int translate_left(void);

#endif
