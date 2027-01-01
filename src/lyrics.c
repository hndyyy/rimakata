#include "lyrics.h"

#include <cJSON.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "clock.h"
#include "guard.h"
#include "store.h"
#include "tags.h"
#include "util.h"

#define MAX_SONGS 8
#define MAX_LRC 1000000
#define MAX_KEPT 100000 /* bytes of lyrics from the internet; a long song has a few thousand */
#define NOT_FOUND_S (14 * 86400)
#define NOT_FOUND_PLAYS 10 /* the same without a clock: how often the song begins until it is looked for again */
#define REST_MS 300000 /* after a failed connection, wait before trying by itself again */
#define BUSY_S 60      /* how long a server is left alone that is too busy and doesn't say for how long */
#define PAUSE_MS 250   /* between two songs, as LRCLIB asks for */
#define PATIENCE_MS 120000 /* so long many songs wait for a busy server */
#define TRIES 3            /* in a row without an answer: then the others wouldn't get one either */
#define NEWS_MS 300        /* how often it is told how far they are */
#define EXPECT_MS 3000     /* the Wi-Fi stays on so long for what may follow new lyrics */

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake;
static bool running;
static void (*notify)(void);

typedef struct {
    http_server server;
    uint64_t rest_until; /* it asked to be left alone until then */
    int told;            /* the last answer that was remarked on */
} source;
static source first, spare;
static atomic_bool use_spare;
static void (*_Atomic expects)(void);

static struct {
    bool search, scan, join, rest, online, again;
    lyrics_song songs[MAX_SONGS];
    int count;
    char hex[65], password[64];
    int (*errand)(wifi_result, atomic_bool *);
    int (*due)(void);
    bool (*beside)(wifi_result, atomic_bool *);
    int (*along)(wifi_result, atomic_bool *);
    bool alone; /* that one may have the Wi-Fi for itself */
} ask;
static unsigned int along_serial; /* counts what was wanted there */
static bool along_runs;
static atomic_bool quit, interrupt, errand_over;
static uint64_t stays_until; /* the Wi-Fi, although nothing is asked for; 0: it doesn't */

static unsigned int serial;
static lyrics_state state = LYR_WAITING;
static lrc *found;
static scan_state scanned;
static wifi_net nets[32];
static int net_count;
static uint64_t retry_at;

static unsigned int many_round; /* another one whenever others are asked for, or none */
static bool many_asks;          /* the network thread is asking for one of them right now */
enum { ASK_NOT, ASK, ASK_LATER }; /* it has words or had its turn; it has none yet; it got no answer */
static struct {
    bool wanted;      /* there is something left to do */
    char *names;      /* path, title, artist and album of each song, one after the other */
    size_t *start;    /* where those of a song begin */
    int32_t *length;  /* in ms */
    unsigned char *ask;
    int at, tries;    /* tries: so many in a row got no answer */
    bool second;      /* those that got none have another turn */
    bool renewed;     /* the connection was made anew, and since then there was no answer */
    fetch_status status;
    uint64_t told;
} many;

/* ---- names ---- */

static bool skip_part(const char *words)
{
    static const char *const noise[] = {"feat", "ft", "featuring", "with", "remaster", "remastered", "prod"};
    while (*words == ' ')
        ++words;
    if (strstr(words, "remaster"))
        return true;
    for (size_t i = 0; i < ARRAY_LEN(noise); ++i) {
        size_t n = strlen(noise[i]);
        if (!strncmp(words, noise[i], n) && (words[n] == ' ' || words[n] == '.' || !words[n]))
            return true;
    }
    return false;
}

/* Lower case, no accents or punctuation, without "(feat. ...)" and "- 2011 Remaster".
 * "(Live)" and the like stay: that is another recording. */
static void simplify(char *out, size_t size, const char *in)
{
    char flat[600];
    text_plain(flat, sizeof(flat), in);
    for (char *open = flat; (open = strpbrk(open, "([")); ++open) {
        char *close = strchr(open, *open == '(' ? ')' : ']');
        if (!close)
            break;
        *close = '\0';
        bool skip = skip_part(open + 1);
        *close = ' ';
        if (skip)
            memset(open, ' ', (size_t)(close - open));
    }
    for (char *dash = flat; (dash = strstr(dash, " - ")); dash += 3)
        if (skip_part(dash + 3)) {
            *dash = '\0';
            break;
        }
    for (char *f = flat; (f = strstr(f, " f")); f += 2)
        if (!strncmp(f + 1, "feat. ", 6) || !strncmp(f + 1, "feat ", 5) || !strncmp(f + 1, "ft. ", 4)) {
            *f = '\0';
            break;
        }
    size_t used = 0;
    bool gap = false;
    for (char *c = flat; *c && used + 5 < size; ++c) {
        if (*c == '\'' || *c == '.')
            continue;
        if (*c == '&') {
            if (used)
                out[used++] = ' ';
            memcpy(out + used, "and", 3);
            used += 3;
            gap = true;
        } else if ((unsigned char)*c >= 0x80 || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9')) {
            if (gap && used)
                out[used++] = ' ';
            gap = false;
            out[used++] = *c;
        } else
            gap = true;
    }
    out[used] = '\0';
    if (!used) /* a name of only signs, like "???" */
        snprintf(out, size, "%s", in);
}

/* Spaces don't count: "Ten 2 Five" is "Ten2Five". */
bool lyrics_same(const char *a, const char *b)
{
    char x[600], y[600];
    simplify(x, sizeof(x), a);
    simplify(y, sizeof(y), b);
    const char *p = x, *q = y;
    for (;; ++p, ++q) {
        p += strspn(p, " ");
        q += strspn(q, " ");
        if (*p != *q)
            return false;
        if (!*p)
            return x[strspn(x, " ")] != '\0';
    }
}

/* ---- lyrics on the card ---- */

/* What this text holds, if that is better than what there is: times beat words alone, and then the first ones win.
 * True when there is nothing better to look for. Frees the text. */
static bool take(lrc **best, char *data, size_t length)
{
    lrc *l = data ? lrc_parse(data, length) : NULL;
    if (data && !l && !*best)
        l = lrc_words(data, length);
    free(data);
    if (l && (!*best || !l->plain)) {
        lrc_free(*best);
        *best = l;
    } else
        lrc_free(l);
    return *best && !(*best)->plain;
}

static bool take_file(lrc **best, const char *path)
{
    size_t length = 0;
    char *data = read_file(path, MAX_LRC, &length);
    return take(best, data, length);
}

static void note_path(char *out, size_t size, const char *song, const char *kind)
{
    char name[60];
    snprintf(name, sizeof(name), "lirik/%016llx.%s", (unsigned long long)hash_text(song), kind);
    store_path(name, out, size);
}

/* *settled: these have times, or were chosen by hand, so there is nothing to look for. */
static lrc *on_card(const char *song, bool *settled)
{
    /* Where to look for a .lrc beside the song: same name, same name in capitals, and a lyrics/ subfolder. */
    static const char *const beside[] = {"%s.lrc", "%s.LRC"};
    char note[700], path[1200], stem[1024], dir[1024];
    lrc *l = NULL;
    /* 1. What was chosen by hand, from the menu of files that are on the card. */
    note_path(note, sizeof(note), song, "pilih");
    char *choice = read_file(note, 1023, NULL);
    if (choice)
        take_file(&l, choice);
    free(choice);
    *settled = l != NULL;
    /* 2. Beside the song: <song>.lrc, <song>.LRC. */
    path_stem(stem, sizeof(stem), song);
    for (size_t i = 0; i < ARRAY_LEN(beside) && !*settled; ++i) {
        snprintf(path, sizeof(path), beside[i], stem);
        *settled = take_file(&l, path);
    }
    /* 3. In a lyrics/ subfolder next to the song: <dir>/lyrics/<name>.lrc. */
    if (!*settled) {
        snprintf(dir, sizeof(dir), "%s", stem);
        char *slash = strrchr(dir, '/');
        if (slash) {
            *slash = '\0';
            const char *base = slash + 1;
            snprintf(path, sizeof(path), "%s/lyrics/%s.lrc", dir, base);
            *settled = take_file(&l, path);
        }
    }
    /* 4. What was downloaded into the app's own folder. */
    note_path(note, sizeof(note), song, "lrc");
    if (!*settled)
        *settled = take_file(&l, note);
    /* 5. Words embedded in the tags. */
    char *inside = *settled ? NULL : tags_lyrics(song);
    if (inside)
        *settled = take(&l, inside, strlen(inside));
    /* 6. What the internet had, as plain text, for want of something better. */
    note_path(note, sizeof(note), song, "txt");
    if (!l)
        take_file(&l, note);
    return l;
}

lrc *lyrics_choose(const char *song, const char *file)
{
    lrc *l = NULL;
    take_file(&l, file);
    if (l) {
        char note[700];
        note_path(note, sizeof(note), song, "pilih");
        write_file(note, file, strlen(file));
    }
    return l;
}

typedef enum { KEPT, KEPT_NOT, CARD_SHUT } kept_as;

static kept_as keep(const char *song, const char *text)
{
    char stem[1024], path[1100];
    path_stem(stem, sizeof(stem), song);
    snprintf(path, sizeof(path), "%s.lrc", stem);
    bool free_place = !file_exists(path);
    if (free_place && write_file(path, text, strlen(text)))
        return KEPT;
    /* Not hundreds of them into the Disc's own memory. That a name is too long or a folder is gone says nothing about the card. */
    if (free_place && many_asks && errno != ENAMETOOLONG && errno != ENOENT)
        return CARD_SHUT;
    note_path(path, sizeof(path), song, "lrc");
    return (!many_asks || store_roomy()) && write_file(path, text, strlen(text)) ? KEPT : KEPT_NOT;
}

/* A search without result isn't made again for a while. The note tells what it was: 1 when only the first source
 * could be asked, 2 when all were, i for a song that has no words. */
static void mark(const char *song, char what)
{
    char note[700];
    note_path(note, sizeof(note), song, "kosong");
    if (what)
        write_file(note, &what, 1);
    else
        unlink(note);
}

/* LYR_WAITING: it is worth looking; *only_spare then tells that the first source has been asked already.
 * begins: the song starts now. That counts where the days can't be counted. */
static lyrics_state known_missing(const char *song, bool begins, bool *only_spare)
{
    char note[700], what[NOT_FOUND_PLAYS + 2] = "";
    note_path(note, sizeof(note), song, "kosong");
    struct stat st;
    char *kept = stat(note, &st) ? NULL : read_file(note, NOT_FOUND_PLAYS, NULL);
    if (kept)
        strcpy(what, kept);
    free(kept);
    bool lost = clock_lost();
    if (!*what || (!lost && time(NULL) - st.st_mtime >= NOT_FOUND_S))
        return LYR_WAITING;
    if (lost && begins) {
        strcat(what, ".");
        write_file(note, what, strlen(what));
    }
    if (*what == 'i')
        return LYR_INSTRUMENTAL;
    *only_spare = *what == '1' && use_spare;
    return *what == '2' || (*what == '1' && !use_spare) ? LYR_NOT_FOUND : LYR_WAITING;
}

/* ---- on the internet ---- */

/* What was found for one song. */
typedef struct {
    lrc *timed, *words;
    char *timed_text, *words_text; /* the same, as they are kept */
    double off;   /* of the words: how much the length differs, in ms */
    bool album;   /* those with times are from the same album */
    bool silent;  /* it is said to have no words */
    bool shown;   /* the words are on the page already */
    bool trouble; /* the first source couldn't be asked */
    bool kept;    /* those with times lie where they are found again */
    bool closed;  /* the card wouldn't take it */
    bool all;     /* there is nobody left to ask */
} finding;

static void forget(finding *f)
{
    lrc_free(f->timed);
    lrc_free(f->words);
    free(f->timed_text);
    free(f->words_text);
}

static const char *text_of(const cJSON *item, const char *name)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, name));
    return s ? s : "";
}

/* Title and artist must agree. Times count only when the length does too: then it is the same recording.
 * The words alone may come from a recording that is somewhat longer or shorter. */
static void pick(const cJSON *item, const lyrics_song *s, const source *from, finding *f)
{
    const cJSON *length = cJSON_GetObjectItemCaseSensitive(item, "duration");
    if (!cJSON_IsNumber(length) || !lyrics_same(text_of(item, "trackName"), s->title) || !lyrics_same(text_of(item, "artistName"), s->artist))
        return;
    const char *synced = text_of(item, "syncedLyrics"), *plain = text_of(item, "plainLyrics");
    if (strlen(synced) > MAX_KEPT || strlen(plain) > MAX_KEPT)
        return;
    double off = fabs(length->valuedouble * 1000 - s->duration_ms);
    if (off <= 2999) { /* whole seconds on either side add up to one second of rounding */
        off = 0;
        bool album = lyrics_same(text_of(item, "albumName"), s->album);
        lrc *l = !f->timed || (album && !f->album) ? lrc_parse(synced, strlen(synced)) : NULL;
        /* The spare source tells the length of the song, not of what it found: at least the times must fit in. */
        if (l && !l->plain && (from == &first || l->lines[l->count - 1].at_ms <= s->duration_ms + 2999)) {
            lrc_free(f->timed);
            free(f->timed_text);
            f->timed = l;
            f->timed_text = text_dup(synced);
            f->album = album;
            return;
        }
        lrc_free(l);
        f->silent |= !*synced && !*plain && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "instrumental"));
    }
    if (off * 3 > s->duration_ms || (f->words && off >= f->off))
        return;
    lrc *l = lrc_words(plain, strlen(plain));
    if (l) {
        lrc_free(f->words);
        free(f->words_text);
        f->words = l;
        f->words_text = text_dup(plain);
        f->off = off;
    }
}

/* An honest answer has a few hundred pieces. A megabyte of tiny ones would take the memory of the whole Disc. */
static bool too_many(const char *json)
{
    int pieces = 0;
    bool quoted = false;
    for (; *json; ++json)
        if (quoted && *json == '\\' && json[1])
            ++json;
        else if (*json == '"')
            quoted = !quoted;
        else if (!quoted && (*json == ',' || *json == '[' || *json == '{'))
            ++pieces;
    return pieces > 5000;
}

static bool resting(const source *from)
{
    return now_ms() < from->rest_until;
}

/* An answer that is not JSON (a hotel login page, a cut-off reply) counts as a server problem. */
static lyrics_state query(source *from, const char *path, bool list, const lyrics_song *s, finding *f)
{
    if (resting(from))
        return LYR_SERVER;
    char *body;
    int rest;
    uint64_t began = now_ms();
    int status = http_get(&from->server, path, &body, &rest, &interrupt);
    bool none = status == 404 || (status == 400 && !list); /* 400: LRCLIB can't look for a length of more than an hour */
    int kind = none ? 200 : status; /* those are answers too */
    if (!interrupt && kind != from->told)
        note("lyrics from %s: %d after %d ms", from->server.host, status, (int)(now_ms() - began)), from->told = kind;
    if (status == 429 || status == 503)
        from->rest_until = now_ms() + (uint64_t)(rest ? rest : BUSY_S) * 1000;
    cJSON *json = status == 200 && !too_many(body) ? cJSON_Parse(body) : NULL;
    free(body);
    if (!none && (list ? !cJSON_IsArray(json) : !cJSON_IsObject(json))) {
        cJSON_Delete(json);
        return LYR_SERVER;
    }
    const cJSON *item;
    if (json && !list)
        pick(json, s, from, f);
    else
        cJSON_ArrayForEach(item, json)
            pick(item, s, from, f);
    cJSON_Delete(json);
    return f->timed ? LYR_READY : LYR_NOT_FOUND;
}

static void publish(unsigned int mine, lyrics_state value, lrc *l)
{
    pthread_mutex_lock(&lock);
    bool current = mine == serial;
    if (current) {
        state = value;
        if (l) { /* without, what was found before still holds */
            lrc_free(found);
            found = l;
        }
    } else
        lrc_free(l);
    pthread_mutex_unlock(&lock);
    if (current && notify)
        notify();
}

/* After every answer: words of another recording don't make a song without words sing, and the first words are shown
 * while those with times are still looked for. show is 0 when that isn't wanted. */
static void settle(finding *f, unsigned int show)
{
    if (f->silent && f->off > 0) {
        lrc_free(f->words);
        f->words = NULL;
    }
    if (show && f->words && !f->timed && !f->shown && !interrupt) {
        publish(show, LYR_SEARCHING, lrc_words(f->words_text, strlen(f->words_text)));
        f->shown = true;
    }
}

static lyrics_state online(const lyrics_song *given, finding *f, bool only_spare, unsigned int show)
{
    lyrics_song s = *given;
    char *dash = strstr(s.title, " - ");
    if (!s.artist[0] && dash) { /* "Artist - Title.mp3" without tags */
        *dash = '\0';
        snprintf(s.artist, sizeof(s.artist), "%s", s.title);
        memmove(s.title, dash + 3, strlen(dash + 3) + 1);
    }
    if (!s.artist[0] || !s.title[0] || s.duration_ms < 1000) {
        f->all = true;
        return LYR_NOT_FOUND;
    }
    /* 255 bytes at most each, and at most three times as long in here. */
    char search[1600] = "/search?artist_name=", exact[2400];
    http_encode(search, sizeof(search) - 20, s.artist);
    strcat(search, "&track_name=");
    http_encode(search, sizeof(search), s.title);
    snprintf(exact, sizeof(exact) - 20, "/get%s%s", search + 7, s.album[0] ? "&album_name=" : "");
    http_encode(exact, sizeof(exact) - 20, s.album);
    sprintf(exact + strlen(exact), "&duration=%d", (int)((s.duration_ms + 500) / 1000));

    lyrics_state result = LYR_NOT_FOUND;
    if (!only_spare && s.album[0])
        result = query(&first, exact, false, &s, f);
    settle(f, show);
    if (!only_spare && result == LYR_NOT_FOUND)
        result = query(&first, search, true, &s, f);
    settle(f, show);
    f->trouble = result == LYR_SERVER;
    if (result != LYR_READY && use_spare && spare.server.host && !f->silent && !interrupt) {
        lyrics_state other = query(&spare, exact, false, &s, f);
        f->all = other != LYR_SERVER;
        result = other == LYR_READY ? other : result;
        settle(f, 0);
    }
    return result == LYR_NOT_FOUND && f->silent && !f->words ? LYR_INSTRUMENTAL : result;
}

/* ---- the network thread ---- */

/* Asks for one song, and keeps what comes of it. */
static lyrics_state look_up(const lyrics_song *s, finding *f, bool only_spare, bool had_words, unsigned int show, bool insists)
{
    uint64_t from = now_ms();
    lyrics_state result = online(s, f, only_spare, show);
    if (interrupt)
        return result;
    if (!many_asks) /* there would be thousands of rows */
        guard_soon("lyrics: %s after %d ms", result == LYR_READY ? "found" : result == LYR_INSTRUMENTAL ? "instrumental," : result == LYR_SERVER ? "no answer," : f->words ? "only words," : "not there,", (int)(now_ms() - from));
    char note[700];
    if (result == LYR_READY) {
        kept_as how = keep(s->path, f->timed_text);
        f->kept = how == KEPT;
        f->closed = how == CARD_SHUT;
        if (many_asks && !f->kept)
            return result;
        note_path(note, sizeof(note), s->path, "txt");
        unlink(note);
        note_path(note, sizeof(note), s->path, "pilih");
        if (insists) /* words that were chosen by hand, but now these were asked for */
            unlink(note);
    } else if (had_words) {
        lrc_free(f->words);
        f->words = NULL;
    } else if (f->words) {
        note_path(note, sizeof(note), s->path, "txt");
        if (many_asks && !store_roomy()) {
            lrc_free(f->words);
            f->words = NULL;
        } else
            write_file(note, f->words_text, strlen(f->words_text));
    }
    if (result != LYR_SERVER && (!only_spare || f->all))
        mark(s->path, result == LYR_READY ? '\0' : result == LYR_INSTRUMENTAL ? 'i' : f->all ? '2' : '1');
    return result;
}

static void beside_step(bool *connected);

static void search(const lyrics_song *songs, int count, unsigned int mine, bool allowed, bool again, bool *connected)
{
    for (int i = 0; i < count; ++i) {
        if (i) { /* what belongs to the first song goes before the lyrics of the others */
            pthread_mutex_lock(&lock);
            if (*connected && ask.beside && !ask.due())
                beside_step(connected);
            pthread_mutex_unlock(&lock);
            if (interrupt)
                return;
        }
        bool settled, only_spare = false;
        lrc *l = on_card(songs[i].path, &settled); /* of the first song only, words without times go out at once */
        settled &= i || !again || !l || !l->plain;
        lyrics_state known = settled ? LYR_READY : known_missing(songs[i].path, !i && !again, &only_spare);
        bool had_words = l != NULL;
        only_spare &= i || !again; /* who asks for it gets a whole new search */
        if (i) {
            lrc_free(l);
            l = NULL;
            if (known != LYR_WAITING)
                continue;
        } else if (settled || (known != LYR_WAITING && !again)) {
            publish(mine, l ? LYR_READY : known, l);
            if (!*connected)
                return; /* the others are not worth turning the radio on for */
            continue;
        }
        if (!allowed) {
            if (!i)
                publish(mine, LYR_WAITING, l);
            return;
        }
        if ((only_spare || resting(&first)) && (!use_spare || !spare.server.host || resting(&spare))) {
            if (!i) /* there is nobody to ask, so the radio needn't go on for it */
                publish(mine, !only_spare ? LYR_SERVER : l ? LYR_READY : LYR_NOT_FOUND, l);
            if (!*connected)
                return;
            continue;
        }
        for (int k = 0; i && k < PAUSE_MS / 50 && !interrupt; ++k)
            usleep(50000);
        if (!*connected) {
            if (!wifi_has_saved() || (!again && now_ms() < retry_at)) {
                publish(mine, LYR_OFFLINE, l);
                return;
            }
            publish(mine, LYR_CONNECTING, l);
            l = NULL;
            *connected = wifi_up(&interrupt) == WIFI_OK;
            if (!*connected) {
                if (!interrupt) {
                    retry_at = now_ms() + REST_MS;
                    wifi_down();
                }
                publish(mine, interrupt ? LYR_WAITING : LYR_WIFI_FAILED, NULL);
                return;
            }
            retry_at = 0;
        }
        if (i == 0) {
            void (*tell)(void) = expects;
            if (tell)
                tell();
            publish(mine, LYR_SEARCHING, l);
        }
        finding f = {0};
        lyrics_state result = look_up(&songs[i], &f, only_spare, had_words, i || had_words ? 0 : mine, again && !i);
        if (interrupt) {
            forget(&f);
            if (!i) /* perhaps nothing newer was asked for: then this is still to be done */
                publish(mine, LYR_WAITING, NULL);
            return;
        }
        if (i == 0) {
            lrc **best = f.timed ? &f.timed : &f.words;
            publish(mine, result == LYR_NOT_FOUND && f.words ? LYR_READY : result, *best);
            *best = NULL;
        }
        bool trouble = f.trouble;
        forget(&f);
        if (trouble)
            return;
    }
}

static void doze(int ms);

static void many_free(void)
{
    free(many.names);
    free(many.start);
    free(many.length);
    free(many.ask);
    memset(&many, 0, sizeof(many));
}

/* With the lock held, as all that follows. */
static void many_ends(fetch_state how)
{
    many.wanted = false;
    many.told = 0;
    many.status.state = how;
    ask.rest = true;
    guard_soon("lyrics: %s, %d of %d songs asked for, %d found, %d had some", how == FETCH_OVER ? "all done" : how == FETCH_CARD ? "the card can't be written" : how == FETCH_SERVER ? "stopped, no answer" : "stopped, no connection", many.status.done, many.status.wanted, many.status.found, many.status.had);
}

static void many_song(int i, lyrics_song *s)
{
    const char *p = many.names + many.start[i];
    snprintf(s->path, sizeof(s->path), "%s", p);
    p += strlen(p) + 1;
    snprintf(s->title, sizeof(s->title), "%s", p);
    p += strlen(p) + 1;
    snprintf(s->artist, sizeof(s->artist), "%s", p);
    p += strlen(p) + 1;
    snprintf(s->album, sizeof(s->album), "%s", p);
    s->duration_ms = many.length[i];
}

/* The lock is let go for that. */
static void many_tells(void)
{
    many.told = now_ms();
    pthread_mutex_unlock(&lock);
    if (notify)
        notify();
    pthread_mutex_lock(&lock);
}

/* All had their turn. Those without an answer get another one; what still has none then is left for the next time. */
static void many_round_over(void)
{
    bool left = false;
    for (int i = 0; i < many.status.count; ++i)
        if (many.ask[i] == ASK_LATER) {
            left = true;
            if (!many.second)
                many.ask[i] = ASK;
        }
    if (left && !many.second) {
        many.second = true;
        many.at = many.tries = 0;
        return;
    }
    many_ends(left ? FETCH_SERVER : FETCH_OVER);
    many_tells();
}

/* One step: it is looked whether a song has words, or the next one without is asked for. What is new comes first in between. */
static void many_step(bool *connected)
{
    static lyrics_song s;
    fetch_status *is = &many.status;
    unsigned int round = many_round;
    bool checking = is->state == FETCH_CHECKING;
    while (!checking && many.at < is->count && many.ask[many.at] != ASK)
        ++many.at;
    if (many.at == is->count) {
        if (checking) {
            is->state = FETCH_ASKING;
            many.at = many.tries = 0;
        }
        if (!checking || !is->wanted)
            many_round_over();
        return;
    }
    uint64_t now = now_ms();
    if (!checking && resting(&first)) {
        bool patient = first.rest_until - now <= PATIENCE_MS;
        if (patient)
            doze((int)(first.rest_until - now) + 1);
        else if (!use_spare || !spare.server.host || resting(&spare)) {
            many_ends(FETCH_SERVER);
            many_tells();
            return;
        }
        if (patient)
            return;
    }
    many_song(many.at, &s);
    pthread_mutex_unlock(&lock);

    bool settled, only_spare = false;
    lrc *l = on_card(s.path, &settled);
    bool had_words = l != NULL;
    lrc_free(l);
    lyrics_state known = settled ? LYR_READY : known_missing(s.path, false, &only_spare);
    fetch_state stop = FETCH_OFF;
    bool asked = false, got = false, wait = false, trouble = false;
    if (!checking && known == LYR_WAITING) {
        if (!*connected) {
            pthread_mutex_lock(&lock);
            if (round == many_round)
                is->state = FETCH_CONNECTING;
            pthread_mutex_unlock(&lock);
            if (notify)
                notify();
            wifi_result network = wifi_has_saved() ? wifi_up(&interrupt) : WIFI_NO_NETWORK;
            *connected = network == WIFI_OK;
            if (!*connected && !interrupt)
                stop = network == WIFI_NO_NETWORK ? FETCH_OFFLINE : FETCH_WIFI_FAILED;
        }
        for (int k = 0; *connected && k < PAUSE_MS / 50 && !interrupt; ++k)
            usleep(50000);
        wait = true; /* until it is known how that went */
        if (*connected && !interrupt) {
            finding f = {0};
            many_asks = true;
            lyrics_state result = look_up(&s, &f, only_spare, had_words, 0, false);
            many_asks = false;
            if (!interrupt || f.kept) {
                asked = true;
                got = f.kept || (f.words && result != LYR_READY);
                trouble = result == LYR_SERVER && !got;
                wait = f.closed || trouble;
                stop = f.closed ? FETCH_CARD : FETCH_OFF;
            }
            forget(&f);
        }
    }

    pthread_mutex_lock(&lock);
    if (round != many_round) /* called off meanwhile, or something else was begun */
        return;
    if (checking) {
        many.ask[many.at++] = known == LYR_WAITING ? ASK : ASK_NOT;
        ++is->checked;
        is->wanted += known == LYR_WAITING;
        is->had += known != LYR_WAITING && (settled || had_words);
        is->missing += known != LYR_WAITING && !settled && !had_words;
    } else {
        if (is->state == FETCH_CONNECTING)
            is->state = FETCH_ASKING;
        if (!wait) {
            many.ask[many.at++] = ASK_NOT;
            ++is->done;
            is->found += got;
            is->had += !got && (settled || had_words);
            is->missing += !got && !settled && !had_words;
            if (got)
                is->last = hash_text(s.path);
        }
        if (trouble) /* one that never gets an answer mustn't stand in the way of the others */
            many.ask[many.at++] = ASK_LATER;
        else if (asked)
            many.renewed = false;
        if (asked)
            many.tries = trouble ? many.tries + 1 : 0;
        if (stop || many.tries >= TRIES)
            many_ends(stop ? stop : FETCH_SERVER);
        else if (many.tries == TRIES - 1 && !many.renewed && *connected && !resting(&first)) { /* perhaps the connection is only there by name */
            many.renewed = true;
            pthread_mutex_unlock(&lock);
            wifi_down();
            *connected = false;
            pthread_mutex_lock(&lock);
            if (round != many_round)
                return;
        }
    }
    if (asked || stop || now_ms() - many.told >= NEWS_MS)
        many_tells();
}

static void doze(int ms)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000;
    t.tv_nsec += ms % 1000 * 1000000L;
    if (t.tv_nsec >= 1000000000L) {
        t.tv_nsec -= 1000000000L;
        ++t.tv_sec;
    }
    pthread_cond_timedwait(&wake, &lock, &t);
}

/* With the lock held, which it lets go of meanwhile. */
static void beside_step(bool *connected)
{
    bool (*job)(wifi_result, atomic_bool *) = ask.beside;
    ask.beside = NULL;
    pthread_mutex_unlock(&lock);
    wifi_result network = *connected ? WIFI_OK : wifi_has_saved() ? wifi_up(&interrupt) : WIFI_NO_NETWORK;
    *connected = network == WIFI_OK;
    bool more = job(network, &interrupt);
    pthread_mutex_lock(&lock);
    if (more)
        ask.beside = job;
}

static void *run(void *unused)
{
    (void)unused;
    static lyrics_song songs[MAX_SONGS];
    bool connected = false;
    pthread_mutex_lock(&lock);
    while (!quit) {
        bool urgent = ask.search || ask.scan || ask.join || ask.errand;
        int wait = ask.beside && !urgent ? ask.due() : 0;
        if (wait < 0)
            ask.beside = NULL;
        else if (wait) { /* that is in a moment: nothing that can wait is begun before it, and the Wi-Fi stays as it is */
            doze(wait);
            continue;
        }
        if (!urgent && !ask.rest && !ask.beside && !many.wanted && !(ask.along && ask.alone && !stays_until)) {
            uint64_t now = now_ms();
            if (!stays_until)
                pthread_cond_wait(&wake, &lock);
            else if (now < stays_until)
                doze((int)(stays_until - now));
            else
                ask.rest = true;
            continue;
        }
        interrupt = false;
        stays_until = 0;
        if (ask.join) {
            ask.join = false;
            retry_at = 0;
            if (connected) {
                pthread_mutex_unlock(&lock);
                wifi_down();
                connected = false;
                pthread_mutex_lock(&lock);
            }
        } else if (ask.scan) {
            ask.scan = false;
            pthread_mutex_unlock(&lock);
            static wifi_net fresh[32];
            int n = wifi_scan(fresh, 32, &interrupt);
            pthread_mutex_lock(&lock);
            if (!ask.scan) {
                scanned = n < 0 ? SCAN_FAILED : SCAN_DONE;
                net_count = n < 0 ? 0 : n;
                memcpy(nets, fresh, sizeof(nets));
            }
            pthread_mutex_unlock(&lock);
            if (notify)
                notify();
            pthread_mutex_lock(&lock);
        } else if (ask.errand) {
            int (*job)(wifi_result, atomic_bool *) = ask.errand;
            ask.errand = NULL;
            ask.rest = errand_over = false;
            pthread_mutex_unlock(&lock);
            wifi_result network = connected ? WIFI_OK : wifi_has_saved() ? wifi_up(&errand_over) : WIFI_NO_NETWORK;
            connected = network == WIFI_OK;
            int more = job(network, &errand_over);
            pthread_mutex_lock(&lock);
            if (more && connected && !errand_over)
                stays_until = now_ms() + (uint64_t)more;
            else if (!ask.search && !ask.scan && !ask.join && !ask.errand)
                ask.rest = true;
        } else if (ask.search) {
            ask.search = false;
            ask.rest = false;
            int count = ask.count;
            bool allowed = ask.online, again = ask.again;
            unsigned int mine = serial;
            memcpy(songs, ask.songs, sizeof(songs[0]) * (size_t)count);
            pthread_mutex_unlock(&lock);
            search(songs, count, mine, allowed, again, &connected);
            pthread_mutex_lock(&lock);
            /* The songs ahead are done, so the radio can go off until something new comes up. */
            if (ask.search || ask.scan || ask.join || ask.rest || scanned == SCAN_BUSY)
                continue;
            if (connected && expects)
                stays_until = now_ms() + EXPECT_MS;
            else
                ask.rest = true;
        } else if (ask.beside) {
            beside_step(&connected);
            if (!ask.search && !ask.scan && !ask.join && !ask.errand)
                ask.rest = true;
        } else if (many.wanted) {
            many_step(&connected);
        } else if (ask.along && (connected || ask.alone)) {
            int (*job)(wifi_result, atomic_bool *) = ask.along;
            bool alone = ask.alone;
            unsigned int mine = along_serial;
            ask.along = NULL;
            along_runs = true;
            pthread_mutex_unlock(&lock);
            wifi_result network = connected ? WIFI_OK : wifi_has_saved() ? wifi_up(&interrupt) : WIFI_NO_NETWORK;
            connected = network == WIFI_OK;
            job(network, &interrupt);
            pthread_mutex_lock(&lock);
            along_runs = false;
            if (interrupt && mine == along_serial) {
                ask.along = job;
                ask.alone = alone;
            }
            ask.rest = true;
        } else {
            ask.rest = false;
            pthread_mutex_unlock(&lock);
            wifi_down();
            connected = false;
            pthread_mutex_lock(&lock);
        }
    }
    pthread_mutex_unlock(&lock);
    wifi_down();
    return NULL;
}

bool lyrics_start(void (*changed)(void), const http_server *server, const http_server *second)
{
    notify = changed;
    memset(&first, 0, sizeof(first));
    memset(&spare, 0, sizeof(spare));
    first.server = *server;
    if (second)
        spare.server = *second;
    quit = interrupt = false;
    retry_at = stays_until = 0;
    many_free();
    memset(&ask, 0, sizeof(ask));
    static bool steady; /* the clock of the Disc can jump, so doze() goes by the one that only goes on */
    if (!steady) {
        pthread_condattr_t how;
        pthread_condattr_init(&how);
        pthread_condattr_setclock(&how, CLOCK_MONOTONIC);
        pthread_cond_init(&wake, &how);
        pthread_condattr_destroy(&how);
        steady = true;
    }
    scanned = SCAN_NONE;
    state = LYR_WAITING;
    if (!http_init())
        note("TLS could not start; online lyrics are off");
    running = pthread_create(&thread, NULL, run, NULL) == 0;
    return running;
}

void lyrics_stop(void)
{
    if (!running)
        return;
    pthread_mutex_lock(&lock);
    quit = interrupt = errand_over = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    pthread_join(thread, NULL);
    running = false;
    http_free();
    lrc_free(found);
    found = NULL;
    many_free();
}

/* ---- many songs ---- */

static void many_begins(void)
{
    ++many_round;
    int count = many.status.count;
    many.status = (fetch_status){.state = FETCH_CHECKING, .count = count};
    many.at = many.tries = 0;
    many.second = many.renewed = false;
    many.told = 0;
    many.wanted = true;
    guard_soon("lyrics: looking at %d songs", count);
    pthread_cond_signal(&wake);
}

bool lyrics_fetch(int count, void (*song)(int i, lyrics_song *out))
{
    static lyrics_song s;
    char *names = NULL;
    size_t length = 0, *start = malloc(sizeof(*start) * (size_t)(count + 1));
    int32_t *lengths = malloc(sizeof(*lengths) * (size_t)(count + 1));
    unsigned char *asks = calloc((size_t)count + 1, 1);
    FILE *f = count > 0 ? open_memstream(&names, &length) : NULL;
    bool ok = f && start && lengths && asks;
    size_t at = 0;
    for (int i = 0; ok && i < count; ++i) {
        song(i, &s);
        start[i] = at;
        lengths[i] = s.duration_ms;
        int n = fprintf(f, "%s%c%s%c%s%c%s%c", s.path, 0, s.title, 0, s.artist, 0, s.album, 0);
        ok = n > 0;
        at += (size_t)n;
    }
    if (f && fclose(f))
        ok = false;
    pthread_mutex_lock(&lock);
    if (ok) {
        many_free();
        many.names = names;
        many.start = start;
        many.length = lengths;
        many.ask = asks;
        many.status.count = count;
        many_begins();
    }
    pthread_mutex_unlock(&lock);
    if (!ok) {
        free(names);
        free(start);
        free(lengths);
        free(asks);
    }
    return ok;
}

bool lyrics_fetch_again(void)
{
    pthread_mutex_lock(&lock);
    bool ok = many.names && !many.wanted;
    if (ok && many.status.state == FETCH_OVER)
        many_begins();
    else if (ok) { /* what was looked at needn't be again, and those whose turn hasn't come go before those without an answer */
        ++many_round;
        many.status.state = FETCH_ASKING;
        many.at = many.tries = 0;
        many.second = many.renewed = false;
        many.wanted = true;
        pthread_cond_signal(&wake);
    }
    pthread_mutex_unlock(&lock);
    return ok;
}

void lyrics_reconnect(void)
{
    pthread_mutex_lock(&lock);
    ask.join = interrupt = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void lyrics_fetch_stop(void)
{
    pthread_mutex_lock(&lock);
    if (many.wanted) {
        interrupt = true;
        ask.rest = true;
        pthread_cond_signal(&wake);
    }
    ++many_round;
    many_free();
    pthread_mutex_unlock(&lock);
}

fetch_status lyrics_fetched(void)
{
    pthread_mutex_lock(&lock);
    fetch_status s = many.status;
    s.busy = many.wanted;
    pthread_mutex_unlock(&lock);
    return s;
}

void lyrics_use_spare(bool use)
{
    use_spare = use;
}

unsigned int lyrics_request(const lyrics_song *songs, int count, bool allowed, bool again)
{
    pthread_mutex_lock(&lock);
    ask.count = count > MAX_SONGS ? MAX_SONGS : count;
    memcpy(ask.songs, songs, sizeof(*songs) * (size_t)ask.count);
    ask.online = allowed;
    ask.again = again;
    ask.search = true;
    interrupt = true;
    lrc_free(found);
    found = NULL;
    state = LYR_SEARCHING;
    unsigned int mine = ++serial;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    return mine;
}

lyrics_state lyrics_get(lrc **out)
{
    pthread_mutex_lock(&lock);
    lyrics_state s = state;
    if (out) {
        *out = found;
        found = NULL;
    }
    pthread_mutex_unlock(&lock);
    return s;
}

void lyrics_scan(void)
{
    pthread_mutex_lock(&lock);
    ask.scan = true;
    ask.rest = false;
    scanned = SCAN_BUSY;
    interrupt = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

scan_state lyrics_scan_result(wifi_net *list, int max, int *count)
{
    pthread_mutex_lock(&lock);
    scan_state s = scanned;
    *count = net_count < max ? net_count : max;
    memcpy(list, nets, sizeof(*list) * (size_t)*count);
    pthread_mutex_unlock(&lock);
    return s;
}

bool lyrics_join(const char *hex, const char *password)
{
    if (password && !wifi_save(hex, password))
        return false;
    pthread_mutex_lock(&lock);
    ask.join = true;
    interrupt = true;
    scanned = SCAN_NONE;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    return true;
}

void lyrics_rest(void)
{
    pthread_mutex_lock(&lock);
    ask.rest = true;
    ask.scan = false;
    ask.online = false; /* a search that hasn't begun yet looks on the card only */
    interrupt = true;
    scanned = SCAN_NONE;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void lyrics_along(int (*job)(wifi_result network, atomic_bool *stop), bool alone)
{
    pthread_mutex_lock(&lock);
    ++along_serial;
    ask.along = job;
    ask.alone = alone;
    if (!job && along_runs)
        interrupt = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void lyrics_beside(int (*due)(void), bool (*job)(wifi_result network, atomic_bool *stop))
{
    pthread_mutex_lock(&lock);
    ask.due = due;
    ask.beside = job;
    if (along_runs)
        interrupt = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void lyrics_expect(void (*connected)(void))
{
    expects = connected;
}

void lyrics_errand(int (*job)(wifi_result network, atomic_bool *stop))
{
    pthread_mutex_lock(&lock);
    ask.errand = job;
    errand_over = true;
    stays_until = 0;
    if (job)
        interrupt = true;
    else
        ask.rest = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}
