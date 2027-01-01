/* lrc, util, store and library, with damaged input on purpose. */
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "bt.h"
#include "cell.h"
#include "check.h"
#include "clock.h"
#include "dsd.h"
#include "eq.h"
#include "fake_dsd.h"
#include "folders.h"
#include "guard.h"
#include "icons.h"
#include "news.h"
#include "fake_hw.h"
#include "fake_song.h"
#include "library.h"
#include "lists.h"
#include "lrc.h"
#include "translate.h"
#include "months.h"
#include "plays.h"
#include "power.h"
#include "queue.h"
#include "search.h"
#include "stock.h"
#include "store.h"
#include "tags.h"
#include "text.h"
#include "usage.h"
#include "util.h"

static lrc *parse(const char *t) { return lrc_parse(t, strlen(t)); }
static lrc *words(const char *t) { return lrc_words(t, strlen(t)); }

/* Translations that come later: beside their lines, and no reason to think that these are other words. */
static void test_given(void)
{
    static const char song[] = "[00:01.00]satu\n[00:02.00]dua\n[00:03.00]tiga"; lrc *l = parse(song), *m = parse(song); const char *some[] = {"one", NULL, "three"}, *none[3] = {NULL}; CHECK(lrc_give(l, some) && l->given); some[0] = "x";
    CHECK(!strcmp(l->lines[0].also, "one") && !l->lines[1].also && !strcmp(l->lines[2].also, "three") && !strcmp(l->lines[0].text, "satu")); CHECK(lrc_equal(l, m) && lrc_equal(m, l)); CHECK(lrc_give(l, some) && !strcmp(l->lines[0].also, "x")); CHECK(lrc_give(l, none) && !l->lines[0].also && !l->lines[2].also);
    lrc_free(m); m = parse("[00:01.00]satu\n[00:02.00]dua\n[00:03.00]empat"); CHECK(!lrc_equal(l, m)); lrc_free(l); lrc_free(m);
}
/* Invented songs: which of them needn't be translated? */
static void test_speaks(void)
{
    static const struct { const char *words; int is; } songs[] = { /* is: a language, -1 for none of the four, 9 for either kind of Chinese */
        {"Aku menunggu di bawah hujan\nKau tak akan datang lagi\nDan malam ini untuk kita\nYang tersisa hanya sunyi", LANG_ID}, {"Rumahku di tepi sawah\nPagi datang bersama kabut\nIbu menanak nasi di dapur\nBapak pergi ke ladang", -1}, {"KU INGIN PULANG KE RUMAH ITU\nTAPI JALANNYA SUDAH TIADA\nHANYA ADA AKU DAN ANGIN", LANG_ID},
        {"Gue nggak tau kenapa lo pergi\nKalau bisa gue mau ikut\nTapi semua udah jadi cerita\nMasih seperti dalam mimpi", LANG_ID},
        {"I left the kettle on the stove\nAnd the garden gate wide open\nYou said that you'd be home by ten", LANG_EN}, {"Paper boats and lemon trees\nCandles burning slowly\nSilver rivers, golden leaves", -1}, {"La la la\nOh oh oh\nNa na na", -1},
        {"Aku dan kamu di sini\nI will wait for you my love\nDi bawah langit yang sama\nThe night is still so young", -1}, {"La petite lampe est encore allumée\nEt je t'attends dans la cuisine\nLe thé est froid", -1}, {"El perro duerme en la casa\nY yo me voy a la playa\nNo me digas que no", -1},
        {"夜里的城市下着雨\n我听见你的声音\n直到早晨", 9}, {"夜の街に雨が降る\n君の声が聞こえる\n朝が来るまで", -1}, {"좁은 골목에 불이 켜지고\n고양이가 창문에서 하품해", -1}, {"我在這裡等你\nOh baby baby\n直到天亮", 9}, {"I love you\nBaby, stay with me tonight\nI will not let you go away\n我愛你", LANG_EN}};
    for (size_t i = 0; i < ARRAY_LEN(songs); ++i) {
        char s[900]; int n = 0, at = 1; char *copy = text_dup(songs[i].words); for (char *p = strtok(copy, "\n"); p; p = strtok(NULL, "\n")) n += snprintf(s + n, sizeof(s) - (size_t)n, "[00:%02d.00]%s\n", at++, p); free(copy); lrc *l = lrc_parse(s, (size_t)n); CHECK(l != NULL, "%zu", i); if (!l) continue;
        for (int to = 0; to < LANG_COUNT; ++to) { bool chinese = to == LANG_HANS || to == LANG_HANT; CHECK(translate_speaks(l, (language)to) == (songs[i].is == to || (songs[i].is == 9 && chinese)), "lagu %zu, bahasa %d", i, to); } lrc_free(l);
    }
}
static void test_lrc(void)
{
    lrc *l = parse("[ti:x]\n[00:01.50]satu\r\n[00:03.5]dua\r[00:02]tengah\n[01:00.123]akhir");
    CHECK(l && l->count == 4);
    CHECK(l->lines[0].at_ms == 1500 && !strcmp(l->lines[0].text, "satu"));
    CHECK(l->lines[1].at_ms == 2000 && l->lines[2].at_ms == 3500 && l->lines[3].at_ms == 60123);
    CHECK(lrc_index(l, 0) == -1 && lrc_index(l, 1499) == -1 && lrc_index(l, 1500) == 0 && lrc_index(l, 999999) == 3);
    lrc_free(l);
    l = parse("[00:05.00][00:01.00] reff \n[offset:+500]\n[00:09:50]x <00:09.60>kata <3");
    CHECK(l && l->count == 3 && l->lines[0].at_ms == 500 && l->lines[1].at_ms == 4500 && !strcmp(l->lines[0].text, "reff"));
    CHECK(l && l->lines[2].at_ms == 9000 && !strcmp(l->lines[2].text, "x kata <3"));
    lrc_free(l);
    l = parse("\xEF\xBB\xBF[00:01.00]\xE4\xBD\xA0\xE5\xA5\xBD\n[00:02.00]rusak \xFF\xC3");
    CHECK(l && !strcmp(l->lines[0].text, "\xE4\xBD\xA0\xE5\xA5\xBD") && !strcmp(l->lines[1].text, "rusak ??"));
    lrc_free(l);
    static const char u16[] = "\xFF\xFE[\0" "0\0" "0\0:\0" "0\0" "1\0]\0A\0\xE9\0";
    l = lrc_parse(u16, sizeof(u16) - 1);
    CHECK(l && l->count == 1 && !strcmp(l->lines[0].text, "A\xC3\xA9"));
    lrc_free(l);
    l = parse("[00:01.00]\n[00:02.00]b"); /* an empty line is an instrumental break */
    CHECK(l && l->count == 2 && !l->lines[0].text[0]);
    lrc_free(l);
    /* Two languages: each line comes twice at the same time, the song's own words first, one after the other or as a second block at the end. */
    static const char *const both[] = {"[00:00.00]Lagu: A\n[00:00.00]Lirik: B\n[00:00.00]Aransemen: C\n[00:00.00]Mix: D\n[00:01.00]夜の街\n[00:01.00]Kota malam\n[00:02.00]yeah\n[00:02.00]yeah\n[00:03.00]\n[00:04.00]雨\n[00:04.00]ame\n[00:04.00]Hujan\n[00:05.00]oh\n",
        "[00:01.00]夜の街\n[00:02.00]yeah\n[00:04.00]雨\n[00:05.00]oh\n[00:00.00]Lagu: A\n[00:00.00]Lirik: B\n[00:00.00]Aransemen: C\n[00:00.00]Mix: D\n[00:01.00]Kota malam\n[00:02.00]yeah\n[00:03.00]\n[00:04.00]ame\n[00:04.00]Hujan\n[00:05.00]\n"};
    for (int i = 0; i < 2; ++i) {
        l = parse(both[i]); CHECK(l && l->count == 9 && l->lines[3].at_ms == 0 && !l->lines[3].also, "%d: %d baris", i, l ? l->count : -1);
        if (l && l->count == 9) CHECK(!strcmp(l->lines[4].text, "夜の街") && l->lines[4].also && !strcmp(l->lines[4].also, "Kota malam") && !strcmp(l->lines[5].text, "yeah") && !l->lines[5].also && !*l->lines[6].text && l->lines[7].also && !strcmp(l->lines[7].also, "ame") && l->lines[7].more && !strcmp(l->lines[7].more, "Hujan") && !l->lines[4].more && !strcmp(l->lines[8].text, "oh") && !l->lines[8].also, "%d", i);
        lrc *m = parse(both[i]); CHECK(lrc_equal(l, m)); if (m && m->count == 9) { char *was = m->lines[7].more; m->lines[7].more = NULL; CHECK(!lrc_equal(l, m) && !lrc_equal(m, l)); m->lines[7].more = was; CHECK(lrc_equal(l, m)); m->lines[4].also = NULL; CHECK(!lrc_equal(l, m) && !lrc_equal(m, l)); } lrc_free(m); lrc_free(l);
    }
    /* A few that are sung at the same time are no translation: all of them stay lines. */
    l = parse("[00:01.00]a\n[00:01.00](a)\n[00:02.00]b\n[00:03.00]c\n[00:03.00](c)\n[00:04.00]d\n[00:05.00]e\n[00:06.00]f\n[00:06.00](f)\n[00:07.00]g"); CHECK(l && l->count == 10); for (int i = 0; l && i < l->count; ++i) CHECK(!l->lines[i].also); lrc_free(l);
    /* The same row for thousands of times, three at once: not one word of them is lost. */
    { static char many[60000]; size_t n = 0; for (int k = 0; k < 3; ++k) { for (int i = 0; i < 1500; ++i) n += (size_t)snprintf(many + n, sizeof(many) - n, "[%02d:%02d.0%d]", i / 60, i % 60, 0); n += (size_t)snprintf(many + n, sizeof(many) - n, "%c%0300d\n", 'a' + k, 0); } l = parse(many); CHECK(l && l->count == 1500, "%d", l ? l->count : -1); int whole = 0; for (int i = 0; l && i < l->count; ++i) whole += *l->lines[i].text == 'a' && l->lines[i].also && *l->lines[i].also == 'b' && l->lines[i].more && *l->lines[i].more == 'c' && strlen(l->lines[i].more) == 301; CHECK(whole == 1500, "%d utuh", whole); lrc_free(l); }
    /* A translation that is there twice is shown once. Lines that only an offset brings together are not translations of each other. */
    l = parse("[offset:4000]\n[00:01]a\n[00:01]b\n[00:01]b\n[00:03]c\n[00:05]d\n[00:05]e\n[00:05]d\n[00:07]f\n[00:07]g"); CHECK(l && l->count == 4, "%d", l ? l->count : -1);
    if (l && l->count == 4) CHECK(!strcmp(l->lines[0].also, "b") && !l->lines[0].more && !strcmp(l->lines[1].text, "c") && !l->lines[1].also && l->lines[1].at_ms == 0 && l->lines[2].at_ms == 1000 && !strcmp(l->lines[2].also, "e") && !l->lines[2].more && l->lines[3].at_ms == 3000);
    lrc_free(l);
    const char *none[] = {"", "tanpa waktu", "[", "[00", "[00:", "[00:99.00]x", "[ab:cd]x", "[00:01.00", "[-1:00]x", "\xFF\xFE", "\xFF\xFE[", "[offset:99999999999999999999]"};
    for (size_t i = 0; i < ARRAY_LEN(none); ++i)
        CHECK(!parse(none[i]), "'%s'", none[i]);
    CHECK(!lrc_parse(NULL, 5) && lrc_index(NULL, 5) == -1);
    /* Random damage must never crash; the sanitizers watch. */
    const char seed[] = "[00:01.50]satu <00:02.00>dua\n[offset:-300]\n[00:03.00][00:04.00]tiga\xE4\xBD\xA0\n";
    srand(7);
    for (int i = 0; i < 40000; ++i) {
        size_t n = (size_t)rand() % sizeof(seed);
        char *b = malloc(n + 1); /* exact size, so over-reads show */
        memcpy(b, seed, n);
        for (int k = 0; k < 4 && n; ++k)
            b[(size_t)rand() % n] = (char)rand();
        l = lrc_parse(b, n);
        for (int k = 1; l && k < l->count; ++k)
            if (l->lines[k - 1].at_ms > l->lines[k].at_ms) abort();
        lrc_free(l);
        free(b);
    }
    char *big = malloc(6000 * 12 + 1), *p = big;
    for (int i = 0; i < 6000; ++i)
        p += sprintf(p, "[%02d:%02d.00]x\n", i / 60, i % 60);
    l = parse(big);
    CHECK(l && l->count == 5000);
    lrc_free(l);
    free(big);
}

/* Words without times: to be read, and only when they can be a song's words. */
static void test_words(void)
{
    lrc *l = words("[ar:Band]\r\n[by: x]\r\n\r\nsatu\r\n  dua  \r\n\r\n\r\n[Chorus]\r\ntiga?\r\n[Verse 2: Ani]\r\n\r\n");
    CHECK(l && l->plain && l->count == 6, "%d", l ? l->count : -1); /* one empty line between verses, none at the ends */
    const char *is[] = {"satu", "dua", "", "[Chorus]", "tiga?", "[Verse 2: Ani]"};
    for (int i = 0; l && i < l->count; ++i) CHECK(!strcmp(l->lines[i].text, is[i]) && l->lines[i].at_ms == 0, "%d '%s'", i, l->lines[i].text);
    CHECK(lrc_index(l, 0) == -1 && lrc_index(l, 99999) == -1);
    lrc *same = words("satu\ndua\n\n[Chorus]\ntiga?\n[Verse 2: Ani]"), *other = words("satu\ndua\n\n[Chorus]\ntiga!\n[Verse 2: Ani]");
    CHECK(lrc_equal(l, same) && !lrc_equal(l, other) && !lrc_equal(l, NULL) && !lrc_equal(NULL, NULL)); lrc_free(l); lrc_free(same); lrc_free(other);
    l = words("satu\rdua\rtiga"); CHECK(l && l->count == 3); lrc_free(l);
    /* Every line at the same time is no timing at all; two lines can be a coincidence. */
    l = parse("[00:00.00]satu\n[00:00.00]dua\n[00:00.00]tiga"); CHECK(l && l->plain && l->count == 3 && !strcmp(l->lines[2].text, "tiga") && lrc_index(l, 5000) == -1); lrc_free(l);
    l = parse("[00:01.00]satu\n[00:01.00]dua"); CHECK(l && !l->plain); lrc_free(l);
    l = parse("[00:01.00]satu\n[00:01.00]dua\n[00:02.00]tiga"); CHECK(l && !l->plain && lrc_index(l, 1500) == 1); lrc_free(l);
    const char *none[] = {"", "\n\n\n", "www.contoh.com", "beli kabel, kartu TF, baterai", "satu\ndua", "[ar:Band]\n[ti:Judul]\n[al:Album]\n[by:Seseorang]", "\xFF\xFE\x01", "\x01\x02\n\x03\n\x04\n\x05"};
    for (size_t i = 0; i < ARRAY_LEN(none); ++i) CHECK(!words(none[i]), "'%s'", none[i]);
    CHECK(!lrc_words(NULL, 5));
    /* Another alphabet's bytes come out as rows of question marks: that is of no use. A stray one is. */
    CHECK(!words("\xC4\xE3\xBA\xC3\xCA\xC0\xBD\xE7\n\xC4\xE3\xBA\xC3\xCA\xC0\xBD\xE7\n\xC4\xE3\xBA\xC3\xCA\xC0\xBD\xE7"));
    l = words("caf\xE9 di sudut jalan yang basah\nmalam ini milik kita berdua saja\npulanglah pelan-pelan"); CHECK(l && l->count == 3 && strchr(l->lines[0].text, '?')); lrc_free(l);
    /* A whole page without line ends is cut between words, and letters stay whole when there are no spaces. */
    char page[2400]; size_t n = 0; for (int i = 0; n < 2000; ++i) n += (size_t)sprintf(page + n, "kata%d ", i);
    l = words(page); size_t all = 0; for (int i = 0; l && i < l->count; ++i) { all += strlen(l->lines[i].text) + 1; CHECK(!strncmp(l->lines[i].text, "kata", 4) && strlen(l->lines[i].text) < 400); } CHECK(l && l->count >= 5 && all == n, "%d %zu %zu", l ? l->count : -1, all, n); lrc_free(l);
    for (n = 0; n < 1998; n += 3) memcpy(page + n, "\xE4\xBD\xA0", 4);
    l = words(page); all = 0; for (int i = 0; l && i < l->count; ++i) { all += strlen(l->lines[i].text); CHECK(strlen(l->lines[i].text) % 3 == 0 && !strchr(l->lines[i].text, '?')); } CHECK(l && all == n, "%zu %zu", all, n); lrc_free(l);
    /* Random damage must never crash; the sanitizers watch. */
    const char seed[] = "[ar:x]\r\nsatu dua\n\ntiga\xE4\xBD\xA0\r[Chorus]\nempat lima enam tujuh\n\n\ndelapan\n[by:";
    srand(9);
    for (int i = 0; i < 40000; ++i) {
        size_t m = (size_t)rand() % sizeof(seed); char *b = malloc(m + 1); memcpy(b, seed, m);
        for (int k = 0; k < 4 && m; ++k) b[(size_t)rand() % m] = (char)rand();
        l = lrc_words(b, m); if (l && (!l->plain || l->count < 1 || !*l->lines[0].text || !*l->lines[l->count - 1].text)) abort(); lrc_free(l); free(b);
    }
    for (int i = 0; i < 300; ++i) { size_t m = 300 + (size_t)rand() % 9000; char *b = malloc(m); for (size_t k = 0; k < m; ++k) b[k] = (char)(rand() % (i % 3 ? 256 : 128) | (i % 5 ? 0 : 0x80)); lrc_free(lrc_words(b, m)); free(b); }
    char *big = malloc(6000 * 3 + 1), *p = big; for (int i = 0; i < 6000; ++i) p += sprintf(p, "x\n%s", i % 2 ? "\n" : ""); l = words(big); CHECK(l && l->count > 4990 && l->count <= 5000, "%d", l ? l->count : -1); lrc_free(l); free(big);
}

static void test_text(void)
{
    char out[6];
    text_clean(out, sizeof(out), "  a\tb\xE4\xBD\xA0");
    CHECK(!strcmp(out, "a b"), "'%s'", out); /* never cuts a character in half */
    text_clean(out, sizeof(out), NULL);
    CHECK(!out[0]);
    char s[20];
    path_stem(s, sizeof(s), "/a.b/lagu");
    CHECK(!strcmp(s, "/a.b/lagu"));
    path_stem(s, sizeof(s), "/a/.x");
    CHECK(!strcmp(s, "/a/.x"));
    CHECK(library_is_audio("a.FLAC") && !library_is_audio("._a.flac") && library_is_audio("a.dsf") && library_is_audio("a.DFF") && !library_is_audio("a.dsd") && !library_is_audio("flac"));
}

static void put(const char *dir, const char *name, const char *text)
{
    char p[600];
    snprintf(p, sizeof(p), "%s/%s", dir, name);
    CHECK(!strncmp(text, "FAKE", 4) ? fake_song(p, text) : write_file(p, text, strlen(text)));
}

static void test_language(void)
{
    CHECK(text_system(0) == LANG_HANS && text_system(1) == LANG_HANT && text_system(2) == LANG_EN);
    for (int i = 3; i < 10; ++i) CHECK(text_system(i) == LANG_EN, "%d", i); /* languages that are not here yet */
    CHECK(text_system(100) == -1 && text_system(-1) == -1);
    for (int l = 0; l < LANG_COUNT; ++l) { /* no language misses a word */
        text_set((language)l);
        for (int i = 0; i < M_SEARCHING; ++i) CHECK(text(i) && text(i)[0], "%d %d", l, i);
    }
    text_set(LANG_ID);
}

/* Rimakata's own presets: each does something, and none is ever louder than the song. */
static void test_presets(int from, int to)
{
    eq_curve c;
    static int32_t out[48000 * 2];
    static const unsigned int rates[] = {44100, 48000, 96000, 192000};
    for (int p = from; p <= to; ++p) for (int k = 0; k < 4; ++k) {
        double low = 9, high = 0;
        CHECK(eq_preset(p, &c)); eq_set(&c); eq_rate(rates[k]);
        for (double hz = 25; hz < 19000; hz *= 1.19) { /* a tone of each height, after it settled */
            double most = 0; int n = (int)rates[k] / 5; n = n > 48000 ? 48000 : n;
            for (int i = 0; i < n; ++i) out[i * 2] = out[i * 2 + 1] = (int32_t)(sin(2 * M_PI * hz * i / rates[k]) * 1e9);
            eq_reset(); eq_run(out, (unsigned int)n); for (int i = n / 2; i < n; ++i) most = fmax(most, fabs((double)out[i * 2]) / 1e9);
            low = fmin(low, most); high = fmax(high, most);
        }
        CHECK(high < 1.012 && high > 0.7 && low < 0.8, "preset %d, %u Hz: %.3f sampai %.3f", p, rates[k], low, high);
    }
    eq_set(NULL);
}

static void test_equalizer(void)
{
    eq_curve c = {.preamp = -3, .count = 3, .bands = {{1000, 6, 0.7}, {100, 0, 0.7}, {40000, 6, 0.7}}};
    static int32_t in[48000 * 2], out[48000 * 2];
    double want[2] = {pow(10, 3 / 20.0), pow(10, -3 / 20.0)}; /* in the middle of the band, and far below it */
    for (int k = 0; k < 2; ++k) {
        double hz = k ? 20 : 1000, a = 0, b = 0;
        for (int i = 0; i < 48000; ++i) in[i * 2] = in[i * 2 + 1] = (int32_t)(sin(2 * M_PI * hz * i / 48000) * 500e6);
        memcpy(out, in, sizeof(in));
        eq_set(&c); eq_rate(48000);
        for (int i = 0; i < 48000; i += 480) eq_run(out + i * 2, 480);
        for (int i = 24000; i < 48000; ++i) a = fmax(a, fabs((double)in[i * 2])), b = fmax(b, fabs((double)out[i * 2 + 1]));
        CHECK(fabs(b / a - want[k]) < 0.02, "%g Hz: %g, seharusnya %g", hz, b / a, want[k]);
    }
    for (int i = 0; i < 96000; ++i) in[i] = i / 48 % 2 ? INT32_MAX : INT32_MIN; /* too loud never wraps round */
    memcpy(out, in, sizeof(in)); c.preamp = 12; eq_set(&c); eq_rate(48000); eq_run(out, 48000);
    int wrong = 0; for (int i = 4800; i < 96000; ++i) wrong += (in[i] > 0) != (out[i] > 0) && i / 48 % 2 == (i - 6) / 48 % 2;
    CHECK(!wrong, "%d", wrong);
    memcpy(out, in, sizeof(in)); eq_set(NULL); eq_rate(48000); eq_run(out, 48000);
    CHECK(!memcmp(in, out, sizeof(in)));
    c = (eq_curve){.count = 2, .bands = {{100, 0, 1}, {0, 5, 0}}}; eq_set(&c); eq_rate(44100); eq_run(out, 48000);
    CHECK(!memcmp(in, out, sizeof(in))); /* flat or senseless: untouched */
    CHECK(!eq_preset(0, &c) && !eq_preset(11, &c) && !eq_preset(-1, &c));
    /* Another curve in the middle of a song: no jump between two samples that the song doesn't have itself. */
    eq_set(NULL); eq_rate(48000); double step = 0, own = 2 * M_PI * 200 / 48000 * 1e9;
    for (int i = 0; i < 48000; ++i) out[i * 2] = out[i * 2 + 1] = (int32_t)(sin(2 * M_PI * 200 * i / 48000) * 1e9);
    for (int i = 0, p = 0; i < 48000; i += 480) { if (i % 4800 == 0) { if (p) eq_preset(p, &c); eq_set(p ? &c : NULL); p = (p + 3) % 11; } eq_run(out + i * 2, 480); }
    for (int i = 1; i < 48000; ++i) step = fmax(step, fabs((double)out[i * 2] - out[i * 2 - 2]));
    CHECK(step < own * 1.25, "loncatan %.0f, lagunya sendiri %.0f", step, own);
    eq_set(NULL);
}

/* How loud a tone comes out on both sides: left only (0), the same on both (1), or against each other (-1). */
static void crossed(int strength, unsigned int rate, double hz, double right, double *a, double *b)
{
    static int32_t s[96000 * 2];
    int n = 96000;
    for (int i = 0; i < n; ++i) {
        double v = sin(2 * M_PI * hz * i / rate) * 500e6;
        s[i * 2] = (int32_t)v, s[i * 2 + 1] = (int32_t)(v * right);
    }
    eq_set(NULL); eq_cross(strength); eq_rate(rate);
    for (int i = 0; i < n; i += 480) eq_run(s + i * 2, 480);
    *a = *b = 0;
    for (int i = n / 2; i < n; ++i) *a = fmax(*a, fabs((double)s[i * 2])), *b = fmax(*b, fabs((double)s[i * 2 + 1]));
    *a = 20 * log10(*a / 500e6 + 1e-9), *b = 20 * log10(*b / 500e6 + 1e-9);
}

static void test_cross(void)
{
    static const double level[] = {0, 9.5, 6, 4.5}; /* how much softer the low tones are on the other side */
    static const unsigned int rates[] = {44100, 96000, 192000};
    double a, b;
    for (int r = 0; r < 3; ++r) {
        for (int k = CROSS_LIGHT; k < CROSS_COUNT; ++k) {
            crossed(k, rates[r], 40, 0, &a, &b);
            CHECK(fabs(a - b - level[k]) < 0.5, "%d, %u Hz: rendah terpisah %.2f dB", k, rates[r], a - b);
            crossed(k, rates[r], 10000, 0, &a, &b);
            CHECK(a - b > 20 && a > -4.5 && a < -0.9, "%d, %u Hz: tinggi %.2f dan %.2f dB", k, rates[r], a, b);
            /* What is in the middle keeps its sound: singing doesn't become dull or loud. */
            double low = 9, high = -99;
            for (double hz = 30; hz < 18000; hz *= 1.5) {
                crossed(k, rates[r], hz, 1, &a, &b);
                CHECK(fabs(a - b) < 0.01, "%g dan %g", a, b);
                low = fmin(low, a), high = fmax(high, a);
            }
            CHECK(high < -0.95 && low > -3.5, "%d, %u Hz: tengah dari %.2f sampai %.2f dB", k, rates[r], low, high);
        }
    }
    /* Off, or a number that means nothing: not one bit is changed. */
    static int32_t in[4800 * 2], out[4800 * 2];
    for (int i = 0; i < 9600; ++i) in[i] = (int32_t)((uint32_t)i * 2654435761u);
    int none[] = {CROSS_OFF, -1, CROSS_COUNT, 99};
    for (int i = 0; i < 4; ++i) { memcpy(out, in, sizeof(in)); eq_cross(none[i]); eq_rate(44100); eq_run(out, 4800); CHECK(!memcmp(in, out, sizeof(in)), "%d", none[i]); }
    /* The loudest there is, on one side or against each other: it never wraps round. */
    for (int k = CROSS_LIGHT; k < CROSS_COUNT; ++k) {
        int wrong = 0;
        for (int i = 0; i < 9600; ++i) in[i] = i / 200 % 2 ? INT32_MAX : INT32_MIN;
        memcpy(out, in, sizeof(in)); eq_cross(k); eq_rate(44100); eq_run(out, 4800);
        for (int i = 200; i < 9600; ++i) if (i % 200 > 190) wrong += (in[i] > 0) != (out[i] > 0);
        CHECK(!wrong, "%d: %d", k, wrong);
    }
    /* Loud records as they are sold, pressed against the limit: nothing is cut off. */
    for (int k = CROSS_LIGHT; k < CROSS_COUNT; ++k) for (int kind = 0; kind < 2; ++kind) {
        static int32_t loud[48000 * 2]; double l = 0, r = 0; int cut = 0; srand(1); eq_set(NULL); eq_cross(k); eq_rate(48000);
        for (int i = 0; i < 48000; ++i) {
            double at = 2 * M_PI * i / 48000, v[2]; l += 0.3 * (2.0 * rand() / RAND_MAX - 1 - l), r += 0.3 * (2.0 * rand() / RAND_MAX - 1 - r);
            if (kind) v[0] = 1.3 * (sin(55 * at) + 0.7 * sin(330 * at)), v[1] = 1.3 * (sin(55 * at) + 0.7 * sin(415 * at)); else v[0] = 1.62 * (sin(60 * at) + l), v[1] = 1.62 * (sin(60 * at) + r);
            for (int c = 0; c < 2; ++c) loud[i * 2 + c] = v[c] >= 1 ? INT32_MAX : v[c] <= -1 ? INT32_MIN : (int32_t)(v[c] * INT32_MAX);
        }
        for (int i = 0; i < 48000; i += 480) eq_run(loud + i * 2, 480);
        for (int i = 0; i < 96000; ++i) cut += loud[i] == INT32_MAX || loud[i] == INT32_MIN;
        CHECK(!cut, "%d, macam %d: %d terpotong", k, kind, cut);
    }
    /* Another crossfeed leaves the curve alone: the bass goes on as if it had been like that from the start. */
    {
        static int32_t always[48000 * 2], later[48000 * 2]; eq_curve bass; double off = 0; eq_preset(4, &bass);
        for (int i = 0; i < 96000; ++i) always[i] = later[i] = (int32_t)(sin(2 * M_PI * 60 * (i / 2) / 48000) * 1e9);
        eq_set(&bass); eq_cross(CROSS_MEDIUM); eq_rate(48000); eq_reset(); for (int i = 0; i < 48000; i += 480) eq_run(always + i * 2, 480);
        eq_cross(CROSS_OFF); eq_rate(48000); eq_reset(); for (int i = 0; i < 48000; i += 480) { if (i == 24000) eq_cross(CROSS_MEDIUM); eq_run(later + i * 2, 480); }
        for (int i = 24500 * 2; i < 96000; ++i) off = fmax(off, fabs((double)always[i] - later[i])); CHECK(off < 1e6, "meleset %.4f", off / 1e9); eq_set(NULL); eq_cross(0);
    }
    /* Together with a curve, and switched on, off and over while the music plays: no click. */
    eq_curve c; double step = 0, own = 2 * M_PI * 200 / 48000 * 1e9;
    static int32_t s[48000 * 2];
    for (int i = 0; i < 48000; ++i) s[i * 2] = (int32_t)(sin(2 * M_PI * 200 * i / 48000) * 1e9), s[i * 2 + 1] = 0;
    eq_cross(0); eq_set(NULL); eq_rate(48000);
    for (int i = 0, k = 0; i < 48000; i += 480) { if (i % 4800 == 0) { eq_cross(k = (k + 3) % 4); if (i % 9600 == 0) eq_preset(2, &c), eq_set(k ? &c : NULL); } eq_run(s + i * 2, 480); }
    for (int i = 1; i < 48000; ++i) for (int k = 0; k < 2; ++k) step = fmax(step, fabs((double)s[i * 2 + k] - s[i * 2 - 2 + k]));
    CHECK(step < own * 1.25, "loncatan %.0f, lagunya sendiri %.0f", step, own);
    /* After a jump nothing of the old place is heard any more. */
    eq_set(NULL); eq_cross(CROSS_STRONG); eq_rate(48000);
    for (int i = 0; i < 9600; ++i) in[i] = 1 << 30;
    eq_run(in, 4800); eq_reset(); memset(out, 0, sizeof(out)); eq_run(out, 4800);
    int left_over = 0; for (int i = 0; i < 9600; ++i) left_over += out[i] != 0;
    CHECK(!left_over, "%d", left_over);
    eq_cross(CROSS_OFF); eq_set(NULL);
}

/* Everything a song gives, in odd portions. */
static int32_t *dsd_all(const char *path, bool narrow, int *frames, dsd_sound *s)
{
    *frames = 0;
    if (!dsd_open(path, narrow, s)) return NULL;
    int room = 1 << 17, n; int32_t *out = malloc((size_t)room * 8);
    static const int parts[] = {512, 1, 333, 2, 1024};
    for (int i = 0; *frames + 1024 <= room && (n = dsd_read(out + *frames * 2, parts[i % 5])) > 0; ++i) *frames += n;
    return out;
}

/* The filter, measured from outside: one bit is turned over at a time, and what changes in the sound is its answer. From all the answers
 * together follows how loud any frequency comes through, also those far above hearing that must not fold down into the music. */
static void dsd_filter(const char *path, int rate, bool narrow)
{
    int step = rate / (rate % 44100 ? 48000 : 44100) / (narrow ? 1 : 4), gap = 200, n[2];
    size_t bytes = (size_t)(step * gap * (step + 2)) / 8;
    uint8_t *b[2] = {fake_bits(bytes, rate, 0, 0), fake_bits(bytes, rate, 0, 0)}; dsd_sound s; int32_t *out[2];
    CHECK(fake_dsf(path, rate, 2, b, bytes, true, NULL)); out[0] = dsd_all(path, narrow, &n[0], &s);
    int *turned = malloc(sizeof(int) * (size_t)step);
    for (int k = 0; k < step; ++k) {
        int at = (gap * (k + 1)) * step + k; turned[k] = b[0][at / 8] >> (7 - at % 8) & 1 ? -1 : 1; b[0][at / 8] ^= (uint8_t)(0x80 >> at % 8);
    }
    CHECK(fake_dsf(path, rate, 2, b, bytes, true, NULL)); out[1] = dsd_all(path, narrow, &n[1], &s);
    CHECK(out[0] && out[1] && n[0] == n[1] && n[0] == (int)bytes * 8 / step, "%d Hz: %d %d", rate, n[0], n[1]);
    if (out[0] && out[1] && n[0] == n[1]) {
        int half = gap / 2, most = 0, other = 0; double *h = calloc((size_t)(gap * step), sizeof(double)); /* h[t]: what a bit adds to the frame t - half * step bits after it */
        for (int k = 0; k < step; ++k)
            for (int i = 0; i < gap; ++i) {
                int frame = gap * (k + 1) - half + i, t = frame * step - (gap * (k + 1) * step + k) + half * step;
                if (t >= 0 && t < gap * step) h[t] = ((double)out[1][frame * 2] - out[0][frame * 2]) * turned[k] / 2 / 2147483648.0;
            }
        for (int i = 0; i < n[0]; ++i) other += out[0][i * 2 + 1] != out[1][i * 2 + 1], most = abs(out[0][i * 2]) > most && i > 100 && i < n[0] - 100 ? abs(out[0][i * 2]) : most;
        CHECK(!other && most < 3000, "%d Hz: kanan berubah %d, senyap %d", rate, other, most); /* silence stays below -117 dB */
        for (int m = 0; m <= step / 2; m += m < 9 ? 1 : 5) {
            static const double near_to[] = {0, 1000, 10000, 15000, 19500, 22000};
            for (int k = 0; k < (narrow ? 10 : 12); ++k) {
                double hz = (double)rate / step * m + near_to[k / 2] * (k % 2 ? -1 : 1), re = 0, im = 0;
                if (hz < 0 || (k == 1)) continue;
                double w = 2 * M_PI * hz / rate, c = cos(w * (-half * step - 0.5)), d = sin(w * (-half * step - 0.5)), cw = cos(w), sw = sin(w), next; /* a frame lies between two bits */
                for (int t = 0; t < gap * step; ++t) { re += h[t] * c; im += h[t] * d; next = c * cw - d * sw; d = c * sw + d * cw; c = next; }
                if (!m) CHECK(fabs(20 * log10(fabs(re))) < 0.02 && re > 0 && fabs(im) < 1e-5, "%d Hz: %g Hz lewat %.4f dB, geser %g", rate, hz, 20 * log10(fabs(re)), im);
                else CHECK(hypot(re, im) < 2e-6, "%d Hz: %g Hz melipat dengan %.1f dB", rate, hz, 20 * log10(hypot(re, im)));
            }
        }
        free(h);
    }
    for (int i = 0; i < 2; ++i) free(b[i]), free(out[i]);
    free(turned);
}

/* How loud one tone is in the sound. */
static double tone(const int32_t *s, int n, double hz, int rate)
{
    double re = 0, im = 0, all = 0;
    for (int i = 0; i < n; ++i) { double w = 0.5 - 0.5 * cos(2 * M_PI * i / n), v = s[i * 2] / 2147483648.0 * w; re += v * cos(2 * M_PI * hz * i / rate); im += v * sin(2 * M_PI * hz * i / rate); all += w; }
    return 2 * hypot(re, im) / all;
}

/* A file of the test itself: without waiting until it is really on the disk, unlike write_file. */
static bool scribble(const char *path, const void *data, size_t n) { FILE *f = fopen(path, "wb"); bool ok = f && fwrite(data, 1, n, f) == n; return f && !fclose(f) && ok; }
static void test_dsd(const char *root)
{
    char p[300], q[300];
    snprintf(p, sizeof(p), "%s/satu.dsf", root); snprintf(q, sizeof(q), "%s/dua.dff", root);
    static const int rates[] = {2822400, 5644800, 11289600, 3072000};
    for (int i = 0; i < 4; ++i) dsd_filter(p, rates[i], false);
    dsd_filter(p, 2822400, true); dsd_filter(p, 6144000, true);
    /* The same sound in every kind of file gives the same frames, and left stays left. */
    int k_; int32_t few_[20]; int rate = 2822400, n[4]; size_t bytes = 40001; dsd_sound s; track_info t;
    uint8_t *b[6]; for (int i = 0; i < 6; ++i) b[i] = fake_bits(bytes, rate, 1000 * (i + 1), i == 1 ? 0.25 : 0.5);
    int32_t *a[4];
    CHECK(fake_dsf(p, rate, 2, b, bytes, true, "Bit Tunggal")); a[0] = dsd_all(p, false, &n[0], &s);
    CHECK(a[0] && s.rate == 176400 && s.channels == 2 && s.duration_ms == 113 && n[0] == 20000, "%d Hz, %d kanal, %d ms, %d", s.rate, s.channels, s.duration_ms, n[0]);
    if (a[0]) {
        double loud[4] = {tone(a[0] + 2000, 17640, 1000, 176400), tone(a[0] + 2000, 17640, 2000, 176400), tone(a[0] + 2001, 17640, 1000, 176400), tone(a[0] + 2001, 17640, 2000, 176400)};
        CHECK(fabs(loud[0] - 0.5) < 0.002 && fabs(loud[3] - 0.25) < 0.002 && loud[1] < 1e-4 && loud[2] < 1e-4, "%g %g %g %g", loud[0], loud[1], loud[2], loud[3]);
        double hiss = 0; for (int hz = 3000; hz < 20000; hz += 500) hiss = fmax(hiss, tone(a[0] + 2000, 17640, hz, 176400)); CHECK(hiss < 3e-4, "desis %.1f dB", 20 * log10(hiss));
    }
    CHECK(tags_read(p, &t) && !strcmp(t.title, "Bit Tunggal") && !strcmp(t.artist, "Senja Utara") && !strcmp(t.codec, "DSD64") && t.rate == rate && t.bits == 1 && t.channels == 2 && t.kbit == 5645 && t.lossless && t.duration_ms == 113, "%s %s %d %d %d", t.title, t.codec, t.rate, t.kbit, t.duration_ms);
    CHECK(fake_dsf(p, rate, 2, b, bytes, false, NULL)); a[1] = dsd_all(p, false, &n[1], &s);
    CHECK(fake_dff(q, rate, 2, b, bytes, "DSD ", "Bit Lain")); a[2] = dsd_all(q, false, &n[2], &s);
    CHECK(tags_read(q, &t) && !strcmp(t.title, "Bit Lain") && !strcmp(t.codec, "DSD64") && t.duration_ms == 113 && t.kbit == 5645, "%s %s", t.title, t.codec);
    CHECK(fake_dff(q, rate, 6, b, bytes, "DSD ", NULL)); a[3] = dsd_all(q, false, &n[3], &s); CHECK(s.channels == 6);
    for (int i = 1; i < 4; ++i) CHECK(a[i] && n[i] == n[0] && !memcmp(a[i], a[0], (size_t)n[0] * 8), "macam %d: %d frame", i, n[i]);
    /* A jump lands on the frame, forwards and back, and beyond the end there is only the end. */
    int narrow; int32_t *low = dsd_all(q, true, &narrow, &s); CHECK(low && narrow == 5000 && s.rate == 44100 && s.duration_ms == 113, "%d frame, %d Hz", narrow, s.rate);
    if (low) { double loud[2] = {tone(low + 500, 4410, 1000, 44100), tone(low + 501, 4410, 2000, 44100)}; CHECK(fabs(loud[0] - 0.5) < 0.002 && fabs(loud[1] - 0.25) < 0.002, "%g %g", loud[0], loud[1]); }
    static const int to[] = {50, 0, 110, 1, 37, 20};
    for (int k = 0; k < 2; ++k) {
        const int32_t *all = k ? low : a[0];
        CHECK(dsd_open(q, k, &s) && dsd_is_open());
        for (int i = 0; i < 6 && all; ++i) { int32_t got[200]; int at = to[i] * (k ? 441 : 1764) / 10; dsd_seek(to[i]); int m = dsd_read(got, 100); CHECK(m == 100 && !memcmp(got, all + at * 2, 800), "%d: %d ms", k, to[i]); }
    }
    free(low);
    int32_t few[20]; dsd_seek(5000); CHECK(dsd_read(few, 10) == -1); dsd_seek(-5); CHECK(dsd_read(few, 10) == 10); dsd_close(); CHECK(!dsd_is_open() && dsd_read(few, 10) == -1); dsd_close();
    /* A record cut into songs in the middle of the music: joined again there is nothing to be heard of the cut, not one number differs. */
    for (int kind = 0; kind < 8; ++kind) {
        int hz = kind & 1 ? 11289600 : 2822400, step = hz / 2822400, one_n, two_n, all_n; bool thin = kind & 2; size_t total = 40000u * (size_t)step, cut = 18520u * (size_t)step;
        uint8_t *whole[2] = {fake_bits(total, hz, 100, 0.5), fake_bits(total, hz, 150, 0.5)}, *rest[2] = {whole[0] + cut, whole[1] + cut};
        bool (*make)(const char *, int, int, uint8_t *const *, size_t, const char *, const char *) = fake_dff;
        CHECK(make(q, hz, 2, whole, total, "DSD ", NULL)); int32_t *full = dsd_all(q, thin, &all_n, &s);
        CHECK(kind & 4 ? fake_dsf(p, hz, 2, whole, cut, true, NULL) : make(p, hz, 2, whole, cut, "DSD ", NULL)); CHECK(make(q, hz, 2, rest, total - cut, "DSD ", NULL));
        CHECK(dsd_open(p, thin, &s)); dsd_follow(q); int32_t *join = calloc((size_t)all_n + 5000, 8); for (one_n = 0; (k_ = dsd_read(join + one_n * 2, 1000)) > 0;) one_n += k_;
        CHECK(dsd_open(q, thin, &s)); for (two_n = one_n; (k_ = dsd_read(join + two_n * 2, 1000)) > 0;) two_n += k_;
        int wrong = 0; for (int i = 0; i < all_n * 2; ++i) wrong += join[i] != full[i]; CHECK(two_n == all_n && !wrong, "macam %d: %d dan %d dari %d frame, %d beda", kind, one_n, two_n, all_n, wrong);
        /* Only the song that was told, only once, and only after the very end. */
        CHECK(dsd_open(q, thin, &s) && dsd_read(few_, 10) == 10); int32_t alone = few_[0]; CHECK(alone != join[one_n * 2]);
        CHECK(dsd_open(p, thin, &s)); dsd_follow(q); dsd_read(few_, 10); CHECK(dsd_open(q, thin, &s) && dsd_read(few_, 10) == 10 && few_[0] == alone);
        dsd_follow(NULL); dsd_follow("/tidak/ada"); dsd_follow(root); dsd_close(); dsd_follow(p); free(full); free(join); free(whole[0]); free(whole[1]);
    }
    /* One channel is heard on both sides. */
    CHECK(fake_dsf(p, rate, 1, b, bytes, true, NULL)); int k; int32_t *one = dsd_all(p, false, &k, &s); int apart = 0; for (int i = 0; one && a[0] && i < k; ++i) apart += one[i * 2] != one[i * 2 + 1] || one[i * 2] != a[0][i * 2]; CHECK(one && k == n[0] && !apart, "%d", apart); free(one);
    /* DST is known but can't be played; other rates neither. */
    CHECK(fake_dff(q, rate, 2, b, bytes, "DST ", "Rapat")); CHECK(!dsd_open(q, false, &s) && tags_read(q, &t) && !strcmp(t.title, "Rapat") && !strcmp(t.codec, "DST"), "%s", t.codec);
    static const int odd[] = {0, 1, 44100, 1411200, 2822401, 45158400, -2822400};
    for (size_t i = 0; i < ARRAY_LEN(odd); ++i) { CHECK(fake_dsf(p, odd[i], 2, b, bytes, true, NULL)); CHECK(!dsd_open(p, i & 1, &s), "%d", odd[i]); }
    CHECK(!dsd_open("/tidak/ada.dsf", false, &s) && !dsd_open(root, false, &s) && !dsd_is_open());
    /* Broken off in the middle: what is there is played. Damaged anywhere: never a crash, and never without an end. */
    CHECK(fake_dsf(p, rate, 2, b, bytes, true, "Rusak")); size_t size; char *good = read_file(p, 1 << 20, &size);
    CHECK(good && scribble(p, good, 92 + 8192 * 2 + 100)); int32_t *part = dsd_all(p, false, &k, &s); CHECK(part && k == 4096 && s.duration_ms == 23, "%d frame, %d ms", k, s.duration_ms); free(part);
    for (size_t cut = 0; cut < 100; ++cut) { scribble(p, good, cut); CHECK(!dsd_open(p, false, &s), "%d", (int)cut); tags_read(p, &t); }
    /* The card is pulled while it plays: over, not minutes of silence. Back in, a jump plays on. */
    CHECK(scribble(p, good, size) && dsd_open(p, false, &s) && dsd_read(few, 10) == 10); CHECK(truncate(p, 92 + 8192) == 0); int heard = 0; for (int i = 0; i < 9999 && (k = dsd_read(few, 10)) > 0; ++i) heard += k;
    CHECK(heard < 2100 && k == -1 && dsd_read(few, 10) == -1, "%d", heard); dsd_seek(2); CHECK(dsd_read(few, 10) == 10 && a[0] && !memcmp(few, a[0] + 352 * 2, 80));
    CHECK(fake_dff(q, rate, 2, b, 3000, "DSD ", "Rusak")); size_t size2; char *good2 = read_file(q, 1 << 20, &size2);
    srand(7);
    for (int i = 0; i < 1500; ++i) {
        size_t all = i & 1 ? size2 : 92 + 8192, head = i & 1 ? 150 : 92; char *bad = malloc(all); memcpy(bad, i & 1 ? good2 : good, all);
        for (int c = 1 + rand() % 3; c--;) bad[rand() % (int)head] = (char)(rand() % 4 ? rand() : rand() % 2 ? 0xFF : 0);
        scribble(i & 1 ? q : p, bad, all); free(bad); tags_read(i & 1 ? q : p, &t);
        int times = i & 2 ? 1 : 4; part = dsd_all(i & 1 ? q : p, i & 2, &k, &s);
        CHECK(k <= 40000 && (!part || ((s.rate == times * 44100 || s.rate == times * 48000) && s.channels > 0 && s.duration_ms >= 0)), "%d: %d frame", i, k); free(part);
    }
    dsd_close(); free(good); free(good2); for (int i = 0; i < 6; ++i) free(b[i]); for (int i = 0; i < 4; ++i) free(a[i]);
}

static bool holds(const char *path, const char *what)
{
    char *data = read_file(path, 100000, NULL);
    bool ok = data && strstr(data, what);
    free(data);
    return ok;
}

/* The databases of the Disc's own player, as far as their shape is known. */
static void test_stock(const char *root)
{
    char d[300], m[300], cmd[1200], a[400], b[400], c[500], s[2000];
    snprintf(d, sizeof(d), "%s/disc", root), make_dirs(d);
    snprintf(m, sizeof(m), "%s/m", root);
    snprintf(a, sizeof(a), "%s/sysconfig.db", d);
    snprintf(b, sizeof(b), "%s/song.db", d);
    snprintf(cmd, sizeof(cmd), "python3 -I tests/make_stock.py '%s' '%s'", d, m);
    CHECK(system(cmd) == 0);
    CHECK(stock_load(a) && stock_number("EQ_TYPE", -1) == 11 && stock_number("BALANCE_VOL", 0) == 0x104);
    CHECK(stock_number("TIDAK_ADA", 7) == 7 && stock_number("WIFI_NAME", 5) == 5 && stock_number("TYPE", 9) == 9);
    stock_describe(s, sizeof(s));
    CHECK(strstr(s, "EQ_TYPE=11") && !strstr(s, "rahasia") && !strstr(s, "WIFI"), "%s", s);
    stock_describe(s, 10);
    CHECK(strlen(s) < 10);
    static eq_curve all[21];
    stock_curves("/tidak/ada", all); for (int i = 0; i < 21; ++i) CHECK(!all[i].count);
    stock_curves(b, all); eq_curve e = all[11];
    CHECK(e.preamp == -3 && e.count == 10 && e.bands[5].hz == 1000 && e.bands[5].gain == 6 && fabs(e.bands[5].q - 0.7) < 1e-9);
    e = all[12]; CHECK(!all[1].count && !all[13].count && !all[20].count);
    CHECK(e.count == 1 && e.preamp == 0 && e.bands[0].gain <= 24 && e.bands[0].q >= 0.1); /* damaged: what is left of it is harmless */
    snprintf(c, sizeof(c), "%s/dari", d);
    stock_export(b, c);
    snprintf(cmd, sizeof(cmd), "%s/Disukai.m3u8", c); CHECK(holds(cmd, "Senja/02 Lantai Dua.flac\n"));
    snprintf(cmd, sizeof(cmd), "%s/Perjalanan.m3u8", c); CHECK(holds(cmd, "Teduh/01 Pasang.flac\n") && holds(cmd, "02 Debu"));
    snprintf(cmd, sizeof(cmd), "%s/jahat.m3u8", d); CHECK(!file_exists(cmd)); /* a name can't lead out of the folder */
    snprintf(cmd, sizeof(cmd), "python3 -I -c \"import sqlite3; d = sqlite3.connect('%s'); d.execute('DELETE FROM PLAYLIST_INFO WHERE ID = 1'); d.commit()\"", b);
    CHECK(system(cmd) == 0);
    stock_export(b, c);
    snprintf(cmd, sizeof(cmd), "%s/Perjalanan.m3u8", c); CHECK(!file_exists(cmd));
    write_file(a, "rusak", 5); write_file(b, "rusak", 5);
    CHECK(!stock_load(a) && stock_number("EQ_TYPE", 3) == 3); stock_curves(b, all); CHECK(!all[11].count);
    CHECK(!stock_load("/tidak/ada") && !stock_load(""));
    stock_export(b, c);
    stock_export("/tidak/ada", c);
}

static void test_queue(void)
{
    int t[6] = {10, 11, 12, 13, 14, 15};
    queue_clear();
    queue_set_repeat(REPEAT_OFF);
    CHECK(queue_step(1, false) == -1 && queue_current() == -1 && queue_peek(1) == -1 && !queue_jump(0) && !queue_set(t, 0, 0));
    CHECK(queue_insert(5) && queue_current() == 5 && queue_step(1, true) == -1);
    CHECK(queue_set(t, 6, 4) && queue_current() == 14 && queue_step(1, true) == 15 && queue_step(1, true) == -1 && queue_current() == 15);
    CHECK(queue_step(1, false) == 10 && queue_step(-1, false) == 15); /* by hand it goes round */
    queue_set_repeat(REPEAT_ALL); CHECK(queue_step(1, true) == 10);
    queue_set_repeat(REPEAT_ONE); CHECK(queue_step(1, true) == 10 && queue_step(1, false) == 11);
    queue_set_repeat(REPEAT_OFF);
    CHECK(queue_insert(99) && queue_peek(1) == 99 && queue_count() == 7);
    for (int round = 0; round < 50; ++round) { /* shuffled: the current song goes on, every song comes once, and back in order after */
        CHECK(queue_set(t, 6, round % 6));
        queue_set_shuffle(true);
        CHECK(queue_current() == 10 + round % 6);
        int seen = 1 << (queue_current() - 10);
        while (queue_step(1, true) >= 0) { CHECK(!(seen & 1 << (queue_current() - 10))); seen |= 1 << (queue_current() - 10); }
        CHECK(seen == 63);
        int now = queue_current();
        queue_set_shuffle(false);
        CHECK(queue_current() == now && queue_at() == now - 10 && queue_track(0) == 10 && queue_track(5) == 15);
    }
    /* What comes next is told without going there. */
    queue_set(t, 6, 4); CHECK(queue_next() == 15 && queue_current() == 14); queue_step(1, true); CHECK(queue_next() == -1); queue_set_repeat(REPEAT_ALL); CHECK(queue_next() == 10); queue_set_repeat(REPEAT_ONE); CHECK(queue_next() == 15); queue_set_repeat(REPEAT_OFF);
    CHECK(queue_append(77) && queue_next() == 77 && queue_count() == 7 && queue_step(1, true) == 77 && queue_next() == -1);
    queue_set_shuffle(true); CHECK(queue_append(78)); queue_set_shuffle(false); CHECK(queue_track(6) == 77 && queue_track(7) == 78 && queue_current() == 77);
    queue_clear(); CHECK(queue_next() == -1 && queue_append(5) && queue_current() == 5 && queue_next() == -1); queue_clear();
    int fresh[16]; for (int i = 0; i < 16; ++i) fresh[i] = i % 2 ? -1 : i / 2; /* half of the songs left the card */
    queue_set(t, 6, 2); CHECK(queue_renumber(fresh, 16) == 6 && queue_count() == 3 && queue_current() == 6);
    queue_set(t, 6, 5); CHECK(queue_renumber(fresh, 16) == -1);
    if (queue_count()) CHECK(queue_at() < queue_count() && queue_current() >= 0);
    queue_set(t, 6, 0); CHECK(queue_renumber(fresh, 0) == -1 && queue_count() == 0 && queue_current() == -1);
    /* Two of them left the card, then others were added: each has a place of its own. Only the added ones that didn't play yet can be dropped. */
    int some[200]; for (int i = 0; i < 200; ++i) some[i] = i < 10 ? -1 : i == 10 ? 0 : i < 13 ? -1 : i < 16 ? i - 12 : i;
    queue_set(t, 6, 5); CHECK(queue_renumber(some, 200) == 3 && queue_count() == 4 && queue_append(100) && queue_append(101) && queue_append(102) && !queue_added());
    queue_set_shuffle(true); queue_set_shuffle(false); CHECK(queue_current() == 3 && queue_at() == 3 && queue_track(0) == 0 && queue_track(4) == 100 && queue_track(6) == 102, "%d di %d", queue_current(), queue_at());
    CHECK(queue_step(1, true) == 100 && queue_added()); for (int i = 0; i < 200; ++i) some[i] = i; CHECK(queue_renumber(some, 200) == 100 && queue_added()); CHECK(queue_insert(50)); queue_drop_added(); CHECK(queue_count() == 6 && queue_current() == 100 && queue_next() == 50 && queue_step(1, true) == 50 && !queue_added() && queue_next() == -1);
    queue_drop_added(); CHECK(queue_count() == 6 && queue_at() == 5); queue_clear(); queue_drop_added(); CHECK(queue_count() == 0 && !queue_added() && queue_current() == -1);
    queue_clear();
}

/* The queue as somebody arranged it by hand. */
static const char *in_a_row(void) { static char s[2][400]; static int k; k = !k; size_t n = 0; s[k][0] = 0; for (int i = 0; i < queue_count(); ++i) n += (size_t)snprintf(s[k] + n, 400 - n, i == queue_at() ? "[%d]" : " %d ", queue_track(i)); return s[k]; }
static void test_arranged(void)
{
    int t[6] = {10, 11, 12, 13, 14, 15}; queue_item gone; queue_set_shuffle(false); queue_set_repeat(REPEAT_OFF);
    CHECK(queue_set(t, 6, 2) && !queue_arranged()); unsigned int was = queue_changes();
    CHECK(!queue_move(2, 2) && !queue_move(-1, 2) && !queue_move(2, 6) && !queue_arranged() && queue_changes() == was); /* nothing happened */
    CHECK(queue_move(5, 3) && !strcmp(in_a_row(), " 10  11 [12] 15  13  14 ") && queue_next() == 15 && queue_arranged() && queue_changes() != was, "%s", in_a_row());
    CHECK(queue_move(0, 5) && !strcmp(in_a_row(), " 11 [12] 15  13  14  10 "), "%s", in_a_row()); /* past the song that plays: that stays the one */
    CHECK(queue_move(4, 0) && !strcmp(in_a_row(), " 14  11 [12] 15  13  10 "), "%s", in_a_row());
    CHECK(queue_move(2, 4) && !strcmp(in_a_row(), " 14  11  15  13 [12] 10 ") && queue_next() == 10, "%s", in_a_row()); /* and that one itself */
    queue_set_shuffle(true); CHECK(queue_current() == 12); queue_set_shuffle(false); CHECK(!strcmp(in_a_row(), " 14  11  15  13 [12] 10 "), "%s", in_a_row()); /* this order is its order now */
    /* Out, and back. */
    CHECK(!queue_remove(4, &gone) && !queue_remove(6, &gone) && !queue_remove(-1, &gone)); /* what is heard stays */
    CHECK(queue_remove(1, &gone) && gone.track == 11 && !strcmp(in_a_row(), " 14  15  13 [12] 10 "), "%s", in_a_row()); CHECK(queue_put_back(1, gone) && !strcmp(in_a_row(), " 14  11  15  13 [12] 10 "), "%s", in_a_row());
    CHECK(queue_remove(5, &gone) && queue_next() == -1 && queue_put_back(5, gone) && queue_next() == 10 && !queue_put_back(9, gone) && !queue_put_back(-1, gone));
    queue_set_shuffle(true); queue_set_shuffle(false); CHECK(!strcmp(in_a_row(), " 14  11  15  13 [12] 10 "), "%s", in_a_row());
    /* Shuffled, only the way they are played changes: without shuffle all is as it was, but for what was taken out. */
    queue_set(t, 6, 0); queue_set_shuffle(true); CHECK(queue_move(5, 1) && queue_remove(3, &gone)); int out = gone.track; queue_set_shuffle(false); int last = 0; for (int i = 0; i < queue_count(); ++i) { CHECK(queue_track(i) > last && queue_track(i) != out); last = queue_track(i); } CHECK(queue_count() == 5 && queue_arranged());
    queue_set_shuffle(true); CHECK(queue_remove(2, &gone) && queue_insert(99) && queue_put_back(2, gone)); { bool twice[20] = {0}; for (int i = 0; i < queue_count(); ++i) { int h = queue_get(i).home; CHECK(h >= 0 && h < 20 && !twice[h], "%d", h); twice[h] = true; } } queue_set_shuffle(false);
    /* Songs that came by themselves are somebody's choice once they were moved. */
    queue_set(t, 2, 0); queue_append(70); queue_append(71); queue_move(3, 1); queue_drop_added(); CHECK(!strcmp(in_a_row(), "[10] 71  11 "), "%s", in_a_row());
    /* As it was, after the app was closed. */
    queue_set(t, 6, 0); queue_move(5, 1); queue_jump(2); queue_item kept[6]; for (int i = 0; i < 6; ++i) kept[i] = queue_get(i); int home = queue_home(); queue_clear(); CHECK(!queue_arranged());
    CHECK(queue_restore(kept, 6, home) && !strcmp(in_a_row(), " 10  15 [11] 12  13  14 ") && queue_arranged(), "%s", in_a_row()); CHECK(!queue_restore(kept, 0, 0) && !queue_restore(kept, 6, 77) && queue_count() == 6);
    queue_set(t, 6, 0); CHECK(!queue_arranged() && queue_insert(5) && queue_arranged()); queue_set(t, 1, 0); CHECK(!queue_move(0, 1) && !queue_remove(0, &gone)); queue_clear(); CHECK(!queue_move(0, 0) && !queue_remove(0, &gone) && queue_get(0).track == -1);
    /* A whole album after this song: in its own order, before what was next, with shuffle as well as without. */
    { int more[3] = {50, 51, 52}; queue_set(t, 6, 2); CHECK(queue_insert_all(more, 3) && queue_arranged() && !strcmp(in_a_row(), " 10  11 [12] 50  51  52  13  14  15 "), "%s", in_a_row()); CHECK(!queue_insert_all(more, 0) && queue_count() == 9); CHECK(queue_insert_all(t, 1) && queue_peek(1) == 10 && queue_peek(2) == 50);
      queue_set(t, 6, 2); queue_set_shuffle(true); int now = queue_current(); CHECK(queue_insert_all(more, 3) && queue_current() == now && queue_peek(1) == 50 && queue_peek(2) == 51 && queue_peek(3) == 52); bool twice[20] = {0}; for (int i = 0; i < queue_count(); ++i) { int h = queue_get(i).home; CHECK(h >= 0 && h < 9 && !twice[h], "%d", h); twice[h] = true; }
      queue_set_shuffle(false); CHECK(!strcmp(in_a_row(), " 10  11 [12] 50  51  52  13  14  15 "), "%s", in_a_row()); queue_clear(); CHECK(queue_insert_all(more, 3) && queue_current() == 50 && queue_next() == 51); }
    /* Any number of these in any order: none is lost, none comes twice, and the song that is heard stays the same. */
    srand(18); for (int round = 0; round < 300; ++round) {
        int n = 2 + rand() % 29, all[30]; for (int i = 0; i < n; ++i) all[i] = i; queue_set(all, n, rand() % n); int now = queue_current();
        for (int step = 0; step < 20; ++step) switch (rand() % 4) { case 0: queue_move(rand() % n, rand() % n); break; case 1: { int p = rand() % n; if (queue_remove(p, &gone)) queue_put_back(p, gone); break; } case 2: queue_set_shuffle(rand() % 2); break; default: { queue_item list[30]; for (int i = 0; i < n; ++i) list[i] = queue_get(i); int h = queue_home(); CHECK(queue_restore(list, n, h)); } }
        unsigned int seen = 0; for (int i = 0; i < queue_count(); ++i) seen |= 1u << queue_track(i); CHECK(queue_count() == n && seen == (1u << n) - 1 && queue_current() == now, "putaran %d", round); queue_set_shuffle(false);
    }
    queue_clear();
}

/* The same on the internal memory: what a song is called there doesn't say which one it is. */
static void test_queue_file(const char *root)
{
    char p[600]; snprintf(p, sizeof(p), "%s/antrean", root); track songs[4] = {{.path = "/m/a.flac"}, {.path = "/m/b.flac"}, {.path = "/m/c.flac"}, {.path = "/m/d.flac"}}; library l = {.tracks = songs, .track_count = 4}; int t[4] = {0, 1, 2, 3};
    queue_set(t, 4, 1); queue_move(3, 0); queue_append(2); int home = queue_home(); CHECK(queue_write(p, &l)); char *s = read_file(p, 9999, NULL); CHECK(s && !strstr(s, "flac") && !strstr(s, "/m")); free(s); char was[400]; snprintf(was, sizeof(was), "%s", in_a_row());
    queue_clear(); CHECK(queue_read(p, &l, home) && !strcmp(in_a_row(), was) && queue_get(4).added && !queue_get(0).added, "%s bukan %s", in_a_row(), was);
    /* A song that left the card is left out; when it is the one that was heard, somebody else has to say what plays. */
    track fewer[3] = {songs[0], songs[1], songs[3]}; library m = {.tracks = fewer, .track_count = 3}; queue_clear(); CHECK(queue_read(p, &m, home) && queue_count() == 3 && queue_current() == 1); library none = {0}; queue_clear(); CHECK(!queue_read(p, &none, home) && !queue_read(p, NULL, home) && !queue_read("/tidak/ada", &l, home) && !queue_count());
    srand(4); for (int i = 0; i < 300; ++i) { char junk[200]; int n = rand() % 200; for (int k = 0; k < n; ++k) junk[k] = "0123456789abcdef -\n"[rand() % 19]; write_file(p, junk, (size_t)n); queue_clear(); if (queue_read(p, &l, 0)) CHECK(queue_current() >= 0 && queue_current() < 4); }
    CHECK(!queue_write("/tidak/ada", &l)); queue_clear(); unlink(p);
}

static track named(char *title, char *artist, char *album) { return (track){.path = "", .title = title, .artist = artist, .album = album, .album_artist = "", .genre = ""}; }
/* The songs found, as their numbers in a row; "-" for none. */
static const char *found(const library *lib, const char *what)
{
    static char s[4][200]; static int k; k = (k + 1) % 4; int n, *t = search_songs(lib, what, &n, NULL); strcpy(s[k], n ? "" : "-");
    CHECK((n > 0) == (t != NULL)); for (int i = 0; i < n && i < 40; ++i) sprintf(s[k] + strlen(s[k]), "%s%d", i ? " " : "", t[i]); free(t); return s[k];
}
#define FOUND(what, want) do { const char *f = found(&lib, what); CHECK(!strcmp(f, want), "%s: %s, seharusnya %s", what, f, want); } while (0)
#define NAMED(what, want) do { int n; const char *name = "?"; free(search_songs(&lib, what, &n, &name)); if (!name) name = "-"; CHECK(!strcmp(name, want), "%s: %s, seharusnya %s", what, name, want); } while (0)
#define LOOKS(lib, what) do { for (looks = 1; !search_closer(lib, what, &n, &by) && looks < 100000; ++looks) ; } while (0)
/* Fingers are wider than keys. When nothing fits as it was typed, the closest names are found; when something does, it is as before. */
static void test_search_forgives(void)
{
    track t[] = {named("Senja Utara", "Garis Pantai", "Lantai Dua"), named("Semua Reda", "Kahitna", "Cerita"), named("Kota Selepas Hujan", "Sheila On 7", "Kisah Klasik"), named("Dan", "Sheila On 7", "Kisah Klasik"),
                 named("Hopp\u00edpolla", "Sigur R\u00f3s", "Takk"), named("Lagu nomor 2001", "Tanpa", ""), named("Beautiful Day", "Beyonc\u00e9", "Terbaik"), named("\u5468\u6770\u4f26", "\u5468", "\u53f6"),
                 named("Beastiful Boy", "Raisa", "Kumpulan")}; t[8].album_artist = "Banyak Artis";
    library lib = {.track_count = (int)ARRAY_LEN(t), .tracks = t}; search_forget();
    /* As it is: what fits exactly stays alone, and in the order it had. */
    FOUND("senja", "0"); FOUND("semua", "1"); FOUND("sen", "0"); FOUND("se", "1 0 2"); FOUND("kisah", "3 2");
    FOUND("semja", "0 1"); /* a key beside it: m for n, or j for u */ FOUND("snja", "0"); FOUND("sennja", "0"); FOUND("sneja", "0"); FOUND("aenja", "0"); FOUND("wenja", "0"); FOUND("semj", "0 1"); /* not typed to its end */
    FOUND("utata", "0"); FOUND("semja utsra", "0"); FOUND("semja zzzz", "-"); FOUND("hujsn", "2"); FOUND("kotaselepad", "2"); /* without its spaces */ FOUND("sheilaom7", "3 2"); FOUND("sheols", "-"); FOUND("sheola", "3 2"); FOUND("HUJSN", "2");
    /* A short word has no room for mistakes: only a key beside it, or two letters that changed places. One or two letters have none. */
    FOUND("dsn", "3"); FOUND("dna", "3"); FOUND("dkn", "-"); FOUND("dq", "-"); FOUND("xy", "-"); FOUND("q", "-");
    /* A long one has room for two, and the fewer the better. */
    FOUND("beautifil", "6"); FOUND("beaitifil", "6 8"); FOUND("beaitifol", "6 8"); FOUND("besitifil", "-"); FOUND("hoppiplla", "4"); FOUND("hopipola", "4");
    /* Another number is another thing, and there are no keys for these signs. */
    FOUND("2002", "-"); FOUND("nomor 2002", "-"); FOUND("nomot 2001", "5"); FOUND("\u5469", "-"); FOUND("\u5468\u6770\u4f27", "-");
    /* What it was found by. */
    NAMED("semja", "Senja Utara"); NAMED("hujan", "Kota Selepas Hujan"); NAMED("sheila", "Sheila On 7"); NAMED("sheols dan", "-"); NAMED("sheola dan", "Dan"); NAMED("beyonce", "Beyonc\u00e9"); NAMED("beyomce", "Beyonc\u00e9"); NAMED("klasik", "Kisah Klasik"); NAMED("lasik", "Kisah Klasik"); NAMED("zzzz", "-"); NAMED("", "-"); NAMED("terbsik", "Terbaik"); NAMED("raisa", "Raisa"); NAMED("banyak", "Banyak Artis"); NAMED("bamyak", "Banyak Artis"); NAMED("bamyak kumpulam", "Banyak Artis");
    /* Any bytes can be typed, or stand in a tag: near ones, so that they are really compared. */
    srand(12); for (int round = 0; round < 400; ++round) { char s[6][3][70], q[80]; track odd[6]; int n; for (int i = 0; i < 18; ++i) { int k = 0, to = rand() % 69; for (; k < to; ++k) s[i / 3][i % 3][k] = rand() % 20 ? "abcdefgh i"[rand() % 10] : (char)(1 + rand() % 255); s[i / 3][i % 3][k] = 0; }
        for (int i = 0; i < 6; ++i) odd[i] = named(s[i][0], s[i][1], s[i][2]);
        library l = {.track_count = 6, .tracks = odd}; for (int i = 0; i < 6; ++i) { size_t from = strlen(s[i][0]) ? (size_t)rand() % strlen(s[i][0]) : 0; snprintf(q, sizeof(q), "%s", s[i][0] + from); for (int k = 0; k < 2 && *q; ++k) q[(size_t)rand() % strlen(q)] = "abcdefgh ij"[rand() % 11]; const char *name = NULL; int *f = search_songs(&l, q, &n, &name); CHECK(n >= 0 && n <= 6 && (f || !n) && (name != NULL) == (n > 0)); for (int k = 0; k < n; ++k) CHECK(f[k] >= 0 && f[k] < 6); free(f); } search_forget(); }
    /* Twenty thousand songs, none of which fits: that is the longest it takes. */
    enum { MANY = 20000 }; track *all = calloc(MANY, sizeof(*all)); static char titles[MANY][40]; int n; for (int i = 0; i < MANY; ++i) { snprintf(titles[i], 40, "%s hujan nomor %d", i % 2 ? "Selepas" : "Senandung", i); all[i] = named(titles[i], "Seorang Penyanyi", "Album Panjang"); }
    library big = {.track_count = MANY, .tracks = all}; free(search_songs(&big, "l", &n, NULL)); CHECK(n == MANY); uint64_t from = now_ms(); free(search_songs(&big, "senandumg hujsn", &n, NULL)); CHECK(n == MANY / 2 && now_ms() - from < 600, "%d, %d ms", n, (int)(now_ms() - from));
    from = now_ms(); free(search_songs(&big, "senandxxg", &n, NULL)); CHECK(n == MANY / 2 && now_ms() - from < 600, "%d, %d ms", n, (int)(now_ms() - from)); from = now_ms(); free(search_songs(&big, "sepandxxg qqqqqqqq", &n, NULL)); CHECK(!n && now_ms() - from < 600, "%d, %d ms", n, (int)(now_ms() - from)); search_forget();
    /* What comes close is looked for a little at a time, so that no key has to wait for it. However it is cut up, the same is found. */
    int looks, most = 0; const char *by; LOOKS(&big, "senandumg hujsn"); CHECK(n == MANY / 2 && looks > 3, "%d in %d kali", n, looks); free(search_exactly(&big, "l", &n, NULL));
    for (bool done = false; !done;) { struct timespec a, b; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a); done = search_closer(&big, "sepandxxg qqqqqqqq", &n, &by); clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b); int ms = (int)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000); if (ms > most) most = ms; } CHECK(!n && most <= 30, "%d ms sekali", most); search_forget(); free(all);
    int step = search_step_ms; search_step_ms = 0; LOOKS(&lib, "semja"); CHECK(looks == 9 && n == 2 && by == t[0].title, "%d kali, %d lagu", looks, n); /* one song each time */
    LOOKS(&lib, "semja"); CHECK(looks == 1 && n == 2 && by == t[0].title, "%d kali", looks); FOUND("semja", "0 1"); LOOKS(&lib, " SEMJA "); CHECK(looks == 1 && n == 2); /* it is known already */
    search_forget(); for (int i = 0; i < 4; ++i) CHECK(!search_closer(&lib, "semja", &n, &by) && !n && !by); LOOKS(&lib, "hujsn"); CHECK(looks == 9 && n == 1 && by == t[2].title, "%d kali, %d lagu", looks, n); /* another word in the middle of it */
    for (int i = 0; i < 4; ++i) search_closer(&lib, "semja", &n, &by); FOUND("semja", "0 1"); /* the list that opens wants it whole */ for (int i = 0; i < 4; ++i) search_closer(&lib, "beaitifil", &n, &by); search_forget(); LOOKS(&lib, "beaitifil"); CHECK(looks == 9 && n == 2, "%d kali, %d lagu", looks, n);
    /* The collection changes in the middle of it, or somebody looks for something else in another one. */
    library less = {.track_count = 2, .tracks = t}; for (int i = 0; i < 7; ++i) search_closer(&lib, "hujsn", &n, &by); LOOKS(&less, "hujsn"); CHECK(looks == 2 && !n && !by, "%d kali, %d lagu", looks, n); for (int i = 0; i < 7; ++i) search_closer(&lib, "hujsn", &n, &by); free(search_exactly(&less, "senja", &n, NULL)); CHECK(n == 1); LOOKS(&lib, "hujsn"); CHECK(looks == 9 && n == 1, "%d kali, %d lagu", looks, n);
    LOOKS(&lib, ""); CHECK(looks == 1 && !n && !by); LOOKS(NULL, "semja"); CHECK(looks == 1 && !n && !by); LOOKS(&lib, "qqqq"); CHECK(looks == 9 && !n && !by);
    /* Anything in between: it is always what a search from the beginning finds. */
    static const char *const words[] = {"semja", "hujsn", "beaitifil", "sheola", "dsn", "qqqq", "", "kotaselepad"}; for (int i = 0; i < 600; ++i) {
        const char *w = words[rand() % 8], *name; int all_of; for (int k = rand() % 12; k > 0; --k) search_closer(&lib, w, &n, &by); if (rand() % 9 == 0) search_forget(); if (rand() % 9 == 0) free(search_exactly(&less, "s", &n, NULL)); if (rand() % 9 == 0) LOOKS(&less, w);
        LOOKS(&lib, w); if (rand() % 2) search_forget(); free(search_songs(&lib, w, &all_of, &name)); CHECK(all_of == n && name == by, "%s: %d, bukan %d", w, n, all_of); }
    search_step_ms = step; search_forget();
}
static void test_search(void)
{
    track t[] = {named("Dan", "Sheila On 7", "Kisah Klasik"), named("Sephia", "Sheila On 7", "Kisah Klasik"), named("Halo", "Beyonc\u00e9", "I Am... Sasha Fierce"), named("Don\u2019t Stop Me Now", "Queen", "Jazz"),
                 named("T.N.T.", "AC/DC", "High Voltage"), named("Klasik", "Kahitna", "Cerita"), named("???", "Tanpa", ""), named("", "", ""), named("\u5468\u6770\u4f26", "\u5468", "\u53f6"), named("Cerita Cinta (feat. Raisa)", "Kahitna & Teman", "Cerita"),
                 named("Ho\u0302m Nay", "S\u01a1n Tu\u0300ng", "Ti\u1ebfng Vi\u1ec7t"), named("Hopp\u00edpolla", "Sigur Ro\u0301s", "")}; /* accents as one letter, or as a sign after it */
    library lib = {.track_count = (int)ARRAY_LEN(t), .tracks = t};
    FOUND("sheila", "0 1"); FOUND("sheilaon7", "0 1"); FOUND("SHEILA on 7", "0 1"); FOUND("on sheila", "0 1"); FOUND("dan", "0"); FOUND("dan 7", "0"); FOUND("beyonce", "2"); FOUND("dont stop", "3"); FOUND("don't", "3");
    FOUND("acdc", "4"); FOUND("ac dc", "4"); FOUND("tnt", "4"); FOUND("raisa", "9"); FOUND("kahitna and", "9"); FOUND("kahitna &", "9"); FOUND("iam", "2");
    FOUND("klasik", "5 0 1"); /* a title before an album */ FOUND("cerita", "9 5"); FOUND("erita", "9 5"); /* also in the middle of a word */ FOUND("\u5468", "8"); FOUND("???", "6");
    FOUND("", "-"); FOUND("   ", "-"); FOUND("zzz", "-"); FOUND("sheila zzz", "-"); FOUND("ros", "11"); FOUND("r\u00f3s", "11"); FOUND("hoppi", "11"); FOUND("hom nay", "10"); FOUND("son tung", "10"); FOUND("tieng viet", "10");
    char flat[60]; text_plain(flat, sizeof(flat), "Ti\u1ebfng Vi\u1ec7t \u01a0n \u0218i \u00d8l A\u0301e\u0302 \u30ac"); CHECK(!strcmp(flat, "tieng viet on si ol ae \u30ac"), "%s", flat); FOUND("dan dan dan dan dan dan dan dan dan dan dan dan dan", "0"); FOUND("\xff\xfe\xc3", "-");
    char much[3000]; memset(much, 'a', sizeof(much) - 1); much[sizeof(much) - 1] = '\0'; FOUND(much, "-");
    search_forget(); FOUND("sephia", "1"); library none = {0}; int n = 5; search_forget(); CHECK(!search_songs(&none, "a", &n, NULL) && !n); n = 5; CHECK(!search_songs(NULL, "a", &n, NULL) && !n); search_forget(); search_forget();
    /* Any bytes can be typed, or stand in a tag. */
    srand(11); for (int round = 0; round < 300; ++round) { char s[6][3][50], q[50]; track odd[6]; for (int i = 0; i < 18; ++i) { int k = 0, to = rand() % 49; for (; k < to; ++k) s[i / 3][i % 3][k] = (char)(1 + rand() % 255); s[i / 3][i % 3][k] = 0; }
        for (int i = 0; i < 6; ++i) odd[i] = named(s[i][0], s[i][1], s[i][2]);
        library l = {.track_count = 6, .tracks = odd}; for (int i = 0; i < 6; ++i) { int k = 0, to = rand() % 9, at = rand() % 20; for (; k < to; ++k) q[k] = rand() % 2 && s[i][0][0] ? s[i][0][(size_t)(at + k) % strlen(s[i][0])] : (char)(1 + rand() % 255); q[k] = 0; int *f = search_songs(&l, q, &n, NULL); CHECK(n >= 0 && n <= 6 && (f || !n)); for (int k2 = 0; k2 < n; ++k2) CHECK(f[k2] >= 0 && f[k2] < 6); free(f); } search_forget(); }
    /* Twenty thousand songs, and each letter is answered at once. */
    enum { MANY = 20000 }; track *all = calloc(MANY, sizeof(*all)); static char titles[MANY][30]; for (int i = 0; i < MANY; ++i) { snprintf(titles[i], 30, "Lagu nomor %d", i); all[i] = named(titles[i], "Seorang Penyanyi", "Album Panjang"); }
    library big = {.track_count = MANY, .tracks = all}; free(search_songs(&big, "l", &n, NULL)); CHECK(n == MANY); uint64_t from = now_ms(); free(search_songs(&big, "nomor 19999", &n, NULL)); CHECK(n == 1 && now_ms() - from < 400, "%d, %d ms", n, (int)(now_ms() - from)); search_forget(); free(all);
}

static int group_size(const groups *g, const char *name)
{
    for (int i = 0; i < g->count; ++i) if (!strcmp(g->list[i].name, name)) return g->list[i].count;
    return -1;
}

/* As many names as anybody puts into a tag. */
static void test_many_names(const char *root)
{
    char m[300]; snprintf(m, sizeof(m), "%s/ramai", root); make_dirs(m); atomic_bool stop = false; static char tags[900]; enum { SONGS_MANY = 150 };
    for (int i = 0; i < SONGS_MANY; ++i) { char name[30]; snprintf(name, sizeof(name), "%d.flac", i); snprintf(tags, sizeof(tags), "FAKE\nms=9000\ntitle=%d\nartist=A%d; B%d; C%d; D%d; E%d; F%d\ngenre=a%d;b%d;c%d;d%d;e%d;f%d\n", i, i, i, i, i, i, i, i, i, i, i, i, i); put(m, name, tags); }
    library *l = library_scan(m, NULL, NULL, &stop); CHECK(l && l->track_count == SONGS_MANY);
    for (int kind = 0; kind < 2; ++kind) { groups g = library_groups(l, kind ? BY_GENRE : BY_ARTIST); CHECK(g.count == SONGS_MANY * 6, "%d", g.count); groups_free(&g); }
    library_free(l);
}

static void test_lists(const char *root)
{
    test_many_names(root);
    char m[300], p[500], f[400], disc[400], seen[400];
    snprintf(m, sizeof(m), "%s/daftar", root), make_dirs(m);
    put(m, "1.flac", "FAKE\nms=9000\ntitle=satu\nartist=Ana feat. Budi\nalbum=S\ngenre=Pop; Rock\ntrack=1\n");
    put(m, "2.flac", "FAKE\nms=9000\ntitle=Dua\nartist=ana\nalbum=S\ngenre=pop\ntrack=2\n");
    put(m, "3.flac", "FAKE\nms=9000\ntitle=The Tiga\nartist=Simon & Garfunkel\nalbum=S\ntrack=3\n");
    put(m, "Punyaku.m3u", "\xEF\xBB\xBF#EXTM3U\r\n#EXTINF:9,x\r\n1.flac\r\n.\\3.flac\r\nhilang.flac\r\n\r\n");
    atomic_bool stop = false;
    library *l = library_scan(m, NULL, NULL, &stop);
    CHECK(l && l->track_count == 3 && l->list_count == 1);
    groups g = library_groups(l, BY_ARTIST);
    CHECK(group_size(&g, "Ana") + group_size(&g, "ana") == 1 && group_size(&g, "Simon & Garfunkel") == 1, "%d kelompok", g.count);
    groups_free(&g);
    g = library_groups(l, BY_GENRE);
    CHECK(g.count == 3 && (group_size(&g, "Pop") == 2 || group_size(&g, "pop") == 2) && group_size(&g, "Rock") == 1 && !g.list[2].name[0]);
    groups_free(&g);
    int *t = library_songs_by(l, SORT_NAME);
    CHECK(t && !strcmp(l->tracks[t[0]].title, "Dua") && !strcmp(l->tracks[t[1]].title, "satu") && !strcmp(l->tracks[t[2]].title, "The Tiga"));
    free(t);
    char letter[8];
    library_letter("The Tiga", letter); CHECK(!strcmp(letter, "T")); library_letter("99", letter); CHECK(!strcmp(letter, "#")); library_letter("", letter); library_letter("\xE5\xA4\x9C", letter); CHECK(!strcmp(letter, "\xE5\xA4\x9C"));

    snprintf(f, sizeof(f), "%s/milik", root), make_dirs(f);
    snprintf(disc, sizeof(disc), "%s/dari", root), make_dirs(disc);
    snprintf(seen, sizeof(seen), "%s/sudah", root);
    const char *one = l->tracks[0].path, *two = l->tracks[1].path;
    snprintf(p, sizeof(p), "%s\n/tidak/ada.flac\n", two); put(disc, "Disukai.m3u8", p); put(disc, "Jalan.m3u8", p);
    lists_init(f, m, disc, seen);
    lists_refresh(l);
    int n, *k;
    CHECK(likes_has(two) && !likes_has(one)); k = likes_tracks(l, &n); CHECK(n == 1 && k[0] == 1); free(k);
    int mine = lists_find("Punyaku"), theirs = lists_find("Jalan");
    CHECK(lists_count() == 2 && mine >= 0 && theirs >= 0 && lists_from_disc(theirs) && !lists_from_disc(mine) && lists_size(mine) == 2 && lists_size(theirs) == 1);
    CHECK(!lists_add(mine, one) && !lists_delete(mine) && !lists_add(theirs, one) && !lists_delete(theirs) && !lists_remove(theirs, l, 0));
    int before = hw.put_in_place; CHECK(likes_toggle(one) && hw.put_in_place == before + 1 && fake_card_settled()); CHECK(!likes_toggle(two) && hw.put_in_place == before + 2 && fake_card_settled() && likes_has(one) && !likes_has(two)); /* on the card before the next song begins, and whole at every moment */
    for (int i = 1; i <= 2; ++i) { hw.card_fails = i; bool shown = likes_toggle(two); hw.card_fails = 0; char like[500]; snprintf(like, sizeof(like), "%s/Disukai.m3u8", f); char *data = read_file(like, 99999, NULL); CHECK(data && shown == likes_has(two) && shown == !!strstr(data, path_name(two)), "%d: tampil lain dari isinya", i); free(data); if (likes_has(two)) likes_toggle(two); CHECK(!likes_has(two)); fake_card_settled(); } CHECK(likes_toggle(one) == false && likes_toggle(one) == true && fake_card_settled());
    lists_refresh(l); CHECK(!likes_has(two)); lists_free();
    lists_init(f, m, disc, seen); lists_refresh(l); CHECK(likes_has(one) && !likes_has(two)); /* unliked here: it doesn't come back */
    int a = lists_create(" Pagi/Sore: ?. "); CHECK(a >= 0 && !strchr(lists_name(a), '/') && lists_ours(a), "'%s'", lists_name(a));
    int b = lists_create(""), c = lists_create("jalan"), d = lists_create("Disukai"), e = lists_create("../../etc");
    CHECK(b >= 0 && c >= 0 && d >= 0 && e >= 0 && lists_count() == 7);
    a = lists_find("Playlist 1"); CHECK(a >= 0 && lists_add(a, one) && lists_add(a, two) && lists_add(a, one)); k = lists_tracks(a, l, &n); CHECK(n == 3 && k[0] == 0 && k[1] == 1 && k[2] == 0); free(k);
    CHECK(lists_remove(a, l, 0) && !lists_remove(a, l, 5) && !lists_remove(a, l, -1)); k = lists_tracks(a, l, &n); CHECK(n == 2 && k[0] == 1); free(k);
    CHECK(fake_card_settled()); before = hw.put_in_place; CHECK(lists_add(a, one) && hw.put_in_place == before + 1 && fake_card_settled() && lists_remove(a, l, 2) && hw.put_in_place == before + 2 && fake_card_settled());
    /* Another order, and a song that was taken out by mistake. Rows whose song isn't on the card now keep their place among the others. */
    { int q = lists_create("Urut"); const char *three = l->tracks[2].path; CHECK(q >= 0 && lists_add(q, one) && lists_add(q, "/tidak/ada.flac") && lists_add(q, two) && lists_add(q, three) && lists_add(q, one));
#define ORDER(a, b, c, d) do { k = lists_tracks(q, l, &n); CHECK(n == 4 && k[0] == a && k[1] == b && k[2] == c && k[3] == d, "%d: %d %d %d %d", n, k[0], k[1], k[2], k[3]); free(k); } while (0)
      before = hw.put_in_place; CHECK(lists_move(q, l, 3, 1) && hw.put_in_place == before + 1 && fake_card_settled()); ORDER(0, 0, 1, 2); CHECK(lists_move(q, l, 0, 3)); ORDER(0, 1, 2, 0); CHECK(lists_move(q, l, 2, 0)); ORDER(2, 0, 1, 0);
      before = hw.put_in_place; CHECK(!lists_move(q, l, 1, 1) && !lists_move(q, l, -1, 1) && !lists_move(q, l, 1, 4) && !lists_move(theirs, l, 0, 0) && !lists_move(99, l, 0, 1) && hw.put_in_place == before); ORDER(2, 0, 1, 0);
      CHECK(lists_remove(q, l, 0) && lists_size(q) == 3 && lists_put(q, l, 0, three) && lists_size(q) == 4); ORDER(2, 0, 1, 0); CHECK(lists_remove(q, l, 3) && lists_put(q, l, 3, one)); ORDER(2, 0, 1, 0); CHECK(!lists_put(q, l, 9, one) && !lists_put(q, l, -1, one) && !lists_put(99, l, 0, one));
      hw.card_fails = 1; CHECK(!lists_move(q, l, 0, 2)); hw.card_fails = 0; fake_card_settled(); k = lists_tracks(q, l, &n); CHECK(n == 4 && k[0] + k[1] + k[2] + k[3] == 3, "%d", n); free(k); /* the old order or the new one, but whole */
      char file[700]; snprintf(file, sizeof(file), "%s/Urut.m3u8", f); char *s = read_file(file, 9999, NULL); CHECK(s && strstr(s, "/tidak/ada.flac")); free(s); CHECK(lists_delete(q)); a = lists_find("Playlist 1"); }
    /* Many at once: the card is written once, and what is in the list already doesn't come twice. */
    { int q = lists_create("Banyak"), all[] = {2, 0, 1, 0}, some[] = {1, 2}; CHECK(q >= 0 && lists_add(q, l->tracks[0].path)); fake_card_settled(); before = hw.put_in_place; CHECK(lists_add_all(q, l, all, 4) == 2 && hw.put_in_place == before + 1 && fake_card_settled() && lists_size(q) == 3);
      k = lists_tracks(q, l, &n); CHECK(n == 3 && k[0] == 0 && k[1] == 2 && k[2] == 1, "%d", n); free(k); before = hw.put_in_place; CHECK(lists_add_all(q, l, some, 2) == 0 && lists_add_all(q, l, all, 0) == 0 && hw.put_in_place == before);
      theirs = lists_find("Jalan"); CHECK(theirs >= 0 && lists_add_all(theirs, l, all, 4) == -1 && lists_add_all(-1, l, all, 4) == -1); CHECK(lists_remove(q, l, 2)); hw.card_fails = 1; CHECK(lists_add_all(q, l, some, 2) == -1); hw.card_fails = 0; fake_card_settled(); CHECK(lists_size(q) == 2 && lists_delete(q)); }
    /* Another name. The card has a whole list at every moment, under the old name or the new one, and nothing else in it changes. */
    { int q = lists_create("lari pagi"); CHECK(q >= 0 && lists_add(q, one) && lists_add(q, "/tidak/ada.flac") && lists_add(q, two) && fake_card_settled()); char was[700], is[700]; snprintf(was, sizeof(was), "%s/lari pagi.m3u8", f); snprintf(is, sizeof(is), "%s/Lari Sore.m3u8", f);
      char *old = read_file(was, 9999, NULL); int count = lists_count(), size = lists_size(q), r = lists_rename(q, " Lari/Sore. "); CHECK(r >= 0 && !strcmp(lists_name(r), "Lari Sore") && lists_ours(r) && lists_size(r) == size && lists_count() == count && lists_find("lari pagi") < 0 && fake_card_settled(), "%d", r);
      char *now = read_file(is, 9999, NULL); CHECK(old && now && !strcmp(old, now) && !file_exists(was)); free(now); k = lists_tracks(r, l, &n); CHECK(n == 2 && k[0] == 0 && k[1] == 1); free(k);
      /* Only capitals: on a card that is the same file, and it must neither be gone nor keep the old name. */
      hw.card_capitals = 1; r = lists_rename(r, "LARI sore"); hw.card_capitals = 0; snprintf(was, sizeof(was), "%s/LARI sore.m3u8", f); CHECK(r >= 0 && !strcmp(lists_name(r), "LARI sore") && !file_exists(is), "%d", r); now = read_file(was, 9999, NULL); CHECK(now && old && !strcmp(old, now)); free(now);
      { char c[600]; snprintf(c, sizeof(c), "[ $(ls '%s' | grep -ic 'lari') = 1 ]", f); CHECK(system(c) == 0, "lebih dari satu"); }
      /* The same name, none, one that is taken, somebody else's list, and a card that can't be written: nothing changes. */
      before = hw.put_in_place; CHECK(lists_rename(r, "LARI sore") == r && lists_rename(r, " . ") == r && lists_rename(r, "") == r && lists_rename(r, "playlist 1") == LISTS_TAKEN && lists_rename(r, "Disukai") == LISTS_TAKEN && lists_rename(r, "punyaku") == LISTS_TAKEN);
      theirs = lists_find("Punyaku"); CHECK(lists_rename(theirs, "lain") == LISTS_FAILED && lists_rename(-1, "lain") == LISTS_FAILED && lists_rename(99, "lain") == LISTS_FAILED && hw.put_in_place == before);
      { char there[700]; snprintf(there, sizeof(there), "%s/Datang.m3u8", f); write_file(there, "isi", 3); CHECK(lists_rename(r, "Datang") == LISTS_TAKEN); char *s = read_file(there, 99, NULL); CHECK(s && !strcmp(s, "isi")); free(s); unlink(there); } /* put there by somebody since the lists were read */
      for (int i = 1; i <= 2; ++i) { hw.card_fails = i; CHECK(lists_rename(r, "Gagal") == LISTS_FAILED && !strcmp(lists_name(r), "LARI sore"), "%d", i); hw.card_fails = 0; fake_card_settled(); now = read_file(was, 9999, NULL); CHECK(now && old && !strcmp(old, now)); free(now); snprintf(is, sizeof(is), "%s/Gagal.m3u8", f); CHECK(!file_exists(is), "%d", i); }
      /* The card fails between the two copies that other capitals need: the list is still whole, still here, and can be renamed later. */
      snprintf(is, sizeof(is), "%s/lari SORE.m3u8", f); mkdir(is, 0755); CHECK(lists_rename(r, "lari SORE") == LISTS_FAILED); rmdir(is); r = lists_find("lari SORE~"); CHECK(r >= 0 && lists_ours(r)); k = lists_tracks(r, l, &n); CHECK(k && n == 2); free(k); fake_card_settled();
      r = lists_rename(r, "Lari Sore"); CHECK(r >= 0 && lists_count() == count); snprintf(is, sizeof(is), "%s/Lari Sore.m3u8", f); now = read_file(is, 9999, NULL); CHECK(now && old && !strcmp(old, now)); free(now); fake_card_settled();
      free(old); CHECK(lists_delete(r));
      /* A long name in another script ends with a whole letter, for a new list and for a renamed one. */
      const char *long_name = "\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C\xE5\xA4\x9C" "ab" "\xE5\xA4\x9C\xE5\xA4\x9C";
      for (int i = 0; i < 2; ++i) { q = i ? lists_rename(lists_create("pendek"), long_name) : lists_create(long_name); CHECK(q >= 0 && strlen(lists_name(q)) == 59 && !strcmp(lists_name(q) + 57, "ab"), "%d: '%s'", i, lists_name(q)); CHECK(lists_delete(q)); } a = lists_find("Playlist 1"); fake_card_settled(); }
    { char c[600]; snprintf(c, sizeof(c), "ls '%s' | grep -qE 'baru|tmp'", f); CHECK(system(c) != 0, "ada sisa di folder playlist"); }
    lists_free(); lists_init(f, m, disc, seen); lists_refresh(l); a = lists_find("Playlist 1"); CHECK(lists_size(a) == 2 && lists_delete(a) && lists_find("Playlist 1") < 0 && lists_count() == 6);
    CHECK(!lists_tracks(-1, l, &n) && !lists_tracks(99, l, &n) && !lists_delete(99) && lists_create("x") >= 0);
    lists_free();
    lists_init("/proc/tidak", m, "/tidak/ada", "/proc/tidak/sudah"); lists_refresh(l); CHECK(lists_create("y") < 0 && !likes_toggle(one) && !likes_has(one)); lists_free();
    /* A list that is there but can't be read, and one that can't be read in full: nothing is written over them, whatever is asked for. Two names that lead to
     * each other stand for the card that gives an error: that can't be read, but another file could take its place. */
    { char big[700], loop[700], like[700], c[2100]; snprintf(big, sizeof(big), "%s/Raksasa.m3u8", f); snprintf(loop, sizeof(loop), "%s/Rusak.m3u8", f); snprintf(like, sizeof(like), "%s/Disukai.m3u8", f); int all[] = {0, 1, 2};
      snprintf(c, sizeof(c), "(echo '%s'; echo '%s'; seq -f '/tidak/ada/%%06.0f.flac' 20500) > '%s' && ln -s Rusak.m3u8 '%s' && cp '%s' '%s.simpan'", one, two, big, loop, big, big); CHECK(system(c) == 0);
      for (int round = 0; round < 2; ++round) { /* too many songs, and too large to be looked into at all */
          lists_init(f, m, disc, seen); lists_refresh(l); int x = lists_find("Raksasa"), y = lists_find("Rusak"); CHECK(x >= 0 && y >= 0); before = hw.put_in_place;
          for (int q = x, i = 0; i < 2; ++i, q = y) CHECK(!lists_add(q, one) && lists_add_all(q, l, all, 3) == -1 && !lists_remove(q, l, 0) && !lists_move(q, l, 0, 1) && !lists_put(q, l, 0, one), "%d", i);
          CHECK(hw.put_in_place == before); k = lists_tracks(y, l, &n); CHECK(!k && n == 0); free(k); k = lists_tracks(x, l, &n); CHECK(round ? !k && n == 0 : k && n == 2); free(k); k = lists_tracks(lists_find("x"), l, &n); CHECK(k && n == 0); free(k); lists_free();
          snprintf(c, sizeof(c), "cmp '%s' '%s.simpan' && head -c 4300000 /dev/zero | tr '\\0' '#' > '%s' && cp '%s' '%s.simpan'", big, big, big, big, big); CHECK(system(c) == 0); }
      struct stat st; CHECK(lstat(loop, &st) == 0 && S_ISLNK(st.st_mode)); snprintf(c, sizeof(c), "rm '%s' '%s' '%s.simpan'", big, loop, big); CHECK(system(c) == 0);
      /* The liked ones, of all lists. They are read once more before one is changed, so what was only a moment's trouble is over then. */
      snprintf(c, sizeof(c), "mv '%s' '%s.simpan' && ln -s Disukai.m3u8 '%s'", like, like, like); CHECK(system(c) == 0); put(disc, "Disukai.m3u8", "/lagu/baru.flac\n"); lists_init(f, m, disc, seen); before = hw.put_in_place; lists_refresh(l);
      CHECK(!likes_has(one) && !likes_toggle(one) && !likes_toggle(two) && !likes_has(two) && hw.put_in_place == before && lstat(like, &st) == 0 && S_ISLNK(st.st_mode)); k = likes_tracks(l, &n); CHECK(!k && n == 0); free(k);
      char *s = read_file(seen, 99999, NULL); CHECK(!s || !strstr(s, "baru.flac")); free(s); snprintf(c, sizeof(c), "rm '%s' && mv '%s.simpan' '%s'", like, like, like); CHECK(system(c) == 0);
      CHECK(likes_toggle(two) && fake_card_settled() && likes_has(one) && likes_has(two)); CHECK(!likes_toggle(two) && fake_card_settled() && likes_has(one)); lists_refresh(l); CHECK(fake_card_settled() && likes_has(one) && !likes_has(two) && likes_has("/lagu/baru.flac"));
      /* The card was away for a moment just when they were read. It is back, and one more is liked: the others are still there. */
      snprintf(c, sizeof(c), "mv '%s' '%s.simpan'", like, like); CHECK(system(c) == 0); lists_refresh(l); CHECK(!likes_has(one)); snprintf(c, sizeof(c), "mv '%s.simpan' '%s'", like, like); CHECK(system(c) == 0);
      CHECK(likes_toggle(one) && likes_has("/lagu/baru.flac")); CHECK(likes_toggle(two) && fake_card_settled()); s = read_file(like, 99999, NULL); CHECK(s && strstr(s, "1.flac") && strstr(s, "2.flac") && strstr(s, "/lagu/baru.flac")); free(s); CHECK(!likes_toggle(two) && fake_card_settled()); lists_free();
      /* So long that it couldn't be read again: it isn't written that way. */
      { char *t = malloc(4400000), row[260]; size_t w = 0; for (int i = 0; w < 4190000; ++i) w += (size_t)snprintf(t + w, 4400000 - w, "/%0230d.flac\n", i); snprintf(row, sizeof(row), "/%0230d.flac", 7); FILE *o = fopen(big, "w"); CHECK(o && fwrite(t, 1, w, o) == w && fclose(o) == 0); free(t); lists_init(f, m, disc, seen); lists_refresh(l); int x = lists_find("Raksasa"), i = 0; before = hw.put_in_place;
        while (i < 60 && lists_add(x, row)) { ++i; fake_card_settled(); } CHECK(i > 0 && i < 60 && hw.put_in_place == before + i, "%d", i); k = lists_tracks(x, l, &n); CHECK(k && n == 0); free(k); CHECK(lists_delete(x)); lists_free(); }
    }
    srand(9); /* damaged lists */
    for (int i = 0; i < 60; ++i) { char junk[300]; for (int q = 0; q < 300; ++q) junk[q] = (char)(rand() % 4 ? rand() : '\n'); snprintf(p, sizeof(p), "%s/acak.m3u8", f); write_file(p, junk, 300); lists_init(f, m, disc, seen); lists_refresh(l); lists_free(); }
    /* The library changes under the queue. */
    snprintf(p, sizeof(p), "%s/1.flac", m), unlink(p);
    library *fresh = library_scan(m, l, NULL, &stop);
    int *map = library_renumber(l, fresh); CHECK(map && map[0] == -1 && map[1] == 0 && map[2] == 1); free(map);
    library_free(l); library_free(fresh);
}

/* The year in a tag, however it is written, and the orders that songs and albums can have. */
static bool in_order(const int *is, int count, const char *want) { bool ok = is && (int)strlen(want) == count; for (int i = 0; ok && i < count; ++i) ok = is[i] == want[i] - '0'; return ok; }
static const char *order_text(const int *is, int count) { static char s[80]; int n = 0; for (int i = 0; is && i < count && n < 70; ++i) n += snprintf(s + n, sizeof(s) - (size_t)n, "%d", is[i]); s[n] = 0; return s; }
static void test_orders(const char *root)
{
    char m[300], p[500], text[200]; track_info t; snprintf(m, sizeof(m), "%s/urutan", root), make_dirs(m); snprintf(p, sizeof(p), "%s/y.flac", m);
    static const struct { const char *date; int year; } dates[] = {{"2011", 2011}, {"2011-03-04", 2011}, {"04/03/1987", 1987}, {" 1999 ", 1999}, {"20110304", 2011}, {"", 0}, {"0", 0}, {"0000", 0}, {"99", 0}, {"11-03-04", 0}, {"abad 20", 0}, {"12345678901234567890", 1234}, {"1000", 1000}, {"2999", 2999}, {"3000", 0}, {"0999", 0}, {"c. 1975, 2003", 1975}};
    for (size_t i = 0; i < ARRAY_LEN(dates); ++i) { snprintf(text, sizeof(text), "FAKE\nms=9000\ntitle=x\ndate=%s\n", dates[i].date); if (!fake_song(p, text)) exit(2); CHECK(tags_read(p, &t) && t.year == dates[i].year, "'%s': %d", dates[i].date, t.year); }
    unlink(p);
    /* Songs by number: 0 and 1 are album Alfa, 2 Beta, 3 Gama, 4 and 5 "The Aneh" */
    static const struct { const char *file, *title, *artist, *album, *date; int track; long came; } songs[] = {
        {"a1", "zulu", "Tono", "Alfa", "1999", 1, 5000000}, {"a2", "Bravo", "", "Alfa", "", 2, 5000001}, {"b1", "alfa", "ana", "Beta", "2020", 1, 9000000},
        {"g1", "The Charlie", "Ana", "Gama", "", 1, 1000000}, {"t1", "delta", "The Budi", "The Aneh", "2020-01-02", 1, 7000000}, {"t2", "echo", "Budi", "The Aneh", "1980", 2, 7000001}};
    for (size_t i = 0; i < ARRAY_LEN(songs); ++i) { snprintf(p, sizeof(p), "%s/%s.flac", m, songs[i].file); snprintf(text, sizeof(text), "FAKE\nms=9000\ntitle=%s\nartist=%s\nalbum=%s\ndate=%s\ntrack=%d\n", songs[i].title, songs[i].artist, songs[i].album, songs[i].date, songs[i].track); if (!fake_song(p, text)) exit(2); }
    atomic_bool stop = false; library *l = library_scan(m, NULL, NULL, &stop); CHECK(l && l->track_count == 6 && l->album_count == 4); for (int i = 0; i < 6; ++i) l->tracks[i].added = songs[i].came;
#define SONGS(sort, want) do { int *is = library_songs_by(l, sort); CHECK(in_order(is, l->track_count, want), "%d: %s", (int)(sort), order_text(is, l->track_count)); free(is); } while (0)
#define ALBUMS(sort, want) do { int *is = library_albums_by(l, sort); CHECK(in_order(is, l->album_count, want), "%d: %s", (int)(sort), order_text(is, l->album_count)); free(is); } while (0)
    SONGS(SORT_NAME, "213450"); SONGS(SORT_ARTIST, "234501"); SONGS(SORT_YEAR, "240513"); SONGS(SORT_NEWEST, "245013"); /* by an artist: album by album. What says no year or artist is at the end */
    ALBUMS(SORT_NAME, "0312"); ALBUMS(SORT_ARTIST, "1230"); ALBUMS(SORT_YEAR, "3102"); ALBUMS(SORT_NEWEST, "1302");
    /* The year is in the index, for this version; the versions before leave it out. What they wrote is read again, once. */
    char index[400]; snprintf(index, sizeof(index), "%s/urutan.idx", root); CHECK(library_save(l, index)); library *again = library_load(index); CHECK(again && again->track_count == 6 && again->tracks[0].year == 1999 && again->tracks[1].year == 0 && again->tracks[2].year == 2020 && again->tracks[2].added == 9000000);
    char *data = read_file(index, 99999, NULL), *old = NULL; size_t size = 0; FILE *f = open_memstream(&old, &size); for (char *row = data, *end; row && (end = strchr(row, '\n')); row = end + 1) { *end = 0; char *last = strrchr(row, '\t'); if (row[0] == '/' && last) *last = 0; fprintf(f, "%s\n", row); } fclose(f); CHECK(write_file(index, old, size)); free(data); free(old); library_free(again);
    again = library_load(index); CHECK(again && again->tracks[0].year == -1 && again->tracks[2].added == 9000000); library *fresh = library_scan(m, again, NULL, &stop); CHECK(fresh && fresh->track_count == 6 && fresh->tracks[0].year == 1999 && fresh->tracks[1].year == 0 && fresh->tracks[2].added == 9000000 && !strcmp(fresh->tracks[2].title, "alfa")); library_free(again);
    /* And only once: a song that is known isn't opened again. */
    snprintf(p, sizeof(p), "%s/b1.flac", m); struct stat st; CHECK(stat(p, &st) == 0); char *junk = calloc(1, (size_t)st.st_size); CHECK(write_file(p, junk, (size_t)st.st_size)); free(junk); struct timespec when[2] = {st.st_mtim, st.st_mtim}; CHECK(utimensat(AT_FDCWD, p, when, 0) == 0);
    again = library_scan(m, fresh, NULL, &stop); CHECK(again && again->track_count == 6 && again->tracks[2].year == 2020 && !strcmp(again->tracks[2].title, "alfa")); library_free(again); /* nor again and again if it says no year */ fresh->tracks[2].year = -1; again = library_scan(m, fresh, NULL, &stop); CHECK(again && again->tracks[2].year == 0 && !strcmp(again->tracks[2].title, "alfa"), "%d", again ? again->tracks[2].year : -9); library_free(again); library_free(fresh); library_free(l);
    library none = {0}; l = &none; SONGS(SORT_YEAR, ""); ALBUMS(SORT_ARTIST, ""); ALBUMS(SORT_NEWEST, "");
}

/* Broken songs must never crash the scan; the sanitizers watch. argv[1]: folder with one sample per format. */
static void test_tags(const char *root, const char *samples)
{
    static const char *const files[] = {"a.flac", "b.mp3", "c.mp3", "d.m4a", "e.ogg", "f.opus", "g.wav", "h.aiff", "i.aac", "j.ape", "k.mp3"};
    char p[600];
    track_info t;
    snprintf(p, sizeof(p), "%s/acak", root);
    srand(5);
    for (size_t i = 0; samples && i < ARRAY_LEN(files); ++i) {
        char path[600];
        snprintf(path, sizeof(path), "%s/%s", samples, files[i]);
        CHECK(tags_read(path, &t) && !strcmp(t.title, "J\xC3\xBA" "dul \xE5\xA4\x9C") && !strcmp(t.artist, "Artis") && !strcmp(t.album, "Album X") && t.track == 3 && t.year == 2011,
              "%s: '%s' '%s' '%s' %d %d", files[i], t.title, t.artist, t.album, t.track, t.year);
        if (files[i][0] != 'j')
            CHECK(t.rate == (files[i][0] == 'f' ? 48000 : 44100) && t.channels == 2 && abs(t.duration_ms - 3000) < 130, "%s: %d %d %d", files[i], t.rate, t.channels, t.duration_ms);
        size_t length;
        tags_place art;
        static const struct { const char *codec; int bits; bool lossless; int least, most; } sound[] = {
            {"FLAC", 16, true, 1, 1411}, {"MP3", 0, false, 32, 320}, {"MP3", 0, false, 8, 320}, {"AAC", 0, false, 2, 320}, {"Vorbis", 0, false, 5, 500}, {"Opus", 0, false, 4, 500},
            {"WAV", 8, true, 705, 706}, {"AIFF", 8, true, 705, 706}, {"AAC", 0, false, 2, 320}, {"APE", 16, true, 0, 1411}, {"MP3", 0, false, 8, 320}};
        printf("  %-7s %-7s %2d bit %4d kbps%s %d Hz\n", files[i], t.codec, t.bits, t.kbit, t.varies ? " VBR" : "", t.rate);
        CHECK(!strcmp(t.codec, sound[i].codec) && t.lossless == sound[i].lossless && (t.bits == sound[i].bits || files[i][0] == 'j') && t.kbit >= sound[i].least && t.kbit <= sound[i].most && t.bytes > 1000, "%s: %s %d %d", files[i], t.codec, t.bits, t.kbit);
        char *words = tags_lyrics(path);
        bool found = tags_picture(path, 1 << 20, &art);
        if (strchr("abcdejk", files[i][0])) CHECK(words && !strncmp(words, "[00:01.00]", 10), "%s: %s", files[i], words ? words : "-");
        if (strchr("abcdjk", files[i][0])) {
            char start[4] = ""; FILE *f = fopen(path, "rb");
            if (found && art.data) memcpy(start, art.data, 4); else if (found && fseek(f, (long)art.at, SEEK_SET) == 0) CHECK(fread(start, 1, 4, f) == 4);
            fclose(f); CHECK(found && art.length > 60 && !memcmp(start, "\x89PNG", 4), "%s: %zu", files[i], art.length);
        }
        free(words); free(art.data);
        CHECK(!tags_picture(path, 20, &art) && !art.data);
        char *data = read_file(path, 4 << 20, &length);
        for (int k = 0; data && k < 250; ++k) {
            size_t cut = k % 3 ? length : (size_t)rand() % length, zone = cut < 3000 ? cut : 3000;
            char *b = malloc(cut + 1);
            memcpy(b, data, cut);
            for (int d = rand() % 12; d >= 0 && zone; --d)
                b[(k % 5 ? 0 : cut - zone) + (size_t)rand() % zone] = (char)(rand() % 2 ? 255 : rand());
            FILE *f = fopen(p, "wb");
            if (!f || fwrite(b, 1, cut, f) != cut) exit(2);
            fclose(f); free(b);
            tags_read(p, &t); free(tags_lyrics(p)); if (tags_picture(p, 1 << 20, &art)) CHECK(art.length <= 1 << 20 && (art.data || art.at + (int64_t)art.length <= (int64_t)cut)); free(art.data);
        }
        free(data);
    }
    CHECK(!tags_read("/tidak/ada", &t) && !tags_read("/tmp", &t) && !tags_lyrics("/tidak/ada"));
}

static void test_store(const char *root)
{
    char dir[300];
    snprintf(dir, sizeof(dir), "%s/simpan", root);
    store_init(dir);
    { /* Settings that can't be read for once aren't overwritten with the usual ones. */
        char file[400], aside[400]; saved_state u = store_load(); u.volume = 77; store_save(&u); snprintf(file, sizeof(file), "%s/terakhir", dir); snprintf(aside, sizeof(aside), "%s/samping", dir); CHECK(rename(file, aside) == 0 && symlink("terakhir", file) == 0); store_init(dir); u = store_load(); CHECK(u.volume == 40); unlink(file); CHECK(rename(aside, file) == 0); u.volume = 41; store_save(&u); store_init(dir); u = store_load(); CHECK(u.volume == 77, "%d", u.volume); u.volume = 40; store_save(&u); u = store_load(); CHECK(u.volume == 40);
        /* What can't be read at two visits in a row never will be: from then on new ones are kept. A good visit between them starts the count again. */
        for (int i = 0; i < 2; ++i) { CHECK(rename(file, aside) == 0 && symlink("terakhir", file) == 0); store_init(dir); u = store_load(); u = store_load(); CHECK(u.volume == 40); unlink(file); CHECK(rename(aside, file) == 0); u.volume = 43; store_save(&u); store_init(dir); u = store_load(); CHECK(u.volume == 40); }
        CHECK(rename(file, aside) == 0 && symlink("terakhir", file) == 0); for (int i = 0; i < 2; ++i) { store_init(dir); u = store_load(); u.volume = 51 + i; store_save(&u); } store_init(dir); u = store_load(); CHECK(u.volume == 52, "%d", u.volume); unlink(aside); unlink(file); store_init(dir);
    }
    saved_state s = store_load();
    CHECK(!s.path[0] && s.volume == 40 && s.far_volume == 50 && s.usb_volume == 25 && s.ears == 3 && s.color == 0 && s.eq == -1 && s.cross == 0 && !s.playing);
    strcpy(s.path, "/m/a = b.flac");
    s.position_ms = 61000, s.playing = true, s.on_lyrics = true, s.volume = 0, s.far_volume = 35, s.usb_volume = 100, s.ears = 1, s.color = 5, s.eq = 7, s.cross = 3;
    strcpy(s.lang, "zh-Hans"), strcpy(s.bluetooth, "AA:BB:CC:DD:EE:FF"), strcpy(s.source_name, "Nama = aneh"), s.shuffle = true, s.repeat = 2, s.source = 3, s.order_seed = 4000000000u, s.order_first = 7, s.order_count = 40;
    store_save(&s);
    store_set_shift("/m/a = b.flac", -1500);
    store_set_shift("/m/c", 99999);
    store_set_shift("/m/d", 0);
    store_init(dir);
    saved_state t = store_load();
    CHECK(!strcmp(t.path, s.path) && t.position_ms == 61000 && t.playing && t.on_lyrics && t.volume == 0 && t.far_volume == 35 && t.usb_volume == 100 && t.ears == 1 && t.color == 5 && t.eq == 7 && t.cross == 3 && !strcmp(t.lang, "zh-Hans") && !strcmp(t.bluetooth, s.bluetooth) && !strcmp(t.source_name, s.source_name) && t.shuffle && t.repeat == 2 && t.source == 3);
    CHECK(t.order_seed == 4000000000u && t.order_first == 7 && t.order_count == 40);
    CHECK(store_shift("/m/a = b.flac") == -1500 && store_shift("/m/c") == 10000 && store_shift("/m/d") == 0);
    store_set_shift("/m/c", 0);
    store_init(dir);
    CHECK(store_shift("/m/c") == 0);
    { /* The order of the pages, the night and the size of the menus. Also beside the longest names there can be, and one change alone is a change. */
        store_init(dir); saved_state a = store_load(); CHECK(a.album_sort == 0 && a.song_sort == 0 && a.night == 0 && a.night_from == 21 && a.night_to == 6 && a.night_light == 0 && !a.menu_large && a.translated && !a.translate);
        saved_state b = {0}; memset(b.path, 'p', sizeof(b.path) - 1); b.path[0] = '/'; memset(b.source_name, 'n', sizeof(b.source_name) - 1); strcpy(b.bluetooth, "AA:BB:CC:DD:EE:FF"); strcpy(b.lang, "zh-Hans"); b.position_ms = 86400000; b.volume = b.far_volume = b.usb_volume = 100; b.dark_after = b.lyrics_dark = 3600; b.lock_shows = 120; b.battery_mah = 5000; b.source = 9; b.source_since = b.order_first = b.order_count = b.list_at = INT_MAX; b.order_seed = UINT_MAX;
        b.album_sort = 3; b.song_sort = 2; b.night = 1; b.night_from = 23; b.night_to = 22; b.night_light = 100; b.menu_large = b.translate = true; store_save(&b); store_init(dir); a = store_load(); CHECK(a.translate && !a.translated);
        CHECK(!strcmp(a.path, b.path) && !strcmp(a.source_name, b.source_name) && a.list_at == INT_MAX && a.album_sort == 3 && a.song_sort == 2 && a.night == 1 && a.night_from == 23 && a.night_to == 22 && a.night_light == 100 && a.menu_large);
        int *const one[] = {&b.album_sort, &b.song_sort, &b.night, &b.night_from, &b.night_to, &b.night_light}; for (size_t i = 0; i < ARRAY_LEN(one); ++i) { *one[i] = i == 4 ? 3 : 2; store_save(&b); store_init(dir); a = store_load(); CHECK(a.album_sort == b.album_sort && a.song_sort == b.song_sort && a.night == b.night && a.night_from == b.night_from && a.night_to == b.night_to && a.night_light == b.night_light, "%zu", i); }
        static const char *const odd[] = {"malam=1 5 5 8", "malam=1 24 3 8", "malam=1 2 -3 8", "malam=1 2 3 0", "malam=1 2 3", "malam=7 2 3 8", "malam=", "urut-album=9", "urut-lagu=-1"}; for (size_t i = 0; i < ARRAY_LEN(odd); ++i) { put(dir, "terakhir", odd[i]); a = store_load(); CHECK(!a.night && a.night_from == 21 && a.night_to == 6 && a.night_light == 0 && !a.album_sort && !a.song_sort, "%s", odd[i]); }
        static const char *const no[] = {"terjemahan-online=9999999999999", "terjemahan-online=-1", "terjemahan-online=2", "terjemahan-online=ya", "terjemahan-online=", "terjemahan=1"}; for (size_t i = 0; i < ARRAY_LEN(no); ++i) { put(dir, "terakhir", no[i]); a = store_load(); CHECK(!a.translate, "%s", no[i]); } /* that is no permission */
        /* The same again isn't written again. */
        char file[400]; snprintf(file, sizeof(file), "%s/terakhir", dir); store_init(dir); store_save(&b); unlink(file); store_save(&b); CHECK(!file_exists(file)); ++b.position_ms; store_save(&b); CHECK(file_exists(file));
    }
    for (int i = 0; i < 2005; ++i) {
        char name[30];
        sprintf(name, "/n/%d", i);
        if (i > 1995) store_set_shift(name, 500); /* file writes are slow, only the end matters */
    }
    CHECK(store_shift("/n/2004") == 500);
    const char *bad[] = {"", "\n\n==\n=", "lagu=tidak/mutlak\nposisi=-5\nvolume=900\nputar=ya", "posisi=99999999999999999999", "bahasa=xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"};
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) {
        put(dir, "terakhir", bad[i]);
        s = store_load();
        CHECK(!s.path[0] && s.position_ms == 0 && s.volume == 40 && !s.playing && !s.lang[0], "%zu", i);
    }
    put(dir, "geser", "zzz\n123\n1 50000\n\n");
    store_init(dir);
    CHECK(store_shift("/m/a = b.flac") == 0);
    store_init("/proc/tidak/bisa"); /* read-only place: keeps working in memory */
    s.volume = 55;
    store_save(&s);
    store_set_shift("x", 500);
    CHECK(store_shift("x") == 500 && store_load().volume == 40);
}

/* Where long songs were left. */
static void test_places(const char *root)
{
    char dir[300], file[400], name[40]; snprintf(dir, sizeof(dir), "%s/tempat-lagu", root); snprintf(file, sizeof(file), "%s/tempat", dir); store_init(dir);
    CHECK(store_place("/m/konser.flac") == 0 && !file_exists(file)); store_set_place("/m/konser.flac", 0); CHECK(!file_exists(file)); /* nothing to say, nothing written */
    store_set_place("/m/konser.flac", 2592000); store_set_place("/m/siniar.mp3", 61000); store_set_shift("/m/konser.flac", -1500); CHECK(store_place("/m/konser.flac") == 2592000 && store_place("/m/siniar.mp3") == 61000 && store_shift("/m/konser.flac") == -1500);
    store_init(dir); CHECK(store_place("/m/konser.flac") == 2592000 && store_place("/m/siniar.mp3") == 61000 && store_shift("/m/konser.flac") == -1500 && store_shift("/m/siniar.mp3") == 0);
    char *t = read_file(file, 10000, NULL); CHECK(t && !strstr(t, "konser")); free(t); /* no names of songs in it */
    store_set_place("/m/konser.flac", 3000000); store_set_place("/m/siniar.mp3", 0); store_init(dir); CHECK(store_place("/m/konser.flac") == 3000000 && store_place("/m/siniar.mp3") == 0);
    /* The ones that were left last are kept. */
    for (int i = 0; i < 99; ++i) { snprintf(name, sizeof(name), "/n/%d", i); store_set_place(name, 1000 + i); } store_set_place("/m/konser.flac", 3100000); for (int i = 99; i < 198; ++i) { snprintf(name, sizeof(name), "/n/%d", i); store_set_place(name, 1000 + i); }
    CHECK(store_place("/m/konser.flac") == 3100000 && store_place("/n/197") == 1197 && store_place("/n/99") == 1099 && store_place("/n/5") == 0, "%d %d %d %d", store_place("/m/konser.flac"), store_place("/n/197"), store_place("/n/99"), store_place("/n/5")); store_init(dir); CHECK(store_place("/m/konser.flac") == 3100000 && store_place("/n/197") == 1197 && store_place("/n/5") == 0);
    static const char *const bad[] = {"", "\n\n", "zz 5\n", "00000000000000aa\n", "00000000000000aa -5\n", "00000000000000aa 99999999999999\n", "00000000000000aa 0\n"}; for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { put(dir, "tempat", bad[i]); store_init(dir); CHECK(store_place("/m/konser.flac") == 0, "%zu", i); store_set_place("/m/konser.flac", 70000 + (int)i); store_init(dir); CHECK(store_place("/m/konser.flac") == 70000 + (int)i, "%zu", i); }
    store_init("/proc/tidak/bisa"); store_set_place("/m/konser.flac", 90000); CHECK(store_place("/m/konser.flac") == 90000); /* a place that can't be written: it is still known until the app is closed */
}

/* No script can be started: what it would have said is empty then, not whatever was there before. */
static void test_script(void)
{
    char out[40] = "masih yang tadi"; struct rlimit was, none; CHECK(getrlimit(RLIMIT_NOFILE, &was) == 0); none = was; none.rlim_cur = 3; CHECK(setrlimit(RLIMIT_NOFILE, &none) == 0);
    int code = run_script("/dev/null", "x", "", out, sizeof(out), 1000, NULL); setrlimit(RLIMIT_NOFILE, &was); CHECK(code == -1 && !out[0], "%d %s", code, out);
    /* A program that the kernel holds isn't waited for forever, and it isn't said that it went well. */
    hw.child_stays = 1; uint64_t t = now_ms(); code = run_script("-c", "echo ada", "x", out, sizeof(out), 1000, NULL); hw.child_stays = 0; t = now_ms() - t; CHECK(code == -1 && !strcmp(out, "ada\n") && t < 6000, "%d %s %d ms", code, out, (int)t); while (waitpid(-1, NULL, 0) > 0);
}

/* That there is one connection more, and that they are connected, is seen at the same moment. Whoever looks in between would leave the sound where it is. */
static atomic_bool looking; static atomic_uint asked_for; static atomic_int too_early;
static void nothing_to_tell(void) {}
static int no_links(char (*list)[18], int max) { (void)list; (void)max; return -1; }
static void *look_all_the_time(void *unused) { while (looking) { bt_status s; bt_get(&s); if (s.joins && s.joins == asked_for && s.state != BT_CONNECTED) ++too_early; } return unused; }
static bool joined(unsigned int n) { bt_status s; for (int i = 0; i < 20000; ++i) { bt_get(&s); if (s.state == BT_CONNECTED && s.joins == n) return true; usleep(200); } return false; }
static void test_joins(const char *root)
{
    char script[400]; bt_status s; pthread_t eyes[3]; snprintf(script, sizeof(script), "%s/bt.sh", root); put(root, "bt.sh", "[ $1 = list ] && printf 'AA:BB:CC:DD:EE:01\\tpaired\\tSatu\\n'\nexit 0\n");
    bt_links = no_links; CHECK(bt_start(script, "/tidak/ada", nothing_to_tell)); bt_turn(true); for (int i = 0; i < 5000; ++i) { bt_get(&s); if (s.state == BT_READY) break; usleep(1000); } CHECK(s.state == BT_READY && s.count == 1);
    looking = true; for (size_t i = 0; i < ARRAY_LEN(eyes); ++i) CHECK(pthread_create(&eyes[i], NULL, look_all_the_time, NULL) == 0);
    for (unsigned int n = 1; n <= 150; ++n) { asked_for = n; bt_connect("AA:BB:CC:DD:EE:01"); if (!joined(n)) { CHECK(false, "%u", n); break; } }
    looking = false; for (size_t i = 0; i < ARRAY_LEN(eyes); ++i) pthread_join(eyes[i], NULL); CHECK(!too_early, "%d", too_early); bt_stop();
}

/* Less light at night. Whatever happens in between, the Disc gets back the light it was set to. */
static void test_light(const char *root)
{
    char memo[400]; snprintf(memo, sizeof(memo), "%s/terang", root); extern uint64_t time_skip; uint64_t was = time_skip; hw.screen = 60; power_times(30, 300, 8); power_init(memo); power_light(20); CHECK(hw.screen == 20, "%d", hw.screen); power_light(35); CHECK(hw.screen == 35);
    time_skip += 21000; power_update(USE_PAUSED); CHECK(hw.screen == 8 && power_screen_dim(), "%d", hw.screen); power_light(10); CHECK(hw.screen <= 10 && hw.screen >= 4 && power_screen_dim(), "%d", hw.screen); power_touch(); CHECK(hw.screen == 10 && !power_screen_dim());
    time_skip += 31000; power_update(USE_PAUSED); CHECK(hw.screen == 0); power_light(25); CHECK(hw.screen == 0 && power_screen_off()); power_wake(false); CHECK(hw.screen == 25); /* nothing lights up by itself */
    power_dark(); power_wake(true); CHECK(hw.screen == 1); power_light(30); CHECK(hw.screen == 1); power_show(); CHECK(hw.screen == 30, "%d", hw.screen);
    power_light(0); CHECK(hw.screen == 60 && !file_exists(memo)); power_light(100); CHECK(hw.screen == 60, "%d", hw.screen); power_light(90); CHECK(hw.screen == 60); /* never brighter than it is set */
    power_light(15); power_restore(); CHECK(hw.screen == 60 && !file_exists(memo)); power_light(15); CHECK(hw.screen == 15); /* back after a look elsewhere */
    /* The program ended without a goodbye: the next one doesn't take the light of the night for what the Disc is set to. */
    { char *kept = read_file(memo, 80, NULL); CHECK(kept); hw.screen = 80; power_init(memo); CHECK(hw.screen == 80 && !file_exists(memo), "%d", hw.screen); if (kept) write_file(memo, kept, strlen(kept)); free(kept); hw.screen = 15; } /* made brighter on the Disc since */
    CHECK(file_exists(memo)); power_init(memo); CHECK(hw.screen == 60 && !file_exists(memo), "%d", hw.screen); power_light(15); power_light(0); CHECK(hw.screen == 60);
    static const char *const bad[] = {"", "x", "%s", "%s 0", "%s -5", "%s 101", "%s 99999999999", "lain 30"}; char id[40]; boot_name(id); CHECK(id[0]); for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { char is[90]; snprintf(is, sizeof(is), bad[i], id); write_file(memo, is, strlen(is)); hw.screen = 45; power_init(memo); CHECK(hw.screen == 45, "%zu: %d", i, hw.screen); power_light(15); power_light(0); CHECK(hw.screen == 45); }
    hw.screen = 5; power_init(memo); power_light(20); CHECK(hw.screen == 5); power_restore(); power_init("/proc/tidak/bisa"); power_light(20); power_restore(); hw.screen = 60; time_skip = was;
}

/* What was chosen for the sound of each pair of headphones, and where music came from lately. */
static void test_sizes(void)
{
    static const struct { uint64_t bytes; const char *id, *en; } is[] = {
        {0, "0 MB", "0 MB"}, {1, "0 MB", "0 MB"}, {49999, "0 MB", "0 MB"}, {50000, "0,1 MB", "0.1 MB"}, {2218604, "2,2 MB", "2.2 MB"}, {3000000, "3 MB", "3 MB"}, {99949999, "99,9 MB", "99.9 MB"}, {99950000, "100 MB", "100 MB"},
        {450400000, "450 MB", "450 MB"}, {999499999, "999 MB", "999 MB"}, {999500000, "1 GB", "1 GB"}, {999949999, "1 GB", "1 GB"}, {999960000, "1 GB", "1 GB"}, {1049960000, "1 GB", "1 GB"}, {38100000000, "38,1 GB", "38.1 GB"}, {127865454592, "128 GB", "128 GB"},
        {999400000000, "999 GB", "999 GB"}, {999500000000, "1 TB", "1 TB"}, {1023990000000, "1 TB", "1 TB"}, {2000398934016, "2 TB", "2 TB"}, {1960000000000, "2 TB", "2 TB"}, {1510000000000, "1,5 TB", "1.5 TB"}, {UINT64_MAX, "18446744 TB", "18446744 TB"}};
    char s[30]; for (size_t i = 0; i < ARRAY_LEN(is); ++i) { text_set(LANG_ID); text_bytes(s, sizeof(s), is[i].bytes); CHECK(!strcmp(s, is[i].id), "%s %s", s, is[i].id); for (int l = LANG_EN; l < LANG_COUNT; ++l) { text_set((language)l); text_bytes(s, sizeof(s), is[i].bytes); CHECK(!strcmp(s, is[i].en), "%s %s", s, is[i].en); } }
    /* Between two units nothing is left out, and nothing looks smaller than what is smaller. */
    text_set(LANG_EN); double before = 0; for (uint64_t b = 900000000; b < 1100000000; b += 777777) { char unit; double n; text_bytes(s, sizeof(s), b); CHECK(sscanf(s, "%lf %c", &n, &unit) == 2 && strlen(s) < 9, "%s", s); n *= unit == 'G' ? 1000 : 1; CHECK(n >= before, "%s after %f", s, before); before = n; } text_set(LANG_ID);
}

static void test_dates(void)
{
    static const char *const week[2][7] = {{"Minggu", "Senin", "Selasa", "Rabu", "Kamis", "Jumat", "Sabtu"}, {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"}}, *const han[7] = {"日", "一", "二", "三", "四", "五", "六"},
        *const months[2][12] = {{"Januari", "Februari", "Maret", "April", "Mei", "Juni", "Juli", "Agustus", "September", "Oktober", "November", "Desember"}, {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}};
    for (int l = 0; l < LANG_COUNT; ++l) for (int w = 0; w < 7; ++w) for (int m = 0; m < 12; ++m) {
        struct tm t = {.tm_wday = w, .tm_mon = m, .tm_mday = 1 + (w * 12 + m) % 31}; char s[80], want[80]; text_set((language)l); text_date(s, sizeof(s), &t);
        if (l < 2) snprintf(want, sizeof(want), "%s, %d %s", week[l][w], t.tm_mday, months[l][m]); else snprintf(want, sizeof(want), "%d月%d日 星期%s", m + 1, t.tm_mday, han[w]);
        CHECK(!strcmp(s, want), "%s bukan %s", s, want); }
    text_set(LANG_ID);
}

static void test_sounds(const char *root)
{
    char dir[300], file[400], name[40]; snprintf(dir, sizeof(dir), "%s/suara-alat", root); snprintf(file, sizeof(file), "%s/suara", dir); store_init(dir); int eq = 3, cross = 1;
    CHECK(!store_sound("usb:PD6", &eq, &cross) && eq == 3 && cross == 1 && !file_exists(file));
    for (int e = -1; e <= 20; ++e) for (int c = 0; c < 4; ++c) { store_set_sound("usb:PD6", e, c); CHECK(store_sound("usb:PD6", &eq, &cross) && eq == e && cross == c, "%d %d: %d %d", e, c, eq, cross); }
    store_set_sound("bluetooth:AA", -1, 0); store_init(dir); CHECK(store_sound("bluetooth:AA", &eq, &cross) && eq == -1 && cross == 0 && store_sound("usb:PD6", &eq, &cross) && eq == 20 && cross == 3 && !store_sound("usb:PD7", &eq, &cross));
    char *t = read_file(file, 10000, NULL); CHECK(t && !strstr(t, "PD6")); free(t);
    static const char *const bad[] = {"", "zz 5\n", "00000000000000aa -5\n", "00000000000000aa 99999\n"}; for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { put(dir, "suara", bad[i]); store_init(dir); CHECK(!store_sound("usb:PD6", &eq, &cross), "%zu", i); }
    for (int i = 0; i < 60; ++i) { snprintf(name, sizeof(name), "usb:%d", i); store_set_sound(name, 5, 1); } CHECK(store_sound("usb:59", &eq, &cross) && store_sound("usb:20", &eq, &cross) && !store_sound("usb:2", &eq, &cross));
    /* Names with anything in them but the end of a row. */
    static recent_source r[STORE_RECENT + 1], back[STORE_RECENT + 1]; memset(r, 0, sizeof(r)); CHECK(store_recent(back, STORE_RECENT) == 0);
    r[0].kind = 4, strcpy(r[0].name, "Malam = 2 %s"); r[1].kind = 0; r[2].kind = 1; memset(r[2].name, 'x', 1023); r[3].kind = 3, strcpy(r[3].name, "  spasi "); store_set_recent(r, 4); CHECK(store_recent(back, STORE_RECENT) == 4 && !memcmp(r, back, sizeof(r)));
    CHECK(store_recent(back, 2) == 2); strcpy(r[0].name, "dua\nbaris"); store_set_recent(r, 2); CHECK(store_recent(back, STORE_RECENT) == 1 && back[0].kind == 0);
    static const char *const odd[] = {"", "\n\n", "x y\n", "-1 a\n", "100 a\n", "4\n"}; for (size_t i = 0; i < ARRAY_LEN(odd); ++i) { put(dir, "riwayat", odd[i]); CHECK(store_recent(back, STORE_RECENT) == 0, "%zu", i); }
    store_init("/proc/tidak/bisa"); store_set_sound("usb:PD6", 4, 2); CHECK(store_sound("usb:PD6", &eq, &cross) && eq == 4 && cross == 2); store_set_recent(r, 1); CHECK(store_recent(back, STORE_RECENT) == 0);
}

static void test_library(const char *root)
{
    char m[300], p[400];
    snprintf(m, sizeof(m), "%s/musik", root);
    snprintf(p, sizeof(p), "%s/B", m), make_dirs(p);
    snprintf(p, sizeof(p), "%s/apps/x", m), make_dirs(p);
    snprintf(p, sizeof(p), "%s/Kosong", m), make_dirs(p);
    put(m, "b2.flac", "FAKE\nms=200000\ntitle=Dua\ngenre=Jazz\nalbum=Alpha\nartist=X\ntrack=2/9\n");
    put(m, "b1.flac", "FAKE\nms=200000\ntitle=Satu\nalbum=alpha\nartist=X\ntrack=1\n");
    put(m, "B/z.mp3", "FAKE\nms=9000\n");
    put(m, "B/rusak.mp3", "ini bukan lagu");
    put(m, "B/nol.wav", "");
    put(m, "apps/x/bunyi.wav", "FAKE\nms=9000\n");
    put(m, "._b1.flac", "x");
    put(m, "catatan.txt", "x");
    put(m, "tab\there.flac", "FAKE\nms=9000\n");
    snprintf(p, sizeof(p), "%s/putar", m);
    CHECK(symlink(m, p) == 0); /* a loop must not hang the scan */
    atomic_int found = 0;
    atomic_bool stop = false;
    library *l = library_scan(m, NULL, &found, &stop);
    CHECK(l && l->track_count == 5 && l->album_count == 2 && found == 5, "%d lagu %d album", l->track_count, l->album_count);
    CHECK(!strcmp(l->tracks[0].title, "Satu") && l->tracks[1].track == 2 && l->albums[0].count == 2);
    CHECK(!strcmp(l->tracks[2].album, "B") && !strcmp(l->tracks[4].title, "z") && l->tracks[4].duration_ms == 9000);
    char index[400];
    snprintf(index, sizeof(index), "%s/indeks", root);
    CHECK(library_save(l, index));
    library *k = library_load(index);
    CHECK(k && k->track_count == 5 && k->album_count == 2 && !strcmp(k->tracks[1].title, "Dua") && !strcmp(k->tracks[1].genre, "Jazz") && k->tracks[4].duration_ms == 9000);
    CHECK(library_find(k, l->tracks[3].path) == 3 && library_find(k, "/x") == -1 && library_find(NULL, "/x") == -1);
    snprintf(p, sizeof(p), "%s/b2.flac", m), unlink(p);
    library *n = library_scan(m, k, NULL, &stop);
    CHECK(n && n->track_count == 4 && !strcmp(n->tracks[0].title, "Satu"));
    library_free(n);
    stop = true;
    n = library_scan(m, k, NULL, &stop);
    CHECK(n && n->track_count == 0);
    library_free(n);
    stop = false;
    n = library_scan("/tidak/ada", NULL, NULL, &stop);
    CHECK(n && n->track_count == 0 && n->album_count == 0);
    library_free(n);
    size_t len;
    char *data = read_file(index, 1 << 20, &len);
    srand(3);
    for (int i = 0; i < 300; ++i) { /* damaged index */
        size_t cut = (size_t)rand() % len;
        char *b = malloc(cut + 1);
        memcpy(b, data, cut);
        for (int d = 0; d < 5 && cut > 20; ++d)
            b[17 + (size_t)rand() % (cut - 17)] = (char)(rand() % 3 ? '\t' : rand());
        write_file(index, b, cut);
        free(b);
        library_free(library_load(index));
    }
    free(data);
    library_free(l);
    library_free(k);
}

/* An index as this and the version before wrote it: one song in each row, named "album/title", and when it came onto the card. */
static library *library_of(const char *root, const char *const *songs, const long long *added, int count)
{
    char p[400], *t = NULL; size_t n = 0; snprintf(p, sizeof(p), "%s/indeks-uji", root); FILE *f = open_memstream(&t, &n); fprintf(f, "rimakata-index 4\n");
    for (int i = 0; i < count; ++i) {
        const char *slash = strchr(songs[i], '/'); fprintf(f, "/m/%s.flac\t10\t20\t1\t%d\t200000\t%s\tX\t%.*s\tX\tPop", songs[i], atoi(slash + 1), slash + 1, (int)(slash - songs[i]), songs[i]);
        if (added) fprintf(f, "\t%lld", added[i]);
        fputc('\n', f);
    }
    fclose(f); if (!write_file(p, t, n)) exit(2); free(t); return library_load(p);
}
static const char *newest_of(const library *l, int most)
{
    static char out[600]; out[0] = '\0'; int n = -1, *t = library_newest(l, most, &n); size_t used = 0;
    for (int i = 0; t && i < n; ++i) used += (size_t)snprintf(out + used, sizeof(out) - used, "%s%s", i ? " " : "", l->tracks[t[i]].title);
    free(t); return n < 0 || n > most ? "salah hitung" : out;
}

static char music_folder[300]; static int folders_until;
static void pull_out(void) { if (--folders_until) return; char away[330]; snprintf(away, sizeof(away), "%s-lepas", music_folder); CHECK(rename(music_folder, away) == 0 && mkdir(music_folder, 0700) == 0); }

/* What came onto the card last comes first, but an album stays an album: its songs in their own order. */
/* Songs that are still on the card never leave the collection because a folder couldn't be read for once. */
static void test_unread(const char *root)
{
    char m[300], p[400]; snprintf(m, sizeof(m), "%s/baca", root); atomic_bool stop = false; atomic_int found = 0;
    static const char *const dirs[] = {"Satu", "Dua", "Dua/Dalam"}; for (int d = 0; d < 3; ++d) { snprintf(p, sizeof(p), "%s/%s", m, dirs[d]); make_dirs(p); for (int i = 0; i < 4; ++i) { char name[60], tags[100]; snprintf(name, sizeof(name), "%s/%d lagu.flac", dirs[d], i); snprintf(tags, sizeof(tags), "FAKE\nms=9000\ntitle=T%d%d\nalbum=A%d\nartist=X\n", d, i, d); put(m, name, tags); } } put(m, "Dua/daftar.m3u8", "0 lagu.flac\n");
    library *all = library_scan(m, NULL, NULL, &stop); CHECK(all && all->track_count == 12 && all->list_count == 1); for (int i = 0; i < 12; ++i) all->tracks[i].added = 1000 + i;
    static const char *const hides[] = {"2 lagu", "Dalam", "Dua", "daftar", "lagu"}; for (int i = 0; i < 5; ++i) { hw.hides = hides[i]; library *l = library_scan(m, all, &found, &stop); hw.hides = NULL; bool same = l && l->track_count == 12 && l->list_count == 1 && found == 12; for (int k = 0; same && k < 12; ++k) same = !strcmp(l->tracks[k].path, all->tracks[k].path) && l->tracks[k].added == all->tracks[k].added; CHECK(same, "%s: %d lagu, %d daftar", hides[i], l ? l->track_count : -1, l ? l->list_count : -1); library_free(l); }
    static const char *const shuts[] = {"Satu", "Dua", "Dalam"}; for (int i = 0; i < 3; ++i) { hw.shuts = shuts[i]; library *l = library_scan(m, all, NULL, &stop); hw.shuts = NULL; CHECK(l && l->track_count == 12 && l->list_count == 1, "%s: %d lagu", shuts[i], l ? l->track_count : -1); library_free(l); }
    /* It can't even be told whether they are there: what is known of them stays. */
    char was[400], away[400]; snprintf(was, sizeof(was), "%s/Satu", m); snprintf(away, sizeof(away), "%s/lain", root); CHECK(rename(was, away) == 0 && symlink("Satu", was) == 0); library *l = library_scan(m, all, NULL, &stop); CHECK(l && l->track_count == 12 && !strcmp(l->tracks[0].title, all->tracks[0].title)); library_free(l); unlink(was);
    /* Gone is gone: a folder that was taken away, a song that moved, and one whose name got other capitals is there once. */
    l = library_scan(m, all, NULL, &stop); CHECK(l && l->track_count == 8); library_free(l); CHECK(rename(away, was) == 0); char a[500], b[500]; snprintf(a, sizeof(a), "%s/Satu/1 lagu.flac", m); snprintf(b, sizeof(b), "%s/Dua/pindah.flac", m); CHECK(rename(a, b) == 0); l = library_scan(m, all, NULL, &stop); CHECK(l && l->track_count == 12 && library_find(l, a) < 0 && library_find(l, b) >= 0); library_free(l); CHECK(rename(b, a) == 0);
    snprintf(b, sizeof(b), "%s/Satu/1 LAGU.flac", m); CHECK(rename(a, b) == 0 && symlink("1 LAGU.flac", a) == 0); l = library_scan(m, all, NULL, &stop); CHECK(l && l->track_count == 12 && library_find(l, a) < 0 && library_find(l, b) >= 0, "%d", l ? l->track_count : -1); library_free(l); unlink(a); CHECK(link(b, a) == 0); hw.hides = "1 lagu"; l = library_scan(m, all, NULL, &stop); hw.hides = NULL; CHECK(l && l->track_count == 12 && library_find(l, b) >= 0 && library_find(l, a) < 0, "%d: dua kali", l ? l->track_count : -1); library_free(l); library_free(all);
    /* The same with letters that only a card knows the capitals of. */
    static const char *const names[][2] = {{"\xC3\xA9lan", "\xC3\x89lan"}, {"\xD0\xBC\xD1\x83\xD0\xB7\xD1\x8B\xD0\xBA\xD0\xB0", "\xD0\x9C\xD1\x83\xD0\xB7\xD1\x8B\xD0\xBA\xD0\xB0"}};
    for (int i = 0; i < 2; ++i) {
        snprintf(m, sizeof(m), "%s/huruf%d", root, i); snprintf(a, sizeof(a), "%s/%s", m, names[i][0]); snprintf(b, sizeof(b), "%s/%s", m, names[i][1]); make_dirs(a); put(a, "1.flac", "FAKE\nms=9000\ntitle=satu\nalbum=S\nartist=X\n"); put(a, "2.flac", "FAKE\nms=9000\ntitle=dua lagi\nalbum=S\nartist=X\n"); put(a, "d.m3u8", "1.flac\n");
        all = library_scan(m, NULL, NULL, &stop); CHECK(all && all->track_count == 2 && all->list_count == 1); all->tracks[0].added = 1000; all->tracks[1].added = 2000; CHECK(rename(a, b) == 0 && symlink(names[i][1], a) == 0);
        l = library_scan(m, all, NULL, &stop); CHECK(l && l->track_count == 2 && l->list_count == 1, "%d lagu, %d daftar", l ? l->track_count : -1, l ? l->list_count : -1); CHECK(l && l->tracks[0].added + l->tracks[1].added == 3000 && strstr(l->tracks[0].path, names[i][1])); library_free(l); library_free(all);
    }
}

/* One album stays one album, whatever some of its songs don't say, and two of the same name stay two. */
static void test_same_name(const char *root)
{
    char m[300], p[400]; snprintf(m, sizeof(m), "%s/nama", root); atomic_bool stop = false; static const struct { const char *file, *artist; } songs[] = {{"a/1.flac", "Xenia"}, {"b/1.flac", ""}, {"b/2.flac", "Xenia"}, {"c/1.flac", "Abba"}, {"c/2.flac", ""}, {"d/1.flac", ""}, {"d/2.flac", ""}, {"e/1.flac", "Queen"}, {"f/1.flac", "Xenia"}, {"f/2.flac", ""}};
    for (size_t i = 0; i < ARRAY_LEN(songs); ++i) { char tags[200]; snprintf(p, sizeof(p), "%s/%.1s", m, songs[i].file); make_dirs(p); snprintf(tags, sizeof(tags), "FAKE\nms=9000\ntitle=%s\nalbum=Greatest Hits\nalbum_artist=%s\n", songs[i].file, songs[i].artist); put(m, songs[i].file, tags); }
    library *l = library_scan(m, NULL, NULL, &stop); CHECK(l && l->track_count == 10 && l->album_count == 4, "%d album", l ? l->album_count : -1); int xenia = 0; for (int i = 0; l && i < 10; ++i) for (int k = 0; k < 10; ++k) { char d = path_name(l->tracks[i].path)[-2], e = path_name(l->tracks[k].path)[-2]; bool x = strchr("abf", d) != NULL, y = strchr("abf", e) != NULL; bool one = l->tracks[i].group == l->tracks[k].group; CHECK(one == (d == e || (x && y)), "%c %c", d, e); xenia += x && y && one; } CHECK(xenia == 25); library_free(l);
}

static void test_newest(const char *root)
{
    enum { DAY = 86400, HOUR = 3600 }; const long long t = 1790000000;
    static const char *const songs[] = {"Biru/1a", "Biru/2b", "Biru/3c", "Abu/1d", "Abu/2e", "Cokelat/1f"};
    long long added[] = {t + 20, t + 10, t + 30, t + DAY, t + DAY + 9, t - DAY}; library *l = library_of(root, songs, added, 6);
    CHECK(l && l->track_count == 6 && l->tracks[l->albums[1].first].added == t + 20); CHECK(!strcmp(newest_of(l, 100), "1d 2e 1a 2b 3c 1f"), "%s", newest_of(l, 100));
    CHECK(!strcmp(newest_of(l, 3), "1d 2e 1a"), "%s", newest_of(l, 3)); CHECK(!strcmp(newest_of(l, 0), "")); library_free(l);
    /* One song that was added to an old album later: that one is new, the album isn't. Albums that came one after the other: the last one first. */
    long long later[] = {t, t + 1, t + 2 * DAY, t + 5, t + 6, t + 60}; l = library_of(root, songs, later, 6); CHECK(!strcmp(newest_of(l, 100), "3c 1f 1d 2e 1a 2b"), "%s", newest_of(l, 100)); library_free(l);
    /* A slow card takes its time for a big album, all at the same second is fine too, and so is a date that nobody can mean. */
    long long slow[] = {t, t + HOUR - 1, t + 2 * HOUR - 2, t + 7, t + 7, t + 7}; l = library_of(root, songs, slow, 6); CHECK(!strcmp(newest_of(l, 100), "1a 2b 3c 1d 2e 1f"), "%s", newest_of(l, 100)); library_free(l);
    long long odd[] = {-5, 0, 9000000000000000000LL, 0, 0, -9000000000000000000LL}; l = library_of(root, songs, odd, 6); CHECK(l != NULL && strlen(newest_of(l, 100)) == 17, "%s", newest_of(l, 100)); library_free(l);
    int n = 9, *none = library_newest(NULL, 100, &n); CHECK(n == 0); free(none);

    /* The version before didn't write down when a song came. What it knew is kept, and the date is taken from the card at the next look. */
    char m[300], p[400], index[400]; snprintf(m, sizeof(m), "%s/baru", root); snprintf(p, sizeof(p), "%s/Lama", m); make_dirs(p); snprintf(index, sizeof(index), "%s/indeks-lama", root); atomic_bool stop = false;
    put(m, "Lama/01 satu.flac", "FAKE\nms=9000\ntitle=Satu\nalbum=Lama\ntrack=1\n"); put(m, "Lama/02 dua.flac", "FAKE\nms=9000\ntitle=Dua\nalbum=Lama\ntrack=2\n");
    library *a = library_scan(m, NULL, NULL, &stop); struct stat s; CHECK(a && a->track_count == 2 && stat(a->tracks[0].path, &s) == 0 && a->tracks[0].added == s.st_ctime && s.st_ctime > 1600000000);
    char old[1500]; int used = snprintf(old, sizeof(old), "rimakata-index 4\n"); for (int i = 0; i < 2; ++i) used += snprintf(old + used, sizeof(old) - used, "%s\t%lld\t%lld\t1\t%d\t9000\tDari indeks %d\t\tLama\t\t\n", a->tracks[i].path, (long long)a->tracks[i].size, (long long)a->tracks[i].mtime, i + 1, i);
    write_file(index, old, strlen(old)); library *b = library_load(index); CHECK(b && b->track_count == 2 && b->tracks[0].added == 0); library *c = library_scan(m, b, NULL, &stop);
    CHECK(c && c->track_count == 2 && !strcmp(c->tracks[0].title, "Dari indeks 0") && c->tracks[0].added == s.st_ctime, "%s", c ? c->tracks[0].title : "-"); /* not read again */
    CHECK(library_save(c, index)); library_free(b); b = library_load(index); CHECK(b && b->tracks[1].added == c->tracks[1].added && b->tracks[1].added); library_free(c);
    { char *kept = read_file(index, 5000, NULL); CHECK(kept && !strncmp(kept, old, strlen("rimakata-index 4\n")) && strstr(kept, "\tDari indeks 0\t\tLama\t\t\t1"), "%s", kept ? kept : "-"); free(kept); } /* whoever goes back to 1.6.0 doesn't wait for all songs to be read again */
    /* A Mac takes the old date of a file along to the card. What wasn't there the last time is still newer than all that was, */
    for (int i = 0; i < 2; ++i) b->tracks[i].added = s.st_ctime + 5 * DAY; put(m, "Lama/00 tiga.flac", "FAKE\nms=9000\ntitle=Tiga\nalbum=Tamu\ntrack=1\n");
    c = library_scan(m, b, NULL, &stop); int k = -1; for (int i = 0; c && i < c->track_count; ++i) if (!strcmp(c->tracks[i].title, "Tiga")) k = i; CHECK(c && c->track_count == 3 && k >= 0 && c->tracks[k].added > s.st_ctime + 5 * DAY && !strncmp(newest_of(c, 9), "Tiga ", 5), "%s", c ? newest_of(c, 9) : "-");
    CHECK(c && c->tracks[(k + 1) % 3].added == s.st_ctime + 5 * DAY && c->tracks[(k + 2) % 3].added == s.st_ctime + 5 * DAY); /* the others keep theirs */
    /* but a song that only went to another folder isn't new. Without tags its album has the name of the folder, and that is another one now. */
    put(m, "Lama/05 polos.flac", "FAKE\nms=9000\n"); library_free(c); c = library_scan(m, b, NULL, &stop); for (int i = 0; c && i < c->track_count; ++i) c->tracks[i].added = s.st_ctime + 5 * DAY;
    char from[500], to[500]; snprintf(from, sizeof(from), "%s/Lama/02 dua.flac", m); snprintf(to, sizeof(to), "%s/Pindah", m); make_dirs(to); snprintf(to, sizeof(to), "%s/Pindah/02 dua.flac", m); CHECK(rename(from, to) == 0);
    snprintf(from, sizeof(from), "%s/Lama/05 polos.flac", m); char plain[500]; snprintf(plain, sizeof(plain), "%s/Pindah/05 polos.flac", m); CHECK(rename(from, plain) == 0);
    library *d = library_scan(m, c, NULL, &stop); k = library_find(d, to); CHECK(k >= 0 && d->tracks[k].added == s.st_ctime + 5 * DAY && !strcmp(d->tracks[k].title, "Dua"), "%s", k >= 0 ? d->tracks[k].title : "-");
    k = library_find(d, plain); CHECK(k >= 0 && d->tracks[k].added == s.st_ctime + 5 * DAY && !strcmp(d->tracks[k].album, "Pindah"), "%s", k >= 0 ? d->tracks[k].album : "-");
    /* A copy next to the first one is new: that one is still there. */
    char copy[1100]; snprintf(copy, sizeof(copy), "mkdir -p '%s/Salinan' && cp -p '%s/Lama/01 satu.flac' '%s/Salinan/'", m, m, m); CHECK(system(copy) == 0); snprintf(to, sizeof(to), "%s/Salinan/01 satu.flac", m);
    library *e = library_scan(m, d, NULL, &stop); k = library_find(e, to); CHECK(k >= 0 && e->tracks[k].added > s.st_ctime + 5 * DAY); library_free(a); library_free(b); library_free(c); library_free(d); library_free(e);

    /* One more song for the album that came last: only that one is new, although its date is as old as theirs. */
    snprintf(m, sizeof(m), "%s/tamu", root); snprintf(p, sizeof(p), "%s/Biru", m); make_dirs(p); put(m, "Biru/1.flac", "FAKE\nms=9000\ntitle=1a\nalbum=Biru\ntrack=1\n"); put(m, "Biru/2.flac", "FAKE\nms=9000\ntitle=2b\nalbum=Biru\ntrack=2\n");
    a = library_scan(m, NULL, NULL, &stop); long long ahead = (long long)time(NULL) + 5 * DAY; for (int i = 0; a && i < a->track_count; ++i) a->tracks[i].added = ahead;
    put(m, "Biru/3.flac", "FAKE\nms=9000\ntitle=3c\nalbum=Biru\ntrack=3\n"); b = library_scan(m, a, NULL, &stop); CHECK(!strcmp(newest_of(b, 9), "3c 1a 2b"), "%s", newest_of(b, 9));
    /* A card doesn't care about capitals, and there the old name leads to the same song. So a folder or a song with other capitals isn't new either. */
    char ways[2000]; snprintf(ways, sizeof(ways), "cd '%s' && mv Biru BIRU && ln -s BIRU Biru && mv BIRU/2.flac BIRU/2.FLAC && ln -s 2.FLAC BIRU/2.flac", m); CHECK(system(ways) == 0); long long last = 0; for (int i = 0; b && i < b->track_count; ++i) if (b->tracks[i].added > last) last = b->tracks[i].added;
    c = library_scan(m, b, NULL, &stop); CHECK(c && c->track_count == 3 && !strcmp(newest_of(c, 9), "3c 1a 2b"), "%s", newest_of(c, 9)); for (int i = 0; c && i < c->track_count; ++i) CHECK(c->tracks[i].added <= last, "%d", i);
    /* Another card: its songs have dates of their own, and that all of them are older than what the first one had means nothing. One song that both have doesn't make it the same card. */
    static const char *const elsewhere[] = {"Lain/1x", "Lain/2y", "Lain/3z"}; long long far[] = {ahead, ahead, ahead}; library_free(a); a = library_of(root, elsewhere, far, 3);
    for (int common = 0; common < 2; ++common) {
        if (common) { char one[500]; snprintf(one, sizeof(one), "%s/BIRU/1.flac", m); free(a->tracks[0].path); a->tracks[0].path = strdup(one); }
        library_free(b); b = library_scan(m, a, NULL, &stop); CHECK(b && b->track_count == 3); int own = 0; for (int i = 0; b && i < b->track_count; ++i) own += stat(b->tracks[i].path, &s) == 0 && b->tracks[i].added == s.st_ctime; CHECK(own == 3 - common, "%d", own);
    }
    /* The card is pulled out while its folders are read: a part of the songs is worse than none, for with none the app keeps what it knows. */
    for (int i = 0; i < 6; ++i) { char name[400]; snprintf(name, sizeof(name), "%s/Map%d", m, i); make_dirs(name); snprintf(name, sizeof(name), "Map%d/1.flac", i); put(m, name, "FAKE\nms=9000\n"); }
    snprintf(music_folder, sizeof(music_folder), "%s", m); folders_until = 5; hw.on_folder = pull_out; library_free(b); b = library_scan(m, NULL, NULL, &stop); hw.on_folder = NULL; CHECK(folders_until <= 0 && b && b->track_count == 0 && b->list_count == 0, "%d", b ? b->track_count : -1);
    library_free(a); library_free(b); library_free(c);
}

static const char *plays_of(const library *l, int most)
{
    static char out[600]; out[0] = '\0'; int n = -1, *t = plays_tracks(l, most, 0, &n); size_t used = 0;
    for (int i = 0; t && i < n; ++i) used += (size_t)snprintf(out + used, sizeof(out) - used, "%s%s", i ? " " : "", l->tracks[t[i]].title);
    free(t); return n < 0 || n > most ? "salah hitung" : out;
}

/* How often each song was heard: the most often first, and of two alike the one that was heard last. */
/* A shuffled queue is the same one when the app is opened again. */
static const char *queue_text(void) { static char s[2][400]; static int k; k = !k; size_t n = 0; s[k][0] = 0; for (int i = 0; i < queue_count(); ++i) n += (size_t)snprintf(s[k] + n, 400 - n, "%d ", queue_track(i)); return s[k]; }
static void test_order(void)
{
    int t[40]; for (int i = 0; i < 40; ++i) t[i] = 100 + i; queue_clear(); queue_set_shuffle(false); CHECK(queue_set(t, 40, 7) && queue_mixed().count == 0);
    queue_set_shuffle(true); queue_order o = queue_mixed(); char was[400]; snprintf(was, sizeof(was), "%s", queue_text()); CHECK(o.count == 40 && o.first == 7 && queue_current() == 107 && queue_at() == 0);
    queue_step(1, false); queue_step(1, false); int now = queue_current(); CHECK(queue_mixed().seed == o.seed && queue_mixed().first == 7); queue_clear(); CHECK(queue_mixed().count == 0); CHECK(queue_set_again(t, 40, now - 100, o) && !strcmp(queue_text(), was), "%s lalu %s", was, queue_text()); CHECK(queue_at() == 2 && queue_current() == now); CHECK(!memcmp(&(queue_order){queue_mixed().seed, queue_mixed().first, queue_mixed().count}, &o, sizeof(o)));
    /* Every song once, and without shuffle the old order comes back. */
    bool seen[40] = {0}; for (int i = 0; i < 40; ++i) { int k = queue_track(i) - 100; CHECK(k >= 0 && k < 40 && !seen[k]); if (k >= 0 && k < 40) seen[k] = true; } queue_set_shuffle(false); CHECK(queue_current() == now && queue_at() == now - 100 && queue_track(0) == 100 && queue_track(39) == 139 && queue_mixed().count == 0);
    /* Chosen while shuffle is on; and never the same order twice in a row. */
    queue_set_shuffle(true); queue_set(t, 40, 20); o = queue_mixed(); snprintf(was, sizeof(was), "%s", queue_text()); CHECK(o.first == 20 && queue_current() == 120); queue_set(t, 40, 20); CHECK(strcmp(was, queue_text())); CHECK(queue_set_again(t, 40, 20, o) && !strcmp(was, queue_text()) && queue_at() == 0);
    /* Other songs by now, or nonsense: shuffled afresh, from the one that plays. */
    CHECK(queue_set_again(t, 39, 5, o) && queue_count() == 39 && queue_current() == 105 && queue_at() == 0); static const queue_order bad[] = {{1, -1, 40}, {1, 40, 40}, {0, 0, 40}, {5, 3, 0}, {7, 0, -40}}; for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { CHECK(queue_set_again(t, 40, 5, bad[i]) && queue_count() == 40 && queue_current() == 105, "%zu", i); }
    queue_set_shuffle(false); CHECK(queue_set_again(t, 40, 5, o) && queue_at() == 5 && queue_track(0) == 100 && !queue_set_again(t, 0, 0, o)); queue_set_shuffle(true); for (int n = 1; n < 4; ++n) { queue_set(t, n, n - 1); o = queue_mixed(); snprintf(was, sizeof(was), "%s", queue_text()); CHECK(queue_set_again(t, n, n - 1, o) && !strcmp(was, queue_text()), "%d", n); }
    /* What was put in by hand isn't known the next time, so the count tells that it is another queue. */
    queue_set(t, 40, 0); queue_insert(300); queue_set_shuffle(false); queue_set_shuffle(true); CHECK(queue_mixed().count == 41); queue_set_shuffle(false); queue_clear();
}

/* What is in a folder, as "[name songs]" for the folders and then the files. */
static const char *inside(const library *l, const char *path)
{
    static char s[4000]; size_t n = 0; s[0] = 0; folders f = folders_in(l, path); for (int i = 0; i < f.count; ++i) n += (size_t)snprintf(s + n, sizeof(s) - n, "[%s %d] ", f.list[i].name, f.list[i].songs); folders_free(&f); CHECK(!f.count && !f.list);
    int count, *t = folders_tracks(l, path, &count); for (int i = 0; i < count; ++i) n += (size_t)snprintf(s + n, sizeof(s) - n, "%s|", path_name(l->tracks[t[i]].path)); free(t); return s;
}
static const char *top_of(const library *l) { static char s[1024]; folders_top(l, "/m", s, sizeof(s)); return s; }
static void test_folders(const char *root)
{
    static const char *const songs[] = {"Z/10 a", "Z/2 b", "Z/01 c", "Z/CD 10/1 y", "Z/CD 2/1 x", "Z/cd 1/2 w", "Z/cd 1/1 v", "Zebra/1 z", "A/Satu/Dua/1 q", "雨/1 r", "A/Satu/2 p"}; library *l = library_of(root, songs, NULL, 11);
    CHECK(!strcmp(inside(l, "/m"), "[A 2] [Z 7] [Zebra 1] [雨 1] "), "%s", inside(l, "/m")); CHECK(!strcmp(inside(l, "/m/Z"), "[cd 1 2] [CD 2 1] [CD 10 1] 01 c.flac|2 b.flac|10 a.flac|"), "%s", inside(l, "/m/Z")); CHECK(!strcmp(inside(l, "/m/A"), "[Satu 2] "), "%s", inside(l, "/m/A")); CHECK(!strcmp(inside(l, "/m/A/Satu"), "[Dua 1] 2 p.flac|"), "%s", inside(l, "/m/A/Satu"));
    CHECK(!strcmp(inside(l, "/m/Z/CD 2"), "1 x.flac|") && !strcmp(inside(l, "/m/雨"), "1 r.flac|") && !strcmp(inside(l, "/m/Tidak ada"), "") && !strcmp(inside(l, "/m/Z/CD"), "") && !strcmp(inside(l, "/m/Z/10 a.flac"), "") && !strcmp(inside(l, ""), "[m 11] "));
    int count, *t = folders_tracks(l, "/m/Z/", &count); static const char *const all[] = {"1 v", "2 w", "1 x", "1 y", "01 c", "2 b", "10 a"}; CHECK(count == 7); for (int i = 0; i < count && i < 7; ++i) CHECK(!strncmp(path_name(l->tracks[t[i]].path), all[i], strlen(all[i])), "%d: %s", i, l->tracks[t[i]].path); free(t);
    t = folders_tracks(l, "/m/", &count); CHECK(count == 11); free(t); t = folders_tracks(l, "/m/Tidak ada/", &count); CHECK(count == 0); free(t);
    CHECK(!strcmp(top_of(l), "/m")); library_free(l);
    /* Everything in one folder: nobody wants to open that one first each time. But a folder that also has a song is a page of its own. */
    static const char *const deep[] = {"Musik/FLAC/A/1a", "Musik/FLAC/B/1b"}, *const one[] = {"Musik/1a", "Musik/2b"}, *const mixed[] = {"Musik/FLAC/A/1a", "Musik/1b"}; l = library_of(root, deep, NULL, 2); CHECK(!strcmp(top_of(l), "/m/Musik/FLAC"), "%s", top_of(l)); library_free(l);
    l = library_of(root, one, NULL, 2); CHECK(!strcmp(top_of(l), "/m/Musik") && !strcmp(inside(l, "/m/Musik"), "1a.flac|2b.flac|"), "%s", top_of(l)); library_free(l); l = library_of(root, mixed, NULL, 2); CHECK(!strcmp(top_of(l), "/m/Musik"), "%s", top_of(l)); library_free(l);
    CHECK(!strcmp(top_of(NULL), "/m") && !strcmp(inside(NULL, "/m"), ""));
    /* Names that count in their own ways. */
    static const char *const odd[] = {"X/1a", "X/01a", "X/1", "X/a", "X/", "X/007", "X/7", "X/99999999999999999999999 b", "X/100000000000000000000000 a", "X/A1b", "X/a1B", "X/_x"}; l = library_of(root, odd, NULL, 12); char first[4000]; snprintf(first, sizeof(first), "%s", inside(l, "/m/X")); CHECK(strstr(first, "99999999999999999999999 b") && strstr(first, "99999999999999999999999 b") < strstr(first, "100000000000000000000000 a"), "%s", first); library_free(l);
    static const char *back[12]; for (int i = 0; i < 12; ++i) back[i] = odd[11 - i]; l = library_of(root, back, NULL, 12); CHECK(!strcmp(inside(l, "/m/X"), first), "%s lalu %s", first, inside(l, "/m/X")); library_free(l); /* the same order however they are found */
}

static void test_plays(const char *root)
{
    static const char *const songs[] = {"A/1a", "A/2b", "A/3c", "A/4d", "A/5e"}; library *l = library_of(root, songs, NULL, 5); char p[400]; snprintf(p, sizeof(p), "%s/putaran", root);
    const char *name[5]; for (int i = 0; i < 5; ++i) name[i] = l->tracks[i].path;
    plays_start(p); CHECK(!strcmp(plays_of(l, 50), "") && !file_exists(p));
    plays_count(name[1]); plays_count(name[3]); plays_count(name[1]); plays_count("/m/sudah/tidak/ada.flac"); plays_count(name[0]); CHECK(!strcmp(plays_of(l, 50), "2b 1a 4d"), "%s", plays_of(l, 50)); CHECK(!strcmp(plays_of(l, 2), "2b 1a") && !strcmp(plays_of(l, 0), ""));
    plays_stop(); CHECK(!strcmp(plays_of(l, 50), "")); plays_start(p); CHECK(!strcmp(plays_of(l, 50), "2b 1a 4d"), "%s", plays_of(l, 50)); plays_count(name[3]); CHECK(!strcmp(plays_of(l, 50), "4d 2b 1a"), "%s", plays_of(l, 50));
    char *t = read_file(p, 10000, NULL); CHECK(t && !strstr(t, "flac")); free(t); /* no names of songs in it */ CHECK(!strcmp(plays_of(NULL, 50), ""));
    /* A file that can't be read just then isn't an empty one: it stays as it is. */
    plays_stop(); t = read_file(p, 10000, NULL); struct rlimit files, few; getrlimit(RLIMIT_NOFILE, &files); few = files; few.rlim_cur = 3; setrlimit(RLIMIT_NOFILE, &few); plays_start(p); setrlimit(RLIMIT_NOFILE, &files); plays_count(name[2]); CHECK(!strcmp(plays_of(l, 50), "3c"), "%s", plays_of(l, 50)); plays_stop();
    char *still = read_file(p, 10000, NULL); CHECK(t && still && !strcmp(t, still), "%s", still ? still : "hilang"); free(t); free(still); plays_start(p); CHECK(!strcmp(plays_of(l, 50), "4d 2b 1a"), "%s", plays_of(l, 50));
    /* What was heard a long time ago gives way: a new favourite isn't kept waiting by an old one. */
    char row[200]; snprintf(row, sizeof(row), "%016llx 998 7\n%016llx 1 8\n", (unsigned long long)hash_text(name[4]), (unsigned long long)hash_text(name[1])); write_file(p, row, strlen(row)); plays_start(p); plays_count(name[2]); plays_count(name[3]); plays_stop(); plays_start(p);
    CHECK(!strcmp(plays_of(l, 50), "5e 4d"), "%s", plays_of(l, 50)); /* what was heard only once is forgotten then, but never the one that was heard just now */ plays_stop();
    plays_start("/proc/tidak/putaran"); for (int i = 0; i < 700; ++i) plays_count(name[4]); for (int i = 0; i < 520; ++i) plays_count(name[2]); CHECK(!strcmp(plays_of(l, 50), "3c 5e"), "%s", plays_of(l, 50)); plays_stop();
    /* More songs than it wants to remember: the ones that were heard least go. */
    for (int i = 0; i < 9; ++i) plays_count(name[4]); /* not started: nothing is counted */ plays_start("/proc/tidak/putaran"); for (int i = 0; i < 6; ++i) plays_count(name[0]); for (int i = 0; i < 2600; ++i) { char s[40]; snprintf(s, sizeof(s), "/m/%d.flac", i); plays_count(s); } CHECK(!strncmp(plays_of(l, 50), "1a", 2), "%s", plays_of(l, 50)); plays_stop();
    /* A damaged file. */
    static const char *const bad[] = {"", "\n\n", "zz 1 1\n", "00000000000000aa\n", "00000000000000aa -3 1\n", "00000000000000aa 99999999999999999999 1\n", "00000000000000aa 1", "\xff\xfe\x01 1 1\n"};
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { write_file(p, bad[i], strlen(bad[i])); plays_start(p); plays_count(name[2]); CHECK(!strcmp(plays_of(l, 50), "3c"), "%zu: %s", i, plays_of(l, 50)); plays_stop(); }
    srand(11); for (int i = 0; i < 40; ++i) { char junk[200]; for (int q = 0; q < 200; ++q) junk[q] = "0123456789abcdef \n-x"[rand() % 20]; write_file(p, junk, 200); plays_start(p); plays_count(name[rand() % 5]); free(strdup(plays_of(l, 50))); plays_stop(); } library_free(l);
}

/* The Disc doesn't know what time it is; those who answer on the internet do. */
extern atomic_bool test_clock_lost;
static int clock_of_day(void) { struct tm t; return clock_local(&t) ? t.tm_hour * 60 + t.tm_min : -1; }
static bool today_is(const char *s) { struct tm t; char is[80]; if (!clock_local(&t)) return false; text_date(is, sizeof(is), &t); return !strcmp(is, s); }
static void test_clock(const char *root)
{
#define SAID "HTTP/1.1 200 OK\r\nServer: x\r\nDate: Wed, 28 Dec 2033 14:45:57 GMT\r\nContent-Length: 2\r\n"
    const long long then = 2019393957; char p[400]; snprintf(p, sizeof(p), "%s/jam", root); setenv("TZ", "WIB-7", 1); tzset(); test_clock_lost = true; clock_start(p); CHECK(clock_now() == 0 && clock_of_day() == -1 && !file_exists(p)); /* nobody has said it yet */
    static const char *const no[] = {"", "HTTP/1.1 200 OK\r\n", "Date: Wed, 28 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nX-Date: Wed, 28 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nLast-Modified: Wed, 28 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate:\r\n",
        "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:45:57\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:45:57 +0700\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dex 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 24:45:57 GMT\r\n",
        "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:60:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 00 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 32 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, -8 Dec 2033 14:45:57 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Sunday, 06-Nov-94 08:49:37 GMT\r\n",
        "HTTP/1.1 200 OK\r\nDate: Sun, 01 Mar 2020 12:10:00 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Tue, 19 Jan 2038 03:14:08 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Fri, 31 Dec 9999 23:59:59 GMT\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:45:57 GMTX\r\n", "HTTP/1.1 200 OK\r\nDate: Wed, 28 JanFebDec 2033 14:45:57 GMT\r\n"};
    for (size_t i = 0; i < ARRAY_LEN(no); ++i) { clock_hear(no[i], clock_awake()); CHECK(clock_now() == 0, "%zu: %lld", i, (long long)clock_now()); } CHECK(!file_exists(p));
    clock_hear(SAID, clock_awake() - 3000); long long now = clock_now(); CHECK(now >= then + 3 && now <= then + 4, "%lld", now - then); CHECK(clock_of_day() == 21 * 60 + 46 && today_is("Rabu, 28 Desember"), "%d", clock_of_day()); /* it took three seconds until it was read, and here it is seven hours later */
    clock_hear(no[3], clock_awake()); clock_hear(no[16], clock_awake()); CHECK(clock_now() >= then + 3); /* and that stays */
    /* The next one puts it right. Small letters are the same, and there may be more blanks. */
    clock_hear("HTTP/1.1 404 Not Found\r\ndate:   Thu, 29 Dec 2033 17:00:00 GMT \r\n", clock_awake()); CHECK(clock_of_day() == 0 && today_is("Jumat, 30 Desember"), "%d", clock_of_day()); setenv("TZ", "UTC+3:30", 1); tzset(); CHECK(clock_of_day() == 13 * 60 + 30 && today_is("Kamis, 29 Desember"), "%d", clock_of_day()); setenv("TZ", "WIB-7", 1); tzset();
    /* The app is opened again: it is still known. The Disc was switched off in between: it isn't. */
    clock_start(p); now = clock_now(); CHECK(now >= 2019488400 && now <= 2019488402, "%lld", now); char *t = read_file(p, 1000, NULL); CHECK(t && strlen(t) > 38); if (!t) return; char *k = strchr(t, ' '); CHECK(k != NULL); if (!k) return;
    t[3] = t[3] == 'a' ? 'b' : 'a'; write_file(p, t, strlen(t)); clock_start(p); CHECK(clock_now() == 0); t[3] = 'x'; k[1] = '\0'; write_file(p, t, strlen(t)); clock_start(p); CHECK(clock_now() == 0); free(t);
    static const char *const junk[] = {"", "\n", "abc", "x 5\n", "00000000-0000-0000-0000-000000000000 2019393957000\n"}; for (size_t i = 0; i < ARRAY_LEN(junk); ++i) { write_file(p, junk[i], strlen(junk[i])); clock_start(p); CHECK(clock_now() == 0, "%zu", i); }
    clock_start("/proc/tidak/jam"); clock_hear(SAID, clock_awake()); CHECK(clock_now() >= then && clock_now() <= then + 1); /* it can't be kept, but it is known */
    srand(12); for (int i = 0; i < 20000; ++i) { char d[] = SAID; for (int q = 0; q < 3; ++q) d[(size_t)rand() % (sizeof(d) - 1)] = (char)(rand() % 255 + 1); clock_hear(d, clock_awake()); }
    /* GitHub keeps an answer for up to a minute, and then says when that was made. So a little earlier is only a late answer; much earlier puts a wrong clock right. */
    clock_start(p); clock_hear(SAID, clock_awake()); clock_hear("HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:44:57 GMT\r\n", clock_awake()); CHECK(clock_now() >= then && clock_now() <= then + 1, "%lld", (long long)clock_now() - then);
    clock_hear("HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:46:07 GMT\r\n", clock_awake()); CHECK(clock_now() >= then + 10 && clock_now() <= then + 11, "%lld", (long long)clock_now() - then);
    clock_hear("HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 14:42:57 GMT\r\n", clock_awake()); CHECK(clock_now() >= then - 180 && clock_now() <= then - 179, "%lld", (long long)clock_now() - then);
    /* The Disc's own clock is right after all, because its player has set it. What a server said counts more. */
    clock_start("/proc/tidak/jam"); test_clock_lost = false; CHECK(llabs((long long)time(NULL) - (long long)clock_now()) <= 1); clock_hear(SAID, clock_awake()); CHECK(clock_now() >= then && clock_now() <= then + 1); clock_start("/proc/tidak/jam"); unsetenv("TZ"); tzset();
}

/* What was heard in each month. The day is what a server says, an hour before midnight where the listener is, unless told otherwise. */
static void day_is(const char *day) { char s[120]; snprintf(s, sizeof(s), "HTTP/1.1 200 OK\r\nDate: %s 10:00:00 GMT\r\n", day); clock_hear(s, clock_awake()); }
static const char *best_of(const library *l, int month)
{
    static char s[1200]; month_report r; s[0] = '\0'; if (!months_report(month, l, &r)) return "-"; int n = snprintf(s, sizeof(s), "%d s %dx |", r.sum.seconds, r.sum.plays);
    for (int i = 0; i < r.song_count; ++i) n += snprintf(s + n, sizeof(s) - (size_t)n, " %s:%d", l->tracks[r.songs[i].track].title, r.songs[i].plays);
    n += snprintf(s + n, sizeof(s) - (size_t)n, " |"); for (int i = 0; i < r.artist_count; ++i) n += snprintf(s + n, sizeof(s) - (size_t)n, " %s:%d(%s)", r.artists[i].name, r.artists[i].seconds, l->tracks[r.artists[i].track].title);
    return s;
}
static void hear(const library *l, const char *title, int seconds, int times) { for (int i = 0; i < l->track_count; ++i) if (!strcmp(l->tracks[i].title, title)) for (int k = 0; k < times; ++k) { months_heard(l->tracks[i].path, seconds * 500, false); months_heard(l->tracks[i].path, seconds * 500, true); } }
static void test_months(const char *root)
{
    enum { DEC = 2033 * 12 + 11, JAN = DEC + 1, FEB = DEC + 2 }; char p[400], file[500], s[100]; snprintf(p, sizeof(p), "%s/bulan", root); setenv("TZ", "WIB-7", 1); tzset(); test_clock_lost = true; clock_start("/proc/tidak/jam");
    static const char *const songs[] = {"A/a", "A/b", "B/c", "B/d", "C/e", "D/f"}; static const char *const who[] = {"Senja", "Senja", "Hujan", "Hujan feat. Senja", "Awan", ""};
    library *l = library_of(root, songs, NULL, 6); for (int i = 0; i < 6; ++i) { free(l->tracks[i].artist); l->tracks[i].artist = strdup(who[l->tracks[i].title[0] - 'a']); l->tracks[i].album_artist[0] = '\0'; }
    month_sum all[MONTHS_KEPT + 1]; months_start(p); CHECK(months_list(all, MONTHS_KEPT + 1) == 0 && !strcmp(best_of(l, DEC), "-") && !strcmp(best_of(l, 0), "-"));
    /* Nobody knows what day it is yet: it is counted all the same, and that goes to the month in which the clock is right again. */
    hear(l, "a", 100, 2); CHECK(!strcmp(best_of(l, 0), "200 s 2x | a:2 | Senja:200(a)"), "%s", best_of(l, 0)); CHECK(months_list(all, 14) == 1 && all[0].month == 0 && all[0].seconds == 200 && all[0].plays == 2);
    months_stop(); months_start(p); CHECK(months_list(all, 14) == 1 && all[0].seconds == 200); day_is("Wed, 28 Dec 2033"); CHECK(months_list(all, 14) == 1 && all[0].month == DEC && all[0].seconds == 200, "%d", all[0].month); hear(l, "b", 300, 1);
    CHECK(!strcmp(best_of(l, DEC), "500 s 3x | a:2 b:1 | Senja:500(b)"), "%s", best_of(l, DEC)); CHECK(!strcmp(best_of(l, 0), "-"));
    /* Songs by how often, artists by how long; who sings along counts for the other one, and a song without an artist for nobody. */
    hear(l, "c", 250, 4); hear(l, "d", 400, 1); hear(l, "e", 60, 5); hear(l, "f", 2000, 9); CHECK(!strcmp(best_of(l, DEC), "20200 s 22x | f:9 e:5 c:4 | Hujan:1400(c) Senja:500(b) Awan:300(e)"), "%s", best_of(l, DEC));
    /* What was only begun adds to the time, but not to the songs. */
    for (int i = 0; i < 6; ++i) if (l->tracks[i].title[0] == 'e') for (int k = 0; k < 10; ++k) months_heard(l->tracks[i].path, 900, false); CHECK(!strcmp(best_of(l, DEC), "20209 s 22x | f:9 e:5 c:4 | Hujan:1400(c) Senja:500(b) Awan:309(e)"), "%s", best_of(l, DEC));
    /* A song that is gone from the card still counts, but isn't named. Two that were heard alike: the one that was heard longer. */
    months_heard("/m/sudah/tidak/ada.flac", 50000, true); library *fewer = library_of(root, songs, NULL, 3); CHECK(!strcmp(best_of(fewer, DEC), "20259 s 23x | c:4 a:2 b:1 | X:1500(c)"), "%s", best_of(fewer, DEC)); library_free(fewer); month_report r; CHECK(months_report(DEC, NULL, &r) && r.sum.plays == 23 && !r.song_count && !r.artist_count);
    /* No names in the files. Another visit goes on where this one ended. */
    months_stop(); snprintf(file, sizeof(file), "%s/2033-12", p); { char *t = read_file(file, 100000, NULL); CHECK(t && !strstr(t, "flac") && !strstr(t, "Senja") && !strncmp(t, "semua 20259 23\n", 15), "%s", t); free(t); } CHECK(months_list(all, 14) == 0); months_start(p); hear(l, "a", 100, 3);
    CHECK(!strcmp(best_of(l, DEC), "20559 s 26x | f:9 a:5 e:5 | Hujan:1400(c) Senja:800(a) Awan:309(e)"), "%s", best_of(l, DEC));
    /* The month ends while music plays: midnight where the listener is, not in Greenwich. */
    clock_hear("HTTP/1.1 200 OK\r\nDate: Sat, 31 Dec 2033 16:59:00 GMT\r\n", clock_awake()); hear(l, "a", 100, 1); CHECK(months_list(all, 14) == 1 && all[0].plays == 27); clock_hear("HTTP/1.1 200 OK\r\nDate: Sat, 31 Dec 2033 17:00:01 GMT\r\n", clock_awake()); hear(l, "e", 60, 1);
    CHECK(months_list(all, 14) == 2 && all[0].month == JAN && all[0].plays == 1 && all[1].month == DEC && all[1].plays == 27 && all[1].seconds == 20659, "%d %d", all[0].month, all[1].plays); CHECK(!strcmp(best_of(l, JAN), "60 s 1x | e:1 | Awan:60(e)"), "%s", best_of(l, JAN)); CHECK(strstr(best_of(l, DEC), "f:9 a:6 e:5"), "%s", best_of(l, DEC)); CHECK(months_list(all, 1) == 1 && all[0].month == JAN);
    /* The Disc was off and its clock is lost: that is the latest of all, whatever there is from before. Then the clock is right, a month later. */
    months_stop(); clock_start("/proc/tidak/jam"); months_start(p); hear(l, "b", 10, 1); CHECK(months_list(all, 14) == 3 && all[0].month == 0 && all[0].plays == 1 && all[1].month == JAN && all[2].month == DEC); months_stop(); clock_start("/proc/tidak/jam"); day_is("Wed, 01 Feb 2034"); months_start(p);
    CHECK(months_list(all, 14) == 3 && all[0].month == FEB && all[0].plays == 1 && all[1].month == JAN); hear(l, "b", 10, 1); CHECK(!strcmp(best_of(l, FEB), "20 s 2x | b:2 | Senja:20(b)"), "%s", best_of(l, FEB)); snprintf(file, sizeof(file), "%s/0000-00", p); CHECK(!file_exists(file));
    /* It isn't kept for ever. */
    static const char *const on[] = {"Mar 2034", "Apr 2034", "May 2034", "Jun 2034", "Jul 2034", "Aug 2034", "Sep 2034", "Oct 2034", "Nov 2034", "Dec 2034", "Jan 2035"}; for (size_t i = 0; i < ARRAY_LEN(on); ++i) { char d[40]; snprintf(d, sizeof(d), "Wed, 05 %s", on[i]); day_is(d); hear(l, "a", 100, (int)i + 1); }
    CHECK(months_list(all, MONTHS_KEPT + 1) == MONTHS_KEPT && all[0].month == 2035 * 12 && all[0].plays == 11 && all[MONTHS_KEPT - 1].month == JAN, "%d", all[0].month); snprintf(file, sizeof(file), "%s/2033-12", p); CHECK(!file_exists(file)); CHECK(!strcmp(best_of(l, DEC), "-") && !strcmp(best_of(l, 2034 * 12 + 11), "1000 s 10x | a:10 | Senja:1000(a)"), "%s", best_of(l, 2034 * 12 + 11));
    /* More songs than it wants to remember: those that were heard least go, but the sum stays right. */
    for (int i = 0; i < 2600; ++i) { snprintf(s, sizeof(s), "/m/%d.flac", i); months_heard(s, 1000, i % 100 == 0 || i > 2590); } CHECK(months_list(all, 14) && all[0].plays == 11 + 26 + 9 && all[0].seconds == 1100 + 2600, "%d %d", all[0].plays, all[0].seconds); CHECK(!strcmp(best_of(l, 2035 * 12), "3700 s 46x | a:11 | Senja:1100(a)"), "%s", best_of(l, 2035 * 12)); months_stop();
    snprintf(file, sizeof(file), "%s/2035-01", p); { struct stat st; CHECK(stat(file, &st) == 0 && st.st_size < 40000, "%d", (int)st.st_size); } months_start(p); CHECK(!strcmp(best_of(l, 2035 * 12), "3700 s 46x | a:11 | Senja:1100(a)"), "%s", best_of(l, 2035 * 12)); months_stop();
    /* A whole file that can't be read just then isn't an empty one: it stays as it is, also the one of an unknown day. */
    char *whole = read_file(file, 100000, NULL), *after; struct rlimit files, few; getrlimit(RLIMIT_NOFILE, &files); few = files; few.rlim_cur = 3; setrlimit(RLIMIT_NOFILE, &few); months_start(p); setrlimit(RLIMIT_NOFILE, &files); hear(l, "b", 50, 1); months_stop(); after = read_file(file, 100000, NULL); CHECK(whole && after && !strcmp(whole, after), "%s", after ? after : "hilang"); free(after); months_start(p); CHECK(!strcmp(best_of(l, 2035 * 12), "3700 s 46x | a:11 | Senja:1100(a)"), "%s", best_of(l, 2035 * 12)); months_stop();
    char unknown[500]; snprintf(unknown, sizeof(unknown), "%s/0000-00", p); clock_start("/proc/tidak/jam"); months_start(p); hear(l, "a", 100, 3); months_stop(); CHECK(file_exists(unknown)); setrlimit(RLIMIT_NOFILE, &few); months_start(p); setrlimit(RLIMIT_NOFILE, &files); hear(l, "b", 50, 1); day_is("Wed, 10 Jan 2035"); hear(l, "b", 50, 1);
    CHECK(!strcmp(best_of(l, 2035 * 12), "3800 s 48x | a:11 b:2 | Senja:1200(a)"), "%s", best_of(l, 2035 * 12)); months_stop(); after = read_file(unknown, 1000, NULL); CHECK(after && !strncmp(after, "semua 300 3\n", 12), "%s", after ? after : "hilang"); free(after); months_start(p); CHECK(!strcmp(best_of(l, 2035 * 12), "4100 s 51x | a:14 b:2 | Senja:1500(a)"), "%s", best_of(l, 2035 * 12)); months_stop(); CHECK(!file_exists(unknown)); write_file(file, whole, strlen(whole)); free(whole);
    /* Damaged files, and others that aren't ours. */
    static const char *const bad[] = {"", "\n\n", "semua\n", "semua -5 -5\n", "semua 99999999999999999999 1\n", "zz 1 1\n", "00000000000000aa -3 1\n", "00000000000000aa 1", "\xff\xfe\x01 1 1\n"}; for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { write_file(file, bad[i], strlen(bad[i])); months_start(p); hear(l, "c", 100, 2); CHECK(strstr(best_of(l, 2035 * 12), "| c:2 | Hujan:200(c)"), "%zu: %s", i, best_of(l, 2035 * 12)); months_stop(); }
    static const char *const other[] = {"2035-13", "2035-00", "2035-1", "99999-01", "x", "2035-01.tmp", "1999-05", "2035-01x"}; for (size_t i = 0; i < ARRAY_LEN(other); ++i) { snprintf(file, sizeof(file), "%s/%s", p, other[i]); write_file(file, "semua 5 5\n", 10); } months_start(p); int n = months_list(all, 14); CHECK(n == MONTHS_KEPT && all[0].month == 2035 * 12, "%d %d", n, all[0].month); for (size_t i = 0; i < ARRAY_LEN(other); ++i) { snprintf(file, sizeof(file), "%s/%s", p, other[i]); CHECK(file_exists(file), "%s", other[i]); } months_stop();
    srand(11); snprintf(file, sizeof(file), "%s/2035-01", p); for (int i = 0; i < 60; ++i) { char junk[300]; for (int q = 0; q < 300; ++q) junk[q] = "0123456789abcdef \n-semua"[rand() % 24]; write_file(file, junk, 300); months_start(p); hear(l, "d", rand() % 500, 1); best_of(l, 2035 * 12); months_stop(); }
    /* A folder that can't be written: then it is known until the app is closed. Not started: nothing is counted. */
    months_heard("/m/x.flac", 5000, true); CHECK(months_list(all, 14) == 0); months_start("/proc/tidak/bulan"); hear(l, "a", 100, 2); CHECK(!strcmp(best_of(l, 2035 * 12), "200 s 2x | a:2 | Senja:200(a)"), "%s", best_of(l, 2035 * 12)); months_stop(); library_free(l);
    /* How it is said. */
    static const struct { int seconds; const char *id, *en, *zh; } say[] = {{0, "0 mnt", "0 min", "0 分钟"}, {59, "1 mnt", "1 min", "1 分钟"}, {60, "1 mnt", "1 min", "1 分钟"}, {3540, "59 mnt", "59 min", "59 分钟"}, {3600, "1 jam", "1 h", "1 小时"}, {6120, "1,7 jam", "1.7 h", "1.7 小时"}, {35990, "10 jam", "10 h", "10 小时"}, {152000, "42 jam", "42 h", "42 小时"}};
    for (size_t i = 0; i < ARRAY_LEN(say); ++i) { text_set(LANG_EN); text_span(s, sizeof(s), say[i].seconds); CHECK(!strcmp(s, say[i].en), "%s", s); text_set(LANG_HANS); text_span(s, sizeof(s), say[i].seconds); CHECK(!strcmp(s, say[i].zh), "%s", s); text_set(LANG_ID); text_span(s, sizeof(s), say[i].seconds); CHECK(!strcmp(s, say[i].id), "%s", s); }
    text_month(s, sizeof(s), DEC); CHECK(!strcmp(s, "Desember 2033"), "%s", s); text_month(s, sizeof(s), 0); CHECK(!strcmp(s, "Belakangan ini"), "%s", s); text_set(LANG_EN); text_month(s, sizeof(s), JAN); CHECK(!strcmp(s, "January 2034"), "%s", s); text_set(LANG_HANT); text_month(s, sizeof(s), DEC); CHECK(!strcmp(s, "2033年12月"), "%s", s); text_set(LANG_ID);
    clock_start("/proc/tidak/jam"); test_clock_lost = false; unsetenv("TZ"); tzset();
}

/* The gauge of a battery that holds this much, seen every five seconds while this flows. Returns how long that took. */
static uint64_t flow(uint64_t t, int *percent, int to, double mah, long ua)
{
    double part = 0;
    for (; *percent != to; t += 5000) {
        cell_feed(t, *percent, ua);
        part += labs(ua) / 1000.0 * 5 / 3600 / mah * 100;
        if (part >= 1) {
            part -= 1;
            *percent += ua > 0 ? 1 : -1;
        }
    }
    return t;
}

/* How long ago a process began: tells how much of the wait for the first page was before our time. */
/* What came with each version: the file that is in the program, and rows that somebody else may have written. */
static void test_news(void)
{
    static news_item a[90]; int count = 0;
    for (int l = 0; l < LANG_COUNT; ++l) {
        text_set((language)l); int n = news_read(rk_news, NULL, a, 90); CHECK(n > 15 && n < 90 && (!l || n == count), "%s: %d, bukan %d", lang_tags[l], n, count); count = n;
        CHECK(n && !newer_version(RK_VERSION, a[0].version), "yang-baru.txt belum menyebut " RK_VERSION);
        for (int i = 0; i < n; ++i) {
            CHECK(a[i].title[0] && a[i].more[0], "%s %s %s", lang_tags[l], a[i].version, a[i].title); CHECK(strcmp(a[i].symbol, IC_AUTO_AWESOME), "tanda untuk %s tidak dikenal", a[i].title);
            CHECK(!i || !newer_version(a[i].version, a[i - 1].version), "%s sesudah %s", a[i].version, a[i - 1].version);
        }
    }
    text_set(LANG_ID); int all = news_read(rk_news, NULL, a, 90), later = news_read(rk_news, "1.10.0", a, 90); CHECK(later > 0 && later < all); for (int i = 0; i < later; ++i) CHECK(newer_version(a[i].version, "1.10.0"), "%s", a[i].version);
    CHECK(news_read(rk_news, "99.0.0", a, 90) == 0 && news_read("", NULL, a, 90) == 0 && news_read(NULL, NULL, a, 90) == 0 && news_read(rk_news, NULL, a, 3) == 3 && news_read(rk_news, NULL, a, 0) == 0);
    /* As a later version may write it: a sign this one doesn't know, a row that isn't there, one that is far too long, and ends of lines from another system. */
    static const char rows[] = "tanpa versi|tidak dibaca\n# catatan\n2.1.0\r\nclock\r\nSatu|a\r\nOne|b\r\n一|c\r\n壹|d\r\nroket\nDua|\nTwo\n二|e|f\n貳|g\n\n2.0.10\nnight\nTiga|h\nThree|i\n";
    text_set(LANG_ID); CHECK(news_read(rows, NULL, a, 90) == 3 && !strcmp(a[0].version, "2.1.0") && !strcmp(a[0].title, "Satu") && !strcmp(a[0].more, "a") && !strcmp(a[0].symbol, IC_SCHEDULE) && !strcmp(a[1].title, "Dua") && !a[1].more[0] && !strcmp(a[1].symbol, IC_AUTO_AWESOME) && !strcmp(a[2].version, "2.0.10") && !strcmp(a[2].title, "Tiga"));
    CHECK(news_read(rows, "2.0.10", a, 90) == 2 && news_read(rows, "2.0.9", a, 90) == 3); text_set(LANG_HANT); CHECK(news_read(rows, NULL, a, 90) >= 1 && !strcmp(a[0].title, "壹") && !strcmp(a[0].more, "d"));
    char *huge = malloc(20000); strcpy(huge, "3.0.0\nclock\n"); size_t n = strlen(huge); memset(huge + n, 'x', 9000); strcpy(huge + n + 9000, "|y\nOne|b\n"); text_set(LANG_ID); int got = news_read(huge, NULL, a, 90); CHECK(got <= 1 && (!got || strlen(a[0].title) < sizeof(a[0].title))); text_set(LANG_EN); CHECK(news_read(huge, NULL, a, 90) == 1 && !strcmp(a[0].title, "One")); free(huge); text_set(LANG_ID);
}

static void test_age(void)
{
    pid_t p = fork(); if (!p) { usleep(900000); _exit(0); }
    usleep(500000); long age = process_age_ms(p); CHECK(age >= 450 && age < 800, "%ld ms", age);
    kill(p, SIGKILL); waitpid(p, NULL, 0); CHECK(process_age_ms(p) == -1 && process_age_ms(0) == -1); CHECK(process_age_ms(1) > 1000);
}

/* What music takes from the battery. The gauge is asked every five seconds. */
static uint64_t drain(uint64_t t, int way, int minutes, long ua) { for (int i = 0; i < minutes * 12; ++i, t += 5000) usage_feed(t, way, ua); return t; }
static void test_usage(const char *root)
{
    char trace[200], path[260]; snprintf(trace, sizeof(trace), "%s/pakai", root); make_dirs(trace); guard_start(trace, trace); cell_start(0);
    usage was[USAGE_WAYS] = {0}; usage_start(was); for (int i = -1; i <= USAGE_WAYS; ++i) CHECK(!usage_of(i).minutes && !usage_tenths(i) && !usage_hours(i), "%d", i);
    uint64_t t = drain(1000, 0, 9, -62000); CHECK(usage_of(0).minutes == 8 && !usage_tenths(0) && !usage_hours(0), "%d", usage_of(0).minutes); /* too short to tell */
    t = drain(t, 0, 3, -62000); CHECK(usage_of(0).minutes == 11 && usage_of(0).microamps == 62000 && usage_tenths(0) == 43 && usage_hours(0) == 23, "%d %d %d", usage_of(0).minutes, usage_tenths(0), usage_hours(0)); /* 62 of 1450 mAh */
    cell_start(1000); CHECK(usage_tenths(0) == 62 && usage_hours(0) == 16, "%d %d", usage_tenths(0), usage_hours(0)); cell_start(0); /* a worn battery is empty sooner */
    /* Nothing plays or the screen is lit, the charger fills, the gauge says next to nothing or nothing at all: none of that is music in the dark. */
    t = drain(t, -1, 30, -300000); t = drain(t, 0, 30, 900000); t = drain(t, 0, 30, -800); t = drain(t, 0, 30, 0); t = drain(t, 7, 30, -300000); CHECK(usage_of(0).minutes == 11 && usage_of(0).microamps == 62000 && !usage_of(1).minutes && !usage_of(2).minutes);
    /* An hour in which nobody looked, and a clock that goes back. */
    usage_feed(t, 0, -500000); t += 3600000; usage_feed(t, 0, -500000); CHECK(usage_of(0).minutes == 11 && usage_of(0).microamps == 62000); usage_feed(t - 60000, 0, -500000); CHECK(usage_of(0).minutes == 11 && usage_of(0).microamps == 62000); t += 5000;
    /* Each way by itself, and the moment of a change counts for none of them. */
    t = drain(t, 1, 20, -87000); t = drain(t, 2, 15, -200000); CHECK(usage_of(1).microamps == 87000 && usage_tenths(1) == 60 && usage_of(2).microamps == 200000 && usage_tenths(2) == 138 && usage_hours(2) == 7 && usage_of(0).microamps == 62000, "%d %d %d", usage_tenths(1), usage_tenths(2), usage_hours(2));
    /* What was long ago counts less and less: a new version or older headphones show within some hours. */
    t = drain(t, 0, 12 * 60, -62000); CHECK(usage_of(0).microamps == 62000 && usage_of(0).minutes >= 100 && usage_of(0).minutes <= 180, "%d", usage_of(0).minutes); t = drain(t, 0, 4 * 60, -100000); CHECK(usage_of(0).microamps > 90000 && usage_of(0).microamps <= 100000, "%d", usage_of(0).microamps);
    guard_stop(); snprintf(path, sizeof(path), "%s/jejak.txt", trace); { char *s = read_file(path, 1 << 18, NULL); CHECK(s && strstr(s, "battery: music through the socket takes 62 mA, 4.3 % an hour, in the dark") && strstr(s, "battery: music through Bluetooth takes 87 mA, 6.0 % an hour") && strstr(s, "through USB")); int n = 0; for (const char *p = s; p && (p = strstr(p, "battery: music")); ++p) ++n; CHECK(n >= 3 && n < 24, "%d baris", n); free(s); }
    /* The next visit goes on where this one ended. */
    for (int i = 0; i < USAGE_WAYS; ++i) was[i] = usage_of(i); int tenths = usage_tenths(1); usage_start(was); CHECK(usage_tenths(1) == tenths && usage_of(0).minutes == was[0].minutes); t = drain(9000, 1, 5, -87000); CHECK(usage_of(1).minutes >= was[1].minutes + 4 && usage_tenths(1) == tenths);
}

static void test_cell(void)
{
    int p = 6;
    cell_start(0);
    uint64_t t = flow(1000, &p, 18, 1450, 1366000);
    CHECK(cell_mah() == 0 && cell_span() > 8 && cell_span() < 12); /* too little to tell anything */
    t = flow(t, &p, 45, 1450, 1366000);
    CHECK(abs(cell_mah() - 1450) < 40 && cell_health(cell_mah()) >= 98, "%d", cell_mah());
    t = flow(t, &p, 20, 1015, -136000); /* the other way, and worn */
    CHECK(abs(cell_mah() - 1015) < 30 && cell_health(cell_mah()) >= 68 && cell_health(cell_mah()) <= 72, "%d", cell_mah());
    /* Broken off by a pause of the system, by the plug, or by a gauge that jumps: nothing is made up. */
    int before = cell_mah();
    t = flow(t, &p, 35, 1450, 1366000);
    t = flow(t + 600000, &p, 50, 1450, 1366000);
    CHECK(cell_mah() == before);
    cell_feed(t, 50, 0); cell_feed(t + 5000, -1, 1366000); cell_feed(t + 10000, 30, 1366000);
    CHECK(cell_mah() == before && cell_span() == 0);
    p = 30;
    t = flow(t + 15000, &p, 70, 200, 1366000); /* no battery of the Disc holds that little: then the gauge means something else */
    CHECK(cell_mah() == before);
    /* The gauge puts itself right all at once, or stands still for long: that is not what flowed. The count begins again after it. */
    for (int kind = 0; kind < 6; ++kind) {
        static const int jump[] = {5, 12, 2, 3, 0, 0}; int up = kind % 2 ? -1 : 1; cell_start(0); p = up > 0 ? 10 : 90; t = flow(1000, &p, p + up * 10, 1450, up * 1366000L);
        p += up * jump[kind]; if (!jump[kind]) for (int i = 0; i < 60; ++i, t += 5000) cell_feed(t, p, up * 1366000L); /* five minutes without a step */
        t = flow(t, &p, p + up * 12, 1450, up * 1366000L); CHECK(cell_mah() == 0, "macam %d: %d", kind, cell_mah());
        t = flow(t, &p, p + up * 12, 1450, up * 1366000L); CHECK(abs(cell_mah() - 1450) < 60, "macam %d: %d", kind, cell_mah());
    }
    /* One that tells only every second percent is as good as any other. */
    cell_start(0); for (int i = 0; i < 40 * 8; ++i) cell_feed(1000 + (uint64_t)i * 5000, 20 + i / 16 * 2, 1366000); CHECK(abs(cell_mah() - 1518) < 60, "%d", cell_mah());
    CHECK(cell_health(1600) == 100 && cell_health(1) == 1 && cell_health(725) == 50);
    cell_start(1300);
    CHECK(cell_mah() == 1300 && cell_span() == 0);
}

int main(int argc, char **argv)
{
    char root[] = "/tmp/rimakata-uji-XXXXXX";
    if (!mkdtemp(root))
        return 2;
    const char *part = argc > 2 ? argv[2] : ""; /* the presets take long as emulated MIPS code, so they can run by themselves */
    int from = 1, to = 10;
    if (sscanf(part, "%d-%d", &from, &to) == 2) {
        test_presets(from, to);
        rmdir(root);
        return CHECK_DONE("preset");
    }
    test_lrc();
    test_given();
    test_speaks();
    test_words();
    test_text();
    test_language();
    test_orders(root); test_tags(root, argc > 1 ? argv[1] : NULL);
    test_store(root);
    test_places(root);
    test_sounds(root);
    test_sizes();
    test_light(root);
    test_script();
    test_joins(root);
    test_dates();
    test_library(root);
    test_unread(root);
    test_same_name(root);
    test_newest(root);
    test_plays(root);
    test_folders(root);
    test_order();
    test_clock(root);
    test_months(root);
    test_equalizer();
    test_cross();
    test_dsd(root);
    test_cell();
    test_usage(root);
    test_age();
    test_news();
    if (!*part)
        test_presets(from, to);
    test_stock(root);
    test_queue();
    test_arranged();
    test_queue_file(root);
    test_search(); test_search_forgives();
    test_lists(root);
    char cmd[100];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
    if (system(cmd)) return 2;
    return CHECK_DONE("inti");
}
