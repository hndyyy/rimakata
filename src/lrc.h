#ifndef RK_LRC_H
#define RK_LRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int32_t at_ms;
    char *text;
    char *also, *more; /* the same in another language, or NULL; and once more, when there is also how it sounds */
    int first_word, word_count; /* into lrc::words: each word with its own time, when the file says so */
} lrc_line;

/* Where one word of a line begins, and when it is sung. */
typedef struct {
    int32_t at_ms;
    int at; /* byte of the line's text */
} lrc_word;

typedef struct {
    int count;
    lrc_line *lines;
    lrc_word *words;
    int word_count;
    char *memory, *given; /* given: the translations that came later */
    bool plain; /* words without times: to be read, not followed */
} lrc;

/* Standard LRC. NULL when the text holds no timed line. Accepts UTF-8 and UTF-16 with a BOM.
 * Lines that all have the same time come out as plain words. When most lines come twice at the same time, the first of the
 * two is what is sung, and the other its translation. */
lrc *lrc_parse(const char *data, size_t length);
/* Words without times, a line each; an empty line stands between two verses. NULL when this can't be a song's words. */
lrc *lrc_words(const char *data, size_t length);
/* Puts a translation beside each line, or none where it is NULL. They are copied. */
bool lrc_give(lrc *lyrics, const char *const *texts);
/* Translations that were given don't count. */
bool lrc_equal(const lrc *a, const lrc *b);
void lrc_free(lrc *lyrics);
/* Line being sung at a position, -1 before the first one and for plain words. */
int lrc_index(const lrc *lyrics, int32_t position_ms);
/* The word of a line being sung at that moment: -1 before the first one, and for lines without their own times. */
int lrc_word_at(const lrc *lyrics, int line, int32_t position_ms);
/* Where that word begins, as bytes into the line's text. */
int lrc_word_bytes(const lrc *lyrics, int line, int word);
/* Writes "[offset:]" into a lyrics file, in one step, so other players show it the same way. False when it can't. */
bool lrc_write_offset(const char *path, long ms);

#endif
