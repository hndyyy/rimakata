#include "translate.h"

#include <cJSON.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "clock.h"
#include "guard.h"
#include "lyrics.h"
#include "store.h"
#include "util.h"

#define DAY_LETTERS 5000  /* what MyMemory gives to who has no account */
#define DAY 86400
#define LONGEST_SHARE (DAY + 3600) /* a share that holds for longer was written down with a wrong clock */
#define MOST_BYTES 480    /* in one request; it takes 500 */
#define MOST_ROWS 1000    /* different lines in one song */
#define MOST_TEXT 400     /* bytes of one line, as for the lyrics themselves */
#define MOST_ANSWER 200000
#define MOST_KEPT 600000
#define PAUSE_MS 400      /* between two requests */
/* What is broken off after it was sent counts for the day, though nothing comes of it, and every other song breaks it off. So nothing is
 * sent while somebody goes from song to song, nor right after a tap, which is often how that begins. */
#ifdef RK_TEST
atomic_int test_settle_ms = 2000;
#define SETTLE_MS test_settle_ms
#else
#define SETTLE_MS 2000
#endif
#define LONGEST_SETTLE 60000
#define HEAD "rimakata-terjemah 1"

typedef struct {
    uint64_t hash;
    char *own, *other; /* other: NULL when there is none */
    bool asked;        /* it had its turn, whatever came of it */
} row;

typedef struct sheet {
    int count, lines;
    row *rows; /* each different line once */
    int *place; /* of each line of the lyrics in there, or -1 */
    language to;
    char name[64]; /* where it is kept */
    bool own; /* it is in that language already */
    bool wanted;           /* somebody asked for the rest of it, and it isn't there yet */
    translate_state ended; /* how that went, until somebody is told */
    struct sheet *next;    /* in the line */
} sheet;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static http_server from;
static void (*notify)(void);
static sheet *now;  /* the words on the page */
static sheet *line; /* those that were asked for, in that order, whatever is on the page */
static sheet *held; /* a request is under way for this one, or it is being written down: so it stays there, wanted or not */
static bool fresh;  /* there is something to be put beside the words on the page */
static int64_t share_ends; /* in seconds since 1970: from then on there is a new one */
static int used, loose;    /* letters sent; loose: those that were sent while nobody knew what time it is */
static uint64_t calm;      /* nothing is sent before */
static int patience;       /* for so long there must have been no other song. After each one that was lost it is twice as long */
static bool broken_off;    /* something more urgent came up, and it goes on after that */

static const char *const codes[LANG_COUNT] = {[LANG_ID] = "id", [LANG_EN] = "en", [LANG_HANS] = "zh-CN", [LANG_HANT] = "zh-TW"};

/* ---- which language ---- */

/* The next letter of valid UTF-8, or 0 at the end. */
static unsigned int letter(const char **text)
{
    const unsigned char *p = (const unsigned char *)*text;
    int more = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC0 ? 1 : 0;
    unsigned int c = more == 3 ? *p & 7 : more == 2 ? *p & 15 : more ? *p & 31 : *p;
    if (*p)
        ++p;
    for (; more && (*p & 0xC0) == 0x80; --more)
        c = c << 6 | (*p++ & 63);
    *text = (const char *)p;
    return c;
}

static int letters(const char *text)
{
    int n = 0;
    for (; *text; ++text)
        n += (*text & 0xC0) != 0x80;
    return n;
}

static bool has_words(const char *text)
{
    for (unsigned int c; (c = letter(&text));)
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c != 0xD7 && c != 0xF7 && (c < 0x2000 || c > 0x2BFF) && (c < 0x3000 || c > 0x303F) && (c < 0xFE00 || c > 0xFE0F) && c < 0x1F000))
            return true;
    return false;
}

/* Only when it is plain to see: several of the small words that nearly every line has and other languages don't, or Chinese signs
 * without Japanese or Korean ones. */
static bool speaks(char *const *lines, int count, language to)
{
    static const char *const common[][50] = {
        {"yang", "dan", "di", "ke", "dari", "aku", "kau", "kamu", "dia", "kita", "kami", "ini", "itu", "tak", "tidak", "bukan", "akan", "untuk", "dengan", "pada", "bila", "jika", "saat", "lagi", "hanya", "ada", "jangan", "telah", "sudah", "karena", "ku", "mu", "hati", "cinta", "kalau", "tapi", "bisa", "mau", "jadi", "masih", "semua", "seperti", "dalam", "nggak", "gak", "saja"},
        {"the", "and", "you", "your", "my", "that", "this", "with", "but", "don't", "i'm", "it's", "you're", "i'll", "can't", "when", "what", "they", "there", "where", "from", "have", "will", "just", "know", "never", "would", "could"},
    };
    int all = 0, latin = 0, signs = 0, others = 0, hits[2] = {0};
    uint64_t met[2] = {0}; /* which of them */
    for (int i = 0; i < count; ++i) {
        char plain[MOST_TEXT + 100], *rest = NULL;
        const char *p = lines[i];
        for (unsigned int c; (c = letter(&p));) {
            signs += (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF);
            others += (c >= 0x3041 && c <= 0x30FF) || (c >= 0xAC00 && c <= 0xD7AF);
        }
        text_plain(plain, sizeof(plain), lines[i]);
        for (char *w = strtok_r(plain, " ,.!?;:\"()[]-", &rest); w; w = strtok_r(NULL, " ,.!?;:\"()[]-", &rest)) {
            ++all;
            latin += *w >= 'a' && *w <= 'z';
            for (int l = 0; l < 2; ++l)
                for (int k = 0; k < (int)ARRAY_LEN(common[0]) && common[l][k]; ++k)
                    if (!strcmp(w, common[l][k])) {
                        ++hits[l];
                        met[l] |= 1ull << k;
                    }
        }
    }
    if (to == LANG_HANS || to == LANG_HANT)
        return others * 10 < signs && signs > latin * 2;
    int l = to == LANG_EN, kinds = 0;
    for (uint64_t m = met[l]; m; m &= m - 1)
        ++kinds;
    return kinds >= 3 && hits[l] * 7 >= all && hits[l] > hits[!l] * 4 && signs + others < all;
}

bool translate_speaks(const lrc *words, language to)
{
    char **lines = malloc(sizeof(*lines) * (size_t)(words->count + 1));
    int n = 0;
    for (int i = 0; lines && i < words->count; ++i)
        lines[n++] = words->lines[i].text;
    bool yes = n && speaks(lines, n, to);
    free(lines);
    return yes;
}

/* ---- one song ---- */

static void sheet_free(sheet *s)
{
    if (!s)
        return;
    for (int i = 0; i < s->count; ++i) {
        free(s->rows[i].own);
        free(s->rows[i].other);
    }
    free(s->rows);
    free(s->place);
    free(s);
}

/* One line for each row: "=" and the translation, "-" when there is none to be had, "?" when it wasn't asked for yet. */
static void take_kept(sheet *s)
{
    char path[700];
    char *data = read_file(store_path(s->name, path, sizeof(path)), MOST_KEPT, NULL), *p = data, *end;
    int n = 0;
    size_t skip = strlen(HEAD) + 1;
    if (data && !strncmp(data, HEAD " ", skip) && atoi(data + skip) == s->count && (p = strchr(data, '\n'))) {
        s->own = p - data > 5 && !strncmp(p - 5, " sama", 5);
        for (++p; n < s->count && (end = strchr(p, '\n')); p = end + 1, ++n) {
            *end = '\0';
            s->rows[n].asked = *p == '=' || *p == '-';
            char clean[MOST_TEXT + 1];
            text_clean(clean, sizeof(clean), p + 1);
            if (*p == '=' && *clean)
                s->rows[n].other = text_dup(clean);
        }
    }
    free(data);
    if (n == s->count)
        return;
    s->own = false; /* it was cut short: what is there may stand beside the wrong lines */
    for (int i = 0; i < s->count; ++i) {
        free(s->rows[i].other);
        s->rows[i].other = NULL;
        s->rows[i].asked = false;
    }
}

/* With the lock held; what comes out is written without it. */
static char *to_keep(const sheet *s, size_t *length)
{
    char *data = NULL;
    FILE *f = open_memstream(&data, length);
    if (!f)
        return NULL;
    fprintf(f, HEAD " %d%s\n", s->count, s->own ? " sama" : "");
    for (int i = 0; i < s->count; ++i)
        fprintf(f, "%c%s\n", s->rows[i].other ? '=' : s->rows[i].asked ? '-' : '?', s->rows[i].other ? s->rows[i].other : "");
    if (fclose(f)) {
        free(data);
        return NULL;
    }
    return data;
}

static sheet *sheet_of(const lrc *words, language to)
{
    sheet *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->to = to;
    s->lines = words->count;
    s->place = malloc(sizeof(*s->place) * (size_t)(words->count + 1));
    s->rows = calloc((size_t)(words->count < MOST_ROWS ? words->count : MOST_ROWS) + 1, sizeof(*s->rows));
    uint64_t name = 14695981039346656037u;
    bool ok = s->place && s->rows;
    for (int i = 0; ok && i < words->count; ++i) {
        const char *text = words->lines[i].text;
        s->place[i] = -1;
        if (!has_words(text) || strlen(text) > MOST_BYTES)
            continue;
        uint64_t hash = hash_text(text);
        int k = 0;
        while (k < s->count && (s->rows[k].hash != hash || strcmp(s->rows[k].own, text)))
            ++k;
        if (k == MOST_ROWS) { /* that is no song */
            for (k = 0; k < s->count; ++k)
                free(s->rows[k].own);
            s->count = 0;
            for (k = 0; k < words->count; ++k)
                s->place[k] = -1;
            break;
        }
        if (k == s->count) {
            s->rows[k] = (row){.hash = hash, .own = text_dup(text)};
            name = (name ^ hash) * 1099511628211u;
            ++s->count;
        }
        s->place[i] = k;
    }
    if (!ok) {
        sheet_free(s);
        return NULL;
    }
    snprintf(s->name, sizeof(s->name), "terjemah/%016llx.%s", (unsigned long long)name, codes[to]);
    if (s->count)
        take_kept(s);
    s->own = s->own || (s->count && translate_speaks(words, to));
    return s;
}

static int missing(const sheet *s)
{
    int n = 0;
    for (int i = 0; s && !s->own && i < s->count; ++i)
        n += !s->rows[i].asked;
    return n;
}

static bool any_other(const sheet *s)
{
    for (int i = 0; s && i < s->count; ++i)
        if (s->rows[i].other)
            return true;
    return false;
}

/* ---- how much a day ---- */

/* With the lock held, as all that follows. A share lasts until midnight where the service counts the days, unless it said something
 * else when it was used up. */
static int sent_today(void)
{
    int64_t t = clock_now();
    if (!t) /* what was kept may be from any day */
        return loose;
    if (t >= share_ends || share_ends > t + LONGEST_SHARE) {
        share_ends = (t / DAY + 1) * DAY;
        used = 0;
    }
    used += loose;
    loose = 0;
    used = used > DAY_LETTERS ? DAY_LETTERS : used;
    return used;
}

static void count_letters(int n)
{
    loose += n;
    sent_today();
}

/* "NEXT AVAILABLE IN 21 HOURS 03 MINUTES 15 SECONDS", in seconds. 0: it doesn't say. */
static int next_share(const char *body)
{
    static const char says[] = "NEXT AVAILABLE IN";
    const char *p = body ? strstr(body, says) : NULL;
    int h, m, s;
    if (!p || sscanf(p + strlen(says), " %2d HOURS %2d MINUTES %2d SECONDS", &h, &m, &s) != 3 || h < 0 || m < 0 || s < 0)
        return 0;
    int all = h * 3600 + m * 60 + s;
    return all < LONGEST_SHARE ? all : 0;
}

/* The lines that go into the next request, one after the other, as far as the share goes. Returns how many letters that are. */
static int next_piece(const sheet *s, char out[MOST_BYTES + 1], int *which, int *count)
{
    size_t length = 0;
    int n = 0, left = DAY_LETTERS - sent_today();
    *count = 0;
    for (int i = 0; i < s->count; ++i) {
        const char *own = s->rows[i].own;
        size_t size = strlen(own);
        int more = letters(own) + (length > 0);
        if (s->rows[i].asked)
            continue;
        if (length + size + (length > 0) > MOST_BYTES || n + more > left)
            break;
        if (length)
            out[length++] = '\n';
        memcpy(out + length, own, size);
        length += size;
        n += more;
        which[(*count)++] = i;
    }
    out[length] = '\0';
    return n;
}

/* When so much was sent, is there no room any more, not even for the next line? */
static bool too_much(const sheet *s, int sent)
{
    for (int i = 0; i < s->count; ++i)
        if (!s->rows[i].asked)
            return letters(s->rows[i].own) > DAY_LETTERS - sent;
    return false;
}

static bool used_up(const sheet *s)
{
    return too_much(s, sent_today());
}

/* ---- answers ---- */

typedef enum { REPLY_GOOD, REPLY_OWN, REPLY_FULL, REPLY_BAD } reply;

/* The service puts its complaints where the translation belongs, so those are looked for first. */
static reply understand(int status, const char *body, char **text)
{
    *text = NULL;
    cJSON *json = body && strlen(body) <= MOST_ANSWER ? cJSON_Parse(body) : NULL;
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(json, "responseData"), *said = cJSON_GetObjectItemCaseSensitive(json, "responseStatus");
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(data, "translatedText"));
    int state = cJSON_IsNumber(said) ? said->valueint : cJSON_IsString(said) ? atoi(said->valuestring) : 0;
    reply r = REPLY_BAD;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "quotaFinished")) || (s && strstr(s, "MYMEMORY WARNING")) || state == 429)
        r = REPLY_FULL;
    else if (state == 403 && s && strstr(s, "DISTINCT LANGUAGES"))
        r = REPLY_OWN;
    else if (status == 200 && state == 200 && s && *s) {
        *text = text_dup(s);
        r = *text ? REPLY_GOOD : REPLY_BAD;
    }
    cJSON_Delete(json);
    return r;
}

/* Some of its translations come from web pages, with the signs as they are written there. */
static void plain_signs(char *s)
{
    static const struct { const char *name; char sign; } signs[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&#039;", '\''}, {"&apos;", '\''}};
    char *out = s;
    while (*s) {
        size_t k = 0;
        while (k < ARRAY_LEN(signs) && strncmp(s, signs[k].name, strlen(signs[k].name)))
            ++k;
        *out++ = k < ARRAY_LEN(signs) ? signs[k].sign : *s;
        s += k < ARRAY_LEN(signs) ? strlen(signs[k].name) : 1;
    }
    *out = '\0';
}

/* Each line of the answer goes to the one it was asked for. When there are more or fewer, nobody knows which belongs where. */
static int fill_in(sheet *s, char *text, const int *which, int count)
{
    int n = 1, got = 0;
    for (const char *p = text; *p; ++p)
        n += *p == '\n';
    for (int i = 0; i < count; ++i)
        s->rows[which[i]].asked = true;
    if (n != count)
        return 0;
    for (int i = 0; i < count; ++i) {
        char *end = strchr(text, '\n'), clean[MOST_TEXT + 1];
        if (end)
            *end = '\0';
        plain_signs(text);
        text_clean(clean, sizeof(clean), text);
        char *from_here = clean + strspn(clean, " ");
        for (size_t k = strlen(from_here); k && from_here[k - 1] == ' ';)
            from_here[--k] = '\0';
        row *r = &s->rows[which[i]];
        if (*from_here && strcmp(from_here, r->own) && !lyrics_same(from_here, r->own)) {
            free(r->other);
            r->other = text_dup(from_here);
            ++got;
        }
        text = end ? end + 1 : text;
    }
    return got;
}

/* ---- one after the other ---- */

static bool in_line(const sheet *s)
{
    const sheet *l = line;
    while (l && l != s)
        l = l->next;
    return l != NULL;
}

static sheet *first(void)
{
    sheet *l = line;
    while (l && !l->wanted)
        l = l->next;
    return l;
}

/* It isn't wanted any more. How that came is told while its words are on the page; TRANSLATE_IDLE is nothing to tell. */
static void take_out(sheet *s, translate_state how)
{
    s->wanted = false;
    s->ended = how;
    if (s == held)
        return;
    for (sheet **l = &line; *l; l = &(*l)->next)
        if (*l == s) {
            *l = s->next;
            break;
        }
    s->next = NULL;
    if (s != now)
        sheet_free(s);
}

/* What holds for the first one holds for all. */
static void end_all(translate_state how)
{
    for (sheet *s = line, *next; s; s = next) {
        next = s->next;
        take_out(s, s->wanted ? how : TRANSLATE_IDLE);
    }
}

/* On the network thread, before it switches the Wi-Fi on: much can have changed since it was told of it. That there is no more today is
 * known without it. */
static int due(void)
{
    pthread_mutex_lock(&lock);
    const sheet *s = first();
    bool any = s != NULL, over = any && used_up(s);
    if (over)
        end_all(TRANSLATE_USED_UP);
    pthread_mutex_unlock(&lock);
    if (over && notify)
        notify();
    return any && !over ? 0 : -1;
}

/* On the network thread. What goes wrong ends it for all that wait. Nobody tries again behind the listener's back. */
static bool job(wifi_result network, atomic_bool *stop)
{
    static const char *const ends[] = {[TRANSLATE_IDLE] = "broken off", [TRANSLATE_DONE] = "done", [TRANSLATE_USED_UP] = "no more today", [TRANSLATE_OFFLINE] = "no network", [TRANSLATE_SERVER] = "no use"};
    static char piece[MOST_BYTES + 1], path[MOST_BYTES * 3 + 60];
    static int which[MOST_BYTES];
    uint64_t began = now_ms(), last = 0;
    int requests = 0, got = 0;
    bool once = false;
    translate_state how = network == WIFI_OK ? TRANSLATE_DONE : TRANSLATE_OFFLINE;
    pthread_mutex_lock(&lock);
    if (broken_off) /* by another song, most of the time, and the next one may be on its way */
        calm = now_ms() + (uint64_t)patience;
    for (sheet *s; how == TRANSLATE_DONE && !*stop && (s = first());) {
        if (used_up(s)) {
            how = TRANSLATE_USED_UP;
            break;
        }
        if (now_ms() < last + PAUSE_MS || now_ms() < calm) {
            pthread_mutex_unlock(&lock);
            usleep(20000);
            pthread_mutex_lock(&lock);
            continue;
        }
        held = s;
        bool guess = !clock_now() && too_much(s, used); /* only the answer tells whether there is a new share */
        int count, n = next_piece(s, piece, which, &count);
        snprintf(path, sizeof(path), "/get?langpair=Autodetect%%7C%s&q=", codes[s->to]);
        http_encode(path, sizeof(path), piece);
        pthread_mutex_unlock(&lock);

        char *body, *text;
        int rest; /* it always says until its midnight, so that means nothing */
        uint64_t sent = now_ms();
        int status = http_get(&from, path, &body, &rest, stop);
        reply r = understand(status, body, &text);
        int new_share = r == REPLY_FULL ? next_share(body) : 0;
        free(body);
        last = now_ms();
        if (r != REPLY_GOOD && !*stop)
            note("translation from %s: %d, %s, after %d ms", from.host, status, r == REPLY_FULL ? "no more today" : r == REPLY_OWN ? "the same language" : "no use", (int)(last - sent));

        char kept[700], share[60];
        size_t length = 0;
        ++requests;
        pthread_mutex_lock(&lock);
        count_letters(r == REPLY_FULL ? DAY_LETTERS : r == REPLY_BAD && status != HTTP_UNHEARD ? 0 : n);
        if (r != REPLY_BAD)
            patience = SETTLE_MS;
        else if (*stop && status == HTTP_UNHEARD) { /* lost: the next one waits longer, and a guess isn't made twice */
            patience = patience * 2 < LONGEST_SETTLE ? patience * 2 : LONGEST_SETTLE;
            once = guess;
        }
        if (new_share && clock_now())
            share_ends = clock_now() + new_share;
        if (r == REPLY_GOOD) {
            got += fill_in(s, text, which, count);
            fresh = fresh || s == now;
        } else if (r == REPLY_OWN) { /* the lines of this request; others may be in another language */
            for (int i = 0; i < count; ++i)
                s->rows[which[i]].asked = true;
            s->own = !missing(s) && !any_other(s);
        } else if (r == REPLY_BAD && !*stop)
            how = TRANSLATE_SERVER;
        char *data = r == REPLY_GOOD || r == REPLY_OWN ? to_keep(s, &length) : NULL;
        store_path(s->name, kept, sizeof(kept));
        snprintf(share, sizeof(share), "%lld %d\n", (long long)share_ends, used);
        bool known = share_ends != 0;
        pthread_mutex_unlock(&lock);
        free(text);
        if (data && store_roomy())
            write_file(kept, data, length);
        free(data);
        if (known)
            write_file(store_path("jatah", kept, sizeof(kept)), share, strlen(share));

        pthread_mutex_lock(&lock);
        held = NULL;
        if (!s->wanted)
            take_out(s, TRANSLATE_IDLE);
        else if (!missing(s))
            take_out(s, s->own ? TRANSLATE_OWN : any_other(s) ? TRANSLATE_DONE : TRANSLATE_NONE);
        pthread_mutex_unlock(&lock);
        if (notify)
            notify();
        pthread_mutex_lock(&lock);
    }
    if (*stop && how != TRANSLATE_USED_UP && how != TRANSLATE_SERVER) /* something more urgent came up: the rest comes after that */
        how = TRANSLATE_IDLE;
    broken_off = how == TRANSLATE_IDLE && first() && !once;
    if (!broken_off)
        end_all(once ? TRANSLATE_SERVER : how); /* who still looks at it is told that nothing came */
    bool again = broken_off;
    if (requests || how != TRANSLATE_DONE)
        guard_soon("translation: %s, %d lines from %d requests in %d ms, %d%% of the day left", ends[how], got, requests, (int)(now_ms() - began), 100 - sent_today() * 100 / DAY_LETTERS);
    pthread_mutex_unlock(&lock);
    if (notify)
        notify();
    return again;
}

/* ---- for the screen ---- */

void translate_start(const http_server *server, void (*changed)(void))
{
    char path[700];
    from = server ? *server : (http_server){0};
    notify = changed;
    fresh = false;
    share_ends = used = loose = 0;
    broken_off = false;
    long long ends;
    int n;
    char *kept = read_file(store_path("jatah", path, sizeof(path)), 100, NULL);
    if (kept && sscanf(kept, "%lld %d", &ends, &n) == 2 && ends > 0 && n > 0) {
        share_ends = ends;
        used = n > DAY_LETTERS ? DAY_LETTERS : n;
    }
    free(kept);
    make_dirs(store_path("terjemah", path, sizeof(path)));
}

void translate_stop(void)
{
    pthread_mutex_lock(&lock);
    sheet *last = now;
    now = held = NULL;
    if (last && !in_line(last))
        sheet_free(last);
    end_all(TRANSLATE_IDLE);
    pthread_mutex_unlock(&lock);
}

void translate_song(const lrc *words, language to)
{
    pthread_mutex_lock(&lock); /* also while it reads what was kept: or it would miss what is being written down for it now */
    sheet *s = words && !words->plain ? sheet_of(words, to) : NULL, *before = now;
    now = s;
    for (sheet *l = line; s && l; l = l->next)
        if (!strcmp(l->name, s->name) && l->count == s->count) { /* the same lines, though these words may repeat them in another way */
            int *place = l->place;
            l->place = s->place;
            l->lines = s->lines;
            s->place = place;
            sheet_free(s);
            now = l;
            break;
        }
    if (before && before != now && !in_line(before))
        sheet_free(before);
    fresh = words != NULL;
    pthread_mutex_unlock(&lock);
}

bool translate_fetch(void)
{
    int waiting = 0, more = 0;
    pthread_mutex_lock(&lock);
    bool begin = from.host && now && !now->wanted && missing(now);
    if (begin && used_up(now)) {
        more = clock_now() && share_ends > clock_now() ? (int)((share_ends - clock_now() + 59) / 60) : 0;
        begin = false;
    }
    if (begin) {
        now->wanted = true;
        now->ended = TRANSLATE_IDLE;
        broken_off = false;
        patience = SETTLE_MS;
        calm = now_ms() + (uint64_t)patience;
        sheet **end = &line;
        while (*end && *end != now)
            end = &(*end)->next;
        *end = now;
        for (const sheet *s = line; s; s = s->next)
            waiting += s->wanted;
    }
    bool wanted = now && now->wanted;
    pthread_mutex_unlock(&lock);
    if (begin) {
        guard_soon("translation: asked for, %d in the line", waiting);
        lyrics_beside(due, job);
    } else if (!wanted)
        guard_soon("translation: asked for, and there is nothing to be had for %d min", more);
    return wanted;
}

void translate_leave(void)
{
    pthread_mutex_lock(&lock);
    bool was = now && now->wanted;
    if (was)
        take_out(now, TRANSLATE_IDLE);
    pthread_mutex_unlock(&lock);
    if (was)
        guard_soon("translation: called off");
}

void translate_drop(void)
{
    pthread_mutex_lock(&lock);
    end_all(TRANSLATE_IDLE);
    pthread_mutex_unlock(&lock);
}

bool translate_give(lrc *words)
{
    pthread_mutex_lock(&lock);
    bool due = fresh && !(now && now->wanted && !missing(now)); /* the last of it comes together with how it ended */
    const char **texts = due && words ? calloc((size_t)words->count + 1, sizeof(*texts)) : NULL;
    bool any = texts && words->given;
    for (int i = 0; texts && now && now->lines == words->count && i < words->count; ++i) {
        texts[i] = now->place[i] < 0 ? NULL : now->rows[now->place[i]].other;
        any = any || texts[i];
    }
    any = any && lrc_give(words, texts);
    fresh = fresh && !due;
    free(texts);
    pthread_mutex_unlock(&lock);
    return any;
}

translate_state translate_get(void)
{
    pthread_mutex_lock(&lock);
    translate_state s = TRANSLATE_IDLE;
    if (now && now->wanted) /* also while the last of it is written down: how it ended is known after that */
        s = TRANSLATE_BUSY;
    else if (now && now->own)
        s = TRANSLATE_OWN;
    else if (now && !missing(now))
        s = any_other(now) ? TRANSLATE_DONE : TRANSLATE_NONE;
    else if (now && used_up(now))
        s = TRANSLATE_USED_UP;
    pthread_mutex_unlock(&lock);
    return s;
}

translate_state translate_ended(void)
{
    pthread_mutex_lock(&lock);
    translate_state s = now ? now->ended : TRANSLATE_IDLE;
    if (now)
        now->ended = TRANSLATE_IDLE;
    pthread_mutex_unlock(&lock);
    return s;
}

int translate_left(void)
{
    pthread_mutex_lock(&lock);
    int left = 100 - (sent_today() * 100 + DAY_LETTERS - 1) / DAY_LETTERS;
    bool unknown = !clock_now() && used;
    pthread_mutex_unlock(&lock);
    return unknown ? -1 : left < 0 ? 0 : left;
}

int translate_renews(void)
{
    pthread_mutex_lock(&lock);
    sent_today();
    int64_t t = clock_now();
    int left = t && share_ends > t ? (int)(share_ends - t) : 0;
    pthread_mutex_unlock(&lock);
    return left;
}

bool translate_unsure(void)
{
    pthread_mutex_lock(&lock);
    bool unsure = !clock_now() && now && too_much(now, used);
    pthread_mutex_unlock(&lock);
    return unsure;
}
