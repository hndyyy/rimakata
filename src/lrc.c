#include "lrc.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "util.h"

#define MAX_LINES 5000
#define MAX_TEXT 400
#define MAX_WORDS 20000

static int compare(const void *a, const void *b)
{
    const lrc_line *x = a, *y = b;
    if (x->at_ms != y->at_ms)
        return x->at_ms < y->at_ms ? -1 : 1;
    return x->text < y->text ? -1 : x->text > y->text;
}

/* [mm:ss], [mm:ss.x], [mm:ss.xx], [mm:ss.xxx] and [mm:ss:xx]. Returns the end, or NULL. */
static const char *read_stamp(const char *p, char open, char close, int32_t *ms)
{
    if (*p++ != open)
        return NULL;
    int minutes = 0, seconds = 0, fraction = 0, digits = 0;
    while (isdigit((unsigned char)*p) && digits < 3)
        minutes = minutes * 10 + *p++ - '0', ++digits;
    if (!digits || *p++ != ':')
        return NULL;
    for (digits = 0; isdigit((unsigned char)*p) && digits < 2; ++digits)
        seconds = seconds * 10 + *p++ - '0';
    if (!digits || seconds > 59)
        return NULL;
    if (*p == '.' || *p == ':') {
        ++p;
        int scale = 100;
        for (digits = 0; isdigit((unsigned char)*p) && digits < 3; ++digits, scale /= 10)
            fraction += (*p++ - '0') * scale;
        if (!digits)
            return NULL;
    }
    if (*p != close)
        return NULL;
    *ms = (minutes * 60 + seconds) * 1000 + fraction;
    return p + 1;
}

static char *from_utf16(const unsigned char *in, size_t length, bool little)
{
    char *out = malloc(length / 2 * 3 + 1);
    size_t used = 0;
    for (size_t i = 0; out && i + 1 < length; i += 2) {
        uint32_t c = little ? in[i] | in[i + 1] << 8 : in[i] << 8 | in[i + 1];
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < length) {
            uint32_t d = little ? in[i + 2] | in[i + 3] << 8 : in[i + 2] << 8 | in[i + 3];
            if (d >= 0xDC00 && d < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
                i += 2;
            }
        }
        if (c < 0x80)
            out[used++] = c ? (char)c : ' ';
        else if (c < 0x800) {
            out[used++] = (char)(0xC0 | c >> 6);
            out[used++] = (char)(0x80 | (c & 63));
        } else if (c < 0x10000) {
            out[used++] = (char)(0xE0 | c >> 12);
            out[used++] = (char)(0x80 | (c >> 6 & 63));
            out[used++] = (char)(0x80 | (c & 63));
        } else {
            out[used++] = (char)(0xF0 | c >> 18);
            out[used++] = (char)(0x80 | (c >> 12 & 63));
            out[used++] = (char)(0x80 | (c >> 6 & 63));
            out[used++] = (char)(0x80 | (c & 63));
        }
    }
    if (out)
        out[used] = '\0';
    return out;
}

/* The file as text that ends in a NUL; caller frees. */
static char *to_text(const char *data, size_t length)
{
    const unsigned char *raw = (const unsigned char *)data;
    if (!data || !length)
        return NULL;
    if (length >= 2 && ((raw[0] == 0xFF && raw[1] == 0xFE) || (raw[0] == 0xFE && raw[1] == 0xFF)))
        return from_utf16(raw + 2, length - 2, raw[0] == 0xFF);
    size_t skip = length >= 3 && !memcmp(raw, "\xEF\xBB\xBF", 3) ? 3 : 0;
    char *text = malloc(length - skip + 1);
    if (text) {
        memcpy(text, data + skip, length - skip);
        text[length - skip] = '\0';
    }
    return text;
}

/* Room for the lines of a text and for their words. */
static lrc *make(const char *text, size_t room)
{
    lrc *l = text ? calloc(1, sizeof(*l)) : NULL;
    if (!l)
        return NULL;
    l->memory = malloc(room);
    l->lines = malloc(sizeof(*l->lines) * MAX_LINES);
    l->words = malloc(sizeof(*l->words) * MAX_WORDS);
    if (l->memory && l->lines && l->words)
        return l;
    lrc_free(l);
    return NULL;
}

static lrc *trim(lrc *l, int count)
{
    lrc_line *fit = realloc(l->lines, sizeof(*fit) * (size_t)count);
    l->lines = fit ? fit : l->lines;
    l->count = count;
    return l;
}

#define MOST_TOGETHER 3 /* the words, how they sound, and what they mean; more at once is about the song */

/* Where the lines of one moment end, and how many of them say something. */
static int moment(const lrc_line *lines, int count, int from, int *said)
{
    int to = from;
    for (*said = 0; to < count && lines[to].at_ms == lines[from].at_ms; ++to)
        *said += *lines[to].text != '\0';
    return to;
}

/* In a file in two languages the lines of one moment become one. A few that are sung at the same time are no translation. The
 * lines are in order, those of one moment as in the file. Returns how many are left. */
static int pair_up(lrc_line *lines, int count)
{
    int moments = 0, pairs = 0, said, kept = 0;
    for (int i = 0; i < count; i = moment(lines, count, i, &said), moments += said > 0, pairs += said > 1 && said <= MOST_TOGETHER)
        ;
    if (pairs < 3 || pairs * 2 < moments)
        return count;
    for (int i = 0, end; i < count; i = end) {
        end = moment(lines, count, i, &said);
        lrc_line one = {.at_ms = lines[i].at_ms, .text = lines[i].text, .first_word = lines[i].first_word, .word_count = lines[i].word_count};
        bool first = true;
        for (int k = i; k < end; ++k) { /* never more than are read already, so they can be written over */
            lrc_line line = lines[k];
            if (said > MOST_TOGETHER || said == 0) {
                if (said || k == i)
                    lines[kept++] = line;
                continue;
            }
            if (!*line.text)
                continue;
            if (first)
                one.text = line.text;
            else if (strcmp(line.text, one.text) && !one.also)
                one.also = line.text;
            else if (strcmp(line.text, one.text) && strcmp(line.text, one.also))
                one.more = line.text;
            first = false;
        }
        if (said && said <= MOST_TOGETHER)
            lines[kept++] = one;
    }
    return kept;
}

static int32_t sooner(int32_t at_ms, long offset)
{
    long at = (long)at_ms - offset;
    return at < 0 ? 0 : (int32_t)at;
}

lrc *lrc_parse(const char *data, size_t length)
{
    char *text = to_text(data, length);
    size_t size = text ? strlen(text) : 0;
    /* Cleaning never grows a line, so the copy fits in the same number of bytes. */
    lrc *out = make(text, size + 2);
    if (!out) {
        free(text);
        return NULL;
    }
    char *memory = out->memory;
    lrc_line *lines = out->lines;
    size_t used = 0, letters = 0;
    int count = 0;
    long offset = 0;
    for (char *row = text; row && *row && count < MAX_LINES;) {
        char *end = row + strcspn(row, "\r\n");
        char *next = *end ? end + 1 : NULL;
        *end = '\0';
        while (*row == ' ' || *row == '\t')
            ++row;
        if (!strncasecmp(row, "[offset:", 8)) {
            offset = strtol(row + 8, NULL, 10);
            if (offset > 60000 || offset < -60000)
                offset = 0;
        }
        int first = count;
        int32_t at;
        const char *p = row, *after;
        while (count < MAX_LINES && (after = read_stamp(p, '[', ']', &at))) {
            lines[count++] = (lrc_line){.at_ms = at};
            for (p = after; *p == ' ' || *p == '\t'; ++p)
                ;
        }
        if (count > first) {
            /* Parse per-word stamps: <mm:ss.xx>. */
            char words[MAX_TEXT];
            size_t n = 0;
            int woff[MAX_TEXT];
            int32_t wtime[MAX_TEXT];
            int wcount = 0;
            while (*p && n + 1 < sizeof(words)) {
                if (*p == '<' && (after = read_stamp(p, '<', '>', &at))) {
                    p = after;
                    if (n && wcount < MAX_TEXT) {
                        woff[wcount] = (int)n;
                        wtime[wcount] = at;
                        ++wcount;
                    }
                } else
                    words[n++] = *p++;
            }
            words[n] = '\0';
            char *copy = memory + used;
            text_clean(copy, size + 2 - used, words);
            size_t clean = strlen(copy);
            letters += clean;
            used += clean + 1;
            for (int i = first; i < count; ++i)
                lines[i].text = copy;
            if (wcount && out->word_count + wcount <= MAX_WORDS) {
                /* text_clean strips leading whitespace, so adjust offsets. */
                int lead = 0;
                while (words[lead] == ' ' || words[lead] == '\t')
                    ++lead;
                for (int i = first; i < count; ++i) {
                    lines[i].first_word = out->word_count;
                    lines[i].word_count = wcount;
                }
                for (int k = 0; k < wcount; ++k) {
                    int start = woff[k] - lead;
                    if (start < 0)
                        start = 0;
                    int end = k + 1 < wcount ? woff[k + 1] - lead : (int)clean;
                    if (end > (int)clean)
                        end = (int)clean;
                    out->words[out->word_count++] = (lrc_word){.at_ms = wtime[k], .bytes = end - start};
                }
            }
        }
        row = next;
    }
    free(text);
    if (!letters) { /* times without a single word are no lyrics */
        lrc_free(out);
        return NULL;
    }
    qsort(lines, (size_t)count, sizeof(*lines), compare);
    /* A positive offset shows the lyrics sooner. What belongs together is known by the times in the file: later several can be 0. */
    out->plain = count > 2 && sooner(lines[0].at_ms, offset) == sooner(lines[count - 1].at_ms, offset);
    if (!out->plain)
        count = pair_up(lines, count);
    for (int i = 0; i < count; ++i)
        lines[i].at_ms = sooner(lines[i].at_ms, offset);
    for (int i = 0; i < out->word_count; ++i)
        out->words[i].at_ms = sooner(out->words[i].at_ms, offset);
    return trim(out, count);
}

/* "[ar:...]" and the like tell about the file; "[Chorus]" belongs to the words. */
static bool about_file(const char *row)
{
    static const char *const names[] = {"ti", "ar", "al", "au", "by", "re", "ve", "la", "lr", "id", "tool", "length", "offset"};
    size_t n = *row == '[' ? strcspn(row + 1, ":]") : 0;
    if (!n || row[1 + n] != ':')
        return false;
    for (size_t i = 0; i < ARRAY_LEN(names); ++i)
        if (strlen(names[i]) == n && !strncasecmp(row + 1, names[i], n))
            return true;
    return false;
}

/* How much of a row goes into one line: all of it, or up to a space when it is a whole page without line ends. */
static size_t portion(const char *row)
{
    size_t n = strlen(row);
    if (n < MAX_TEXT)
        return n;
    for (n = MAX_TEXT - 1; n > MAX_TEXT / 2; --n)
        if (row[n] == ' ')
            return n;
    for (n = MAX_TEXT - 1; n > MAX_TEXT / 2 && (row[n] & 0xC0) == 0x80; --n) /* not in the middle of a letter */
        ;
    return n;
}

static size_t marks(const char *s)
{
    size_t n = 0;
    for (; *s; ++s)
        n += *s == '?';
    return n;
}

lrc *lrc_words(const char *data, size_t length)
{
    char *text = to_text(data, length);
    size_t size = text ? strlen(text) : 0;
    lrc *out = make(text, size + size / 100 + 8); /* a page that is cut up needs an end for every piece */
    if (!out) {
        free(text);
        return NULL;
    }
    char *memory = out->memory;
    size_t used = 1, letters = 0, broken = 0;
    int count = 0, rows = 0;
    bool gap = false;
    memory[0] = '\0'; /* all the empty lines */
    for (char *row = text, *next; *row && count + 1 < MAX_LINES; row = next) {
        size_t n = strcspn(row, "\r\n");
        next = row + n + (row[n] == '\r' && row[n + 1] == '\n' ? 2 : row[n] ? 1 : 0);
        row[n] = '\0';
        if (about_file(row))
            continue;
        bool blank = true;
        while (*row && count + 1 < MAX_LINES) {
            char *copy = memory + used;
            n = portion(row);
            char kept = row[n];
            row[n] = '\0';
            text_clean(copy, n + 2, row);
            broken += marks(copy) - marks(row); /* what can't be read comes out as one */
            row[n] = kept;
            row += n;
            if (!*copy)
                continue;
            if (gap)
                out->lines[count++] = (lrc_line){.text = memory};
            gap = blank = false;
            out->lines[count++] = (lrc_line){.text = copy};
            ++rows;
            letters += strlen(copy);
            used += strlen(copy) + 1;
        }
        gap |= blank && count;
    }
    free(text);
    /* A web address or a remark is not a song, and neither is a file full of signs that can't be read. */
    if ((rows < 3 && letters < 200) || broken * 20 > letters) {
        lrc_free(out);
        return NULL;
    }
    out->plain = true;
    return trim(out, count);
}

static bool same(const char *a, const char *b)
{
    return a && b ? !strcmp(a, b) : a == b;
}

bool lrc_give(lrc *lyrics, const char *const *texts)
{
    size_t size = 1;
    for (int i = 0; i < lyrics->count; ++i)
        size += texts[i] ? strlen(texts[i]) + 1 : 0;
    char *memory = malloc(size), *at = memory;
    if (!memory)
        return false;
    for (int i = 0; i < lyrics->count; ++i) {
        lyrics->lines[i].also = texts[i] ? strcpy(at, texts[i]) : NULL;
        lyrics->lines[i].more = NULL;
        at += texts[i] ? strlen(texts[i]) + 1 : 0;
    }
    free(lyrics->given);
    lyrics->given = memory;
    return true;
}

bool lrc_equal(const lrc *a, const lrc *b)
{
    if (!a || !b || a->count != b->count || a->plain != b->plain)
        return false;
    bool given = a->given || b->given;
    for (int i = 0; i < a->count; ++i)
        if (a->lines[i].at_ms != b->lines[i].at_ms || !same(a->lines[i].text, b->lines[i].text) || (!given && (!same(a->lines[i].also, b->lines[i].also) || !same(a->lines[i].more, b->lines[i].more))))
            return false;
    return true;
}

void lrc_free(lrc *lyrics)
{
    if (!lyrics)
        return;
    free(lyrics->words);
    free(lyrics->lines);
    free(lyrics->memory);
    free(lyrics->given);
    free(lyrics);
}

int lrc_index(const lrc *lyrics, int32_t position_ms)
{
    int low = 0, high = lyrics && !lyrics->plain ? lyrics->count : 0;
    while (low < high) {
        int mid = (low + high) / 2;
        if (lyrics->lines[mid].at_ms <= position_ms)
            low = mid + 1;
        else
            high = mid;
    }
    return low - 1;
}

int lrc_word_at(const lrc *lyrics, int32_t position_ms)
{
    int line = lrc_index(lyrics, position_ms);
    if (!lyrics || line < 0 || line >= lyrics->count)
        return -1;
    const lrc_line *l = &lyrics->lines[line];
    if (!l->word_count)
        return -1;
    int low = l->first_word, high = l->first_word + l->word_count;
    while (low < high) {
        int mid = (low + high) / 2;
        if (lyrics->words[mid].at_ms <= position_ms)
            low = mid + 1;
        else
            high = mid;
    }
    return low > l->first_word ? low - 1 : -1;
}

int lrc_word_bytes(const lrc *lyrics, int word)
{
    if (!lyrics || word < 0 || word >= lyrics->word_count)
        return 0;
    return lyrics->words[word].bytes;
}

void lrc_write_offset(lrc *lyrics, long offset)
{
    if (!lyrics)
        return;
    for (int i = 0; i < lyrics->count; ++i) {
        long at = (long)lyrics->lines[i].at_ms - offset;
        lyrics->lines[i].at_ms = at < 0 ? 0 : (int32_t)at;
    }
    for (int i = 0; i < lyrics->word_count; ++i) {
        long at = (long)lyrics->words[i].at_ms - offset;
        lyrics->words[i].at_ms = at < 0 ? 0 : (int32_t)at;
    }
}
