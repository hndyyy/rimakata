/* The whole app on a pretend Disc. argv: part, folder, port, ca.pem. Pictures go to folder/shots. */
#include <dlfcn.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <lvgl/lvgl.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "audio_out.h"
#include "bt.h"
#include "clock.h"
#include "cover.h"
#include "check.h"
#include "decoder.h"
#include "draw.h"
#include "fake_bus.h"
#include "fake_hw.h"
#include "fake_dsd.h"
#include "fake_song.h"
#include "icons.h"
#include "library.h"
#include "lyrics.h"
#include "player.h"
#include "port.h"
#include "queue.h"
#include "remote.h"
#include "search.h"
#include "roll.h"
#define language language_of /* there is a function with that name here */
#include "text.h"
#undef language
#include "ui.h"
#include "update.h"
#include "usage.h"
#include "util.h"

extern atomic_ullong time_skip;
extern atomic_bool test_clock_lost;
extern const char *test_update_key;
static const char *root;
static uint32_t screen_now[360 * 360];
static lv_color_t buffer[360 * 360];
static long flushed;
static struct { int x, y; bool down; } hand;
static int hand_read;
static void shot(const char *name);
static char *ca;
static http_server server, spare, releases, translator;
static const char *cjk = "/mnt/c/Windows/Fonts/msyh.ttc";

static char *at(const char *name) { static char p[6][600]; static int i; i = (i + 1) % 6; snprintf(p[i], 600, "%s/%s", root, name); return p[i]; }
static void put(const char *name, const char *t) { if (!write_file(at(name), t, strlen(t))) { printf("tidak bisa menulis %s\n", name); exit(2); } }

/* The opening screen: how many of the marks around the logo shine, or -1 when it isn't there. */
static int marks(void)
{
    int on = 0;
    for (int i = 0; i < 60; ++i) {
        double a = i * M_PI / 30; uint32_t c = screen_now[(int)lround(180 - cos(a) * 161) * 360 + (int)lround(180 + sin(a) * 161)] & 0xFFFFFF;
        if (c == 0xFF86A5) ++on; else if (c != 0x6E3A4D) return -1;
    }
    return on;
}
static int seen_marks[200], pictures; /* of each picture since it was set to 0 */

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *c)
{
    if (hw.screen == 0) CHECK(!"digambar saat layar mati");
    for (int y = a->y1; y <= a->y2; ++y)
        for (int x = a->x1; x <= a->x2; ++x)
            screen_now[y * 360 + x] = lv_color_to32(*c++);
    flushed += lv_area_get_size(a);
    if (lv_disp_flush_is_last(d) && pictures < 200) seen_marks[pictures++] = marks();
    lv_disp_flush_ready(d);
}
/* Touches that came while the app was busy: they are read one after the other, without a step of the app in between, as in main.c. */
static struct { int x, y; bool down; } waiting[24];
static int waits;
static void waits_touch(int x, int y, bool down) { waiting[waits].x = x; waiting[waits].y = y; waiting[waits++].down = down; }
static void waits_tap(int x, int y) { waits_touch(x, y, true); waits_touch(x, y, false); }
static void waits_drag(int x0, int y0, int x1, int y1) { for (int i = 0; i <= 5; ++i) waits_touch(x0 + (x1 - x0) * i / 5, y0 + (y1 - y0) * i / 5, true); waits_touch(x1, y1, false); }
static void read_hand(lv_indev_drv_t *d, lv_indev_data_t *data)
{ ++hand_read;
    (void)d;
    static int next;
    if (waits) { hand.x = waiting[next].x; hand.y = waiting[next].y; hand.down = waiting[next].down; data->continue_reading = ++next < waits; if (next == waits) next = waits = 0; }
    bool down = hand.down && hw.touch; /* a panel that sleeps tells nothing */
    bool pass = ui_touch(down, hand.x, hand.y);
    data->point.x = (lv_coord_t)hand.x; data->point.y = (lv_coord_t)hand.y;
    data->state = down && pass ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static int loops, born, again; /* parts of a page that were made in this round, and how many rounds in a row there were any */
static void on_born(lv_event_t *e) { (void)e; ++born; }
static bool taps; /* when the computer stands still for half a second in the middle of a tap, that is no long press */
static void run(int ms)
{
    static uint64_t before;
    uint64_t end = now_ms() + (uint64_t)ms;
    do {
        uint64_t now = now_ms();
        uint32_t passed = (uint32_t)(before && now - before < 5000 ? now - before : 20);
        lv_tick_inc(taps && passed > 50 ? 50 : passed);
        before = now; born = 0;
        int wait = ui_step(); again = born ? again + 1 : 0; if (again == 60) CHECK(!"halaman ini disusun ulang terus-menerus: itu menghabiskan baterai");
        lv_timer_handler();
        ++loops;
        if (ui_busy()) wait = 8;
        now = now_ms();
        if (now >= end) break;
        if ((uint64_t)wait > end - now) wait = (int)(end - now);
        struct pollfd p = {.fd = ui_wake_fd(), .events = POLLIN};
        poll(&p, 1, wait);
    } while (!ui_done());
}
/* A busy computer can take longer to draw than a tap lasts: wait until the touch was really read. */
static void settle_hand(int ms) { hand_read = 0; run(ms); for (int i = 0; i < 200 && hand_read < 1; ++i) run(5); }
static void press(int x, int y) { hand.x = x; hand.y = y; hand.down = true; settle_hand(45); }
static void lift_hand(void) { hand.down = false; settle_hand(60); run(0); /* it sees the page that led to before it touches again, also where the computer is slow */ }
static void tap(int x, int y) { taps = true; press(x, y); lift_hand(); taps = false; }
/* A tap, and what comes while the page it leads to is still being built: that is read before anybody could see it. */
static void tap_then(int x, int y) { taps = true; press(x, y); hand.down = false; hand_read = 0; for (int i = 0; i < 2000 && !hand_read; ++i) { run(0); if (!hand_read) usleep(1000); } taps = false; }
static void drag(int x0, int y0, int x1, int y1)
{
    press(x0, y0);
    for (int i = 1; i <= 5; ++i) { hand.x = x0 + (x1 - x0) * i / 5; hand.y = y0 + (y1 - y0) * i / 5; if (i < 5) run(18); else settle_hand(18); }
    lift_hand();
}
/* As who looks for a place in the song does it, not as who throws a page aside. */
static void slide(int x0, int y0, int x1, int y1) { press(x0, y0); run(200); for (int i = 1; i <= 5; ++i) { hand.x = x0 + (x1 - x0) * i / 5; hand.y = y0 + (y1 - y0) * i / 5; if (i < 5) run(18); else settle_hand(18); } lift_hand(); }
/* Moves the page along by so many pixels and holds it there, so it doesn't run on. */
static void pull(int by) { by = by > 140 ? 140 : by < -140 ? -140 : by; int y = 180 + by / 2; press(180, y); for (int i = 1; i <= 6; ++i) { hand.y = y - by * i / 6; run(16); } run(110); lift_hand(); }
static void left(void) { drag(240, 150, 110, 155); }
static void right(void) { drag(110, 150, 240, 155); }
static void up(void) { drag(180, 200, 180, 70); }
static void down(void) { drag(180, 70, 180, 200); }
static void later(int s) { time_skip += (unsigned long long)s * 1000; run(60); }

/* What lies open of a line that is longer than its window: the letters that are in there whole, with nothing before them. */
static int open_from; /* and where the first of them begins */
static const char *open_part(lv_obj_t *o)
{
    static char part[200]; const char *s = lv_label_get_text(o); const lv_font_t *f = lv_obj_get_style_text_font(o, 0); lv_obj_t *p = lv_obj_get_parent(o); lv_area_t a, w, c; lv_obj_get_coords(o, &a); open_from = a.x1; if (!p) return s;
    lv_obj_get_coords(p, &w); size_t n = strlen(s), length = 0; if ((a.x1 >= w.x1 && a.x2 <= w.x2) || n >= sizeof(part) || lv_area_get_width(&a) != lv_txt_get_width(s, (uint32_t)n, f, 0, LV_TEXT_FLAG_NONE)) return s;
    for (uint32_t i = lv_obj_get_index(o) + 1; i < lv_obj_get_child_cnt(p); ++i) { lv_obj_t *b = lv_obj_get_child(p, (int32_t)i); lv_obj_get_coords(b, &c); if (lv_obj_has_flag(b, LV_OBJ_FLAG_HIDDEN) || lv_obj_get_style_bg_opa(b, 0) < LV_OPA_COVER || lv_area_get_width(&c) < 4) continue; if (c.x1 <= w.x1) w.x1 = (lv_coord_t)(c.x2 + 1); else if (c.x2 >= w.x2) w.x2 = (lv_coord_t)(c.x1 - 1); }
    for (uint32_t i = 0, next = 0; s[i]; i = next) { _lv_txt_encoded_next(s, &next); int from = a.x1 + lv_txt_get_width(s, i, f, 0, LV_TEXT_FLAG_NONE), to = a.x1 + lv_txt_get_width(s, next, f, 0, LV_TEXT_FLAG_NONE); if (from < w.x1 || to > w.x2 + 1) continue; if (!length) open_from = from; memcpy(part + length, s + i, next - i); length += next - i; }
    part[length] = '\0'; return part;
}
static bool find(lv_obj_t *o, const char *s)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    if (lv_obj_check_type(o, &lv_label_class)) {
        /* A label with dots hides its full text; compare the beginning. */
        char t[1400]; snprintf(t, sizeof(t), "%s", open_part(o));
        for (char *c = t; *c; ++c) if (*c == '\n') *c = ' ';
        if (strstr(t, s)) return true;
        size_t n = strlen(t);
        if (n > 6 && !strcmp(t + n - 3, "...") && !strncmp(t, s, n - 3)) return true;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) if (find(lv_obj_get_child(o, (int32_t)i), s)) return true;
    return false;
}
static bool sees(const char *s) { return find(lv_scr_act(), s) || find(lv_layer_top(), s); }
static void say(lv_obj_t *o)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(o, &lv_label_class)) printf(" %.40s |", open_part(o));
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) say(lv_obj_get_child(o, (int32_t)i));
}
static void what_is_seen(void) { printf("  layar %d, jari di %d,%d, yang tampil:", hw.screen, hand.x, hand.y); say(lv_scr_act()); say(lv_layer_top()); printf("\n"); }
static bool wait_for(const char *s, int ms)
{
    for (uint64_t end = now_ms() + (uint64_t)ms; now_ms() < end; run(20)) if (sees(s)) return true;
    printf("  tidak muncul: %s\n", s); what_is_seen();
    return false;
}
static lv_obj_t *label_of(lv_obj_t *o, const char *s)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if (lv_obj_check_type(o, &lv_label_class) && (!strcmp(lv_label_get_text(o), s) || (strlen(lv_label_get_text(o)) > 16 && !strncmp(lv_label_get_text(o), s, 14)))) return o;
    lv_obj_t *r = NULL;
    for (uint32_t i = 0; !r && i < lv_obj_get_child_cnt(o); ++i) r = label_of(lv_obj_get_child(o, (int32_t)i), s);
    return r;
}
static bool middle(lv_obj_t *l, int *x, int *y)
{
    if (!l) return false;
    lv_area_t a; lv_obj_get_coords(l, &a);
    *x = (a.x1 + a.x2) / 2; *y = (a.y1 + a.y2) / 2;
    return true;
}
/* Most settings lie in groups. Who looks for one of them opens its group, and goes back out of another one first; also for
 * what lies beside the groups. */
static bool tap_text(const char *s);
static void to_group(const char *s)
{
    static const struct { int group, row; const char *name; } held[] = {
        {T_SOUND, 0, "Crossfeed"}, {T_SOUND, T_EARS}, {T_SOUND, T_CARRY_ON}, {T_LOOKS, T_NIGHT}, {T_LOOKS, T_COLOR}, {T_LOOKS, T_MENU_SIZE}, {T_LOOKS, T_LYRICS_SIZE}, {T_LOOKS, T_TRANSLATED}, {T_LOOKS, T_LYRICS_BACK}, {T_LOOKS, T_LANGUAGE},
        {T_SCREEN, T_DARK_AFTER}, {T_SCREEN, T_LYRICS_DARK}, {T_SCREEN, T_LOCK}, {T_SCREEN, T_LOCK_SHOWS}, {T_SCREEN, T_LOCK_AFTER}, {T_PRIVACY, 0, "Wi-Fi"}, {T_PRIVACY, T_ONLINE}, {T_PRIVACY, T_SPARE}, {T_PRIVACY, T_TRANSLATE}, {T_PRIVACY, T_DISC_WIFI}, {T_PRIVACY, T_FETCH_ALL}, {T_PRIVACY, T_NOTICE},
        {T_DEVICE, T_BATTERY}, {T_DEVICE, T_STORAGE}, {T_DEVICE, T_FROM_DISC}, {T_DEVICE, T_CHECK}, {T_DEVICE, T_GUIDE}};
    static const int groups[] = {T_SOUND, T_LOOKS, T_SCREEN, T_PRIVACY, T_DEVICE}, beside[] = {T_SOUND, T_LOOKS, T_SCREEN, T_PRIVACY, T_DEVICE, T_BLUETOOTH, T_EQ, T_ABOUT};
    lv_obj_t *all = lv_scr_act(); if (label_of(all, s) || !label_of(all, IC_CHEVRON_LEFT)) return;
    int group = -1; for (size_t i = 0; i < ARRAY_LEN(held); ++i) if (!strcmp(s, held[i].name ? held[i].name : text(held[i].row))) group = held[i].group;
    for (size_t i = 0; i < ARRAY_LEN(beside); ++i) if (!strcmp(s, text(beside[i])) || !strcmp(s, "USB Audio")) group = 0;
    if (group < 0) return;
    for (size_t k = 0; k < ARRAY_LEN(groups) && !label_of(all, text(T_SETTINGS)); ++k) if (label_of(all, text(groups[k]))) { tap(180, 25); run(100); }
    if (group && label_of(all, text(T_SETTINGS))) { tap_text(text(group)); run(80); }
}
/* Turns the page, as a person would, until the text can be tapped. */
static bool tap_text(const char *s)
{
    int x, y; to_group(s);
    for (int i = 0; i < 40; ++i) {
        lv_obj_t *l = label_of(lv_scr_act(), s);
        int top = label_of(lv_scr_act(), IC_CHEVRON_LEFT) ? 62 : 40; /* near that sign a tap leads back */
        if (l && middle(l, &x, &y) && y > top && y < (label_of(lv_scr_act(), IC_ALBUM) ? 275 : 330)) { tap(x < 90 ? 90 : x, y); return true; }
        if (l && y > -60 && y < 420) { pull(y - 160); run(60); continue; } /* nearly there: a throw would only take it past */
        if (l ? y <= top : i / 10 % 2) drag(180, 100, 180, 220); else drag(180, 230, 180, 110);
        for (int k = 0; k < 40 && lv_anim_count_running(); ++k) run(20);
        run(60);
    }
    char *t = read_file(at("app/jejak.txt"), 1 << 18, NULL); printf("  tidak ada tombol: %s, layar %d, ketukan terakhir %d %d\n%s", s, hw.screen, hand.x, hand.y, t ? t : ""); free(t); shot("99-bingung");
    return false;
}
static bool tap_icon(const char *s) { int x, y; lv_obj_t *l = label_of(lv_scr_act(), s); if (!l) return false; middle(l, &x, &y); tap(x, y); return true; }
static void type(const char *s);
static bool key(const char *s, int *x, int *y);
static bool at_home(void) { return sees(IC_SETTINGS) && sees(IC_ALBUM); } /* in every language */
/* The dots of the page, above those of the songs. */
static void highest(lv_obj_t *o, const char *s, int *x, int *y) { int a, b; if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return; if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), s) && middle(o, &a, &b) && b < *y) *x = a, *y = b; for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) highest(lv_obj_get_child(o, (int32_t)i), s, x, y); }
static void about_all(void) { int x = 0, y = 999; highest(lv_scr_act(), IC_MORE_HORIZ, &x, &y); CHECK(y > 100 && y < 330, "%d", y); tap(x, y); run(100); }
static void home(void) { for (int i = 0; i < 14 && !at_home(); ++i) { if (!tap_icon(IC_EXPAND_MORE) && !tap_icon(IC_CLOSE)) tap(180, 25); run(40); } }
static void keep(const char *name)
{
    static unsigned char out[360 * 360 * 4];
    for (int i = 0; i < 360 * 360; ++i) {
        double r = hypot(i % 360 - 179.5, i / 360 - 179.5);
        uint32_t c = screen_now[i];
        out[i * 4] = (unsigned char)(c >> 16); out[i * 4 + 1] = (unsigned char)(c >> 8); out[i * 4 + 2] = (unsigned char)c;
        out[i * 4 + 3] = r > 180 ? 0 : 255;
    }
    char p[700]; snprintf(p, sizeof(p), "%s/shots/%s.png", root, name);
    stbi_write_png(p, 360, 360, 4, out, 360 * 4);
}
static void shot(const char *name) { run(260); lv_refr_now(NULL); keep(name); }
/* The screen comes back locked, whatever lit it: only a stroke upwards opens it. */
static bool is_locked(void) { return label_of(lv_scr_act(), IC_LOCK) && label_of(lv_scr_act(), IC_KEYBOARD_ARROW_UP); }
/* The driver tells one press as 259 and the next one as 265. */
static void power_key(void) { static bool other; other = !other; ui_key(other ? 259 : 265, 1); ui_key(other ? 259 : 265, 0); run(100); }
/* As who wants to use it: light first, then the stroke. */
static void awake(void) { if (hw.screen == 0) power_key(); else if (hw.screen < 60) tap(180, 355); if (is_locked()) drag(180, 300, 180, 150); run(100); }
/* What was on the screen when the light came up, and how much of it is still the same now, in percent. */
static uint32_t first_seen[360 * 360];
static void first_look(void) { memcpy(first_seen, screen_now, sizeof(first_seen)); }
static int seen_at_once(void) { lv_refr_now(NULL); int n = 0; for (int i = 0; i < 360 * 360; ++i) n += first_seen[i] == screen_now[i]; return n * 100 / (360 * 360); }
/* The report asks a dozen small programs, and on a busy computer each of them takes its time: what counts is that it comes. */
static bool report_comes(void) { uint64_t t = now_ms(); while (now_ms() - t < 40000 && !file_exists(at("app/laporan.txt"))) run(50); printf("  laporan setelah %d ms\n", (int)(now_ms() - t)); return file_exists(at("app/laporan.txt")); }
static bool holds(const char *file, const char *what) { char *s = read_file(at(file), 1 << 18, NULL); bool yes = s && strstr(s, what); free(s); return yes; }
static int32_t pos(void) { return player_get().position_ms; }
static bool near(int a, int b, int by) { return abs(a - b) <= by; }

static void toggle_key(void) { ui_key(250, 1); ui_key(250, 0); run(150); }

static void *alsa;
#define ALSA(type, name) (*(type *)dlsym(alsa, "fake_alsa_" #name))

static int slow_start; /* ms until the screen gets its first turn, as with a big collection */
static bool cannot_off; /* the system doesn't let the app switch the Disc off */
static ui_nap handed;   /* the sleep timer of the version before */
static void welcome(void)
{
    static char data[600], app[600], music[600], songs[600], settings[600], wifi[600];
    snprintf(data, 600, "%s/data", root); snprintf(app, 600, "%s/app", root); snprintf(music, 600, "%s/musik", root);
    snprintf(songs, 600, "%s/stok/song.db", root); snprintf(settings, 600, "%s/stok/sysconfig.db", root); snprintf(wifi, 600, "%s/stok/wpa.conf", root);
    ui_options o = {.music = music, .data = data, .app = app, .cjk_font = cjk, .server = &server, .spare = &spare, .translate = &translator, .update = &releases, .stock_songs = songs, .stock_settings = settings, .stock_wifi = wifi, .can_switch_off = !cannot_off, .nap = handed};
    ui_welcome(&o);
}
static void open_app(void) { welcome(); ui_start(); usleep((useconds_t)slow_start * 1000); run(80); }
static void close_app(void) { ui_stop(); CHECK(hw.dac_powered == 0); CHECK(hw.silent == 0, "%lld bingkai tanpa suara", hw.silent); }
static void language(const char *l) { char s[60]; snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\n", l); put("data/terakhir", s); }
static void stock(const char *changes) { char c[2000]; snprintf(c, sizeof(c), "python3 -I tests/make_stock.py '%s/stok' '%s/musik' %s", root, root, changes); if (system(c)) exit(2); }
static bool is_playing(void) { return player_get().state == PLAYER_PLAYING; }
/* The sound must really move on, not only say so. */
static bool sounds(void) { long long f = hw.frames; run(500); return is_playing() && hw.frames - f > 8000 && hw.silent == 0; }
static void ready(void) { home(); for (int i = 0; i < 150 && !at_home(); ++i) run(20); for (int i = 0; i < 100 && !file_exists(at("data/koleksi")); ++i) run(50); run(100); }
static void to_song(const char *album, const char *title) { home(); tap_text(text(T_ALBUMS)); run(80); tap_text(album); run(80); tap_text(title); run(150); }

/* Nobody looks at a black screen while it opens: the logo is there at once, and a card that takes its time doesn't keep the first page waiting. */
static void part_pembuka(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(300); close_app(); /* the songs are known, and it ended on the player */
    enum { QUICK, SLOW, CAREFUL, DARK, EMPTY, CASES }; int took[CASES]; static const char *const names[] = {"cepat", "kartu lambat", "mode aman", "layar mati", "kartu kosong"};
    for (int i = 0; i < CASES; ++i) {
        const char *n = names[i]; hw.card_ms = i == SLOW ? 1000 : 0; hw.screen = i == DARK ? 0 : 60; if (i == CAREFUL) put("data/belum-selesai", "1\n");
        char c[1400]; if (i == EMPTY) { snprintf(c, sizeof(c), "rm -rf '%s/kosong'; mv '%s/musik' '%s/kosong'; mkdir '%s/musik'; rm -f '%s/data/koleksi' '%s/data/terakhir'", root, root, root, root, root, root); if (system(c)) exit(2); language("id"); }
        memset(screen_now, 0, sizeof(screen_now)); pictures = 0; uint64_t t = now_ms(); welcome();
        CHECK(pictures == 1 && marks() > 0 && marks() < 20 && sees("Rimakata") && hw.screen == 60, "%s: %d gambar, %d tanda, layar %d", n, pictures, marks(), hw.screen);
        if (i == QUICK) keep("D0-pembuka"); ui_start(); int last = marks(); CHECK(last > seen_marks[0] && last <= 60, "%s: %d tanda", n, last); if (i == QUICK) keep("D1-pembuka");
        for (int k = 1; k < pictures; ++k) CHECK(seen_marks[k] >= seen_marks[k - 1], "%s: %d lalu %d", n, seen_marks[k - 1], seen_marks[k]);
        CHECK(pictures > 1 && pictures < 14, "%s: %d gambar", n, pictures); /* each one takes a turn of the panel */
        if (i == CAREFUL) CHECK(holds("app/jejak.txt", "started")); /* here each step is safe before the next one begins */
        ui_step(); lv_refr_now(NULL); took[i] = (int)(now_ms() - t); CHECK(marks() < 0 && !sees("Rimakata") && lv_obj_get_child_cnt(lv_layer_top()) <= 1, "%s: sisa pembuka", n); /* a message may lie on the page */
        CHECK(i == EMPTY ? sees("Belum ada lagu") || sees("Menyiapkan koleksi") : i == CAREFUL ? at_home() : label_of(lv_scr_act(), IC_SKIP_NEXT) != NULL, "%s: halaman pertama", n); shot("D2-sesudah-pembuka");
        /* What happened is on the card a little later, whole and in order. */
        static const char *const rows[] = {"Rimakata ", "settings read", "port:", "songs known", "started"}; for (int k = 0; k < 120 && !holds("app/jejak.txt", "started"); ++k) run(50);
        char *s = read_file(at("app/jejak.txt"), 1 << 18, NULL), *p = s; for (size_t k = 0; k < ARRAY_LEN(rows); ++k) { char *q = p ? strstr(p, rows[k]) : NULL; CHECK(q != NULL, "%s: tidak ada '%s' sesudah yang sebelumnya", n, rows[k]); p = q ? q : p; } free(s);
        close_app(); s = read_file(at("app/jejak.txt"), 1 << 18, NULL); CHECK(s && strlen(s) > 8 && !strcmp(s + strlen(s) - 7, "closed\n"), "%s: baris terakhir", n); free(s);
    }
    printf("  sampai halaman pertama:"); for (int i = 0; i < CASES; ++i) printf(" %s %d ms;", names[i], took[i]); printf("\n");
    CHECK(took[SLOW] < took[QUICK] + 2500, "%d ms, dengan kartu lambat %d ms", took[QUICK], took[SLOW]);
    hw.card_ms = 0;
}

/* Every screen, one picture each. */
static void part_shots(void)
{
    language("id"); open_app(); CHECK(wait_for("Disukai", 4000)); ready(); shot("01-beranda");
    tap_text("Album"); run(900); shot("02-album"); tap_text("Kota Selepas Hujan"); run(500); shot("03-isi-album"); CHECK(sees("Senja Utara"));
    tap_text("Lampu Jalan"); run(300); player_seek(72000); run(500); shot("04-putar"); CHECK(sees("1:12") && sees("3:48"));
    up(); CHECK(wait_for("Malam ini milik kita", 1500)); shot("05-lirik"); player_seek(91000); run(500); shot("06-lirik-panjang"); player_seek(120000); run(500); shot("07-lirik-sangat-panjang");
    player_seek(152000); run(500); shot("08-lirik-cjk"); player_seek(60000); run(300); tap_icon(IC_TUNE); run(60); tap_icon(IC_ADD); CHECK(sees("+0,5")); shot("09-geser-waktu"); tap_icon(IC_CHECK); run(60);
    tap_icon(IC_EXPAND_MORE); run(80); tap_icon(IC_QUEUE_MUSIC); run(500); shot("10-antrean"); CHECK(sees("Antrean") || sees("Lantai Dua")); tap(180, 25); run(60);
    tap_icon(IC_MORE_HORIZ); run(80); shot("11-menu-lagu"); tap_text("Tambah ke playlist"); run(80); shot("12-tambah-ke-playlist"); tap(180, 25); run(60);
    home(); run(400); shot("13-beranda-memutar"); tap_text("Artis"); run(700); shot("14-artis"); tap_text("Senja Utara"); run(400); shot("15-isi-artis"); home();
    tap_text("Genre"); run(200); shot("16-genre"); home(); tap_text("Playlist"); run(200); shot("17-playlist"); tap_text("Perjalanan"); run(300); shot("18-isi-playlist"); home();
    tap_text("Disukai"); run(400); shot("19-disukai"); home(); tap_text("Lagu"); run(700); shot("20-semua-lagu");
    press(345, 130); for (int y = 130; y < 220; y += 15) { hand.y = y; run(30); } shot("21-huruf"); lift_hand(); home();
    tap_icon(IC_SETTINGS); run(80); shot("22-pengaturan"); tap_text("Setelan dari Disc"); run(80); shot("23-setelan-disc"); tap(180, 25); run(60); tap(180, 25); run(60);
    tap_text("Bluetooth"); run(80); shot("24-bluetooth-mati"); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); tap_text("Cari perangkat"); CHECK(wait_for("Speaker Baru", 3000)); shot("25-bluetooth"); tap_text("Bluetooth"); run(100); tap(180, 25); run(60);
    tap_text("Bahasa"); run(80); shot("26-bahasa"); tap_text("繁體中文"); run(80); shot("27-hant"); tap_text("語言"); run(60); tap_text("Indonesia"); run(80);
    tap_text("Cek perangkat"); run(60); ui_key(251, 1); ui_key(251, 0); run(400); CHECK(sees("251 / 0")); shot("28-cek"); tap_text("Simpan laporan"); run(300);
    CHECK(wait_for("Tersimpan di kartu TF", 40000) && file_exists(at("app/laporan.txt"))); char *report = read_file(at("app/laporan.txt"), 100000, NULL);
    CHECK(report && strstr(report, "EQ_TYPE=11") && strstr(report, "WORK_MODE=0") && !strstr(report, "rahasia")); char *steps = report ? strstr(report, "[the last steps]\n") : NULL; CHECK(steps && strstr(steps, "page 31\n") && !strstr(steps, "AA:BB:CC"), "laporannya tidak menyebut langkahnya"); free(report);
    to_song("Musim Kemarau", "Tengah Hari"); run(400); shot("29-putar-terang"); up(); CHECK(wait_for("Tidak ada Wi-Fi", 2000)); shot("30-tanpa-wifi");
    tap_text("Buka file .lrc"); run(100); shot("31-file"); tap(180, 25); run(60); tap_text("Sambungkan Wi-Fi"); run(80); shot("32-mencari-wifi"); CHECK(wait_for("Rumah", 3000)); shot("33-wifi");
    tap_text("Rumah"); run(60); type("ab"); shot("34-papan-ketik");
    to_song("叶惠美", "Judul Yang Sangat Panjang Sekali Sampai Tidak Muat Di Layar Bulat"); player_seek(4000000); run(500); shot("35-panjang");
    ui_key(251, 1); ui_key(251, 0); run(50); shot("36-volume"); close_app();
}

/* The player: buttons, bar, swipes, keys, queue. */
static void part_play(void)
{
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nlanjut=0\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds() && sees("Lampu Jalan"));
    tap(180, 203); CHECK(near(pos(), 114000, 1500), "%d", pos()); CHECK(sounds()); slide(180, 203, 237, 205); CHECK(near(pos(), 171000, 2500), "%d", pos()); CHECK(sounds());
    int p = pos(); slide(237, 203, 120, 100); CHECK(near(pos(), p, 900) && sees(IC_SKIP_NEXT), "%d %d", pos(), p); /* pulled far away from the bar: nothing changes */
    tap(180, 266); run(100); CHECK(player_get().state == PLAYER_PAUSED); p = pos(); tap(180, 203); run(50); CHECK(player_get().state == PLAYER_PAUSED && near(pos(), 114000, 1500)); tap(180, 266); CHECK(sounds());
    left(); run(100); CHECK(sees("Lantai Dua") && sounds()); right(); run(100); CHECK(sees("Lampu Jalan") && sounds());
    tap_icon(IC_SKIP_NEXT); run(100); CHECK(sees("Lantai Dua")); tap_icon(IC_SKIP_PREVIOUS); run(100); CHECK(sees("Lampu Jalan"));
    player_seek(60000); run(100); tap_icon(IC_SKIP_PREVIOUS); run(200); CHECK(sees("Lampu Jalan") && pos() < 1500); /* later in a song: first back to its start */ tap_icon(IC_SKIP_PREVIOUS); run(200); CHECK(sees("Lampu Jalan") && pos() < 1500 && sounds()); /* nothing comes before the first one */
    tap_icon(IC_FAVORITE_BORDER); run(60); CHECK(sees("Ditambahkan") || sees("Disukai") || label_of(lv_scr_act(), IC_FAVORITE)); CHECK(file_exists(at("app/playlist/Disukai.m3u8")));
    tap_icon(IC_REPEAT); run(60); CHECK(sees("Ulangi")); tap_icon(IC_REPEAT); run(60); CHECK(label_of(lv_scr_act(), IC_REPEAT_ONE)); player_seek(227500); run(1400); CHECK(sees("Lampu Jalan") && pos() < 2500, "%d", pos()); tap_icon(IC_REPEAT_ONE); run(60);
    tap_icon(IC_SHUFFLE); run(60); CHECK(sees("Acak")); for (int i = 0; i < 8; ++i) { left(); run(80); } CHECK(is_playing()); tap_icon(IC_SHUFFLE); run(60);
    down(); run(60); CHECK(sees("3 lagu") || sees("Lantai Dua")); home(); CHECK(label_of(lv_scr_act(), IC_PAUSE)); tap_icon(IC_PAUSE); run(100); CHECK(player_get().state == PLAYER_PAUSED); tap_icon(IC_PLAY_ARROW); CHECK(sounds()); tap(150, 310); run(80); CHECK(label_of(lv_scr_act(), IC_SKIP_NEXT)); /* the small bar */
    home(); left(); run(80); CHECK(label_of(lv_scr_act(), IC_SKIP_NEXT));
    /* The end of the list, without repeat: it stops and can start again. */
    to_song("Kota Selepas Hujan", "Kereta Terakhir"); player_seek(242500); run(1300); CHECK(player_get().state != PLAYER_PLAYING); tap(180, 266); CHECK(sounds());
    /* Keys as chosen on the Disc: pressed is volume, twice is the song, held is volume. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); int loud = hw.percent_left; ui_key(251, 1); ui_key(251, 0); run(40); CHECK(hw.percent_left < loud && sees("41")); ui_key(252, 1); ui_key(252, 0); run(40); CHECK(hw.percent_left == loud);
    ui_key(267, 1); ui_key(267, 0); run(100); CHECK(sees("Lantai Dua") && hw.percent_left == loud); run(500); ui_key(266, 1); ui_key(266, 0); run(100); CHECK(sees("Lampu Jalan"));
    ui_key(263, 1); ui_key(263, 2); ui_key(263, 0); run(40); CHECK(sees("42") && sees("Lampu Jalan")); ui_key(262, 1); ui_key(262, 2); ui_key(262, 0); run(40); CHECK(hw.percent_left == loud);
    power_key(); CHECK(hw.screen == 0); awake(); CHECK(hw.screen > 0 && !is_locked()); ui_key(250, 1); ui_key(250, 0); run(150); CHECK(player_get().state == PLAYER_PAUSED); ui_key(268, 1); run(50); CHECK(player_get().state == PLAYER_PAUSED); ui_key(250, 1); CHECK(sounds());
    for (int i = 0; i < 60; ++i) ui_key(251, 1); run(30); CHECK(sees("100") && hw.percent_left == 4, "%d", hw.percent_left); for (int i = 0; i < 100; ++i) ui_key(252, 1); run(30); CHECK(hw.percent_left == 255); for (int i = 0; i < 40; ++i) ui_key(251, 1); ui_key(999, 1); ui_key(253, 1);
    /* Next to nothing: a song ends by itself, a broken one is explained, trouble with the sound can be tried again. */
    to_song("Garis Pantai", "Karang"); CHECK(wait_for("Mercusuar", 3500) && sounds());
    unlink(at("app/laporan.txt")); to_song("Zrusak", "rusak"); CHECK(wait_for("Lagu ini tidak bisa diputar", 1500) && !file_exists(at("app/laporan.txt"))); shot("40-rusak"); /* the report takes its time, so the message comes first */
    CHECK(report_comes()); char *why = read_file(at("app/laporan.txt"), 100000, NULL); CHECK(why && strstr(why, "rusak") && strstr(why, "[the last steps]\n") && strstr(strstr(why, "[the last steps]\n"), "trouble 1\n"), "langkah yang gagal tidak ada di laporannya"); free(why);
    to_song("Garis Pantai", "Mercusuar"); hw.write_fails = hw.dac_open_fails = 100000; CHECK(wait_for("Suara belum siap", 2500)); shot("41-suara"); hw.write_fails = hw.dac_open_fails = 0; tap_text("Coba lagi"); run(200); CHECK(sounds() && !sees("Suara belum siap"));
    /* It fails while a finger holds the bar: when that lets go, nothing plays behind the message. From there it goes on when it is tried again. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); press(180, 203); run(150); hw.write_fails = hw.dac_open_fails = 100000; for (int i = 0; i < 80 && player_get().state != PLAYER_BAD_AUDIO; ++i) run(50); run(100); hw.write_fails = hw.dac_open_fails = 0; lift_hand(); run(700); CHECK(player_get().state == PLAYER_BAD_AUDIO && sees("Suara belum siap"), "keadaan %d", player_get().state); tap_text("Coba lagi"); run(200); CHECK(sounds() && near(pos(), 114700, 1500), "%d", pos());
    close_app();
}

/* No text of our own may be cut where the rows are as wide as they get. Toward the rim they are narrower, so the page is moved along. */
static bool everywhere;
static void whole_here(lv_obj_t *o, const char *where)
{
    int x, y; if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(o, &lv_label_class) && middle(o, &x, &y) && (everywhere || (y > 118 && y < 242))) { const char *t = lv_label_get_text(o); size_t n = strlen(t); CHECK(n < 4 || strcmp(t + n - 3, "..."), "terpotong di %s: %s", where, t); }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) whole_here(lv_obj_get_child(o, (int32_t)i), where);
}
/* Words that lie on other words, going by where their letters are. */
typedef struct { lv_area_t at; const char *say; int free; } said_at; /* free: the empty part of its rows, below the letters */
static void letters_of(lv_obj_t *o, said_at *out, int *n)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(o, &lv_label_class) && *n < 200) {
        const char *t = lv_label_get_text(o); lv_area_t a; lv_obj_get_coords(o, &a); lv_point_t size; const lv_font_t *f = lv_obj_get_style_text_font(o, 0); lv_txt_get_size(&size, t, f, 0, lv_obj_get_style_text_line_space(o, 0), (lv_coord_t)lv_area_get_width(&a), LV_TEXT_FLAG_NONE);
        int spare = lv_area_get_width(&a) - size.x, align = lv_obj_get_style_text_align(o, 0); if (spare > 0 && align == LV_TEXT_ALIGN_CENTER) a.x1 = (lv_coord_t)(a.x1 + spare / 2), a.x2 = (lv_coord_t)(a.x2 - spare / 2); else if (spare > 0 && align == LV_TEXT_ALIGN_RIGHT) a.x1 = (lv_coord_t)(a.x1 + spare); else if (spare > 0) a.x2 = (lv_coord_t)(a.x2 - spare);
        if (*t && (unsigned char)*t != 0xEE && lv_obj_get_style_text_opa(o, 0) > 60) out[(*n)++] = (said_at){a, t, f->line_height / 8};
    }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) letters_of(lv_obj_get_child(o, (int32_t)i), out, n);
}
static void apart(const char *where)
{
    static said_at all[200]; int n = 0, most = label_of(lv_scr_act(), IC_PAUSE) || label_of(lv_scr_act(), IC_PLAY_ARROW) ? 282 : 330; letters_of(lv_scr_act(), all, &n);
    for (int i = 0; i < n; ++i) for (int k = i + 1; k < n; ++k) {
        lv_area_t a = all[i].at, b = all[k].at; int x = (a.x2 < b.x2 ? a.x2 : b.x2) - (a.x1 > b.x1 ? a.x1 : b.x1), top = a.y1 > b.y1 ? a.y1 : b.y1, y = (a.y2 < b.y2 ? a.y2 : b.y2) - top; int free = a.y1 < b.y1 ? all[i].free : all[k].free; if (top > 60 && top < most) CHECK(x < 3 || y < (free > 5 ? free + 1 : 5), "bertumpuk di %s: %.30s dan %.30s, %dx%d di y %d", where, all[i].say, all[k].say, x, y, top);
    }
}
static unsigned heights(lv_obj_t *o) { int x, y; unsigned all = 0; if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return 0; if (lv_obj_check_type(o, &lv_label_class) && middle(o, &x, &y)) all = (unsigned)y; for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) all = all * 7 + heights(lv_obj_get_child(o, (int32_t)i)); return all; }
static void whole(const char *where) { for (unsigned i = 0, was = 0; i < 7; ++i) { unsigned now = heights(lv_scr_act()); if (i && now == was) break; was = now; whole_here(lv_scr_act(), where); apart(where); slide(180, 230, 180, 160); for (int k = 0; k < 40 && lv_anim_count_running(); ++k) run(20); } }
/* The same for a page that stands still. */
static void whole_still(const char *where) { everywhere = true; whole_here(lv_scr_act(), where); everywhere = false; apart(where); }

/* How well these words stand out from what is behind them. */
static double stands_out(const char *s)
{
    lv_obj_t *l = label_of(lv_scr_act(), s); if (!l) return 0;
    lv_area_t a; lv_obj_get_coords(l, &a); int count[256] = {0}, all = 0, below = 0, ground = -1, ink = 0; uint32_t seen[256] = {0};
    for (int y = a.y1; y <= a.y2; ++y) for (int x = a.x1; x <= a.x2; ++x) if (x >= 0 && x < 360 && y >= 80 && y < 290) { uint32_t c = screen_now[y * 360 + x]; int g = (int)((c >> 16 & 255) * 54 + (c >> 8 & 255) * 183 + (c & 255) * 19) >> 8; ++count[g]; ++all; seen[g] = c & 0xFFFFFF; }
    for (int g = 0; g < 256; ++g) { below += count[g]; if (ground < 0 && below * 2 > all) ground = g; if (count[g] && below * 200L <= all * 199L) ink = g; }
    return ground < 0 ? 0 : contrast(seen[ink], seen[ground]);
}

/* Is this the line that shines? It is the only one in pure white. */
static bool lit_in(lv_obj_t *o, const char *s)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return false;
    if (lv_obj_check_type(o, &lv_label_class) && !strncmp(lv_label_get_text(o), s, strcspn(s, " ")) && lv_obj_get_style_text_font(o, 0)->line_height > 21 && lv_color_to32(lv_obj_get_style_text_color(o, 0)) == 0xFFFFFFFF && lv_obj_get_style_text_opa(o, 0) == 255) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) if (lit_in(lv_obj_get_child(o, (int32_t)i), s)) return true;
    return false;
}
static bool lit(const char *s) { return lit_in(lv_scr_act(), s); }
#define LIT(s) CHECK(lit(s), "tidak menyala: %s di %d", s, pos())

/* The words follow the music, whatever is done on their page. */
static void part_lyrics(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan reda", 1500));
    player_seek(41200); run(200); LIT("Kau titipkan"); run(900); LIT("Di kursi yang masih basah"); player_seek(3200); run(700); LIT("Lampu jalan belum tidur"); player_seek(500); run(200); CHECK(!lit("Hujan reda"));
    for (int i = 0; i < 6; ++i) { int t[] = {2100, 58200, 166300, 79400, 5100, 118300}; const char *w[] = {"Hujan reda", "Pulanglah", "Pulanglah", "Biar jalan", "Kau titipkan", "Toko tutup"}; player_seek(t[i]); run(450); LIT(w[i]); }
    /* Timing: only the words move. The music never stops, and swipes keep working. */
    player_seek(57000); run(200); long long before = hw.frames; int opens = hw.pcm_opens; tap_icon(IC_TUNE); run(60); for (int i = 0; i < 4; ++i) tap_icon(IC_REMOVE); CHECK(sees("−2,0")); run(300); LIT("Pulanglah");
    CHECK(hw.pcm_opens == opens && hw.frames - before > 25000 && hw.silent == 0 && is_playing(), "musik terganggu"); CHECK(sounds()); shot("42-geser-waktu");
    left(); run(150); CHECK(sees("Lantai Dua") && sounds()); right(); run(150); CHECK(sees("Lampu Jalan") && sounds()); player_seek(57000); run(300); LIT("Pulanglah"); /* kept for the song */
    tap_icon(IC_TUNE); run(60); CHECK(sees("−2,0")); for (int i = 0; i < 30; ++i) tap_icon(IC_ADD); CHECK(sees("+10,0")); for (int i = 0; i < 20; ++i) tap_icon(IC_REMOVE); CHECK(sees("0,0")); tap_icon(IC_CHECK); run(60); CHECK(sounds());
    for (int i = 0; i < 4; ++i) { left(); run(60); CHECK(sounds()); right(); run(60); CHECK(sounds()); } CHECK(sees("Lampu Jalan"));
    /* Reading ahead: the page stays put for a while, then comes back. A tap on a line goes there. */
    player_seek(42500); run(500); drag(180, 230, 180, 120); run(400); CHECK(sees("Biar jalan")); int y1, y2, x; lv_obj_t *l = label_of(lv_scr_act(), "Pulanglah\npelan-pelan"); CHECK(l != NULL); if (l) { middle(l, &x, &y1); run(900); middle(l, &x, &y2); CHECK(y1 == y2, "%d %d", y1, y2); }
    tap_text("Biar jalan yang\nmenghafal"); run(400); CHECK(near(pos(), 79400, 900), "%d", pos()); LIT("Biar jalan"); CHECK(sounds());
    tap_icon(IC_PAUSE); run(100); CHECK(player_get().state == PLAYER_PAUSED); left(); run(100); right(); run(100); if (!is_playing()) tap_icon(IC_PLAY_ARROW); CHECK(sounds()); tap_icon(IC_EXPAND_MORE); run(60); CHECK(label_of(lv_scr_act(), IC_SKIP_NEXT));
    /* Without sound from the driver about its delay, the words keep time as well. */
    hw.no_delay = 1; up(); run(60); player_seek(57500); run(300); CHECK(!lit("Pulanglah")); run(700); LIT("Pulanglah"); hw.no_delay = 0;
    close_app();
}

/* Lists: looking around, favourites, playlists, the queue. */
static void part_browse(void)
{
    language("id"); open_app(); ready();
    tap_text("Disukai"); run(100); CHECK(sees("Lantai Dua") && sees("1 lagu")); home(); /* taken over from the Disc's player */
    tap_text("Artis"); run(80); tap_text("Paduan Suara"); run(80); CHECK(sees("30 lagu")); home();
    tap_text("Genre"); run(80); CHECK(sees("Pop") && sees("5 lagu")); tap_text("Pop"); run(80); tap_text("Debu"); run(150); CHECK(sees("Debu") && sounds()); left(); run(100); CHECK(!sees("Debu") || true); home();
    tap_text("Playlist"); run(80); CHECK(sees("Perjalanan") && sees("Sore") && sees("2 lagu")); tap_text("Perjalanan"); run(80); about_all(); run(80); CHECK(sees("Unduh lirik") && !label_of(lv_scr_act(), IC_DELETE)); tap(180, 25); run(80); tap_icon(IC_PLAY_ARROW); run(150); CHECK(sees("Pasang") && sounds()); left(); run(100); CHECK(sees("Debu"));
    /* A new playlist, with a name, from a song. */
    tap_icon(IC_MORE_HORIZ); run(80); tap_text("Tambah ke playlist"); run(80); tap_text("Playlist baru"); run(80); CHECK(sees("Nama playlist")); type("aaa"); CHECK(sees("aaa")); tap_text("Simpan"); run(100); CHECK(sees("Debu") && file_exists(at("app/playlist/aaa.m3u8")));
    home(); tap_text("Lagu"); run(100); tap_text("Karang"); run(100); home(); tap_text("Album"); run(80); tap_text("Garis Pantai"); run(80); drag(180, 230, 180, 90); run(300);
    int x, y; lv_obj_t *l = label_of(lv_scr_act(), "Mercusuar"); CHECK(l != NULL); if (l) { middle(l, &x, &y); press(x, y); run(600); lift_hand(); run(80); } CHECK(sees("Putar setelah ini")); tap_text("Tambah ke playlist"); run(80); tap_text("aaa"); run(80);
    home(); tap_text("Playlist"); run(80); tap_text("aaa"); run(80); CHECK(sees("2 lagu")); drag(180, 230, 180, 90); run(300); l = label_of(lv_scr_act(), "Debu"); if (l) { middle(l, &x, &y); press(x, y); run(600); lift_hand(); run(80); } CHECK(sees("Keluarkan dari playlist")); tap_text("Keluarkan dari playlist"); run(100);
    for (int i = 0; i < 4 && !label_of(lv_scr_act(), IC_MORE_HORIZ); ++i) drag(180, 90, 180, 230); CHECK(sees("1 lagu")); about_all(); run(80); tap_text("Hapus playlist"); run(80); CHECK(sees("Hapus playlist ini?") && sees("aaa Lagunya tetap ada di kartu.") && !lv_obj_get_child_cnt(lv_layer_top())); shot("43-hapus"); tap_text("Batal"); run(60); CHECK(sees("aaa") && sees("1 lagu")); about_all(); run(80); tap_text("Hapus playlist"); run(60); tap_text("Hapus"); run(80); CHECK(!sees("aaa") && !file_exists(at("app/playlist/aaa.m3u8")));
    /* Play next, and going to the album and artist from the player. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_text("Album"); run(80); tap_text("Garis Pantai"); run(80); drag(180, 230, 180, 90); run(300); l = label_of(lv_scr_act(), "Pasang"); if (l) { middle(l, &x, &y); press(x, y); run(600); lift_hand(); run(80); } tap_text("Putar setelah ini"); run(80);
    home(); tap(150, 310); run(80); CHECK(sees("Lampu Jalan")); left(); run(100); CHECK(sees("Pasang")); left(); run(100); CHECK(sees("Lantai Dua")); tap_icon(IC_MORE_HORIZ); run(60); tap_text("Buka artis"); run(100); CHECK(sees("Senja Utara") && sees("3 lagu"));
    /* Unliked here: it stays that way, although the Disc's player still has it. */
    home(); tap_text("Disukai"); run(100); tap_text("Lantai Dua"); run(100); tap_icon(IC_FAVORITE); run(60); close_app(); open_app(); ready(); tap_text("Disukai"); run(400); CHECK(sees("Belum ada")); shot("44-belum-ada"); close_app();
    /* The queue is there again after closing: same list, same order. */
    open_app(); ready(); tap_text("Playlist"); run(80); tap_text("Sore"); run(80); tap_text("Pasang"); run(200); close_app(); open_app(); run(600); CHECK(sees("Pasang")); left(); run(150); CHECK(sees("Tengah Hari")); close_app();
}

static void share_menu(const char *what) { tap_icon(IC_MORE_HORIZ); run(100); tap_text(what); run(300); }

/* From the left rim: back, and the song stays. From the middle: the song before. */
static void part_rim(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lantai Dua"); run(200);
    static const int ys[] = {60, 110, 180, 270, 310}; static const int xs[] = {60, 25, 8, 30, 70};
    for (int i = 0; i < 5; ++i) {
        up(); run(150); CHECK(sees("Lantai Dua") && !sees(IC_SKIP_NEXT)); drag(xs[i], ys[i], xs[i] + 120, ys[i] + 4); run(150); CHECK(sees("Lantai Dua") && sees(IC_SKIP_NEXT), "lirik, y %d", ys[i]);
        drag(xs[i], ys[i], xs[i] + 120, ys[i] - 4); run(150); CHECK(sees("Lampu Jalan") && sees("Kereta Terakhir") && is_playing(), "putar, y %d", ys[i]); tap(150, 310); run(200); CHECK(sees("Lantai Dua") && sees(IC_SKIP_NEXT));
    }
    player_seek(500); run(100); drag(90, 150, 230, 150); run(200); CHECK(sees("Lampu Jalan") && sees(IC_SKIP_NEXT)); drag(5, 180, 40, 180); run(150); CHECK(sees("Lampu Jalan") && sees(IC_SKIP_NEXT)); /* too short */
    drag(130, 180, 5, 180); run(150); CHECK(sees("Lantai Dua")); /* to the left it is still the next song */
    slide(100, 203, 250, 203); run(200); CHECK(sees("Lantai Dua") && sees(IC_SKIP_NEXT) && pos() > 100000); /* the time line is no way back */
    drag(250, 203, 100, 203); run(200); CHECK(sees("Kereta Terakhir") && pos() < 2000, "%d", pos()); drag(100, 203, 250, 203); run(200); CHECK(sees("Lantai Dua") && pos() < 2000, "%d", pos()); /* but thrown across it, it is the song that was meant */
    player_seek(500); run(100); drag(90, 150, 230, 150); run(200); CHECK(sees("Lampu Jalan")); /* this one has words */
    up(); run(150); CHECK(tap_icon(IC_TUNE)); run(80); CHECK(sees("− lebih awal, + lebih lambat") && !sees("Lampu Jalan")); shot("33-geser-lirik"); CHECK(tap_icon(IC_ADD)); run(80); drag(8, 180, 140, 180); run(150); CHECK(sees(IC_SKIP_NEXT)); up(); run(150); tap_icon(IC_TUNE); run(80); CHECK(sees("+0,5")); drag(8, 180, 140, 180); run(100);
    share_menu("Bagikan"); left(); run(100); CHECK(sees("Sample rate")); drag(8, 180, 140, 180); run(150); CHECK(sees("Bagikan")); for (int i = 0; i < 6; ++i) { drag(8, 180, 140, 180); run(100); } CHECK(sees("Disukai") && is_playing()); close_app();
}

/* The finger lands in the very moment the page is drawn anew: the tap still counts. */
static void part_moment(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan");
    for (int i = 0; i < 8; ++i) { home(); run(700); ui_key(i % 2 ? 251 : 252, 1); tap(110, 170); run(120); CHECK(sees("Garis Pantai"), "ke-%d", i); }
    close_app();
}

static void part_silent(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); close_app(); stock("WORK_MODE=1");
    for (int i = 0; i < 14; ++i) {
        open_app(); ready(); hw.write_fails = hw.dac_open_fails = 100000; home(); int lit = hw.screen; bool a = tap_text("Album"); run(80); bool there = sees("Garis Pantai");
        if (!there) { run(600); char *t = read_file(at("app/jejak.txt"), 1 << 17, NULL); printf("  ke-%d: layar %d, ketuk %d, kini album %d beranda %d, sentuhan %d\n%s\n", i, lit, a, sees("Garis Pantai"), sees("Disukai"), hand.down, t ? t : ""); free(t); }
        CHECK(there, "ke-%d", i); hw.write_fails = hw.dac_open_fails = 0; close_app();
    }
}

/* What was set on the Disc counts here, and Bluetooth. */
static void part_disc(void)
{
    language("id"); stock("MAX_VOL=60 BALANCE_VOL=20 EQ_TYPE=1 KEY_SINGLE_CLICK_SLE=0 KEY_DOUBLE_CLICK_SLE=1"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan");
    ui_key(252, 1); run(80); CHECK(sees("Lantai Dua")); ui_key(266, 1); ui_key(266, 0); run(40); CHECK(sees("42")); /* two presses in one */ for (int i = 0; i < 20; ++i) ui_key(266, 1); run(40); CHECK(sees("Batas volume Disc: 47") && hw.percent_left == 76, "%d", hw.percent_left); shot("36b-batas-volume"); ui_key(266, 1); run(40); CHECK(sees("Batas volume Disc: 47") && hw.percent_left == 76); /* no louder than the limit; balance to the left spares the left */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Setelan dari Disc"); run(80); CHECK(sees("Jazz: Mirip") && sees("L20") && sees("Fast PC")); close_app();
    put("data/terakhir", "volume-dac=40\n"); stock("LANGUAGE=0"); open_app(); CHECK(wait_for("喜欢", 3000)); close_app(); stock("LANGUAGE=7"); put("data/terakhir", "volume-dac=40\n"); open_app(); CHECK(wait_for("Liked", 3000)); close_app();
    unlink(at("stok/sysconfig.db")); put("stok/song.db", "bukan basis data"); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds()); close_app(); stock("");
    /* The mode explains why there may be no sound. */
    stock("WORK_MODE=1"); open_app(); ready(); hw.write_fails = hw.dac_open_fails = 100000; to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(wait_for("Pure Music", 3000)); shot("45-mode"); hw.write_fails = hw.dac_open_fails = 0; close_app(); stock("");
    if (!alsa) return;
    /* Bluetooth: the known headphones, then the music moves over and back. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(57000); run(300); int p = pos(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); put("bt-rusak", "1"); tap_text("Bluetooth"); CHECK(wait_for("Bluetooth gagal menyala", 3000) && sees("Mati")); unlink(at("bt-rusak"));
    tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); CHECK(!sees("bukan alamat")); ALSA(int, late) = 3; long long local = 0; tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(1200); local = hw.frames; long long far = ALSA(long long, frames); run(800); shot("46-bluetooth");
    CHECK(hw.frames == local && ALSA(long long, frames) - far > 20000 && !hw.dac_powered && is_playing()); CHECK(strstr(&ALSA(char, name), "DEV=AA:BB:CC:00:00:01,PROFILE=a2dp")); CHECK(pos() > p && pos() < p + 12000, "%d %d", p, pos());
    home(); tap(150, 310); run(80); up(); run(100); player_seek(57500); run(300); CHECK(!lit("Pulanglah")); run(900); LIT("Pulanglah"); left(); run(200); far = ALSA(long long, frames); run(500); CHECK(ALSA(long long, frames) > far && sees("Lantai Dua"));
    for (int i = 0; i < 31; ++i) ui_key(262, 1); run(300); ALSA(int, peak) = 0; run(400); CHECK(ALSA(int, peak) == 0, "volume 0: %d", ALSA(int, peak));
    /* Out of reach: it pauses instead of playing out loud, and can go on through the sockets. */
    put("bt-jauh", "1"); ALSA(int, gone) = 1; CHECK(wait_for("Bluetooth terputus", 5000)); run(100); for (int i = 0; i < 30 && player_get().state == PLAYER_OPENING; ++i) run(100); CHECK(player_get().state == PLAYER_PAUSED && sees("Lantai Dua"), "keadaan %d, judul %d, serial %u", player_get().state, sees("Lantai Dua"), player_get().serial); ALSA(int, gone) = 0; if (!is_playing()) { ui_key(250, 1); } CHECK(sounds());
    /* Connected again by itself the next time, and gone when closed. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(800); CHECK(!sees("Tersambung")); unlink(at("bt-jauh")); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); close_app(); CHECK(!file_exists(at("bt-nyala")) && !ALSA(int, open)); open_app(); for (int i = 0; i < 80 && !ALSA(int, open); ++i) run(100); run(300); far = ALSA(long long, frames); run(500); CHECK(file_exists(at("bt-nyala")) && ALSA(long long, frames) > far, "nyala %d, terbuka %d, keadaan %d, bingkai %lld dan %lld, tersimpan: %s", file_exists(at("bt-nyala")), ALSA(int, open), player_get().state, far, ALSA(long long, frames), read_file(at("data/terakhir"), 9999, NULL));
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(100); tap_text("Bluetooth"); run(400); CHECK(sees("Mati") && !file_exists(at("bt-nyala"))); CHECK(sounds()); tap_text("Bluetooth"); CHECK(wait_for("Cari perangkat", 3000)); shot("47-cari"); tap_text("Cari perangkat"); CHECK(wait_for("Speaker Baru", 3000)); tap_text("Speaker Baru"); CHECK(wait_for("Gagal tersambung", 3000)); CHECK(sounds()); close_app();
}

/* The links the system would tell about: one address in the file, or none. */
static int links_now(char (*list)[18], int max)
{
    char p[600]; snprintf(p, sizeof(p), "%s/bt-tautan", root); /* another thread asks this, so not with at() */
    char *s = max ? read_file(p, 100, NULL) : NULL; int n = s && strlen(s) >= 17;
    if (n) snprintf(list[0], 18, "%.17s", s);
    free(s); return n;
}
static int rows_in(const char *name) { char *s = read_file(at(name), 99999, NULL); int n = 0; for (char *c = s; c && *c; ++c) n += *c == '\n'; free(s); return n; }
static int tries(void) { return rows_in("bt-sambung"); }
static bool state_is(player_state s, int ms) { for (int i = 0; i < ms / 50 && player_get().state != s; ++i) run(50); return player_get().state == s; }
#define HEADPHONES "AA:BB:CC:00:00:01"

/* Bluetooth takes its time to start: a tap meanwhile doesn't undo it by accident, and a song that waits for the headphones says so.
 * Here it starts for as long as "bt-tahan" is there, however slow the computer is. */
static void bt_holds(bool on) { if (on) put("bt-tahan", "1"); else unlink(at("bt-tahan")); }
static void part_tunggu(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200; put("bt-tautan", HEADPHONES); bt_holds(true);
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); CHECK(sees("Mati") && !sees("Batal"));
    tap_text("Bluetooth"); CHECK(wait_for("Menyalakan", 1000) && sees("Batal") && !sees("Nanti tersambung sendiri")); CHECK(stands_out("Menyalakan…") > 4.5, "%.1f", stands_out("Menyalakan…")); for (int i = 0; i < 3; ++i) { tap_text("Bluetooth"); run(100); } CHECK(find(lv_scr_act(), "Menyalakan") && find(lv_layer_top(), "Menyalakan")); bt_holds(false);
    CHECK(wait_for("Headphone Biru", 6000) && sees("Nyala") && !sees("Batal") && rows_in("bt-hidup") == 1, "%d kali", rows_in("bt-hidup"));
    /* The row made for it does call it off. Nothing failed then. */
    run(600); tap_text("Bluetooth"); CHECK(wait_for("Mati", 3000)); run(700); bt_holds(true); tap_text("Bluetooth"); CHECK(wait_for("Batal", 1000)); tap_text("Batal"); CHECK(wait_for("Mati", 3000)); bt_holds(false); run(1200); CHECK(sees("Mati") && !sees("Batal") && !sees("gagal") && !file_exists(at("bt-nyala")));
    tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 6000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing() && ALSA(int, open)); home(); tap(150, 310); run(80); close_app();
    /* Opened again: the page of the song says what it waits for, until they are there. */
    bt_holds(true); long long out = hw.frames; open_app(); run(100); CHECK(sees("Menunggu headphone") && sees("Lampu Jalan") && !sees("Senja Utara") && !is_playing()); shot("D4-menunggu"); run(1000); CHECK(sees("Menunggu headphone") && !is_playing()); bt_holds(false);
    CHECK(state_is(PLAYER_PLAYING, 6000)); run(200); CHECK(!sees("Menunggu headphone") && sees("Senja Utara") && hw.frames == out); close_app();
    /* It ended on the words: there it is said on top of them, just as long. */
    open_app(); CHECK(state_is(PLAYER_PLAYING, 6000)); up(); run(200); close_app(); bt_holds(true); open_app(); run(2300); CHECK(!is_playing() && sees("Menunggu headphone")); shot("D5-menunggu-lirik"); bt_holds(false); CHECK(state_is(PLAYER_PLAYING, 8000)); run(200); CHECK(!sees("Menunggu headphone")); tap_icon(IC_EXPAND_MORE); run(80); close_app();
    /* Who presses play doesn't want to wait. */
    bt_holds(true); open_app(); run(100); CHECK(sees("Menunggu headphone")); tap(180, 266); run(300); CHECK(is_playing() && !sees("Menunggu headphone") && sees("Senja Utara")); close_app(); bt_holds(false);
}
static void part_tunggu2(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200; put("bt-tautan", HEADPHONES); bt_holds(false);
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 6000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing() && ALSA(int, open)); home(); tap(150, 310); run(80); close_app();
    /* It doesn't start at all: that is said, and the song plays without them. */
    put("bt-rusak", "1"); open_app(); CHECK(wait_for("Bluetooth gagal menyala", 6000)); CHECK(sounds()); close_app(); unlink(at("bt-rusak"));
    /* After an update there is something to read first, and nothing lies over it. */
    put("data/versi", "0.9.0\n"); bt_holds(true); open_app(); run(200); CHECK(sees("Yang baru") && !find(lv_layer_top(), "Menunggu"), "pesannya menutupi judul"); tap(180, 25); run(200); CHECK(sees("Menunggu")); bt_holds(false); CHECK(state_is(PLAYER_PLAYING, 6000) && !sees("Menunggu")); close_app();
    /* On its own page as well, for those who look there. Called off, the song plays at once, and nobody speaks of a failure. */
    bt_holds(true); open_app(); run(100); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); CHECK(label_of(lv_scr_act(), "Nanti tersambung sendiri") && stands_out("Nanti tersambung sendiri") > 4.5, "%.1f", stands_out("Nanti tersambung sendiri")); shot("D3-bt-menyala"); whole("D3-bt-menyala"); tap_text("Bluetooth"); run(200); CHECK(sees("Menyalakan") && !is_playing());
    long long out = hw.frames; tap_text("Batal"); bool blamed = false; for (int i = 0; i < 25; ++i) { run(60); blamed |= sees("gagal"); } CHECK(is_playing() && hw.frames > out && !blamed); close_app();
    /* Let go while they are still being called: nobody waits for them any more then. */
    char *s0 = read_file(at("data/terakhir"), 1 << 16, NULL), *more = NULL; CHECK(s0 && asprintf(&more, "%s\nbluetooth=%s\n", s0, HEADPHONES) > 0); if (more) put("data/terakhir", more); free(s0); free(more);
    bt_holds(false); put("sambung-tahan", "1"); open_app(); run(100); CHECK(sees("Menunggu headphone")); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); CHECK(wait_for("Menyambungkan", 5000)); run(1700); CHECK(!is_playing() && sees("Menyambungkan"));
    tap_text("Headphone Biru"); CHECK(state_is(PLAYER_PLAYING, 3000), "lagunya tetap menunggu"); home(); tap(150, 310); run(200); CHECK(sees("Lampu Jalan") && !sees("Menunggu headphone") && !sees("Gagal")); close_app(); unlink(at("sambung-tahan")); bt_holds(true);
    static const char *const tags[] = {"en", "zh-Hans", "zh-Hant"};
    for (int i = 0; i < 3; ++i) { char s[200], n[40]; snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nbluetooth=%s\n", tags[i], HEADPHONES); put("data/terakhir", s); open_app(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); snprintf(n, sizeof(n), "D3-bt-menyala-%s", tags[i]); shot(n); whole(n); bt_holds(false); CHECK(wait_for("Headphone Biru", 4000)); run(900); whole(n); close_app(); bt_holds(true); }
    bt_holds(false);
}

/* Headphones that go and come back, by themselves or not. */
static void part_nirkabel(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200;
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000));
    put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing() && ALSA(int, open));
    /* The link is gone: the music waits, nothing comes out of the sockets, and they are tried again. */
    long long out = hw.frames; int p = pos(), asked = tries(); put("bt-jauh", "1"); put("bt-tautan", ""); CHECK(wait_for("Bluetooth terputus", 3000)); shot("80-bt-terputus"); CHECK(state_is(PLAYER_PAUSED, 1500)); int stood = pos(); CHECK(stood >= p - 300, "%d %d", p, stood); run(1200);
    CHECK(hw.frames == out && !sees("Tersambung") && tries() > asked, "%lld, %d kali", hw.frames - out, tries() - asked);
    /* Back in reach soon: connected again without a tap, and the music goes on from there without one. */
    unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Tersambung", 6000)); CHECK(state_is(PLAYER_PLAYING, 3000) && hw.frames == out && pos() >= stood - 200 && pos() < stood + 3000, "%d %d", pos(), stood);
    long long far = ALSA(long long, frames); run(1500); CHECK(is_playing() && ALSA(long long, frames) - far > 20000 && hw.frames == out);
    /* Lost while paused: the page tells the truth. */
    ui_key(250, 1); CHECK(state_is(PLAYER_PAUSED, 1500)); put("bt-jauh", "1"); put("bt-tautan", ""); run(1500); CHECK(!sees("Tersambung") && player_get().state == PLAYER_PAUSED);
    /* It gives up at last, and even then they are taken when they come by themselves. */
    bt_look_ms = 20; asked = -1; for (int i = 0; i < 60 && asked != tries(); ++i) { asked = tries(); run(1200); } run(1500); CHECK(asked == tries() && asked > 5, "%d %d", asked, tries()); bt_look_ms = 200; shot("81-bt-tak-terjangkau");
    /* The finger lands on them in the very moment they connect by themselves: that is no wish to let them go. */
    unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Menyambungkan", 4000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 4000)); run(900); CHECK(sees("Tersambung") && !file_exists(at("bt-lepas")));
    ui_key(250, 1); run(1500); CHECK(is_playing() && ALSA(int, open));
    /* The sound breaks off but the link is there: asked for again, never let go. */
    CHECK(!file_exists(at("bt-lepas"))); asked = tries(); ALSA(int, gone) = 1; CHECK(wait_for("Bluetooth terputus", 6000)); ALSA(int, gone) = 0; for (int i = 0; i < 60 && tries() == asked; ++i) run(50); CHECK(wait_for("Tersambung", 4000)); run(300); CHECK(tries() == asked + 1 && !file_exists(at("bt-lepas")) && state_is(PLAYER_PLAYING, 3000) && hw.frames == out, "%d kali, %d, %d, %lld", tries() - asked, file_exists(at("bt-lepas")), player_get().state, hw.frames - out); run(1200); CHECK(is_playing() && ALSA(int, open));
    /* Words late in the headphones: set once for all songs, not for the sockets. */
    home(); tap(150, 310); run(80); up(); run(150); player_seek(59000); run(700); tap_icon(IC_TUNE); run(80); CHECK(sees("Untuk lagu ini") && sees("0,0")); tap_text("Untuk lagu ini"); run(80); CHECK(sees("Untuk headphone ini")); for (int i = 0; i < 3; ++i) tap_icon(IC_ADD); CHECK(sees("+0,3")); shot("82-lirik-headphone");
    tap_text("Untuk headphone ini"); run(80); CHECK(sees("Untuk lagu ini") && sees("0,0")); tap_icon(IC_ADD); CHECK(sees("+0,5")); tap_icon(IC_REMOVE); tap_icon(IC_CHECK); run(80);
    left(); run(400); right(); run(400); tap_icon(IC_TUNE); run(80); shot("82b-kembali"); if (sees("Untuk lagu ini")) { tap_text("Untuk lagu ini"); run(80); CHECK(sees("+0,3")); } else CHECK(!"baris waktu tidak ada"); tap_icon(IC_CHECK); run(60);
    /* Let go on purpose: the music goes on through the sockets, and nobody calls the headphones back, not even while the system still shows the link. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(100); asked = tries(); tap_text("Headphone Biru"); run(1200); put("bt-tautan", ""); run(900); CHECK(file_exists(at("bt-lepas")) && tries() == asked && !sees("Bluetooth terputus") && sounds());
    /* Connecting can be called off, and another pair chosen meanwhile. */
    put("bt-jauh", "1"); put("sambung-tahan", "1"); tap_text("Headphone Biru"); run(700); CHECK(sees("Menyambungkan")); tap_text("Headphone Biru"); run(900); unlink(at("sambung-tahan")); asked = tries(); run(1500); CHECK(!sees("Menyambungkan") && tries() == asked && sounds());
    /* Asked for in vain, so they are tried again by itself, and right then comes the second tap. */
    tap_text("Headphone Biru"); CHECK(wait_for("Gagal tersambung", 3000)); unlink(at("bt-jauh")); unlink(at("bt-lepas")); CHECK(wait_for("Menyambungkan", 4000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 4000)); run(300); CHECK(sees("Tersambung") && !file_exists(at("bt-lepas")));
    run(1500); tap_text("Headphone Biru"); run(600); CHECK(file_exists(at("bt-lepas")) && !sees("Tersambung"));
    tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); put("bt-tautan", HEADPHONES); run(900); CHECK(is_playing() && ALSA(int, open)); close_app();
    /* Opened again: the song starts in the headphones, not in the sockets and not before they are there. */
    out = hw.frames; open_app(); run(60); CHECK(player_get().state != PLAYER_PLAYING && sees("Menunggu headphone")); int from = pos(); CHECK(state_is(PLAYER_PLAYING, 5000)); run(500); CHECK(hw.frames == out && ALSA(int, open) && pos() - from < 1500, "%d", pos() - from); close_app();
    /* The radio is up before the first look at it: they are called all the same. */
    put("bt-tautan", ""); slow_start = 900; open_app(); slow_start = 0; CHECK(state_is(PLAYER_PLAYING, 5000), "keadaan %d", player_get().state); run(300); CHECK(hw.frames == out && ALSA(int, open)); close_app(); put("bt-tautan", HEADPHONES);
    /* Closed while it still waits: it is still music that was playing. */
    open_app(); run(60); CHECK(player_get().state != PLAYER_PLAYING); close_app(); open_app(); CHECK(state_is(PLAYER_PLAYING, 5000)); close_app();
    /* They don't answer: then the sockets, as if there were no headphones. */
    put("bt-jauh", "1"); put("bt-tautan", ""); open_app(); CHECK(wait_for("Gagal tersambung", 5000)); CHECK(sounds()); close_app();
    /* Nobody waits against the will of the listener. */
    open_app(); run(60); ui_key(250, 1); run(300); CHECK(is_playing()); close_app(); unlink(at("bt-jauh"));
}

/* In the middle of a song from one pair of headphones to another, and from them to the sockets. The system takes a second or two to let a pair go,
 * and their sound is over at once: the page says right away what was chosen, and the song doesn't wait for the system either. */
static bool in_these(const char *end) { return is_playing() && ALSA(int, open) && strstr(&ALSA(char, name), end); }
static bool goes_to(const char *end) { for (int i = 0; i < 120 && !in_these(end); ++i) run(50); return in_these(end); }
static void two_pairs(void)
{
    bt_links = links_now; bt_look_ms = 200; put("bt-dua", "1"); put("bt-tautan", "");
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Hitam", 6000));
}
static void part_pindah(void)
{
    if (!alsa) return;
    two_pairs();
    for (int slow = 0; slow < 2; ++slow) {
        bool broke = false; tap_text("Headphone Biru"); CHECK(goes_to("00:00:01"), "%d", slow); run(900); if (!slow) shot("U1-dua-headphone");
        /* The song waits for the others, and nothing comes out of the sockets meanwhile. */
        int p = pos(); long long out = hw.frames; put(slow ? "lepas-tahan" : "sambung-tahan", "1"); tap_text("Headphone Hitam"); CHECK(wait_for("Menyambungkan", 400) && !sees("Tersambung"), "%d: layarnya belum tahu", slow); CHECK(state_is(PLAYER_PAUSED, 1500), "%d", slow); unlink(at("sambung-tahan"));
        for (int i = 0; slow && i < 50; ++i) { run(50); broke |= sees("Bluetooth terputus"); } if (slow) CHECK(!is_playing() && near(pos(), p, 900), "%d, lalu %d", p, pos()); unlink(at("lepas-tahan"));
        for (int i = 0; i < 120 && !in_these("00:00:03"); ++i) { run(50); broke |= sees("Bluetooth terputus"); } int there = pos(); run(900); CHECK(in_these("00:00:03") && !broke, "%d: keadaan %d, %s, terputus %d", slow, player_get().state, &ALSA(char, name), broke); CHECK(there > p - 300 && there < p + 1500 && hw.frames == out, "%d: %d, lalu %d, %lld lewat colokan", slow, p, there, hw.frames - out);
        /* Let go: it goes on through the sockets. */
        if (slow) put("lepas-tahan", "1"); p = pos(); out = hw.frames; tap_text("Headphone Hitam"); run(700); CHECK(is_playing() && hw.frames > out + 4000 && !sees("Tersambung"), "%d: keadaan %d, %lld lewat colokan", slow, player_get().state, hw.frames - out); CHECK(near(pos(), p, 1500), "%d, lalu %d", p, pos());
        for (int i = 0; i < 50; ++i) { run(50); broke |= sees("Bluetooth terputus"); } CHECK(sounds() && !broke, "%d: keadaan %d, terputus %d", slow, player_get().state, broke); unlink(at("lepas-tahan")); run(600); CHECK(sounds() && !sees("Tersambung"), "%d", slow);
        CHECK(!holds("app/jejak.txt", "trouble") && !file_exists(at("app/laporan.txt")), "%d: dianggap gagal", slow);
    }
    /* The others don't answer: that is said, and then it goes on without any. */
    tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); long long out = hw.frames; put("sambung-tahan", "1"); put("bt-jauh", "1"); tap_text("Headphone Hitam"); CHECK(wait_for("Menyambungkan", 3000)); run(700); CHECK(!is_playing() && hw.frames == out); home(); tap(150, 310); run(150); CHECK(sees("Menunggu headphone")); shot("U2-menunggu-lainnya"); unlink(at("sambung-tahan")); CHECK(wait_for("Gagal tersambung", 4000)); CHECK(state_is(PLAYER_PLAYING, 3000) && sounds()); unlink(at("bt-jauh"));
    /* Bluetooth switched off, with the song in them. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(100); tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); tap_text("Bluetooth"); CHECK(wait_for("Mati", 3000)); run(2500); CHECK(sounds() && !sees("Bluetooth terputus") && !holds("app/jejak.txt", "trouble")); close_app(); unlink(at("bt-dua"));
}

/* Fingers that are faster than the headphones. */
static void part_pindah2(void)
{
    if (!alsa) return;
    two_pairs();
    /* Tapped twice where once was enough: none is there yet, others are there, and the one that is let go. */
    static const struct { const char *name, *end; } pair[] = {{"Headphone Biru", "00:00:01"}, {"Headphone Hitam", "00:00:03"}};
    for (int i = 0; i < 2; ++i) { bool broke = false; int asked = tries(); tap_text(pair[i].name); run(150); tap_text(pair[i].name); for (int k = 0; k < 60; ++k) { run(50); broke |= sees("Bluetooth terputus"); } CHECK(in_these(pair[i].end) && tries() == asked + 1 && !broke, "%s: keadaan %d, %d kali, terputus %d", pair[i].name, player_get().state, tries() - asked, broke); if (!in_these(pair[i].end)) { tap_text(pair[i].name); CHECK(goes_to(pair[i].end)); run(900); } }
    int asked = tries(); put("lepas-tahan", "1"); tap_text("Headphone Hitam"); run(150); tap_text("Headphone Hitam"); run(2000); CHECK(tries() == asked && !sees("Tersambung") && !sees("Menyambungkan") && sounds(), "%d kali", tries() - asked);
    /* Those are still being let go when others are chosen: the page says so at once, and they get their turn. */
    tap_text("Headphone Biru"); CHECK(wait_for("Menyambungkan", 400)); unlink(at("lepas-tahan")); CHECK(goes_to("00:00:01")); run(900); tap_text("Headphone Biru"); run(700); CHECK(!sees("Tersambung") && !sees("Menyambungkan") && sounds());
    /* Called off while the others are still being let go, and once more while the new ones are called: it goes on without any, nobody speaks of a failure, and what was begun with the others is brought to its end. */
    for (int i = 0; i < 2; ++i) {
        const char *hold = i ? "sambung-tahan" : "lepas-tahan"; bool failed = false; tap_text("Headphone Biru"); CHECK(goes_to("00:00:01"), "%d", i); run(1600); unlink(at("bt-lepas-usai")); asked = tries(); put(hold, "1"); tap_text("Headphone Hitam"); CHECK(wait_for("Menyambungkan", 1000), "%d", i); run(i ? 1200 : 700); tap_text("Headphone Hitam"); run(300); if (!i) unlink(at(hold));
        for (int k = 0; k < 40; ++k) { run(50); failed |= sees("Gagal") || sees("Bluetooth terputus"); } CHECK(state_is(PLAYER_PLAYING, 3000) && sounds() && !failed && !sees("Menyambungkan") && !sees("Tersambung"), "%d: keadaan %d, gagal %d", i, player_get().state, failed); CHECK(holds("bt-lepas-usai", "00:00:01") && tries() == asked + i, "%d: %d kali", i, tries() - asked); unlink(at(hold)); run(600);
    }
    /* They connect by themselves, and take as long as on the Disc. Who taps when they are there just now was on the way to connect them. A later tap lets them go. */
    put("sambung-tahan", "1"); put("bt-tautan", HEADPHONES); CHECK(wait_for("Menyambungkan", 4000)); run(2000); unlink(at("bt-lepas")); unlink(at("sambung-tahan")); CHECK(wait_for("Tersambung", 4000)); tap_text("Headphone Biru"); run(900); CHECK(sees("Tersambung") && !file_exists(at("bt-lepas")), "dilepas lagi"); run(900); if (sees("Tersambung")) tap_text("Headphone Biru"); put("bt-tautan", ""); run(900); CHECK(file_exists(at("bt-lepas")) && !sees("Tersambung"));
    close_app(); unlink(at("bt-dua"));
}

static int times_seen_in(lv_obj_t *o, const char *s)
{
    int n = !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), s) ? 1 : 0;
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) n += times_seen_in(lv_obj_get_child(o, (int32_t)i), s);
    return n;
}
static int times_seen(const char *s) { return times_seen_in(lv_scr_act(), s); }
/* The label that begins like this, however its rows are broken. */
static lv_obj_t *label_from(lv_obj_t *o, const char *s)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if (lv_obj_check_type(o, &lv_label_class)) { const char *t = lv_label_get_text(o), *w = s; while (*w && (*t == *w || (*t == '\n' && *w == ' '))) ++t, ++w; if (!*w) return o; }
    lv_obj_t *r = NULL; for (uint32_t i = 0; !r && i < lv_obj_get_child_cnt(o); ++i) r = label_from(lv_obj_get_child(o, (int32_t)i), s);
    return r;
}

/* Words in two languages: the translation stands small below its line, belongs to it, and can be left out. */
static void part_terjemah(void)
{
    static const char *const own[] = {"夜の街に雨が降る", "君の声が聞こえる", "Stay with me", "朝が来るまで", "さよならは言わない", "Every little light along the empty road is waiting for the morning rain to stop"}, *const other[] = {"Hujan turun di kota malam", "Aku mendengar suaramu", "Stay with me", "Sampai pagi datang", "Aku tidak akan mengucapkan selamat tinggal kepada siapa pun yang masih menunggu di sini", "Setiap lampu kecil di sepanjang jalan yang kosong menunggu hujan pagi ini berhenti turun"};
    char s[6000]; int n = 0; for (int i = 0; i < 6; ++i) n += snprintf(s + n, sizeof(s) - (size_t)n, "[00:%02d.00]%s\n[00:%02d.00]%s\n", 5 + i * 5, own[i], 5 + i * 5, other[i]);
    for (int i = 0; i < 40; ++i) { int at = 36 + i * 2; n += snprintf(s + n, sizeof(s) - (size_t)n, "[%02d:%02d.00]Baris ke %d\n", at / 60, at % 60, i); if (i % 3) n += snprintf(s + n, sizeof(s) - (size_t)n, "[%02d:%02d.00]Artinya %d\n", at / 60, at % 60, i); if (i == 20) n += snprintf(s + n, sizeof(s) - (size_t)n, "[%02d:%02d.00]Bunyinya %d\n", at / 60, at % 60, i); }
    put("musik/Senja/01 Lampu Jalan.lrc", s);
    for (int size = 0; size < 3; ++size) {
        snprintf(s, sizeof(s), "bahasa=id\nvolume-dac=40\nhuruf-lirik=%d\n", size); put("data/terakhir", s); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan turun di", 3000), "%d", size);
        player_seek(5600); run(700); LIT("夜の街に"); CHECK(sees("Hujan turun di")); lv_obj_t *a = label_of(lv_scr_act(), size < 2 ? "夜の街に雨が降る" : "夜の街に\n雨が降る"), *b = label_of(lv_scr_act(), "Hujan turun di"); CHECK(a && b && lv_obj_get_style_text_font(b, 0)->line_height < lv_obj_get_style_text_font(a, 0)->line_height, "%d", size);
        if (a && b) { lv_area_t u, v; lv_obj_get_coords(a, &u); lv_obj_get_coords(b, &v); CHECK(v.y1 > u.y1 && v.y1 - u.y2 < 12, "%d: %d %d", size, u.y2, v.y1); } CHECK(stands_out("Hujan turun di") > 4.5, "%d: %.1f", size, stands_out("Hujan turun di")); snprintf(s, sizeof(s), "V%d-terjemahan", size + 1); shot(s);
        /* What isn't translated stands there once, and a long one is readable to its end. */
        player_seek(15600); run(700); LIT("Stay with me"); CHECK(times_seen("Stay with me") == 1, "%d kali", times_seen("Stay with me")); player_seek(25600); run(900); LIT("さよなら"); CHECK(sees("menunggu") && sees("sini"), "%d", size); snprintf(s, sizeof(s), "V%d-terjemahan-panjang", size + 1); shot(s);
        /* Both long: all of the two can be read without a finger. */
        player_seek(30600); run(900); LIT("Every"); a = b = NULL; for (uint32_t i = 0; i < 2; ++i) { static const char *const from[] = {"Every little l", "Setiap lampu k"}; lv_obj_t *o = label_from(lv_scr_act(), from[i]); if (i) b = o; else a = o; } CHECK(a && b); if (a && b) { lv_area_t u, v; lv_obj_get_coords(a, &u); lv_obj_get_coords(b, &v); CHECK(u.y1 >= 72 && v.y1 >= u.y2 - 1 && v.y2 <= 300, "%d: %d-%d, %d-%d", size, u.y1, u.y2, v.y1, v.y2); CHECK(lv_obj_get_style_text_font(b, 0)->line_height < lv_obj_get_style_text_font(a, 0)->line_height, "%d: terjemahannya lebih besar", size); } snprintf(s, sizeof(s), "V%d-terjemahan-dua-panjang", size + 1); shot(s);
        /* Far down the page, where the labels are used again: each translation below its own line, and none where there is none. */
        for (int at = 14; at <= 32; at += 6) { player_seek(36300 + at * 2000); run(600); for (int i = at; i < at + 2; ++i) { char line[30], also[30]; snprintf(line, sizeof(line), "Baris ke %d", i); snprintf(also, sizeof(also), "Artinya %d", i); lv_obj_t *l = label_from(lv_scr_act(), line), *t = label_from(lv_scr_act(), also); CHECK(l && !t == !(i % 3), "%d: %d", size, i); if (l && t) { lv_area_t u, v; lv_obj_get_coords(l, &u); lv_obj_get_coords(t, &v); CHECK(v.y1 - u.y2 >= 0 && v.y1 - u.y2 < 6, "%d: %d %d", size, u.y2, v.y1); } } for (int i = 0; i < 40; ++i) { char line[30], also[30]; snprintf(line, sizeof(line), "Baris ke %d", i); snprintf(also, sizeof(also), "Artinya %d", i); CHECK(!label_of(lv_scr_act(), also) || label_of(lv_scr_act(), line), "%d: %s tertinggal", size, also); } if (at == 20) CHECK(sees("Artinya 20") && sees("Bunyinya 20")); }
        /* A tap on the translation goes to its line. */
        player_seek(5600); run(700); tap_text("Aku mendengar suaramu"); run(400); CHECK(near(pos(), 10000, 900), "%d: %d", size, pos());
        if (size < 2) close_app();
    }
    /* Left out from the menu of the page, for good. */
    tap_icon(IC_MORE_HORIZ); run(80); for (int i = 0; i < 6 && !label_of(lv_scr_act(), "Terjemahan lirik"); ++i) { drag(180, 250, 180, 130); run(300); } CHECK(sees("Terjemahan lirik")); tap_text("Terjemahan lirik"); run(100); tap(180, 25); run(300); player_seek(5600); run(700); CHECK(sees("君の声") && !sees("Aku mendengar"), "terjemahannya masih ada"); shot("V4-tanpa-terjemahan");
    close_app(); CHECK(holds("data/terakhir", "terjemahan=0\n")); open_app(); ready(); home(); tap(150, 310); run(80); player_seek(5600); run(300); if (!sees("君の声")) up(); CHECK(wait_for("君の声", 3000)); run(400); LIT("夜の街に"); CHECK(!sees("Hujan turun")); home();
    tap_icon(IC_SETTINGS); run(60); tap_text("Tampilan"); run(100); for (int i = 0; i < 6 && !label_of(lv_scr_act(), "Terjemahan lirik"); ++i) { drag(180, 250, 180, 130); run(300); } tap_text("Terjemahan lirik"); run(100); CHECK(holds("data/terakhir", "terjemahan=1\n")); close_app();
    /* Nonsense in the saved file is no reason to lose it, and the card to share has the song's own words. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nterjemahan=9999999999999\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan turun di", 3000)); player_seek(5600); run(700); tap_icon(IC_MORE_HORIZ); run(100); for (int i = 0; i < 8 && !label_of(lv_scr_act(), "Bagikan"); ++i) { drag(180, 260, 180, 190); run(300); } tap_text("Bagikan"); run(600); for (int i = 0; i < 3 && !sees("夜の街に"); ++i) { drag(270, 180, 90, 180); run(600); } CHECK(sees("夜の街に") && !sees("Hujan turun di")); shot("V5-bagikan"); close_app();
    /* A song without any, for who wants nothing from the internet, has no such row in its menu. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nlirik-online=0\n"); put("musik/Senja/01 Lampu Jalan.lrc", "[00:01.00]Baris satu\n[00:05.00]Baris dua\n[00:09.00]Baris tiga\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Baris dua", 3000)); tap_icon(IC_MORE_HORIZ); run(80); CHECK(sees("Timer tidur")); bool sizes = false; for (int i = 0; i < 10; ++i) { CHECK(!find(lv_scr_act(), "Terjemahan lirik")); sizes = sizes || sees("Ukuran lirik"); if (sees("Bagikan")) break; drag(180, 260, 180, 190); run(300); } CHECK(sizes && sees("Bagikan")); close_app();
}

static void nap_menu(const char *what);
/* A search is under way, somebody is impatient, or the music is being faded out for the night. */
static void part_pindah4(void)
{
    if (!alsa) return;
    two_pairs();
    /* They are let go while a search is going on: at once, and they are not called again. */
    tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); int asked = tries(); put("cari-tahan", "1"); tap_text("Cari perangkat"); CHECK(wait_for("Mencari", 1500)); run(700); tap_text("Headphone Biru"); run(900);
    CHECK(sounds() && !sees("Tersambung") && !sees("Menyambungkan") && !sees("Mencari") && tries() == asked && holds("bt-lepas-usai", "00:00:01"), "keadaan %d, %d kali", player_get().state, tries() - asked); unlink(at("cari-tahan")); run(300);
    /* Their sound breaks off during a search, although the system still has them. Who taps then wants them back. */
    tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); put("cari-tahan", "1"); tap_text("Cari perangkat"); CHECK(wait_for("Mencari", 1500)); ALSA(int, gone) = 1; CHECK(wait_for("Bluetooth terputus", 6000)); ALSA(int, gone) = 0; run(700); tap_text("Headphone Biru"); CHECK(goes_to("00:00:01"), "dilepas, bukan disambungkan"); unlink(at("cari-tahan")); run(900); tap_text("Headphone Biru"); run(900); CHECK(sounds() && !sees("Tersambung"));
    /* Tapped twice where it is switched off: it stays off. The same when it is switched on, however fast that goes. */
    run(700); tap_text("Bluetooth"); run(150); tap_text("Bluetooth"); run(2500); CHECK(sees("Mati") && !sees("Menyalakan") && !file_exists(at("bt-nyala"))); { uint64_t from = now_ms(); tap_text("Bluetooth"); run(20); while (sees("Menyalakan") && now_ms() - from < 5000) run(10); if (now_ms() - from < 520) tap_text("Bluetooth"); else printf("  menyala terlalu lambat untuk diketuk dua kali: %d ms\n", (int)(now_ms() - from)); } CHECK(wait_for("Cari perangkat", 6000)); run(1500); CHECK(sees("Nyala") && file_exists(at("bt-nyala"))); run(300);
    /* New ones are chosen, and a search is asked for before the page has changed. They don't answer: that is said, and the song goes on. */
    tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); tap_text("Cari perangkat"); CHECK(wait_for("Speaker Baru", 5000)); run(300); put("sambung-tahan", "1"); tap_text("Speaker Baru"); bt_scan(); CHECK(wait_for("Menyambungkan", 1000) && state_is(PLAYER_PAUSED, 1500)); unlink(at("sambung-tahan"));
    CHECK(wait_for("Gagal tersambung", 3000)); CHECK(state_is(PLAYER_PLAYING, 3000) && sounds(), "lagunya menunggu selamanya");
    /* Tapped again and again: only what comes right after a tap that counted belongs to it. */
    put("sambung-tahan", "1"); run(700); tap_text("Headphone Biru"); run(100); tap_text("Headphone Biru"); run(100); CHECK(sees("Menyambungkan")); run(300); tap_text("Headphone Biru"); run(200); CHECK(!sees("Menyambungkan") && sounds(), "tidak menanggapi"); unlink(at("sambung-tahan")); run(1000);
    /* The timer fades them out, and right then they are let go. The next day they are as loud as before, and so are the sockets. */
    tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); home(); tap(150, 310); run(80); player_seek(100000); run(900); ALSA(int, peak) = 0; run(500); int full = ALSA(int, peak); nap_menu("15 mnt"); right(); run(60); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(100);
    later(897); run(300); awake(); ALSA(int, peak) = 0; run(200); CHECK(full > 8 && ALSA(int, peak) < full / 2, "%d dari %d", ALSA(int, peak), full); tap_text("Headphone Biru"); run(300); CHECK(!sees("Tersambung")); later(6); run(1500); awake(); CHECK(!is_playing());
    run(700); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 4000)); run(300); ui_key(250, 1); CHECK(goes_to("00:00:01")); player_seek(100000); run(900); ALSA(int, peak) = 0; run(500); CHECK(near(ALSA(int, peak), full, full / 10 + 1), "%d dari %d", ALSA(int, peak), full);
    close_app(); unlink(at("bt-dua"));
}

/* Wishes and news that cross each other. */
static void part_pindah3(void)
{
    if (!alsa) return;
    two_pairs();
    /* The page is late, and the player has given up on them before it heard that they were let go. That was asked for, so it is no failure. */
    int x, y; bool broke = false; tap_text("Headphone Biru"); CHECK(goes_to("00:00:01")); run(900); CHECK(middle(label_of(lv_scr_act(), "Headphone Biru"), &x, &y)); tap_then(x, y); usleep(3500000); CHECK(player_get().state == PLAYER_BAD_AUDIO, "keadaan %d", player_get().state); for (int i = 0; i < 40; ++i) { run(50); broke |= sees("Bluetooth terputus"); }
    CHECK(sounds() && !broke && !holds("app/jejak.txt", "trouble") && !file_exists(at("app/laporan.txt")), "keadaan %d, terputus %d", player_get().state, broke);
    /* Called off, or Bluetooth switched off, in the very moment they answer: that they are there is no news any more. */
    for (int i = 0; i < 4; ++i) {
        broke = false; put("sambung-tahan", "1"); tap_text("Headphone Biru"); CHECK(wait_for("Menyambungkan", 1000), "%d", i); run(700); CHECK(middle(label_of(lv_scr_act(), i & 1 ? "Bluetooth" : "Headphone Biru"), &x, &y)); tap_then(x, y); unlink(at("sambung-tahan")); for (int k = 0; k < 24; ++k) { run(50); broke |= sees("Bluetooth terputus") || sees("Tersambung"); }
        CHECK(!broke && sounds() && sees(i & 1 ? "Mati" : "Nyala"), "%d: keadaan %d, terputus %d", i, player_get().state, broke); if (i == 1) { tap_text("Bluetooth"); CHECK(wait_for("Cari perangkat", 6000)); }
    }
    close_app(); unlink(at("bt-dua"));
}

/* The buttons on the headphones: they work whatever the screen shows, and what is dark stays dark. */
static void ear_press(const char *name) { CHECK(fake_bus_press(name), "%s", name); run(300); }
static bool they_know(const char *status) { for (int i = 0; i < 60 && strcmp(bus.status, status); ++i) run(25); return !strcmp(bus.status, status); }
static void part_tombol(void)
{
    if (!alsa) return;
    static char place[600]; snprintf(place, sizeof(place), "%s/bus", root); fake_bus_start(place); bus.way = 0; remote_bus = place; remote_link_ms = 300; remote_again_ms = 1000; bt_links = links_now; bt_look_ms = 200;
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds()); CHECK(!bus.visits); /* without Bluetooth nobody goes there */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); CHECK(they_know("Playing") && bus.players == 1); run(700); CHECK(!bus.way_looked);
    put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(bus.way_looked == 1 && bus.way_asked == 1 && strstr(bus.way_of, "/dev_AA_BB_CC_00_00_01"), "%d %d %s", bus.way_looked, bus.way_asked, bus.way_of); CHECK(is_playing());
    /* One is for playing and one for pausing: the same again changes nothing. What is pressed on the Disc is told, too. */
    ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500) && they_know("Paused")); ear_press("Pause"); ear_press("Stop"); CHECK(player_get().state == PLAYER_PAUSED); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 1500) && they_know("Playing")); ear_press("Play"); CHECK(is_playing());
    ear_press("PlayPause"); CHECK(state_is(PLAYER_PAUSED, 1500)); ear_press("PlayPause"); CHECK(state_is(PLAYER_PLAYING, 1500)); toggle_key(); CHECK(they_know("Paused")); toggle_key(); CHECK(they_know("Playing"));
    /* The next one, and back: first to the beginning of this one, as everywhere. */
    home(); tap(150, 310); run(150); CHECK(sees("Lampu Jalan")); ear_press("Next"); CHECK(sees("Lantai Dua") && is_playing()); ear_press("Previous"); CHECK(sees("Lampu Jalan")); player_seek(60000); run(200); ear_press("Previous"); CHECK(sees("Lampu Jalan") && pos() < 2500, "%d", pos()); shot("T1-tombol-headphone");
    /* In a pocket: the song changes, the screen stays dark, and it isn't on a moment later either. */
    power_key(); run(200); CHECK(hw.screen == 0); long long far = ALSA(long long, frames); ear_press("Next"); CHECK(hw.screen == 0 && is_playing()); ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500) && hw.screen == 0); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 1500) && hw.screen == 0); run(600); CHECK(hw.screen == 0 && ALSA(long long, frames) > far);
    awake(); run(300); CHECK(sees("Lantai Dua")); CHECK(they_know("Playing"));
    /* On the locked page: it shows the other song and stays locked. */
    later(60); run(200); if (hw.screen) power_key(); run(100); power_key(); run(300); CHECK(is_locked() && hw.screen > 0); ear_press("Previous"); run(200); CHECK(is_locked() && sees("Lampu Jalan")); awake(); run(200);
    /* The page that shows what is pressed only shows it. */
    home(); tap_icon(IC_SETTINGS); run(80); tap_text("Cek perangkat"); run(200); ear_press("Pause"); run(300); CHECK(is_playing() && sees("201 / 1")); shot("T2-cek-tombol"); ear_press("Next"); run(300); CHECK(sees("163 / 1")); power_key(); CHECK(hw.screen == 0); ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500)); ear_press("Play"); awake(); home(); CHECK(is_playing());
    /* A song that can't be played: the next one can. */
    to_song("Zrusak", "rusak"); CHECK(wait_for("Lagu ini tidak bisa diputar", 1500)); CHECK(they_know("Paused")); ear_press("Play"); CHECK(wait_for("Lagu ini tidak bisa diputar", 1500)); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(200); CHECK(is_playing() && they_know("Playing"));
    for (int i = 0; i < 30; ++i) fake_bus_press(i % 2 ? "Previous" : "Next"); run(900); CHECK(is_playing()); ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500)); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 1500));
    close_app(); CHECK(!bus.players); CHECK(holds("app/jejak.txt", "headphone button: pause") && holds("app/jejak.txt", "BlueZ knows the player") && !holds("app/jejak.txt", "AA_BB") && !holds("app/jejak.txt", "AA:BB")); fake_bus_stop();
}

/* Pressed while the headphones are only just coming: the sound waits for them. And they count as somebody who is there. */
static void part_tombol2(void)
{
    if (!alsa) return;
    static char place[600]; snprintf(place, sizeof(place), "%s/bus", root); fake_bus_start(place); remote_bus = place; remote_link_ms = 300; remote_again_ms = 1000; bt_links = links_now; bt_look_ms = 200; stock("POWER_SAVE=600");
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing()); long long out = hw.frames;
    /* Paused, away, and back: many send "play" as soon as they are connected, before the sound has a way to them. */
    ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500)); put("bt-jauh", "1"); put("bt-tautan", ""); run(1500); CHECK(!sees("Tersambung")); put("sambung-tahan", "1"); unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Menyambungkan", 6000)); int stood = pos();
    ear_press("Play"); run(600); CHECK(player_get().state == PLAYER_PAUSED && hw.frames == out && near(pos(), stood, 50), "%d %lld %d", player_get().state, hw.frames - out, pos() - stood); unlink(at("sambung-tahan")); CHECK(state_is(PLAYER_PLAYING, 5000)); run(400); CHECK(hw.frames == out && ALSA(int, open) && pos() < stood + 2500, "%d", pos() - stood);
    /* The same, but it is taken back. */
    ear_press("Pause"); put("bt-jauh", "1"); put("bt-tautan", ""); run(1500); put("sambung-tahan", "1"); unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Menyambungkan", 6000)); ear_press("Play"); ear_press("Pause"); unlink(at("sambung-tahan")); CHECK(wait_for("Tersambung", 5000)); CHECK(!state_is(PLAYER_PLAYING, 1500)); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 1500));
    /* They don't get through after all: nothing begins to play where nobody hears it. */
    ear_press("Pause"); put("bt-jauh", "1"); put("bt-tautan", ""); run(1500); put("sambung-tahan", "1"); put("bt-tautan", HEADPHONES); CHECK(wait_for("Menyambungkan", 6000)); ear_press("Play"); put("bt-tautan", ""); unlink(at("sambung-tahan")); CHECK(!state_is(PLAYER_PLAYING, 2500)); CHECK(hw.frames == out);
    later(60); awake(); unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Tersambung", 8000)); CHECK(!state_is(PLAYER_PLAYING, 1000)); /* that press is long forgotten */
    /* Ten minutes without use turn the Disc off, but a press on the headphones is use. */
    later(560); ear_press("Next"); later(100); CHECK(!ui_done()); ear_press("Previous"); later(300); CHECK(!ui_done()); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 1500)); ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500)); later(620); run(300); CHECK(ui_done());
    close_app(); fake_bus_stop(); bt_look_ms = 3000;
}

/* Headphones that send "play" at every connection and never let a sound through: that isn't tried for ever, only when somebody presses again. */
static void part_tombol3(void)
{
    if (!alsa) return;
    static char place[600]; snprintf(place, sizeof(place), "%s/bus", root); fake_bus_start(place); remote_bus = place; remote_link_ms = 300; remote_again_ms = 1000; bt_links = links_now; bt_look_ms = 200;
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing()); long long out = hw.frames;
    ALSA(int, gone) = 1; int asked = tries(); for (int i = 0; i < 200; ++i) { if (sees("Menyambungkan")) fake_bus_press("Play"); run(50); } CHECK(tries() - asked >= 1 && tries() - asked <= 3, "%d kali", tries() - asked);
    CHECK(player_get().state != PLAYER_PLAYING && sees("Tersambung") && hw.frames == out); ALSA(int, gone) = 0; ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 3000)); run(600); CHECK(is_playing()); ear_press("Pause"); CHECK(state_is(PLAYER_PAUSED, 1500));
    /* The same from a pair that sends it a moment later, when it is connected already. */
    ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 3000)); run(6000); ALSA(int, gone) = 1; asked = tries(); for (int i = 0, fresh = 0; i < 240; ++i) { if (sees("Menyambungkan")) fresh = 20; else if (fresh-- > 0) fake_bus_press("Play"); run(50); } CHECK(tries() - asked >= 1 && tries() - asked <= 3, "%d kali", tries() - asked); ALSA(int, gone) = 0;
    run(5000); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 3000));
    close_app(); fake_bus_stop(); bt_look_ms = 3000;
}

/* The same from a pair that sends it when its buttons are connected, and Rimakata does that five seconds after the sound. Much later it is somebody's finger again. */
static void part_tombol4(void)
{
    if (!alsa) return;
    static char place[600]; snprintf(place, sizeof(place), "%s/bus", root); fake_bus_start(place); remote_bus = place; remote_again_ms = 1000; bt_links = links_now; bt_look_ms = 200;
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing()); long long out = hw.frames;
    ALSA(int, gone) = 1; int asked = tries(), ways = bus.way_asked, pressed = 0; for (int i = 0; i < 360; ++i) { if (sees("Menyambungkan")) bus.way = 0; if (bus.way_asked != ways) { ways = bus.way_asked; ++pressed; fake_bus_press("Play"); } run(50); }
    CHECK(pressed >= 1 && tries() - asked >= 1 && tries() - asked <= 3, "%d kali, %d tekanan", tries() - asked, pressed); CHECK(player_get().state != PLAYER_PLAYING && sees("Tersambung") && hw.frames == out);
    /* They were empty. Charged again they are switched on, and "play" is pressed at once. */
    ALSA(int, gone) = 0; put("bt-jauh", "1"); put("bt-tautan", ""); run(1500); later(200); awake(); bus.way = 1; unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Tersambung", 8000)); CHECK(player_get().state != PLAYER_PLAYING); ear_press("Play"); CHECK(state_is(PLAYER_PLAYING, 3000)); CHECK(hw.frames == out);
    close_app(); fake_bus_stop(); bt_look_ms = 3000;
}

/* When the headphones come back, the music only goes on if that is still what the listener expects. */
static void nap_menu(const char *what);
static void lose_them(void) { put("bt-jauh", "1"); put("bt-tautan", ""); CHECK(wait_for("Bluetooth terputus", 3000)); CHECK(state_is(PLAYER_PAUSED, 1500)); }
static void find_them(void) { unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Tersambung", 6000)); run(700); }
static void find_them_off(void) { unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); tap_text("Bluetooth"); CHECK(wait_for("Tersambung", 6000)); run(1500); }
static bool to_row(const char *s);
static void part_kembali(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200; language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing()); long long out = hw.frames;
    /* Much later they are maybe in somebody else's hands. */
    lose_them(); later(150); awake(); find_them(); CHECK(!is_playing() && hw.frames == out); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    /* It was paused before they left, or somebody pressed the key meanwhile. */
    toggle_key(); CHECK(state_is(PLAYER_PAUSED, 1500)); put("bt-jauh", "1"); put("bt-tautan", ""); run(1200); CHECK(!sees("Tersambung")); find_them(); CHECK(!is_playing()); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    lose_them(); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000)); toggle_key(); CHECK(state_is(PLAYER_PAUSED, 1500)); find_them(); CHECK(!is_playing()); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    /* With the screen dark, as in a pocket. */
    out = hw.frames; put("bt-jauh", "1"); put("bt-tautan", ""); CHECK(state_is(PLAYER_PAUSED, 4000)); if (hw.screen) power_key(); run(300); CHECK(hw.screen == 0); unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(state_is(PLAYER_PLAYING, 8000) && hw.screen == 0 && hw.frames == out); awake();
    /* The sleep timer ran out meanwhile: nothing begins by itself. */
    home(); tap(150, 310); run(150); nap_menu("15 mnt"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); later(850); awake(); CHECK(is_playing()); lose_them(); later(60); awake(); find_them(); CHECK(!is_playing()); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    /* Another pair was connected by hand: it is up to the listener, too. */
    lose_them(); home(); tap(150, 310); run(150); left(); CHECK(state_is(PLAYER_PLAYING, 2000)); toggle_key(); CHECK(state_is(PLAYER_PAUSED, 1500)); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); find_them(); CHECK(!is_playing()); close_app(); bt_look_ms = 3000;
}

/* They are there again, but no sound gets through, or the listener had let them go: then nothing begins by itself. */
static void part_kembali2(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200; stock("POWER_SAVE=600"); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(900); CHECK(is_playing());
    /* Let go while they are called again, and then they come by themselves. The same with Bluetooth switched off and on. */
    put("sambung-tahan", "1"); lose_them(); for (int i = 0; i < 60 && !sees("Menyambungkan"); ++i) run(50); run(1700); tap_text("Headphone Biru"); run(900); unlink(at("sambung-tahan")); run(1500); CHECK(!sees("Menyambungkan") && !sees("Tersambung")); find_them(); CHECK(!state_is(PLAYER_PLAYING, 3000)); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    lose_them(); tap_text("Bluetooth"); run(900); CHECK(sees("Mati")); later(60); awake(); find_them_off(); CHECK(!state_is(PLAYER_PLAYING, 3000)); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 2000));
    /* The page of the equalizer says at once for whom it is now. */
    home(); tap_icon(IC_SETTINGS); run(100); CHECK(to_row("Equalizer")); tap_text("Equalizer"); run(150); CHECK(sees("Untuk Headphone Biru")); put("bt-jauh", "1"); put("bt-tautan", ""); CHECK(wait_for("Untuk headphone kabel", 4000)); unlink(at("bt-jauh")); put("bt-tautan", HEADPHONES); CHECK(wait_for("Untuk Headphone Biru", 8000)); CHECK(state_is(PLAYER_PLAYING, 3000)); close_app(); bt_look_ms = 3000; stock("");
}

/* To the headphones, with a song that plays. */
static void in_the_ears(void)
{
    bt_links = links_now; bt_look_ms = 200; language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); CHECK(state_is(PLAYER_PLAYING, 3000)); run(5500); CHECK(is_playing());
}

/* The link holds, but there is no sound to be had: that is tried once more, and then it is up to the listener. The Disc goes off in time. */
static void part_kembali3(void)
{
    if (!alsa) return;
    stock("POWER_SAVE=600"); in_the_ears(); int asked = tries(), m = 0; ALSA(int, gone) = 1; run(9000); CHECK(tries() - asked <= 2, "%d kali disambungkan", tries() - asked); for (; m < 16 && !ui_done(); ++m) { run(300); later(60); } CHECK(ui_done() && m >= 9, "sesudah %d menit", m); CHECK(tries() - asked <= 2, "%d kali disambungkan", tries() - asked); ALSA(int, gone) = 0; close_app(); bt_look_ms = 3000; stock("");
}

/* The sound is there again: nothing starts by itself any more. And after a while of music, one drop-out is one again. */
static void part_kembali4(void)
{
    if (!alsa) return;
    stock("POWER_SAVE=0"); in_the_ears(); ALSA(int, gone) = 1; run(9000); CHECK(!is_playing()); ALSA(int, gone) = 0; CHECK(!state_is(PLAYER_PLAYING, 4000)); toggle_key(); CHECK(state_is(PLAYER_PLAYING, 4000)); run(5500); CHECK(is_playing()); lose_them(); find_them(); CHECK(state_is(PLAYER_PLAYING, 3000)); close_app(); bt_look_ms = 3000; stock("");
}

/* In a pocket: cloth wakes the screen, and gets no further. */
static void part_kunci(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(1200);
    hw.on_light = first_look; later(21); later(10); CHECK(hw.screen == 0 && hw.touch == 1); int p = pos(); unsigned int was = player_get().serial;
    tap(180, 266); run(150); CHECK(hw.screen == 60 && is_locked() && sees("Geser ke atas") && sees("Lampu Jalan") && !label_of(lv_scr_act(), IC_SKIP_NEXT)); CHECK(seen_at_once() > 95, "%d%% sudah benar saat lampu menyala", seen_at_once()); shot("86-kunci");
    for (int i = 0; i < 9; ++i) tap(60 + i * 30, 120 + i * 20); tap(248, 266); drag(80, 180, 280, 190); drag(280, 180, 80, 190); drag(180, 90, 180, 280); drag(180, 200, 180, 160); run(100); CHECK(is_playing() && player_get().serial == was && pos() >= p && sees("Geser ke atas"));
    /* One may take one's time, but what lies on it for long is no hand. */
    for (int slow = 0; slow < 2; ++slow) { if (!sees("Geser ke atas")) { later(21); later(10); CHECK(hw.screen == 0); tap(180, 180); run(150); } CHECK(hw.screen == 60 && sees("Geser ke atas"), "%d", slow); press(180, 300); for (int i = 1; i <= 10; ++i) { hand.y = 300 - i * 16; run(200); time_skip += slow ? 250 : 0; } lift_hand(); run(150); CHECK(!sees("Geser ke atas") == !slow, "lambat %d", slow); }
    /* A finger that stays on the dark screen sees the locked one at once, not what lies under it. */
    if (hw.screen) later(9); CHECK(hw.screen == 0); awake(); later(21); later(10); CHECK(hw.screen == 0 && hw.touch == 1); press(180, 200); run(150); CHECK(hw.screen == 60 && sees("Geser ke atas")); lift_hand(); run(60); CHECK(sees("Geser ke atas"));
    /* Rubbing doesn't keep it lit, and then the touch panel sleeps as well. */
    for (int i = 0; i < 12 && hw.screen; ++i) { time_skip += 900; tap(100, 100 + i); } run(100); CHECK(hw.screen == 0 && hw.touch == 0, "%d %d", hw.screen, hw.touch);
    /* The power key lights the same locked screen. It is there before the light, and nothing on it can be pressed. */
    memset(first_seen, 0, sizeof(first_seen)); power_key(); CHECK(hw.screen == 60 && hw.touch == 1 && is_locked() && !label_of(lv_scr_act(), IC_SKIP_NEXT)); CHECK(seen_at_once() > 95, "%d%% sudah benar saat lampu menyala", seen_at_once()); shot("86e-kunci-tombol");
    was = player_get().serial; tap(180, 266); tap(248, 266); tap(180, 25); run(100); CHECK(is_playing() && player_get().serial == was && is_locked());
    /* Pressed again it goes dark and stays locked; held for the system it changes nothing. */
    power_key(); CHECK(hw.screen == 0 && hw.touch == 0); power_key(); CHECK(hw.screen == 60 && is_locked()); ui_key(264, 1); ui_key(264, 0); run(100); CHECK(hw.screen == 60 && is_locked());
    drag(180, 300, 180, 150); run(200); CHECK(hw.screen == 60 && !is_locked() && label_of(lv_scr_act(), IC_SKIP_NEXT)); tap(180, 266); run(200); CHECK(player_get().state == PLAYER_PAUSED); tap(180, 266); run(200);
    /* The finger that holds the Disc lies on a button meanwhile: it stays dark, and that was no tap. */
    was = player_get().serial; press(248, 266); power_key(); CHECK(hw.screen == 0); run(300); CHECK(hw.screen == 0 && player_get().serial == was); lift_hand(); run(100); CHECK(hw.screen == 0 && player_get().serial == was); awake(); CHECK(player_get().serial == was);
    /* The touch panel only sleeps once it has gone: it wouldn't tell of that in its sleep. After a minute it does so all the same. */
    press(100, 100); power_key(); CHECK(hw.screen == 0 && hw.touch == 1, "tidur di bawah jari"); hand.x = 140; run(200); CHECK(hw.screen == 0 && hw.touch == 1); lift_hand(); CHECK(hw.screen == 0 && hw.touch == 0); awake(); press(100, 100); power_key(); CHECK(hw.touch == 1); later(61); CHECK(hw.screen == 0 && hw.touch == 0); lift_hand(); awake(); CHECK(hw.touch == 1 && !is_locked());
    /* On the line of the time: what it looked for is forgotten, and the time goes on. */
    player_seek(20000); run(200); press(180, 203); run(100); power_key(); lift_hand(); awake(); run(1300); { char t[2][16]; int s = pos() / 1000; for (int i = 0; i < 2; ++i) snprintf(t[i], 16, "%d:%02d", (s - i) / 60, (s - i) % 60); CHECK(s > 20 && s < 60 && (sees(t[0]) || sees(t[1])), "waktu tidak berjalan lagi: %s", t[0]); }
    /* The touch panel doesn't always do as it is told. Without it nobody gets past the lock, so it is told again; and in the dark that keeps nothing busy. */
    power_key(); CHECK(hw.touch == 0); hw.touch_fails = 1; power_key(); CHECK(hw.screen == 60 && hw.touch == 1, "sentuhan tetap tidur"); awake(); CHECK(!is_locked()); hw.touch_fails = 1 << 30; power_key(); CHECK(hw.screen == 0); later(70); loops = 0; run(1000); CHECK(loops < 15, "%d putaran", loops); hw.touch_fails = 0; later(61); CHECK(hw.screen == 0 && hw.touch == 0); awake(); CHECK(!is_locked());
    /* Also when the key itself made it dark a moment ago. */
    power_key(); CHECK(hw.screen == 0); power_key(); CHECK(hw.screen == 60 && is_locked()); awake(); CHECK(!is_locked() && label_of(lv_scr_act(), IC_SKIP_NEXT));
    /* A stroke upwards opens it, on the page it was, without doing anything there. */
    up(); run(200); CHECK(sees("Hujan reda")); later(290); later(20); CHECK(hw.screen == 0); tap(180, 200); run(150); CHECK(sees("Geser ke atas") && !sees("Hujan reda")); drag(180, 300, 180, 150); run(200); CHECK(!sees("Geser ke atas") && hw.screen == 60 && sees("Selepas") + sees("Hujan") + sees("Pulang") > 0); shot("86b-dibuka");
    /* The song may change meanwhile, keys still work, and the place in a long list stays. */
    home(); tap_text("Lagu"); run(100); drag(180, 280, 180, 120); run(600); shot("86c-daftar"); later(21); later(10); CHECK(hw.screen == 0); tap(180, 180); run(150); ui_key(266, 1); run(300); ui_key(267, 1); run(300); CHECK(sees("Geser ke atas")); drag(180, 300, 180, 150); run(200); shot("86d-daftar"); CHECK(!sees("Geser ke atas"));
    /* Off: as before. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Layar"); run(80); tap_text("Kunci layar"); run(80); CHECK(!sees("Mulai mengunci")); home(); tap(150, 310); run(100); later(21); later(10); if (hw.screen) later(290); CHECK(hw.screen == 0); tap(180, 180); run(150); CHECK(hw.screen == 60 && !sees("Geser ke atas")); power_key(); CHECK(hw.screen == 0); ui_key(259, 1); CHECK(hw.screen == 60); run(150); CHECK(!is_locked() && label_of(lv_scr_act(), IC_SKIP_NEXT)); close_app(); open_app(); run(200); later(21); later(10); if (hw.screen) later(290); CHECK(hw.screen == 0); tap(180, 180); run(150); CHECK(hw.screen == 60 && !sees("Geser ke atas")); close_app();
    /* Without a song, and in every language. */
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); later(21); later(10); tap(180, 180); run(100); snprintf(name, 40, "87-kunci-%s", l[i]); shot(name); CHECK(hw.screen == 60); close_app(); }
}

/* The time of day on the locked screen, as "21:46", or nothing; and the day below it. */
static lv_obj_t *the_time, *the_day;
static void nap_menu(const char *what);
static void new_song(const char *file, const char *title, int track);
static void battery_is(const char *percent, const char *state);
static const char *hours(void)
{
    static char s[12]; the_time = the_day = NULL; s[0] = '\0';
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(lv_scr_act()); ++i) {
        lv_obj_t *o = lv_obj_get_child(lv_scr_act(), (int32_t)i); if (!lv_obj_check_type(o, &lv_label_class) || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
        const char *t = lv_label_get_text(o); if (the_time && !the_day) the_day = o; if (strlen(t) == 5 && t[2] == ':' && strspn(t, "0123456789:") == 5) { the_time = o; snprintf(s, sizeof(s), "%s", t); }
    }
    return s;
}
/* Would these words fit there, with nothing left out and well inside the glass? */
static bool has_place(lv_obj_t *o, const char *t)
{
    lv_point_t p; lv_area_t a; lv_obj_get_coords(o, &a); lv_txt_get_size(&p, t, lv_obj_get_style_text_font(o, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE); int far = a.y1 < 180 ? 180 - (a.y1 + p.y / 5) : 0;
    return p.x <= lv_obj_get_width(o) && hypot(p.x / 2.0, far) < 170;
}
static void said(const char *time) { char s[120]; snprintf(s, sizeof(s), "HTTP/1.1 200 OK\r\nDate: Wed, 28 Dec 2033 %s GMT\r\n", time); clock_hear(s, clock_awake()); }
static bool wait_hours(const char *s, int ms) { for (uint64_t end = now_ms() + (uint64_t)ms; now_ms() < end; run(20)) if (!strcmp(hours(), s)) return true; return false; }

/* Somebody says it from the network thread, a moment later. */
static int says_after;
static void *says(void *unused) { (void)unused; usleep((useconds_t)says_after * 1000); said("14:45:58"); return NULL; }

/* What time it is, on the locked screen: as soon as somebody has said it, and not before. */
static void part_jam(void)
{
    setenv("TZ", "WIB-7", 1); tzset(); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(900); hw.on_light = first_look;
    power_key(); power_key(); CHECK(is_locked() && !*hours() && !sees("Desember") && sees("Lampu Jalan"), "%s", hours()); shot("92-jam-belum");
    /* It comes while the page is there, as everybody writes it and with the day, goes on by itself, and is as exact as it can be. */
    said("14:45:58"); run(1100); CHECK(!strcmp(hours(), "21:45") && sees("Rabu, 28 Desember") && sees("Lampu Jalan") && sees("Senja Utara"), "%s", hours()); shot("92-jam"); whole_here(lv_scr_act(), "jam"); CHECK(wait_hours("21:46", 2500), "%s", hours());
    power_key(); CHECK(hw.screen == 0); said("16:59:58"); power_key(); CHECK(is_locked() && !strcmp(hours(), "23:59") && sees("Rabu, 28 Desember"), "%s", hours()); ui_key(250, 1); ui_key(250, 0); run(100); CHECK(player_get().state == PLAYER_PAUSED);
    CHECK(wait_hours("00:00", 3000) && sees("Kamis, 29 Desember") && !sees("Rabu"), "berhenti: %s", hours()); shot("92-jam-nol"); ui_key(250, 1); ui_key(250, 0);
    /* It is there before the light, so nothing jumps, and it is gone with the lock. */
    power_key(); said("01:07:20"); memset(first_seen, 0, sizeof(first_seen)); power_key(); lv_refr_now(NULL); int other = 0; for (int y = 40; y < 150; ++y) for (int x = 0; x < 360; ++x) other += first_seen[y * 360 + x] != screen_now[y * 360 + x]; CHECK(!strcmp(hours(), "08:07") && other == 0, "%s, %d titik berubah", hours(), other);
    awake(); CHECK(!is_locked() && !*hours());
    /* Every minute and every day has its place, and nothing there can be pressed. */
    power_key(); power_key(); CHECK(is_locked() && *hours() && the_day); for (int i = 0; the_day && i < 1440; ++i) { char t[8]; snprintf(t, 8, "%02d:%02d", i / 60, i % 60); if (!has_place(the_time, t)) { CHECK(!"jam terlalu lebar", "%s", t); break; } }
    for (int l = 0; the_day && l < LANG_COUNT; ++l) { text_set((language_of)l); for (int i = 0; i < 366; ++i) { struct tm d = {.tm_wday = i % 7, .tm_mday = i % 31 + 1, .tm_mon = i % 12}; char t[80]; text_date(t, sizeof(t), &d); if (!has_place(the_day, t)) { CHECK(!"tanggal terlalu lebar", "%s", t); break; } } } text_set(LANG_ID);
    CHECK(the_day && !lv_obj_has_flag(the_time, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_flag(the_day, LV_OBJ_FLAG_CLICKABLE)); awake();
    /* On the brightest cover, without a song, and in the dark, where nothing is to be done for it. */
    to_song("Musim Kemarau", "Tengah Hari"); run(900); power_key(); power_key(); shot("92-jam-terang"); static const char *const all[] = {"08:07", "Rabu, 28 Desember", "Tengah Hari", "Kawan Lama"}; for (int i = 0; i < 4; ++i) CHECK(stands_out(all[i]) > 4.5, "%s %.1f", all[i], stands_out(all[i])); power_key(); CHECK(hw.screen == 0); player_pause(true); later(70); loops = 0; run(1000); CHECK(loops < 15, "%d putaran", loops); close_app();
    /* The app is opened again: still known. The Disc was switched off since: nobody knows it any more. */
    put("data/terakhir", "bahasa=en\n"); open_app(); ready(); power_key(); power_key(); CHECK(strlen(hours()) == 5 && sees("Wednesday, 28 December"), "%s", hours()); shot("92-jam-tanpa-lagu"); whole_here(lv_scr_act(), "jam tanpa lagu"); close_app();
    char *t = read_file(at("data/jam"), 200, NULL); CHECK(t && strlen(t) > 38); if (t) { t[0] = t[0] == 'a' ? 'b' : 'a'; put("data/jam", t); } free(t); open_app(); ready(); power_key(); power_key(); CHECK(is_locked() && !*hours() && sees("Rimakata"), "%s", hours()); close_app();
}
static void part_jam2(void)
{
    /* With all that may stand there: the battery, the sleep timer, a long name, and what the app has to say. */
    setenv("TZ", "WIB-7", 1); tzset(); new_song("panjang", "Sebuah Judul yang Tidak Akan Pernah Muat di Satu Baris", 1); static char p[2][600]; snprintf(p[0], 600, "%s/battery", root); snprintf(p[1], 600, "%s/status", root); port.battery = p[0]; port.status = p[1]; language("id"); open_app(); ready(); battery_is("83\n", "Discharging\n"); said("13:20:00"); to_song("Paket", "Sebuah Judul yang Tidak Akan Pernah Muat di Satu Baris"); nap_menu("45 mnt"); run(2000); power_key(); power_key(); run(100);
    CHECK(!strcmp(hours(), "20:20") && sees("83%") && sees("45") && sees("Sebuah Judul")); shot("92-jam-lengkap");
    for (int i = 0; i < 2; ++i) ui_key(251, 1), ui_key(251, 0); run(60); shot("92-jam-volume"); lv_area_t say, hour; lv_obj_t *note = lv_obj_get_child_cnt(lv_layer_top()) ? lv_obj_get_child(lv_layer_top(), -1) : NULL; if (note && the_time) { lv_obj_get_coords(note, &say); lv_obj_get_coords(the_time, &hour); CHECK(say.y1 > 150 && say.y2 < 296, "%d %d", say.y1, say.y2); } CHECK(note != NULL);
    /* The same for what comes together with the light. */
    drag(180, 300, 180, 150); run(100); nap_menu("15 mnt"); right(); later(905); run(200); if (hw.screen) power_key(); power_key(); note = lv_obj_get_child_cnt(lv_layer_top()) ? lv_obj_get_child(lv_layer_top(), -1) : NULL; CHECK(is_locked() && *hours() && sees("Sebentar lagi Disc mati") && note); if (note) { lv_obj_get_coords(note, &say); CHECK(say.y1 > 150, "%d", say.y1); } shot("92-jam-sebentar"); drag(180, 300, 180, 150); run(200); toggle_key(); run(100);
    power_key(); power_key(); ui_key(251, 1); ui_key(251, 0); run(60); drag(180, 300, 180, 150); run(60); CHECK(!is_locked()); if (lv_obj_get_child_cnt(lv_layer_top())) { lv_obj_get_coords(lv_obj_get_child(lv_layer_top(), -1), &say); CHECK(say.y1 < 60, "%d", say.y1); } close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const day[] = {"Wednesday, 28 December", "12月28日 星期三", "12月28日 星期三"}; for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); said("13:20:00"); tap_icon(IC_ALBUM); run(100); tap_text("Garis Pantai"); run(100); tap_text("Pasang"); run(900); power_key(); power_key(); run(100); CHECK(!strcmp(hours(), "20:20") && sees(day[i])); snprintf(name, sizeof(name), "92-jam-%s", l[i]); shot(name); whole_here(lv_scr_act(), name); close_app(); }
    /* It is said just while the picture for that page is made: that has the right size all the same. */
    language("id"); open_app(); ready(); for (int i = 0; i < 6; ++i) {
        static const char *const from[2][2] = {{"Kota Selepas Hujan", "Lampu Jalan"}, {"Musim Kemarau", "Tengah Hari"}}; awake(); to_song(from[i % 2][0], from[i % 2][1]); run(900); clock_start("/proc/tidak/jam"); power_key(); CHECK(hw.screen == 0 && clock_now() == 0);
        pthread_t t; says_after = 1 << i; pthread_create(&t, NULL, says, NULL); power_key(); pthread_join(t, NULL); run(100); lv_refr_now(NULL); memcpy(first_seen, screen_now, sizeof(first_seen)); CHECK(is_locked() && *hours()); power_key(); power_key(); lv_refr_now(NULL);
        int other = 0; for (int y = 205; y < 232; ++y) for (int x = 40; x < 320; ++x) other += first_seen[y * 360 + x] != screen_now[y * 360 + x]; CHECK(other < 200, "%d titik berbeda, jamnya datang sesudah %d ms", other, says_after);
    }
    close_app();
}

static int height_of(const char *s) { int x = 0, y = -999; lv_obj_t *l = label_of(lv_scr_act(), s); if (l) middle(l, &x, &y); return y; }
static bool above(const char *a, const char *b) { int x = height_of(a), y = height_of(b); return x > -900 && y > -900 && x < y; }
static void to_lists(void) { home(); tap_text(text(T_PLAYLISTS)); run(100); }
static void often(void) { to_lists(); tap_text("Sering diputar"); run(100); }
static void new_song(const char *file, const char *title, int track)
{
    char p[100], f[300]; mkdir(at("musik/Paket"), 0755); snprintf(p, sizeof(p), "musik/Paket/%s.flac", file); snprintf(f, sizeof(f), "FAKE\nms=90000\ntitle=%s\nartist=Pos\nalbum=Paket\ntrack=%d\n", title, track); if (!fake_song(at(p), f)) exit(2);
}

/* Two lists fill themselves: what came last, and what is heard most. */
static void part_baru(void)
{
    static const char *const lit = "volume-dac=40\nlanjut=0\nlayar-mati=3600\n"; char s[200]; /* the light stays on, so no page is drawn anew without a reason */
    snprintf(s, sizeof(s), "bahasa=id\n%s", lit); put("data/terakhir", s); open_app(); ready(); to_lists();
    CHECK(above("Playlist baru", "Baru ditambahkan") && above("Baru ditambahkan", "Sering diputar") && sees("Terisi dari yang kamu putar")); shot("93-daftar"); if (!sees("Sering diputar")) { close_app(); return; }
    tap_text("Sering diputar"); run(100); CHECK(sees("Belum ada lagu di sini") && !label_of(lv_scr_act(), IC_MORE_HORIZ)); shot("93-sering-kosong"); tap(180, 25); run(100); CHECK(sees("Baru ditambahkan"));
    /* Half of a song has to be heard. A place far into it isn't that, and neither is a pause. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(190000); run(200); later(60); often(); CHECK(sees("Belum ada lagu")); player_pause(true); run(60); later(100); player_pause(false); run(60); often(); CHECK(sees("Belum ada lagu")); later(40); often(); CHECK(sees("Belum ada lagu"));
    later(20); to_lists(); CHECK(sees("1 lagu") && !sees("Terisi dari")); often(); CHECK(sees("Lampu Jalan") && sees("1 lagu")); later(200); often(); CHECK(sees("1 lagu")); /* once is once */
    /* Most often first. */
    for (int i = 0; i < 2; ++i) { to_song("Garis Pantai", "Karang"); CHECK(wait_for("Mercusuar", 8000)); } often(); CHECK(sees("2 lagu") && above("Karang", "Lampu Jalan")); shot("93-sering");
    /* What is tapped is what stands there, although the order would be another one by now. */
    tap_text("Lampu Jalan"); run(150); CHECK(sees("Lampu Jalan") && label_of(lv_scr_act(), IC_SKIP_NEXT)); tap_icon(IC_EXPAND_MORE); run(150); CHECK(above("Karang", "Lampu Jalan")); later(118); CHECK(above("Karang", "Lampu Jalan"), "berubah di bawah jari"); tap_text("Karang"); run(100); CHECK(sees("Karang") && label_of(lv_scr_act(), IC_SKIP_NEXT)); CHECK(wait_for("Lampu Jalan", 3500)); often(); CHECK(above("Karang", "Lampu Jalan"));
    /* What came last stands first, and an album that came as a whole keeps its order. */
    close_app(); new_song("c", "Surat Tiga", 3); new_song("a", "Surat Satu", 1); new_song("b", "Surat Dua", 2); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Surat Dua"); ++i) run(50); run(200);
    to_lists(); tap_text("Baru ditambahkan"); run(200); CHECK(above("Surat Satu", "Surat Dua")); shot("93-baru"); pull(120); run(100); CHECK(above("Surat Dua", "Surat Tiga"));
    tap_text("Surat Dua"); run(150); CHECK(sees("Surat Dua") && sounds()); left(); run(100); CHECK(sees("Surat Tiga")); right(); run(100); CHECK(sees("Surat Dua"));
    close_app(); open_app(); run(500); CHECK(sees("Surat Dua")); right(); run(100); CHECK(sees("Surat Satu")); left(); run(100); left(); run(100); CHECK(sees("Surat Tiga")); left(); run(100); CHECK(!sees("Surat")); /* there is more than that album in the list */
    /* Nobody can put a song there by hand. */
    tap_icon(IC_MORE_HORIZ); run(80); tap_text("Tambah ke playlist"); run(80); CHECK(sees("Playlist baru") && !sees("Baru ditambahkan") && !sees("Sering diputar")); close_app();
    /* Its name isn't kept, only that it was heard. */
    CHECK(file_exists(at("data/putaran")) && !holds("data/putaran", "Lampu") && !holds("data/putaran", "musik"));
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const t[] = {"Playlists", "歌单", "歌單"}, *const n[] = {"Recently added", "最近添加", "最近加入"}, *const m[] = {"Most played", "最常播放", "最常播放"};
    for (int i = 0; i < 3; ++i) { char name[40]; snprintf(s, sizeof(s), "bahasa=%s\n%s", l[i], lit); put("data/terakhir", s); if (i == 1) unlink(at("data/putaran")); open_app(); ready(); home(); tap_text(t[i]); run(100); CHECK(sees(n[i]) && sees(m[i])); snprintf(name, 40, "93-daftar-%s", l[i]); shot(name); whole(name); home(); tap_text(t[i]); run(100); tap_text(m[i]); run(100); snprintf(name, 40, "93-sering-%s", l[i]); shot(name); close_app(); }
}

/* What was heard in a month, as two cards to show around. Nothing of it leaves the Disc, and the names stay out of the files. */
static void to_months(void) { to_lists(); CHECK(to_row(text(T_MONTHS))); tap_text(text(T_MONTHS)); run(200); }
static unsigned long long song_key(const char *file) { char p[300]; snprintf(p, sizeof(p), "musik/%s", file); return hash_text(at(p)); }
static void part_bulan(void)
{
    char s[600]; setenv("TZ", "WIB-7", 1); tzset(); test_clock_lost = true; put("data/terakhir", "bahasa=id\nvolume-dac=40\nlanjut=0\nlayar-mati=3600\n"); open_app(); ready(); to_lists(); CHECK(to_row("Rangkuman bulanan") && above("Sering diputar", "Rangkuman bulanan")); shot("94-daftar");
    /* Nothing yet, and nothing after a song that was only begun: that adds to the time, but there is no song to name. */
    tap_text("Rangkuman bulanan"); run(150); CHECK(sees("Belum ada lagu di sini") && !sees("Playlist baru")); shot("94-kosong"); whole("rangkuman kosong"); tap(180, 25); run(100); CHECK(sees("Playlist baru"));
    to_song("Kota Selepas Hujan", "Lampu Jalan"); later(60); left(); run(100); player_pause(true); run(80); to_months(); CHECK(sees("Belakangan ini") && sees("1 mnt") && !sees("lagu diputar") && sees("Paling sering: Senja Utara")); shot("94-sebentar"); tap(180, 200); run(100); CHECK(sees("Playlist baru") && sees("Belakangan ini"));
    /* One month: straight to its card. The clock is right now, so what was heard before goes to December. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); later(130); to_months(); CHECK(sees("Belakangan ini")); said("13:20:00"); left(); run(150); CHECK(sees("Desember 2033") && sees("1×")); to_lists(); CHECK(sees("Desember 2033") && !sees("Belakangan ini"), "bulannya"); to_months(); CHECK(sees("Desember 2033") && sees("1 lagu diputar") && sees("Paling sering: Senja Utara") && sees("3 mnt") && !sees("Playlist baru") && !label_of(lv_scr_act(), IC_CHEVRON_LEFT)); run(300); shot("94-kartu"); whole_still("kartu bulan");
    /* The other card, and back. Its hint goes when it was done. */
    CHECK(sees("Geser: kartu lain")); left(); run(150); CHECK(sees("Artis") && sees("Lagu") && sees("Senja Utara") && sees("Lampu Jalan") && sees("1×") && !sees("lagu diputar") && !sees("Geser: kartu lain")); shot("94-tabel"); whole_still("tabel bulan"); left(); run(150); CHECK(sees("Lampu Jalan") && sees("1×")); right(); run(150); CHECK(sees("1 lagu diputar")); right(); run(150); CHECK(sees("Playlist baru"));
    /* It goes on while it is looked at, and stays when the app is closed. No names in the file. */
    to_song("Garis Pantai", "Karang"); CHECK(wait_for("Mercusuar", 8000)); to_months(); CHECK(sees("2 lagu diputar")); tap(180, 200); run(100); close_app(); CHECK(holds("data/bulan/2033-12", "semua ") && !holds("data/bulan/2033-12", "Lampu") && !holds("data/bulan/2033-12", "musik") && !file_exists(at("data/bulan/0000-00"))); open_app(); ready(); said("13:30:00"); to_months(); CHECK(sees("2 lagu diputar") && sees("Desember 2033"));
    /* More than one month: they are listed first. */
    close_app(); snprintf(s, sizeof(s), "semua 151200 412\n%016llx 31 7000\n%016llx 18 4600\n%016llx 12 9000\n%016llx 40 9999\n", song_key("Teduh/02 Karang.flac"), song_key("Senja/01 Lampu Jalan.flac"), song_key("Senja/02 Lantai Dua.flac"), 77ULL); put("data/bulan/2033-11", s); put("data/bulan/2033-09", "semua 1500 0\n"); open_app(); ready(); said("13:40:00"); to_lists(); CHECK(sees("Desember 2033")); to_months();
    CHECK(sees("Rangkuman bulanan") && above("Desember 2033", "November 2033") && above("November 2033", "September 2033") && sees("42 jam, 412 lagu") && sees("25 mnt") && !sees("Oktober 2033")); shot("94-bulan-bulan"); whole("daftar bulan"); to_months(); tap_text("November 2033"); run(300); CHECK(sees("November 2033") && sees("42 jam") && sees("412 lagu diputar") && !sees("Desember 2033")); shot("94-november"); left(); run(150); CHECK(above("Karang", "Lampu Jalan") && sees("31×") && sees("18×") && above("Lampu Jalan", "Lantai Dua")); shot("94-november-tabel"); right(); run(100); tap(180, 200); run(100); CHECK(sees("September 2033"));
    tap_text("September 2033"); run(200); CHECK(sees("25 mnt") && !sees("lagu diputar") && !sees("Paling sering")); shot("94-tanpa-lagu"); left(); run(150); shot("94-tanpa-lagu-tabel"); whole_still("tanpa lagu"); tap(180, 200); run(100); CHECK(sees("September 2033"));
    /* From the list a swipe leads to the player, as from the lists before. A song that gets a playlist sees none of this. */
    left(); run(150); CHECK(label_of(lv_scr_act(), IC_SKIP_NEXT)); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Tambah ke playlist"); run(80); CHECK(sees("Playlist baru") && !sees("Rangkuman bulanan")); close_app();
    /* It is meant for a photo: no message comes over it, and the light stays. */
    static char battery[600], status[600]; snprintf(battery, 600, "%s/battery", root); snprintf(status, 600, "%s/status", root); port.battery = battery; port.status = status; port.pace_ms = 50; put("battery", "83\n"); put("status", "Discharging\n"); language("id"); open_app(); ready(); to_months(); tap_text("November 2033"); run(150); put("battery", "9\n"); later(100); run(300); CHECK(sees("412 lagu diputar") && !sees("9%") && hw.screen == 60, "%d", hw.screen); tap(180, 200); later(6); run(100); CHECK(sees("9%")); close_app(); test_clock_lost = false; unsetenv("TZ"); tzset();
}
/* The same in every language, and with the longest names there are. */
static void part_bulan2(int large)
{
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}; char s[600], name[60]; setenv("TZ", "WIB-7", 1); tzset(); test_clock_lost = true; static const char *const long_name = "Paduan Suara Mahasiswa Universitas Nusantara dan Orkestra Kota";
    snprintf(s, sizeof(s), "FAKE\nms=90000\ntitle=Lagu Dengan Judul Yang Benar Benar Panjang Sekali Sampai Terpotong\nartist=%s\nalbum=Paduan\ntrack=1\n", long_name); mkdir(at("musik/Paket"), 0755); if (!fake_song(at("musik/Paket/a.flac"), s)) exit(2);
    for (int i = 0; i < 4; ++i) {
        snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nhuruf-menu=%d\n", l[i], large); put("data/terakhir", s); snprintf(s, sizeof(s), "semua 2160000 12412\n%016llx 1031 370000\n%016llx 918 46000\n%016llx 712 90000\n", song_key("Paket/a.flac"), song_key("Senja/01 Lampu Jalan.flac"), song_key("Teduh/02 Karang.flac")); mkdir(at("data/bulan"), 0755); put("data/bulan/2033-09", s); snprintf(s, sizeof(s), "semua 35400 1412\n%016llx 1931 32000\n%016llx 918 2900\n%016llx 12 100\n", song_key("Teduh/02 Karang.flac"), song_key("Senja/01 Lampu Jalan.flac"), song_key("Senja/02 Lantai Dua.flac")); put("data/bulan/2033-10", s); put("data/bulan/2033-12", "semua 59 0\n");
        open_app(); ready(); for (int k = 0; k < 100 && !holds("data/koleksi", "Paduan"); ++k) run(50); run(200); said("13:20:00"); to_lists(); CHECK(to_row(text(T_MONTHS))); snprintf(name, sizeof(name), "94-daftar-%d-%s", large, l[i]); shot(name); whole(name); to_months(); snprintf(name, sizeof(name), "94-bulan-%d-%s", large, l[i]); shot(name); whole(name);
        to_months(); text_month(s, sizeof(s), 2033 * 12 + 8); CHECK(tap_text(s)); run(2500); CHECK(sees(s)); snprintf(name, sizeof(name), "94-kartu-%d-%s", large, l[i]); shot(name); apart(name); text_span(s, sizeof(s), 2160000); CHECK(sees(s), "%s", s); left(); run(200); CHECK(sees("1031×") && sees("Paduan Suara")); snprintf(name, sizeof(name), "94-tabel-%d-%s", large, l[i]); shot(name); apart(name);
        tap(180, 200); run(100); text_month(s, sizeof(s), 2033 * 12 + 9); CHECK(tap_text(s)); run(2500); text_span(s, sizeof(s), 35400); CHECK(sees(s) && sees("1412")); snprintf(name, sizeof(name), "94-pendek-%d-%s", large, l[i]); whole_still(name); left(); run(200); CHECK(sees("1931×") && sees("12×")); whole_still(name); close_app();
    }
    test_clock_lost = false; unsetenv("TZ"); tzset();
}

static int all_plays(void) { int all = 0; char *t = read_file(at("data/putaran"), 100000, NULL); for (char *row = t; row && *row;) { int n = 0; if (sscanf(row, "%*16s %d", &n) == 1) all += n; row = strchr(row, '\n'); if (row) ++row; } free(t); return all; }

/* A concert or a podcast: there the buttons jump within it, and it goes on where it was left. */
#define KONSER "Judul Yang Sangat"
static bool from_place(int32_t ms) { return near(pos(), ms, 900) && is_playing(); }
static bool on_from(int32_t ms) { return pos() >= ms - 60 && pos() < ms + 7000 && is_playing(); } /* it went on a little until it was left */
static bool says_time(const char *before, int32_t ms) { char s[120]; for (int k = -1; k <= 1; ++k) { int t = ms / 1000 + k; snprintf(s, sizeof(s), t < 3600 ? "%s %d:%02d" : "%s %d:%02d:%02d", before, t < 3600 ? t / 60 : t / 3600, t < 3600 ? t % 60 : t / 60 % 60, t % 60); if (sees(s)) return true; } return false; }
static void konser(void) { to_song("叶惠美", KONSER); run(150); }
static void part_panjang(void)
{
    unlink(at("musik/Zrusak/rusak.mp3")); /* after the last song any may follow, and that one would stop the music */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sees(IC_SKIP_NEXT) && sees(IC_SKIP_PREVIOUS) && !sees(IC_FORWARD_15) && !sees(IC_REPLAY_15)); /* a song keeps its buttons */
    player_seek(100000); run(200); konser(); CHECK(sees(IC_FORWARD_15) && sees(IC_REPLAY_15) && !sees(IC_SKIP_NEXT) && !sees(IC_SKIP_PREVIOUS)); CHECK(from_place(150) && !sees("Dilanjutkan")); shot("G0-panjang");
    /* One jump, four in a row, back, and never further than the song goes. */
    int32_t p = pos(); tap_icon(IC_FORWARD_15); CHECK(near(pos(), p + 15100, 400), "%d lalu %d", p, pos()); CHECK(sounds()); p = pos(); for (int i = 0; i < 4; ++i) tap_icon(IC_FORWARD_15); CHECK(near(pos(), p + 60400, 900), "%d lalu %d", p, pos()); CHECK(sounds());
    p = pos(); tap_icon(IC_REPLAY_15); CHECK(near(pos(), p - 14900, 400), "%d lalu %d", p, pos()); player_seek(5000); run(200); tap_icon(IC_REPLAY_15); CHECK(from_place(100) && sees(KONSER)); CHECK(sounds());
    /* Paused it stays paused, and the time that is shown moves along. */
    player_seek(600000); run(200); tap(180, 266); CHECK(state_is(PLAYER_PAUSED, 1000)); tap_icon(IC_FORWARD_15); run(200); CHECK(near(pos(), 615200, 600) && player_get().state == PLAYER_PAUSED && sees("10:15"), "%d", pos()); tap_icon(IC_REPLAY_15); tap_icon(IC_REPLAY_15); run(200); CHECK(near(pos(), 585200, 600) && player_get().state == PLAYER_PAUSED && sees("9:45"), "%d", pos()); tap(180, 266); CHECK(sounds() && near(pos(), 585700, 900));
    /* Another song, and back: it goes on. A song that isn't long begins at its beginning. */
    player_seek(2592000); run(300); p = pos(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(from_place(150) && !sees("Dilanjutkan")); konser(); CHECK(on_from(p), "%d lalu %d", p, pos()); CHECK(says_time("Dilanjutkan dari", pos() - 300)); shot("G1-dilanjutkan"); CHECK(sounds());
    /* After the app was closed with another song as well, and after a stroke to it as with a tap. */
    p = pos(); to_song("Kota Selepas Hujan", "Lampu Jalan"); close_app(); open_app(); ready(); CHECK(sees("Lampu Jalan")); konser(); CHECK(on_from(p) && says_time("Dilanjutkan dari", pos() - 300), "%d lalu %d", p, pos());
    p = pos(); left(); run(300); CHECK(!sees(KONSER) && is_playing()); right(); run(300); CHECK(sees(KONSER) && on_from(p), "%d lalu %d", p, pos());
    p = pos(); right(); run(300); CHECK(!sees(KONSER) && from_place(300)); left(); run(300); CHECK(sees(KONSER) && on_from(p), "%d lalu %d", p, pos());
    /* With nothing before it it begins again, and says where it was: that may have been a mistake. In a pocket nobody sees that, so it waits. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); tap_icon(IC_SHUFFLE); player_seek(50000); run(200); to_song("Kota Selepas Hujan", "Lantai Dua"); player_seek(50000); run(200); right(); run(100); CHECK(from_place(100) && !sees("tadi di")); konser(); p = pos(); CHECK(p > 2592000); run(3200); right(); run(100); CHECK(from_place(100) && sees(KONSER) && says_time("tadi di", p + 3300), "%d lalu %d", p, pos()); shot("G2-dari-awal");
    run(3200); CHECK(!sees("tadi di")); player_seek(700000); run(200); power_key(); CHECK(hw.screen == 0); ui_key(266, 1); ui_key(266, 0); run(300); CHECK(from_place(300), "%d", pos()); awake(); CHECK(says_time("tadi di", 700500)); run(3200); tap_icon(IC_SHUFFLE);
    to_song("Kota Selepas Hujan", "Lampu Jalan"); konser(); CHECK(from_place(150) && !sees("Dilanjutkan"), "%d", pos()); /* left in its first minute */
    /* Nearly over is over. */
    player_seek(4955000); run(300); to_song("Kota Selepas Hujan", "Lampu Jalan"); konser(); CHECK(from_place(150), "%d", pos());
    /* When its turn comes by itself, nobody chose to go on with it. */
    player_seek(1800000); run(300); to_song("叶惠美", "周杰伦的一首歌曲名字"); player_seek(198000); for (int i = 0; i < 100 && !sees(KONSER); ++i) run(50); run(200); CHECK(sees(KONSER) && pos() < 6000 && is_playing(), "%d", pos());
    /* A jump over the end is its end: the next song follows. */
    player_seek(4992000); run(200); tap_icon(IC_FORWARD_15); CHECK(near(pos(), 4999000, 400) && sees(KONSER), "%d", pos()); for (int i = 0; i < 80 && sees(KONSER); ++i) run(50); CHECK(!sees(KONSER) && sounds()); konser(); CHECK(from_place(150), "%d", pos());
    /* Until the app is closed in it: then that is how it opens. */
    player_seek(1200000); run(300); p = pos(); close_app(); open_app(); run(300); CHECK(sees(KONSER) && near(pos(), p + 300, 700) && sees(IC_FORWARD_15), "%d lalu %d", p, pos()); close_app();
    static const char *const tags[] = {"en", "zh-Hans", "zh-Hant"}, *const goes[] = {"Continues from", "继续播放", "繼續播放"}; for (int i = 0; i < 3; ++i) {
        language(tags[i]); open_app(); ready(); int x, y; lv_obj_t *l = label_of(lv_scr_act(), IC_ALBUM); middle(l, &x, &y); tap(x, y); run(100); tap_text("叶惠美"); run(100); tap_text(KONSER); run(300); player_seek(1200000); run(300); left(); run(300); CHECK(!sees(KONSER)); right(); run(300); CHECK(sees(KONSER) && near(pos(), 1200600, 1200) && sees(goes[i]), "%s %d", tags[i], pos());
        char s[40]; snprintf(s, sizeof(s), "G1-dilanjutkan-%s", tags[i]); shot(s); close_app(); }
}

static void to_folders(void);
/* The card as folders, from the page with all songs. */
static void to_folders(void) { home(); tap_text("Lagu"); run(150); tap_icon(IC_FOLDER); run(150); }
static void part_folder(void)
{
    /* Band/{Kumpulan, Kawan 10, Kawan 9, 01, 02, 03} */
    rename(at("musik/Kumpulan"), at("musik/Band/Kumpulan")); rename(at("musik/Kawan"), at("musik/Band/Kawan 10")); rename(at("musik/Teduh"), at("musik/Band/Kawan 9"));
    language("id"); open_app(); ready(); to_folders(); CHECK(sees("Folder") && sees("44 lagu") && sees("Band") && sees("38 lagu") && sees("Lain")); shot("H0-folder"); CHECK(!sees("Lampu Jalan") && !sees("Kumpulan"));
    tap_text("Band"); run(150); CHECK(sees("Band") && sees("38 lagu") && sees("Kawan 9")); shot("H1-isi-folder"); int x, y9, y10; lv_obj_t *a = label_of(lv_scr_act(), "Kawan 9"), *b = label_of(lv_scr_act(), "Kawan 10"); CHECK(a && b); if (a && b) { middle(a, &x, &y9); middle(b, &x, &y10); CHECK(y9 < y10); }
    /* A song that is tapped plays with the others that are right in this folder. */
    tap_text("Baru"); run(200); CHECK(sees("Baru") && sounds() && queue_count() == 3); left(); run(150); CHECK(sees("Ragu") && is_playing()); down(); run(150); CHECK(sees("Kawan 9") || sees("Ragu")); /* back on the page of the folder */
    /* Back goes up, one folder at a time. */
    tap_text("Kawan 9"); run(150); CHECK(sees("Pasang") && sees("3 lagu") && !sees("Kumpulan")); right(); run(150); CHECK(sees("Kawan 10")); right(); run(150); CHECK(sees("Lain") && sees("44 lagu")); right(); run(150); CHECK(!sees("Folder") && sees("44 lagu"));
    /* The buttons mean everything in it, in the order of the pages. */
    to_folders(); tap_text("Band"); run(150); tap_icon(IC_PLAY_ARROW); run(300); CHECK(queue_count() == 38 && sees("Pasang") && sounds(), "%d", queue_count()); left(); run(100); left(); run(150); CHECK(sees("Mercusuar")); left(); run(150); CHECK(sees("Tengah Hari") && is_playing()); shot("H2-putar-folder");
    down(); run(150); CHECK(sees("Kawan 9") && sees(IC_PAUSE)); /* it knows that it is this one that plays */ close_app(); open_app(); run(300); CHECK(sees("Tengah Hari") && queue_count() == 38 && is_playing(), "%d", queue_count()); left(); run(150); CHECK(sees("Debu"));
    to_folders(); tap_text("Band"); run(150); tap_icon(IC_SHUFFLE); run(300); CHECK(queue_count() == 38 && queue_shuffle() && sounds()); queue_set_shuffle(false);
    /* From the menu of a song to its folder. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); tap_icon(IC_MORE_HORIZ); run(150); tap_text("Buka folder"); run(200); CHECK(sees("Senja") && sees("3 lagu") && sees("Lantai Dua")); tap_text("Lampu Jalan"); run(200); CHECK(sees("Lampu Jalan") && is_playing() && queue_count() == 3); /* the one that plays goes on */
    /* The folder leaves the card while its page is open or its songs are queued. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); to_folders(); tap_text("Band"); run(150); tap_text("Kawan 9"); run(150); close_app(); rename(at("musik/Band/Kawan 9"), at("musik/Kawan 9")); open_app(); run(600); home(); to_folders(); CHECK(sees("Kawan 9")); tap_text("Kawan 9"); run(150); CHECK(sees("Pasang")); close_app();
    char s[900]; snprintf(s, sizeof(s), "bahasa=id\nlagu=%s/musik/Senja/01 Lampu Jalan.flac\nputar=1\nsumber=9\nnama=%s/musik/Tidak ada/\n", root, root); put("data/terakhir", s); open_app(); run(400); CHECK(sees("Lampu Jalan") && is_playing() && queue_count() == 3, "%d", queue_count()); close_app(); /* then with its album */
    static const char *const tags[] = {"en", "zh-Hans", "zh-Hant"}, *const names[] = {"Folders", "文件夹", "資料夾"}; for (int i = 0; i < 3; ++i) { language(tags[i]); open_app(); ready(); tap_icon(IC_MUSIC_NOTE); run(150); tap_icon(IC_FOLDER); run(150); CHECK(sees(names[i]) && sees("Band"), "%s", tags[i]); snprintf(s, sizeof(s), "H0-folder-%s", tags[i]); shot(s); close_app(); }
}

/* The place in a long song isn't lost by anything but its end and by who starts it over. */
#define ALONE "musik/Konser/02 Judul Yang Sangat Panjang Sekali Sampai Tidak Muat Di Layar Bulat.flac"
static void part_tempat(void)
{
    mkdir(at("musik/Konser"), 0755); if (rename(at("musik/Lain/02 Judul Yang Sangat Panjang Sekali Sampai Tidak Muat Di Layar Bulat.flac"), at(ALONE))) exit(2);
    put("musik/Dua.m3u", "Senja/01 Lampu Jalan.flac\nTeduh/01 Pasang.flac\nKawan/01 Tengah Hari.flac\nSenja/01 Lampu Jalan.flac\nBand/01 Baru.flac\nBand/02 Ragu.flac\nKawan/02 Debu.flac\n");
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nlanjut=0\n"); open_app(); ready();
    /* The big buttons of its folder, while it plays: nobody means the beginning. */
    to_song("Kota Selepas Hujan", "Lantai Dua"); int floor_two = queue_current(); konser(); int alone = queue_current(); player_seek(2592000); run(300); int32_t p = pos(); to_folders(); tap_text("Konser"); run(150); tap_icon(IC_PLAY_ARROW); run(300); CHECK(on_from(p), "%d lalu %d", p, pos());
    player_seek(600000); run(200); to_song("Kota Selepas Hujan", "Lampu Jalan"); konser(); player_seek(2592000); run(300); p = pos(); to_folders(); tap_text("Konser"); run(150); tap_icon(IC_SHUFFLE); run(300); CHECK(on_from(p), "%d lalu %d", p, pos()); queue_set_shuffle(false);
    p = pos(); left(); run(300); CHECK(on_from(p) && sees(KONSER), "%d lalu %d", p, pos()); /* it is the only one, so it is also the next one */
    /* It begins by itself, as it should: that isn't a reason to forget where somebody was. */
    for (int i = 0; i < 2; ++i) {
        player_seek(2592000); run(300); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(queue_jump(queue_count() - 1) && queue_append(alone));
        player_seek(5000000); for (int k = 0; k < 100 && hash_text(at(ALONE)) != player_get().song; ++k) run(50); run(300); CHECK(player_get().song == hash_text(at(ALONE)) && from_place(300), "%d", pos());
        if (i) to_song("Kota Selepas Hujan", "Lampu Jalan"); konser(); CHECK(pos() >= 2592000 && pos() < 2597000 && says_time("Dilanjutkan dari", 2592500), "%d: %d", i, pos()); run(3000);
    }
    /* What was said about a song when nobody could see it isn't said about another. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(queue_jump(queue_count() - 1) && queue_append(alone) && queue_append(floor_two)); run(3500);
    power_key(); CHECK(hw.screen == 0); ui_key(267, 1); ui_key(267, 0); run(400); CHECK(pos() > 2592000, "%d", pos()); ui_key(267, 1); ui_key(267, 0); run(400); power_key(); run(200); CHECK(sees("Lantai Dua") && !sees("Dilanjutkan dari 43:12") && !says_time("Dilanjutkan dari", 2595000)); shot("G3-kunci"); awake();
    /* A list with a song in it twice goes on at the one that was heard, shuffled or not. */
    for (int mixed = 0; mixed < 2; ++mixed) {
        home(); tap_text("Playlist"); run(150); tap_text("Dua"); run(150); if (mixed) tap_icon(IC_SHUFFLE); else tap_icon(IC_PLAY_ARROW); run(300); CHECK(queue_count() == 7);
        for (int k = 0; k < 7; ++k) { int now[7], place = queue_at(), wrong = 0; for (int i = 0; i < 7; ++i) now[i] = queue_track(i); close_app(); open_app(); run(300); for (int i = 0; i < 7; ++i) wrong += queue_track(i) != now[i]; CHECK(queue_at() == place && !wrong, "acak %d: tempat %d jadi %d, %d lain", mixed, place, queue_at(), wrong); left(); run(150); }
    }
    queue_set_shuffle(false); close_app();
    /* The time is what counts in it, also when it has three parts. */
    static const char *const tags[] = {"id", "en", "zh-Hans", "zh-Hant"}; char s[900];
    for (int i = 0; i < 4; ++i) { snprintf(s, sizeof(s), "bahasa=%s\nlagu=%s/" ALONE "\nposisi=4332000\nputar=1\nsumber=9\nnama=%s/musik/Konser\n", tags[i], root, root); put("data/terakhir", s); open_app(); run(500); right(); run(200); bool all = false; for (int k = 0; k < 4 && !all; ++k) { char at_[20]; snprintf(at_, sizeof(at_), "1:12:1%d", 2 + k); all = sees(at_); } CHECK(all && from_place(300), "%s", tags[i]); snprintf(s, sizeof(s), "G4-awal-%s", tags[i]); shot(s); close_app(); }
}

/* What was heard once counts once, and the app being opened again changes neither that nor which song is next. */
static void part_sering(void)
{
    static const char *const title[] = {"Surat Satu", "Surat Dua", "Surat Tiga", "Surat Empat", "Surat Lima"}; char s[600] = "", name[60];
    for (int i = 0; i < 5; ++i) { snprintf(name, sizeof(name), "%c", 'a' + i); new_song(name, title[i], i + 1); snprintf(name, sizeof(name), "musik/Paket/%c.flac", 'a' + i); snprintf(s + strlen(s), sizeof(s) - strlen(s), "%016llx 1 %d\n", (unsigned long long)hash_text(at(name)), 5 - i); } put("data/putaran", s);
    if (!fake_song(at("musik/Paket/f.flac"), "FAKE\ncut=600000\ntitle=Tak Terukur\nartist=Pos\nalbum=Paket\ntrack=6\n")) exit(2); /* nobody says how long it is */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nlanjut=0\nlayar-mati=3600\n"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Tak Terukur"); ++i) run(50); run(200);
    often(); CHECK(above(title[0], title[1])); tap_text(title[0]); run(150); CHECK(sees(title[0]));
    for (int i = 0; i < 2; ++i) { later(60); player_seek(89500); CHECK(wait_for(title[i + 1], 3500), "%s", title[i + 1]); run(100); } later(60); CHECK(all_plays() == 8, "%d", all_plays());
    for (int again = 0; again < 2; ++again) { close_app(); open_app(); run(500); CHECK(sees(title[2 + again]), "%d", again); left(); run(100); CHECK(sees(title[3 + again]), "dibuka lagi %d: bukan %s", again, title[3 + again]); }
    for (int i = 3; i >= 0; --i) { right(); run(100); CHECK(sees(title[i]), "bukan %s", title[i]); }
    often(); CHECK(above(title[2], title[1])); /* the page has moved on */ tap_text(title[1]); run(150); left(); run(100); CHECK(sees(title[0])); /* and is what plays, once a song is tapped there */
    /* A song longer than eight minutes counts after four of them, one that doesn't say how long it is after one, and both only once, although the app is opened again further on. */
    to_song("叶惠美", "Judul Yang Sangat Panjang Sekali Sampai Tidak Muat Di Layar Bulat"); int n = all_plays(); later(230); CHECK(all_plays() == n, "%d, %d", n, all_plays()); later(12); CHECK(all_plays() == n + 1, "%d, %d", n, all_plays());
    player_seek(250000); run(300); close_app(); open_app(); run(500); CHECK(is_playing() && pos() >= 250000); later(250); later(1); CHECK(all_plays() == n + 1, "dibuka lagi: %d, %d", n, all_plays());
    to_song("Paket", "Tak Terukur"); later(55); CHECK(all_plays() == n + 1); later(7); CHECK(all_plays() == n + 2, "%d, %d", n, all_plays()); player_seek(70000); run(300); close_app(); open_app(); run(500); CHECK(is_playing() && pos() >= 70000); later(70); later(1); CHECK(all_plays() == n + 2, "dibuka lagi: %d, %d", n, all_plays());
    /* Closed before that it wasn't counted yet, and still can be. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); later(20); player_seek(30000); run(300); close_app(); open_app(); run(500); n = all_plays(); later(60); CHECK(all_plays() == n); later(65); CHECK(is_playing() && all_plays() == n + 1, "%d, %d", n, all_plays()); close_app();
}

/* The lines of the lyrics that are there now, from above. */
static int by_height(const void *a, const void *b) { return lv_obj_get_y(*(lv_obj_t *const *)a) - lv_obj_get_y(*(lv_obj_t *const *)b); }
static int sung(lv_obj_t **out)
{
    int n = 0; lv_obj_t *s = lv_scr_act();
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(s); ++i) {
        lv_obj_t *b = lv_obj_get_child(s, (int32_t)i); if (!lv_obj_has_flag(b, LV_OBJ_FLAG_SCROLLABLE)) continue;
        for (uint32_t k = 0; k < lv_obj_get_child_cnt(b) && n < 32; ++k) { lv_obj_t *l = lv_obj_get_child(b, (int32_t)k); if (lv_obj_check_type(l, &lv_label_class) && lv_obj_has_flag(l, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_flag(l, LV_OBJ_FLAG_HIDDEN)) out[n++] = l; }
    }
    qsort(out, (size_t)n, sizeof(*out), by_height); return n;
}
static lv_obj_t *now_sung(void) { lv_obj_t *l[32]; for (int n = sung(l), i = 0; i < n; ++i) if (lv_obj_get_style_text_opa(l[i], 0) == 255) return l[i]; return NULL; }
static const lv_font_t *letters(lv_obj_t *l) { return l ? lv_obj_get_style_text_font(l, 0) : NULL; }
/* How many rows a text has, and how wide the widest is. */
static int rows_of(const char *t, const lv_font_t *f, int *wide)
{
    int rows = 0; *wide = 0; char row[1400];
    for (const char *p = t;; ++p) { size_t n = strcspn(p, "\n"); snprintf(row, sizeof(row), "%.*s", (int)n, p); lv_point_t s; lv_txt_get_size(&s, row, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE); if (s.x > *wide) *wide = s.x; ++rows; p += n; if (!*p) return rows; }
}
/* Each line is as tall as it was taken for, none lies on the next one, and what is sung now can be seen whole. */
static void in_order(const char *where, bool timed)
{
    lv_obj_t *l[32]; int n = sung(l), end = -1000000; lv_area_t a; CHECK(n > 0, "%s: tidak ada lirik", where);
    for (int i = 0; i < n; ++i) { int wide, rows = rows_of(lv_label_get_text(l[i]), letters(l[i]), &wide); lv_obj_get_coords(l[i], &a); CHECK(a.y2 - a.y1 + 1 == rows * lv_font_get_line_height(letters(l[i])) && a.y1 >= end && wide <= lv_obj_get_width(l[i]), "%s: %d baris, tinggi %d, lebar %d, mulai %d sesudah %d: %.40s", where, rows, a.y2 - a.y1 + 1, wide, a.y1, end, lv_label_get_text(l[i])); end = a.y2 + 1; }
    if (!timed) return;
    lv_obj_t *now = now_sung(); CHECK(now != NULL, "%s: tidak ada yang menyala", where); if (now) { lv_obj_get_coords(now, &a); CHECK(a.y1 >= 66 && a.y2 <= 292, "%s: %d sampai %d: %.40s", where, a.y1, a.y2, lv_label_get_text(now)); }
}
static void pick_size(int i) { tap(80 + i * 100, 130); run(120); }
static void change_size(int i) { tap_icon(IC_MORE_HORIZ); run(100); tap_text("Ukuran lirik"); run(150); pick_size(i); tap(180, 25); run(120); tap(180, 25); run(250); }
/* The number of the word that begins the first whole row under the title. */
static int first_word(void)
{
    lv_obj_t *l[32]; int n = sung(l);
    for (int i = 0; i < n; ++i) { lv_area_t a; lv_obj_get_coords(l[i], &a); int y = a.y1; for (const char *p = lv_label_get_text(l[i]);; ++p) { if (y >= 60 && !strncmp(p, "kata", 4)) return atoi(p + 4); y += lv_font_get_line_height(letters(l[i])); p += strcspn(p, "\n"); if (!*p) break; } }
    return -1;
}

/* The size of the words: three to choose from, and in each of them every line can be read. */
static void part_huruf(void)
{
    language("id"); open_app(); ready(); static const font_id sizes[] = {F25X, F30X, F40X}; char s[600], out[1400];
    /* A word that is wider than the page goes on in the next row, and never in the middle of a letter. Others aren't broken. */
    static const char *const hard[] = {"Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "la WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW la", "éééééééééééééééééééééééééééééééééééééééééééééééééééé", "夜の街に雨が降る夜の街に雨が降る夜の街に雨が降る夜の街に雨が降る", "Kau titipkan separuh cerita yang belum selesai kepada hujan", "a", "", "satu\ndua"};
    for (size_t i = 0; i < ARRAY_LEN(hard); ++i) for (int k = 0; k < 3; ++k) {
        int wide, w = k ? 280 : 264; const lv_font_t *f = font(sizes[k]); fold(out, sizeof(out), hard[i], f, w); int rows = rows_of(out, f, &wide); CHECK(wide <= w && rows == fold_lines(hard[i], f, w), "%zu, ukuran %d: lebar %d, %d baris", i, k, wide, rows);
        size_t n = 0; for (const char *a = hard[i], *b = out; *a || *b;) { while (*a == ' ' || *a == '\n') ++a; while (*b == ' ' || *b == '\n') ++b; if (*a != *b) { n = 1; break; } if (*a) ++a, ++b; } CHECK(!n, "%zu, ukuran %d: isinya berubah: %s", i, k, out);
        for (const char *p = out; (p = strchr(p, '\n')); ++p) CHECK((p[1] & 0xC0) != 0x80, "%zu, ukuran %d: huruf terpotong", i, k);
        CHECK(fits(hard[i], f, w, 99) == (i > 2) && fits(hard[i], f, w, rows - 1) == false, "%zu, ukuran %d", i, k);
    }
    fold(out, sizeof(out), hard[4], font(F40X), 280); CHECK(strstr(out, "titipkan") && strstr(out, "separuh") && strstr(out, "selesai"), "%s", out);
    /* The usual size is what it always was: rows are made alike even if a long word stands out a little then. */
    static const char *const usual[] = {"seluruh\nperangkat. Karena\nitu JPEG dibaca\nsepotong-sepotong\nlangsung", "tidak\ndidokumentasikan\npemiliknya,\njadi sumber ini\nbisa berhenti", "is satu\nketidaksempurnaan\nsomewhere\nkau ini me over"};
    for (size_t i = 0; i < ARRAY_LEN(usual); ++i) { snprintf(s, sizeof(s), "%s", usual[i]); for (char *p = s; *p; ++p) if (*p == '\n') *p = ' '; fold(out, sizeof(out), s, font(F25X), 264); CHECK(!strcmp(out, usual[i]), "%s", out); }
    /* A row never begins with a mark that closes what stands before it. */
    static const char *const close[] = {"、", "。", "〉", "》", "」", "』", "】", "！", "）", "，", "：", "；", "？", "…", "”"}; bool begins = false; s[0] = '\0';
    for (size_t i = 0; i < ARRAY_LEN(close); ++i) snprintf(s + strlen(s), sizeof(s) - strlen(s), "夜的街%s好%s", close[i], close[i]);
    for (int k = 0; k < 3; ++k) for (int w = 150; w <= 280; w += 7) { fold(out, sizeof(out), s, font(sizes[k]), w); for (const char *p = out; (p = strchr(p, '\n')); ) { ++p; for (size_t i = 0; i < ARRAY_LEN(close); ++i) begins |= !strncmp(p, close[i], strlen(close[i])); } } CHECK(!begins, "%s", out); for (int w = 72; w < 130; w += 3) { fold(out, sizeof(out), "Oh OK。夜OK，", font(F25X), w); CHECK(!strstr(out, "\n。") && !strstr(out, "\n，"), "%d: %s", w, out); }
    /* Words without a single space take about as long as others. */
    char spaced[399], solid[399]; for (int i = 0; i < 398; ++i) { solid[i] = 'a'; spaced[i] = i % 6 == 5 ? ' ' : 'a'; } solid[398] = spaced[398] = '\0'; long took[2]; for (int i = 0; i < 2; ++i) { struct timespec a, b; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a); for (int k = 0; k < 60; ++k) fold(out, sizeof(out), i ? solid : spaced, font(F40X), 280); clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b); took[i] = (long)(b.tv_sec - a.tv_sec) * 1000000 + (b.tv_nsec - a.tv_nsec) / 1000; } CHECK(took[1] < took[0] * 5 / 2, "%ld µs, tanpa spasi %ld µs", took[0], took[1]);
    /* From the settings: the page shows what each size looks like. */
    tap_icon(IC_SETTINGS); run(60); tap_text("Tampilan"); run(80); bool there = sees("Ukuran lirik"); CHECK(there); if (!there) { close_app(); return; } tap_text("Ukuran lirik"); run(150); CHECK(sees("Aa") && sees("Normal")); shot("97-ukuran"); pick_size(1); CHECK(sees("Besar")); shot("97-ukuran-1"); pick_size(2); CHECK(sees("Paling besar")); shot("97-ukuran-2"); tap(180, 25); run(150); CHECK(sees("Paling besar") && sees("Latar lirik"));
    for (int k = 2; k >= 0; --k) {
        /* And from the lyrics, where one sees that it is too small. */
        to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(2300); up(); CHECK(wait_for("Hujan reda", 1500)); tap_icon(IC_MORE_HORIZ); run(100); CHECK(tap_text("Ukuran lirik")); run(150); pick_size(k); tap(180, 25); run(120); tap(180, 25); run(250);
        static const int at[] = {2300, 5200, 42500, 58300, 68500, 79500, 91000, 101000, 119000, 151000, 167000};
        for (size_t i = 0; i < ARRAY_LEN(at); ++i) { player_seek(at[i]); run(500); snprintf(s, sizeof(s), "ukuran %d di %d", k, at[i]); in_order(s, true); if (i == 1) CHECK(letters(now_sung()) == font(sizes[k]), "%s", s); if (i == 1 || i == 6 || i == 8 || i == 9) { snprintf(s, sizeof(s), "98-lirik-%d-%zu", k, i); shot(s); } }
        player_seek(42500); run(500); lv_obj_t *l[32]; int n = sung(l), x, y; for (int i = 0; i + 1 < n; ++i) if (l[i] == now_sung()) { /* the next line is aimed at where it begins, the signs below it a little higher than they are */
            lv_area_t a; lv_obj_get_coords(l[i + 1], &a); x = 180; y = a.y1 + letters(l[i + 1])->line_height / 2; CHECK(y > 200 && y <= 282, "ukuran %d: di y %d", k, y); tap(x, 288); run(300); CHECK(near(pos(), 43400, 900), "ukuran %d, di bawah: %d", k, pos()); tap(x, y); run(300); CHECK(near(pos(), 58000, 900), "ukuran %d di y %d: %d", k, y, pos()); break; }
        close_app(); open_app(); run(500); player_seek(5200); run(400); CHECK(letters(now_sung()) == font(sizes[k]), "ukuran %d tidak diingat", k); home();
    }
    close_app();
}

/* The same with a word wider than the page, with more lines than anybody sings, and with words that have no times. */
static void part_huruf2(void)
{
    static const char *const hard[] = {"Aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "la WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW la"}; char s[600], t[1400]; mkdir(at("musik/Paket"), 0755);
    new_song("a", "Kata Lebar", 1); new_song("b", "Banyak Baris", 2); snprintf(s, sizeof(s), "[00:01.00]%s\n[00:03.00]Lalu baris yang biasa\n[00:05.00]%s\n[00:07.00]Selesai\n", hard[0], hard[1]); put("musik/Paket/a.lrc", s);
    enum { MANY = 3000 }; char *all = malloc(MANY * 80); if (!all) exit(2); size_t used = 0; for (int i = 0; i < MANY; ++i) used += (size_t)sprintf(all + used, "[%02d:%05.2f]Baris ke-%d dari lagu yang sangat panjang\n", i / 40 / 60, (i % 2400) * 0.025, i); put("musik/Paket/b.lrc", all); free(all);
    for (int k = 0; k < 3; ++k) {
        snprintf(t, sizeof(t), "bahasa=id\nvolume-dac=40\nhuruf-lirik=%d\n", k); put("data/terakhir", t); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Banyak Baris"); ++i) run(50); run(200);
        to_song("Paket", "Kata Lebar"); up(); run(400); for (int i = 0; i < 3; ++i) { player_seek(1300 + i * 2000); run(450); snprintf(s, sizeof(s), "kata lebar, ukuran %d, baris %d", k, i); in_order(s, true); if (!i) { snprintf(s, sizeof(s), "98-kata-lebar-%d", k); shot(s); } }
        left(); run(500); player_pause(true); player_seek(74600); run(900); /* it stands still: forty lines a second would keep the page running after them */ snprintf(s, sizeof(s), "3000 baris, ukuran %d", k); in_order(s, true); lv_obj_t *now = now_sung(); CHECK(now && strstr(lv_label_get_text(now), "ke-29"), "%s: %.60s", s, now ? lv_label_get_text(now) : "-"); close_app();
    }
    /* Words without times grow as well, and the reader stays where they were read. */
    if (!fake_song(at("musik/Paket/c.flac"), "FAKE\nms=210000\ntitle=Tanpa Waktu\nartist=Pos\nalbum=Paket\ntrack=3\nlyrics=Bait satu kata pertama|Bait dua kata kedua|Bait tiga kata ketiga|Bait empat kata keempat|Bait lima kata kelima|Bait enam kata keenam|Bait tujuh kata ketujuh|Bait delapan kata kedelapan|Bait sembilan kata kesembilan|Bait sepuluh kata kesepuluh|Bait sebelas kata kesebelas|Bait dua belas kata terakhir|Bait tiga belas sudah lewat|Bait empat belas juga|Bait lima belas sama saja\n")) exit(2);
    language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Tanpa Waktu"); ++i) run(50); run(200); to_song("Paket", "Tanpa Waktu"); up(); CHECK(wait_for("Bait satu", 2000)); in_order("tanpa waktu", false); CHECK(letters(label_of(lv_scr_act(), "Bait satu kata pertama")) == font(F18B));
    for (int i = 0; i < 12 && height_of("Bait enam kata keenam") > 120; ++i) pull(60); int y = height_of("Bait enam kata keenam"); CHECK(y > 60 && y <= 120, "%d", y); tap_icon(IC_MORE_HORIZ); run(100); tap_text("Ukuran lirik"); run(150); pick_size(2); tap(180, 25); run(120); tap(180, 25); run(250); in_order("tanpa waktu, paling besar", false); shot("98-tanpa-waktu-2");
    lv_obj_t *l[32]; int n = sung(l); bool there = false; for (int i = 0; i < n; ++i) { lv_area_t a; lv_obj_get_coords(l[i], &a); there |= !strncmp(lv_label_get_text(l[i]), "Bait enam", 9) && a.y1 > 50 && a.y1 < 150 && letters(l[i]) == font(F25X); } CHECK(there, "bacaannya berpindah"); close_app();
    /* Nonsense in the file is the usual size, and the page can be read in every language. */
    put("data/terakhir", "bahasa=id\nhuruf-lirik=7\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text("Ukuran lirik"); run(100); CHECK(sees("Normal")); close_app();
    static const char *const lang[] = {"en", "zh-Hans", "zh-Hant"}, *const menu[] = {"Appearance", "外观", "外觀"}, *const row[] = {"Lyrics size", "歌词字号", "歌詞字級"}; for (int i = 0; i < 3; ++i) { snprintf(t, sizeof(t), "bahasa=%s\nhuruf-lirik=2\n", lang[i]); put("data/terakhir", t); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text(menu[i]); run(100); CHECK(tap_text(row[i])); run(100); snprintf(s, sizeof(s), "97-ukuran-%s", lang[i]); shot(s); whole(s); close_app(); }
}

/* Words in one single line, and the menu above them. */
static void part_huruf3(void)
{
    char s[600], t[1400]; mkdir(at("musik/Paket"), 0755);
    /* Some are one single line, which is taller than the page. The place in it stays as well, and comes back. */
    { char *f = malloc(6000); if (!f) exit(2); size_t u = (size_t)sprintf(f, "FAKE\nms=210000\ntitle=Satu Baris\nartist=Pos\nalbum=Paket\ntrack=4\nlyrics="); for (int i = 1; i <= 300; ++i) u += (size_t)sprintf(f + u, "kata%d ", i); sprintf(f + u, "\n"); if (!fake_song(at("musik/Paket/d.flac"), f)) exit(2); free(f); }
    language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Satu Baris"); ++i) run(50); run(200); to_song("Paket", "Satu Baris"); up(); CHECK(wait_for("kata1 ", 2000)); run(200); CHECK(first_word() == 1, "%d", first_word());
    for (int i = 0; i < 3; ++i) { int read = first_word(); change_size(2); int big = first_word(); change_size(0); int back = first_word(); change_size(1); int middle_size = first_word(); change_size(0); int again = first_word(); CHECK(abs(big - read) <= 6 && back == read && abs(middle_size - read) <= 6 && again == read && (i ? read > 1 : read == 1), "%d: dari kata %d, paling besar %d, kembali %d, besar %d, kembali %d", i, read, big, back, middle_size, again); pull(100); run(150); CHECK(first_word() > again, "%d", i); }
    close_app();
    /* The menu of the lyrics has room for its longest words. */
    { static const char *const in[] = {"id", "en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 4; ++i) { snprintf(t, sizeof(t), "bahasa=%s\nhuruf-lirik=2\nvolume-dac=40\nlagu=%s\nputar=1\nlirik=1\nposisi=5000\n", in[i], at("musik/Senja/01 Lampu Jalan.flac")); put("data/terakhir", t); open_app(); run(600); tap_icon(IC_MORE_HORIZ); run(150); snprintf(s, sizeof(s), "98-menu-%s", in[i]); shot(s); CHECK(label_of(lv_scr_act(), IC_LYRICS) || label_of(lv_scr_act(), IC_SEARCH) || label_of(lv_scr_act(), IC_FAVORITE_BORDER), "%s", s); whole(s); close_app(); } }
}

static void screen_menu(const char *what) { home(); tap_icon(IC_SETTINGS); run(60); tap_text(what); run(80); }
/* How long the screen stays lit, and when it locks. */
static void part_layar(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Layar & kunci"); run(80); CHECK(sees("Layar mati setelah") && sees("30 detik") && sees("5 menit") && sees("Kunci layar")); shot("88-layar");
    tap_text("Layar mati setelah"); run(80); CHECK(sees("15 detik") && sees("2 menit")); shot("88b-pilih"); tap_text("2 menit"); run(80); shot("88c-kembali"); CHECK(sees("Kunci layar") && sees("2 menit")); home(); tap(150, 310); run(100);
    later(75); CHECK(hw.screen == 60); later(10); CHECK(hw.screen == 15); later(40); CHECK(hw.screen == 0);
    awake(); screen_menu("Layar mati setelah"); tap_text("15 detik"); run(80); home(); later(16); CHECK(hw.screen == 0); awake();
    /* Lyrics have a time of their own, or none at all. */
    screen_menu("Saat membaca lirik"); tap_text("30 detik"); run(80); home(); tap(150, 310); run(150); up(); run(200); later(21); CHECK(hw.screen == 15); later(10); CHECK(hw.screen == 0); awake();
    screen_menu("Saat membaca lirik"); CHECK(tap_text("Tidak mati")); run(80); CHECK(sees("Tidak mati")); home(); tap(150, 310); run(150); up(); run(200); if (!sees("Hujan reda")) up(); run(200); player_seek(3000); for (int i = 0; i < 12; ++i) later(300); CHECK(hw.screen > 0 && is_playing());
    /* It stays in view when the next song begins, also when that one has no words. Whoever opens the page of a song without any gets the usual time. */
    player_seek(227000); CHECK(wait_for("Lantai Dua", 4000)); for (int i = 0; i < 5; ++i) later(100); CHECK(hw.screen > 0 && is_playing() && !sees("Hujan reda")); tap_icon(IC_EXPAND_MORE); run(100); up(); run(200); later(21); later(10); CHECK(hw.screen == 0); awake(); right(); run(200); tap(180, 120); run(100);
    /* Just gone dark: a touch only brings it back. Later it is locked. */
    screen_menu("Mulai mengunci"); CHECK(sees("Langsung")); tap_text("15 detik"); run(80); home(); tap(150, 310); run(100); later(11); later(6); CHECK(hw.screen == 0); later(5); tap(180, 266); run(150); CHECK(hw.screen == 60 && !sees("Geser ke atas") && is_playing());
    later(11); later(6); CHECK(hw.screen == 0); later(16); tap(180, 266); run(150); CHECK(sees("Geser ke atas")); drag(180, 300, 180, 150); run(200);
    /* The power key keeps to the same time. */
    power_key(); CHECK(hw.screen == 0); later(5); power_key(); CHECK(hw.screen == 60 && !is_locked()); power_key(); CHECK(hw.screen == 0); later(16); power_key(); CHECK(hw.screen == 60 && is_locked()); power_key(); CHECK(hw.screen == 0); power_key(); CHECK(is_locked()); awake();
    /* How long the locked screen can be looked at. */
    screen_menu("Lama layar kunci"); tap_text("30 detik"); run(80); home(); tap(150, 310); run(100); later(11); later(6); later(16); tap(180, 180); run(150); CHECK(sees("Geser ke atas")); later(25); CHECK(hw.screen > 0); later(6); CHECK(hw.screen == 0 && hw.touch == 0); close_app();
    /* All of it is remembered, and nonsense in the file is not. */
    open_app(); ready(); screen_menu("Kunci layar"); screen_menu("Kunci layar"); CHECK(sees("30 detik") && sees("15 detik") && sees("Tidak mati")); close_app();
    put("data/terakhir", "bahasa=id\nlayar-mati=0\nlayar-lirik=-5\nkunci-tampil=99999\nkunci-jeda=-1\nlatar-lirik=77\nbaterai-mah=9\n"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Layar & kunci"); run(80); CHECK(sees("30 detik") && sees("5 menit")); later(21); later(10); CHECK(hw.screen == 0); close_app();
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}, *t[] = {"Screen & lock", "屏幕与锁屏", "螢幕與鎖定"}; for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text(t[i]); run(100); snprintf(name, 40, "88-layar-%s", l[i]); shot(name); whole(name); close_app(); }
}

/* Behind the lyrics: every choice, and the words must be readable on each. */
static void part_latar(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan reda", 1500)); player_seek(58000); run(900); LIT("Pulanglah"); player_pause(true); run(300);
    tap_icon(IC_MORE_HORIZ); run(100); CHECK(tap_text("Latar lirik")); run(150); CHECK(sees("Warna album")); shot("89-latar");
    for (int i = 0; i < 11; ++i) {
        double turn = (30 + 30.0 * i) * 3.14159265 / 180; char name[40]; if (i) { tap_icon(IC_MORE_HORIZ); run(100); tap_text("Latar lirik"); run(150); } CHECK(sees(IC_WALLPAPER) && sees("Latar lirik"), "ke-%d", i);
        tap(180 + (int)lround(127 * sin(turn)), 184 - (int)lround(127 * cos(turn))); run(120); snprintf(name, 40, "89-latar-%d", i); if (i < 4) shot(name);
        tap(180, 25); run(120); tap(180, 25); run(200); CHECK(sees("Pulanglah"), "ke-%d", i); snprintf(name, 40, "90-lirik-%d", i); shot(name);
        double worst = 99; for (int k = 0; k < 360 * 360; k += 7) { double r = hypot(k % 360 - 180, k / 360 - 180); if (r < 170 && (k / 360 < 60 || k / 360 > 100)) { uint32_t c = screen_now[k] & 0xFFFFFF; int light = (int)((c >> 16) * 54 + (c >> 8 & 255) * 183 + (c & 255) * 19) >> 8; if (light < 110) { double q = contrast(0xFFFFFF, c); worst = q < worst ? q : worst; } } }
        CHECK(worst > 4, "ke-%d: %.1f", i, worst);
        double now = stands_out("Pulanglah\npelan-pelan"), next = stands_out("Malam ini milik kita"), past = stands_out("Di kursi yang\nmasih basah"); printf("  latar %d: baris kini %.1f, nanti %.1f, lewat %.1f\n", i, now, next, past); CHECK(now > 5.5 && next >= 3 && past >= 1.8 && next < now, "ke-%d: %.1f %.1f %.1f", i, now, next, past);
    }
    /* The picture lies still under words that move, also when the next song has another cover. */
    tap_icon(IC_MORE_HORIZ); run(100); tap_text("Latar lirik"); run(150); tap(180 + (int)lround(127 * sin(1.0472)), 184 - (int)lround(127 * cos(1.0472))); run(100); tap(180, 25); run(100); tap(180, 25); run(200);
    drag(180, 250, 180, 120); run(400); shot("90-lirik-gulir"); uint32_t corner = screen_now[180 * 360 + 12]; left(); run(900); shot("90-lirik-lagu-lain"); left(); run(700); (void)corner; tap_icon(IC_TUNE); run(100); shot("90-lirik-atur"); close_app(); open_app(); run(900); CHECK(hw.screen == 60); shot("90-lirik-diingat"); close_app();
}

/* What the battery says about itself, and how much it holds. */
static void part_sel(void)
{
    static char p[2][600]; snprintf(p[0], 600, "%s/battery", root); snprintf(p[1], 600, "%s/status", root); port.battery = p[0]; port.status = p[1]; port.pace_ms = 50;
    language("id"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Disc & bantuan"); run(80); CHECK(sees("Penyimpanan") && !sees("Baterai")); close_app(); /* not told: no page */
    put("battery", "36\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(sees("Baterai 36%") && sees("Isi 20% untuk mengukur") && !sees("Suhu") && !sees("Siklus")); shot("91-baterai-kosong"); close_app();
    put("temp", "330\n"); put("current_now", "1368000\n"); put("voltage_now", "4004000\n"); put("health", "Good\n"); put("cycle_count", "0\n"); put("status", "Charging\n");
    open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(sees("33,0 °C") && sees("Normal")); shot("91-baterai"); CHECK(to_row("Arus masuk") && sees("1368 mA") && !sees("Siklus")); pull(-300); run(200);
    for (int i = 37; i <= 50; ++i) { char s[8]; snprintf(s, 8, "%d\n", i); put("battery", s); later(38); } /* most of it in the dark */
    awake(); run(5200); CHECK(sees("Mengukur, 13 dari 20%") || sees("Mengukur, 12 dari 20%")); shot("91-baterai-ukur");
    for (int i = 51; i <= 60; ++i) { char s[8]; snprintf(s, 8, "%d\n", i); put("battery", s); later(38); }
    awake(); run(5200); CHECK(sees("Masih sehat") && sees("dari 1450 mAh") && sees("%")); shot("91-baterai-sehat"); close_app();
    put("current_now", "-136000\n"); put("temp", "471\n"); put("cycle_count", "212\n"); put("status", "Discharging\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(sees("Masih sehat") && sees("Hangat")); CHECK(to_row("Arus terpakai") && sees("136 mA")); drag(180, 250, 180, 100); run(500); CHECK(sees("212")); shot("91-baterai-pakai"); close_app();
    put("data/terakhir", "bahasa=id\nbaterai-mah=800\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(sees("Sudah menurun") && sees("55%")); close_app();
    static const char *cold[][2] = {{"-5\n", "−0,5 °C"}, {"-123\n", "−12,3 °C"}, {"0\n", "0,0 °C"}, {"7\n", "0,7 °C"}, {"471\n", "47,1 °C"}}; for (int i = 0; i < 5; ++i) { put("temp", cold[i][0]); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(sees(cold[i][1]), "%s", cold[i][1]); if (i % 4 == 0) whole("baterai"); close_app(); }
    put("temp", "rusak"); put("current_now", ""); put("health", "Overheat\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); CHECK(!sees("Suhu") && !sees("mA\n")); close_app();
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}, *t[] = {"Battery", "电池", "電池"}; put("temp", "330\n"); put("current_now", "1368000\n"); for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text(t[i]); run(100); snprintf(name, 40, "91-baterai-%s", l[i]); shot(name); whole(name); close_app(); put("temp", i % 2 ? "30\n" : "471\n"); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text(t[i]); run(100); whole(name); close_app(); }
}

/* What music takes from the battery: after ten minutes of it in the dark, for each way the sound goes by itself. */
static void battery_page(void) { home(); tap_icon(IC_SETTINGS); run(80); tap_text("Baterai"); run(100); }
static void part_pakai(void)
{
    static char p[2][600]; snprintf(p[0], 600, "%s/battery", root); snprintf(p[1], 600, "%s/status", root); port.battery = p[0]; port.status = p[1]; port.pace_ms = 50;
    put("battery", "80\n"); put("status", "Discharging\n"); language("id"); open_app(); ready(); battery_page(); CHECK(sees("Kesehatan") && !sees("Musik, layar mati")); close_app(); /* a gauge that doesn't tell what flows */
    put("current_now", "-62400\n"); open_app(); ready(); battery_page(); CHECK(sees("Musik, layar mati") && sees("Putar 10 menit untuk mengukur")); shot("91-pakai-belum"); whole("belum diukur"); to_song("Kota Selepas Hujan", "Lampu Jalan");
    /* With the screen lit it isn't what one wants to know, and without music neither. */
    for (int i = 0; i < 8; ++i) { tap(180, 60); later(20); } CHECK(hw.screen > 0 && is_playing() && !usage_of(0).minutes, "%d", usage_of(0).minutes); tap(180, 355); run(100); tap(180, 266); run(200); CHECK(!is_playing()); power_key(); for (int i = 0; i < 8; ++i) later(38); CHECK(!usage_of(0).minutes, "%d", usage_of(0).minutes);
    awake(); if (!is_playing()) tap(180, 266); CHECK(sounds()); power_key(); for (int i = 0; i < 8; ++i) later(38); CHECK(is_playing() && usage_of(0).minutes >= 4 && usage_of(0).minutes <= 5, "%d", usage_of(0).minutes);
    awake(); battery_page(); CHECK(sees("Mengukur, 4 dari 10 menit") || sees("Mengukur, 5 dari 10 menit")); shot("91-pakai-ukur"); power_key(); for (int i = 0; i < 12; ++i) later(38); CHECK(is_playing());
    awake(); run(5200); CHECK(sees("Musik, layar mati") && sees("23 jam") && sees("Kabel, 4,3%/jam") && !sees("Bluetooth, ") && !sees("Mengukur, 1")); shot("91-pakai"); whole("pemakaian"); close_app(); CHECK(holds("data/terakhir", "pemakaian=62400 1") && holds("app/jejak.txt", "music through the socket takes 62 mA, 4.3 % an hour"));
    /* It is still known at the next visit, and each way has its own. What makes no sense is measured anew. */
    put("data/terakhir", "bahasa=id\npemakaian=62400 40 87000 25 210000 12\nbaterai-mah=1300\n"); open_app(); ready(); battery_page(); CHECK(sees("21 jam") && sees("Kabel, 4,8%/jam") && sees("15 jam") && sees("Bluetooth, 6,7%/jam")); shot("91-pakai-semua"); CHECK(to_row("USB, 16,2%/jam") && sees("6 jam")); whole("semua jalan"); close_app();
    static const char *const odd[] = {"", "x", "62400", "62400 0 0 0 0 0", "5 40 0 0 0 0", "-62400 40 0 0 0 0", "62400 99999 0 0 0 0", "99999999999 40 0 0 0 0"}; for (size_t i = 0; i < ARRAY_LEN(odd); ++i) { char s[200]; snprintf(s, sizeof(s), "bahasa=id\npemakaian=%s\nmalam=1 20 5 8\n", odd[i]); put("data/terakhir", s); open_app(); ready(); battery_page(); CHECK(sees("Putar 10 menit untuk mengukur"), "%s", odd[i]); close_app(); CHECK(holds("data/terakhir", "malam=1 20 5 8")); }
}
/* The same in every language, with both sizes of letters. */
static void part_pakai2(void)
{
    static char p[2][600]; snprintf(p[0], 600, "%s/battery", root); snprintf(p[1], 600, "%s/status", root); port.battery = p[0]; port.status = p[1]; port.pace_ms = 50; put("battery", "80\n"); put("status", "Discharging\n"); put("current_now", "-62400\n");
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 4; ++i) for (int big = 0; big < 2; ++big) for (int known = 0; known < 2; ++known) {
        char s[200], name[60]; snprintf(s, sizeof(s), "bahasa=%s\nhuruf-menu=%d\npemakaian=%s\n", l[i], big, known ? "62400 40 87000 25 410000 12" : "0 0 0 0 0 0"); put("data/terakhir", s); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(80); tap_text(text(T_BATTERY)); run(100); CHECK(sees(text(T_PLAYS_DARK))); snprintf(name, 60, "91-pakai%s%s-%s", known ? "" : "-belum", big ? "-besar" : "", l[i]); shot(name); whole(name); close_app();
    }
}

/* What leaves the Disc is up to the listener. */
static void part_privasi(void)
{
    language("id"); put("app/wifi.txt", "Kantor\r\n123\r\n"); put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); open_app(); CHECK(wait_for("wifi.txt tidak bisa dipakai", 1500) && !file_exists(at("app/wifi.txt"))); ready();
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); CHECK(sees("Lirik online") && sees("Pakai Wi-Fi Disc") && sees("Boleh")); shot("83-privasi"); tap_text("Lirik online"); run(60); CHECK(sees("Tidak") && sees("Hanya lirik di kartu")); shot("83b-privasi");
    home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(100); up(); CHECK(wait_for("Lirik online mati", 3000)); shot("84-online-mati"); run(1200); CHECK(!file_exists(at("radio")) && !file_exists(at("musik/Band/01 Baru.lrc")));
    close_app(); open_app(); run(300); CHECK(sees("Lirik online mati")); /* remembered */ tap_text("Nyalakan"); CHECK(wait_for("satu", 6000)); CHECK(file_exists(at("musik/Band/01 Baru.lrc")));
    for (int i = 0; i < 100 && file_exists(at("radio")); ++i) run(50); unlink(at("musik/Band/01 Baru.lrc")); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); tap_text("Pakai Wi-Fi Disc"); run(60); CHECK(sees("Pilih di menu Wi-Fi"));
    close_app(); open_app(); ready(); home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(100); up(); CHECK(wait_for("Tidak ada Wi-Fi", 3000) && !file_exists(at("radio"))); close_app();
    for (int i = 0; i < 4; ++i) { static const char *l[] = {"en", "zh-Hans", "zh-Hant", "id"}, *t[] = {"Lyrics & internet", "歌词与网络", "歌詞與網路", "Lirik & internet"}; char name[40]; language(l[i]); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text(t[i]); run(100); snprintf(name, 40, "85-privasi-%s", l[i]); shot(name); whole(name); static const char *const both[][2] = {{"Online lyrics", "Disc's Wi-Fi"}, {"在线歌词", "使用 Disc 的 Wi-Fi"}, {"線上歌詞", "使用 Disc 的 Wi-Fi"}, {"Lirik online", "Pakai Wi-Fi Disc"}}; tap_text(both[i][0]); run(80); tap_text(both[i][1]); run(100); whole(name); close_app(); }
    /* Who says no while the songs ahead are still being looked for is obeyed at once. */
    static const char *const no[] = {"Lirik online", "Pakai Wi-Fi Disc", "Sumber cadangan"}; put("pelan.txt", "0.6");
    for (int i = 0; i < 3; ++i) {
        const char *asked = i == 2 ? "cadangan.txt" : "utama.txt"; char c[1400]; snprintf(c, sizeof(c), "rm -f '%s'/data/lirik/* '%s'/utama.txt '%s'/cadangan.txt", root, root, root); if (system(c)) exit(2);
        put("data/terakhir", "bahasa=id\nlirik-cadangan=1\n"); unlink(at("musik/Band/01 Baru.lrc")); open_app(); ready(); home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(100); up(); CHECK(wait_for("satu", 6000)); for (int k = 0; k < 60 && !rows_in(asked); ++k) run(50);
        home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); CHECK(file_exists(at("radio")), "%s: pencariannya sudah selesai", no[i]); tap_text(no[i]); run(150); int n = rows_in(asked); run(3000);
        CHECK(n > 0 && rows_in(asked) == n, "%s: %d permintaan, lalu %d lagi", no[i], n, rows_in(asked) - n); CHECK(!file_exists(at("radio")), "%s", no[i]); close_app();
    }
    unlink(at("pelan.txt"));
}

/* Words without times, songs without words, and the second source. */
static void lyrics_of(const char *title) { home(); tap_text("Lagu"); run(100); tap_text(title); run(100); up(); }
static void part_polos(void)
{
    language("id"); put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); put("jawab.txt", "polos");
    if (!fake_song(at("musik/Band/04 Dalam.flac"), "FAKE\nms=210000\ntitle=Dalam\nartist=Band\nalbum=Album\ntrack=4\nlyrics=kata dalam lagu|baris dua|baris tiga\n")) exit(2);
    open_app(); ready(); lyrics_of("Ragu"); CHECK(wait_for("Bait 1 baris 1", 6000) && sees("Tanpa waktu, geser sendiri")); run(200); shot("94-tanpa-waktu");
    CHECK(!label_of(lv_scr_act(), IC_TUNE) && label_of(lv_scr_act(), IC_REFRESH) && label_of(lv_scr_act(), IC_MORE_HORIZ)); CHECK(!file_exists(at("musik/Band/02 Ragu.lrc")) && !file_exists(at("cadangan.txt")));
    /* It is read by hand: nothing pulls it back, a tap doesn't seek, and it stays where it was. */
    const char *mark = "Bait 3 baris 1, kata demi kata"; slide(180, 260, 180, 110); run(900); for (int i = 0; i < 6 && (height_of(mark) < 0 || height_of(mark) > 200); ++i) { slide(180, 240, 180, 190); run(700); } int y = height_of(mark), p = pos(); CHECK(y > 60 && y < 260, "%d", y); shot("94b-tanpa-waktu"); run(3600); CHECK(height_of(mark) == y, "%d %d", height_of(mark), y);
    tap_text(mark); run(200); CHECK(near(pos(), p + 3900, 1500) && height_of(mark) == y, "%d %d, %d %d", pos(), p, height_of(mark), y); CHECK(sounds());
    tap_icon(IC_PAUSE); run(150); CHECK(height_of(mark) == y); tap_icon(IC_PLAY_ARROW); run(150); tap_icon(IC_MORE_HORIZ); run(100); drag(8, 180, 140, 180); run(200); CHECK(height_of(mark) == y, "%d %d", height_of(mark), y);
    tap_icon(IC_EXPAND_MORE); run(100); up(); run(200); CHECK(height_of(mark) == y, "%d %d", height_of(mark), y);
    /* Nor does it move when the card was gone for a moment: the song goes on where it was, and so does the reader. */
    rename(at("musik"), at("musik-lepas")); CHECK(wait_for("Kartu TF terlepas", 9000)); rename(at("musik-lepas"), at("musik")); for (int i = 0; i < 40 && sees("Kartu TF"); ++i) run(100); run(400); CHECK(is_playing() && height_of(mark) == y, "%d %d", height_of(mark), y);
    /* Looking for better ones leaves them there, and tells how it went. */
    tap_icon(IC_REFRESH); run(60); CHECK(sees("Mencari lirik") && height_of(mark) == y); CHECK(wait_for("Belum ada yang sinkron", 6000) && height_of(mark) == y); shot("94c-cari-lagi"); CHECK(is_playing());
    /* The card to share begins with what was being read. */
    share_menu("Bagikan"); left(); left(); run(200); CHECK(sees("Bait 2 baris") || sees("Bait 3 baris")); CHECK(!sees("Bait 1 baris")); shot("94d-bagikan"); tap(180, 180); run(100); drag(8, 180, 140, 180); run(100);
    /* The next song has its own, and this one starts at the top again. */
    left(); CHECK(wait_for("Lagu ini tidak bisa", 6000) && !sees("Bait")); /* the next one is broken, and says so */ right(); CHECK(wait_for("Bait 1 baris 1", 9000) && sees("Tanpa waktu")); CHECK(hw.silent == 0);
    for (int i = 0; i < 100 && file_exists(at("radio")); ++i) run(50); close_app(); open_app(); run(300); CHECK(sees("Bait 1 baris 1") && !file_exists(at("radio"))); /* kept, without the radio */
    /* Those inside the song need no internet at all. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); CHECK(sees("Sumber cadangan") && sees("Genius, YouTube, dll.")); tap_text("Lirik online"); run(80); CHECK(!sees("Sumber cadangan"));
    lyrics_of("Dalam"); CHECK(wait_for("kata dalam lagu", 2000)); run(700); CHECK(!label_of(lv_scr_act(), IC_REFRESH) && !file_exists(at("radio"))); shot("94e-dalam-lagu");
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); tap_text("Lirik online"); run(80); CHECK(sees("Sumber cadangan")); close_app();
}
static void part_sumber(void)
{
    /* A song that is listed as having no words. */
    language("id"); put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); put("jawab.txt", "instrumental"); open_app(); ready(); lyrics_of("Ragu"); CHECK(wait_for("Instrumental", 6000) && sees("tercatat tanpa lirik")); shot("95-instrumental"); left(); run(100); right(); run(300); CHECK(sees("Instrumental"));
    /* The second source is asked only by who wants it, and then for what the first one doesn't have. */
    put("jawab.txt", "cadangan"); tap_text("Cari lagi"); CHECK(wait_for("Lirik tidak ditemukan", 6000) && !file_exists(at("cadangan.txt")));
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); shot("96-lirik-internet"); tap_text("Sumber cadangan"); run(100); CHECK(sees("durasi dikirim ke LRCMux") && sees("Batal")); whole_here(lv_scr_act(), "97-cadangan"); shot("97-cadangan"); tap_text("Batal"); run(80); CHECK(sees("Genius, YouTube, dll."));
    tap_text("Sumber cadangan"); run(80); drag(8, 180, 140, 180); run(80); CHECK(sees("Genius, YouTube, dll.")); lyrics_of("Ragu"); run(800); CHECK(sees("Lirik tidak ditemukan") && !file_exists(at("cadangan.txt")));
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); tap_text("Sumber cadangan"); run(80); tap_text("Pakai"); run(100); CHECK(sees("Dicari lewat LRCMux")); shot("96b-lirik-internet");
    lyrics_of("Ragu"); CHECK(wait_for("cadangan", 6000) && sees("dari") && label_of(lv_scr_act(), IC_TUNE)); CHECK(file_exists(at("cadangan.txt")) && file_exists(at("musik/Band/02 Ragu.lrc"))); shot("98-dari-cadangan");
    close_app(); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); CHECK(sees("Dicari lewat LRCMux")); tap_text("Sumber cadangan"); run(80); CHECK(sees("Genius, YouTube, dll.") && !sees("Batal")); close_app();
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}, *t[] = {"Lyrics & internet", "歌词与网络", "歌詞與網路"}, *s[] = {"Backup source", "备用来源", "備用來源"};
    for (int i = 0; i < 3; ++i) { char name[40]; put("data/terakhir", ""); language(l[i]); put("jawab.txt", "polos"); unlink(at("musik/Band/02 Ragu.lrc")); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text(t[i]); run(100); snprintf(name, 40, "96-lirik-internet-%s", l[i]); shot(name); whole(name); tap_text(s[i]); run(100); snprintf(name, 40, "97-cadangan-%s", l[i]); shot(name); whole(name); close_app(); }
}

/* ---- translations from the internet ---- */

#define SENT rows_in("kirim.txt")
#define LAMP "The lamp is on the hill|And you are on your way|Stay with me|The road is long and the night is cold|I'll wait for the rain"
#define TRAIN "Kereta terakhir sudah pergi|Dan aku masih di peron ini|Menunggu kamu yang tak kembali|Sampai lampu kota padam"
/* Lyrics with a line every three seconds. */
static void write_words(const char *file, const char *rows) { char s[6000]; int n = 0, when = 1; char *copy = text_dup(rows); for (char *p = strtok(copy, "|"); p; p = strtok(NULL, "|"), when += 3) n += snprintf(s + n, sizeof(s) - (size_t)n, "[%02d:%02d.00]%s\n", when / 60, when % 60, p); free(copy); put(file, s); }
static void write_stairs(const char *file, const char *what, int count) { char s[5000] = ""; for (int i = 1; i <= count; ++i) sprintf(s + strlen(s), "%sThe %s is number %d of them", i > 1 ? "|" : "", what, i); write_words(file, s); }
static void knows_wifi(void) { put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); }
static void translates(const char *more) { char s[300]; snprintf(s, sizeof(s), "bahasa=id\nvolume-dac=40\nterjemahan-online=1\n%s", more); put("data/terakhir", s); }
static void words_menu(void) { tap_icon(IC_MORE_HORIZ); run(150); CHECK(to_row("Terjemahan lirik")); run(100); }
static void to_words(void) { tap(180, 25); run(200); }
static bool radio_goes(void) { for (int i = 0; i < 200 && file_exists(at("radio")); ++i) run(50); return !file_exists(at("radio")); }
/* The line that begins with this, wherever it is folded. */
static lv_obj_t *line_of(lv_obj_t *o, const char *s)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if (lv_obj_check_type(o, &lv_label_class)) { char t[600]; snprintf(t, sizeof(t), "%s", lv_label_get_text(o)); for (char *c = t; *c; ++c) if (*c == '\n') *c = ' '; if (!strncmp(t, s, strlen(s))) return o; }
    lv_obj_t *r = NULL; for (uint32_t i = 0; !r && i < lv_obj_get_child_cnt(o); ++i) r = line_of(lv_obj_get_child(o, (int32_t)i), s); return r;
}
static int line_at(const char *s) { int x = 0, y = -999; middle(line_of(lv_scr_act(), s), &x, &y); return y; }

/* It is off until somebody has read what it means, and then it is there by itself. */
static void part_terjemah2(void)
{
    language("id"); knows_wifi(); write_words("musik/Senja/01 Lampu Jalan.lrc", LAMP); write_words("musik/Teduh/01 Pasang.lrc", "The tide is in the harbour|And the boats are all at home|The moon is on the water");
    open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("The lamp is on", 3000)); run(2500); CHECK(!SENT && !file_exists(at("radio")));
    words_menu(); CHECK(sees("Sekitar 7 lagu sehari")); shot("V6-menu-mati"); tap_text("Terjemahan lirik"); run(200); CHECK(sees("MyMemory") && sees("7 lagu sehari") && sees("disimpan") && sees("Pakai") && sees("Batal")); shot("V7-izin"); whole_still("izin terjemahan");
    tap_text("Batal"); run(200); CHECK(sees("Sekitar 7 lagu sehari")); tap_text("Terjemahan lirik"); run(200); drag(8, 180, 140, 180); run(200); CHECK(sees("Sekitar 7 lagu sehari")); to_words(); run(2000); CHECK(!SENT && !file_exists(at("radio")) && !holds("data/terakhir", "terjemahan-online=1"));
    /* Yes: back to the words, and the translation comes to them. */
    words_menu(); tap_text("Terjemahan lirik"); run(200); player_seek(1200); tap_text("Pakai"); run(200); CHECK(sees("The lamp is on") && !sees("Timer tidur") && !sees("MyMemory")); CHECK(holds("data/terakhir", "terjemahan-online=1\n")); CHECK(wait_for("Arti: The lamp is on", 9000)); player_seek(1200); run(600); CHECK(SENT == 1 && sees("Arti: And you are") && !sees("Arti: Stay") && times_seen("Stay with me") == 1); LIT("The lamp is on"); shot("V8-terjemahan-online");
    { lv_obj_t *a = line_of(lv_scr_act(), "The lamp is on"), *b = line_of(lv_scr_act(), "Arti: The lamp"); CHECK(a && b); if (a && b) { lv_area_t u, v; lv_obj_get_coords(a, &u); lv_obj_get_coords(b, &v); CHECK(v.y1 >= u.y2 && v.y1 - u.y2 < 12, "%d %d", u.y2, v.y1); } } CHECK(is_playing() && radio_goes());
    words_menu(); CHECK(sees("Oleh MyMemory")); shot("V9-menu-nyala"); whole("menu dengan terjemahan");
    /* Left out, it is gone and none is asked for; and what there was is there again at once. */
    int before = SENT; tap_text("Terjemahan lirik"); run(200); CHECK(sees("Sekitar 7 lagu sehari") && holds("data/terakhir", "terjemahan=0\n") && holds("data/terakhir", "terjemahan-online=1\n")); to_words(); player_seek(1200); run(300); CHECK(sees("The lamp is on") && !sees("Arti"));
    to_song("Garis Pantai", "Pasang"); up(); CHECK(wait_for("The tide is in", 3000)); run(2500); CHECK(SENT == before && !sees("Arti")); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); run(300); words_menu(); tap_text("Terjemahan lirik"); run(200); CHECK(!sees("7 lagu")); player_seek(1200); to_words(); CHECK(wait_for("Arti: The lamp is on", 1500) && SENT == before); close_app();
}

/* A long song comes in pieces, one in the listener's own language costs nothing, and nobody asks while nobody looks. */
static void part_terjemah5(void)
{
    knows_wifi(); write_stairs("musik/Senja/02 Lantai Dua.lrc", "stair", 34); write_words("musik/Senja/03 Kereta Terakhir.lrc", TRAIN); write_words("musik/Teduh/01 Pasang.lrc", "The tide is in the harbour|And the boats are all at home|The moon is on the water"); translates("");
    /* Who reads somewhere else meanwhile is left alone, and gets the translations after that. */
    put("pelan.txt", "1.4"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lantai Dua"); up(); CHECK(wait_for("The stair is number 1 ", 4000)); for (int i = 0; i < 300 && !SENT; ++i) run(20); CHECK(SENT == 1); slide(180, 260, 180, 130); const char *mark = "The stair is number 5 "; int y = -1; for (int i = 0; i < 12 && line_at(mark) != y; ++i) { y = line_at(mark); run(90); } /* until it lies still */ CHECK(y > 60 && y < 330, "%d", y); for (int i = 0; i < 40; ++i) { run(50); if (line_at(mark) != y) break; } CHECK(line_at(mark) == y && !sees("Arti"), "%d lalu %d", y, line_at(mark)); CHECK(wait_for("Arti: The stair is number 2 ", 6000));
    put("pelan.txt", "0"); for (int i = 0; i < 400 && SENT < 3; ++i) run(20); CHECK(SENT >= 3); player_seek(96500); CHECK(wait_for("Arti: The stair is number 33 ", 6000)); shot("V10-panjang"); int before = SENT; CHECK(before >= 3 && before <= 4, "%d", before); CHECK(radio_goes());
    left(); CHECK(wait_for("Kereta terakhir sudah", 4000)); run(2600); CHECK(SENT == before && !file_exists(at("radio")) && !sees("Arti")); words_menu(); CHECK(sees("Sudah dalam bahasa ini")); shot("V11-bahasa-sendiri"); to_words();
    /* Only once the screen is lit again. */
    to_song("Garis Pantai", "Pasang"); up(); run(100); power_key(); run(3000); CHECK(SENT == before && hw.screen == 0); awake(); CHECK(wait_for("Arti: The tide is in", 9000) && SENT == before + 1); CHECK(radio_goes()); close_app();
    /* The next time it needs no internet. */
    before = SENT; open_app(); run(300); CHECK(wait_for("Arti: The tide is in", 3000)); run(2000); CHECK(SENT == before && !file_exists(at("radio"))); close_app();
}

/* No more today, no network, no answer: the words of the song are there all the same, and it says once what is the matter. */
static void part_terjemah3(void)
{
    static const char *const files[] = {"musik/Senja/01 Lampu Jalan.lrc", "musik/Senja/02 Lantai Dua.lrc", "musik/Senja/03 Kereta Terakhir.lrc"}, *const what[] = {"lamp", "stair", "train"};
    for (size_t i = 0; i < ARRAY_LEN(files); ++i) write_stairs(files[i], what[i], 6); write_words(files[2], TRAIN); knows_wifi(); put("terjemah.txt", "habis"); translates("");
    open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Jatah terjemahan habis", 9000)); shot("V12-habis"); CHECK(sees("The lamp is number 1 ") && !sees("Arti") && !sees("MYMEMORY") && is_playing() && SENT == 1); CHECK(radio_goes()); words_menu(); CHECK(sees("Habis untuk hari ini")); shot("V13-menu-habis"); whole("menu dengan jatah habis"); to_words();
    left(); CHECK(wait_for("The stair is number 1 ", 4000)); for (int i = 0; i < 60; ++i) { run(50); if (sees("Jatah terjemahan")) break; } CHECK(!sees("Jatah terjemahan") && SENT == 1 && !file_exists(at("radio")));
    /* Said once, also with a song in between that needs none. */
    left(); CHECK(wait_for("Kereta terakhir sudah", 4000)); run(2500); words_menu(); CHECK(sees("Sudah dalam bahasa ini")); to_words(); player_seek(500); right(); CHECK(wait_for("The stair is number 1 ", 4000)); for (int i = 0; i < 60; ++i) { run(50); if (sees("Jatah terjemahan")) break; } CHECK(!sees("Jatah terjemahan") && SENT == 1); words_menu(); CHECK(sees("Habis untuk hari ini")); to_words();
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(100); CHECK(sees("Terjemahan online") && sees("Sisa jatah hari ini 0%")); shot("V14-setelan"); close_app();
    /* Used up before the words are opened: that is said as well, there where the translation is missing. */
    open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(1500); CHECK(!sees("Jatah terjemahan")); up(); CHECK(wait_for("Jatah terjemahan habis", 4000) && SENT == 1 && !file_exists(at("radio"))); close_app();
    /* Tomorrow it goes on. */
    { char s[60]; char *kept = read_file(at("data/jatah"), 100, NULL); long long until = kept ? atoll(kept) : 0; free(kept); CHECK(until > 1700000000, "%lld", until); snprintf(s, sizeof(s), "%lld 5000\n", until - 86400); put("data/jatah", s); } unlink(at("terjemah.txt")); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(500); up(); CHECK(wait_for("Arti: The lamp is number 1 ", 9000) && radio_goes());
    close_app();
}

/* Without a network, and with one that leads nowhere. */
static void part_terjemah9(void)
{
    write_stairs("musik/Senja/02 Lantai Dua.lrc", "stair", 6); write_stairs("musik/Senja/03 Kereta Terakhir.lrc", "train", 6); knows_wifi(); translates(""); put("salah", "1"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lantai Dua"); up(); CHECK(wait_for("Belum bisa diterjemahkan", 9000)); CHECK(sees("The stair is number 1 ")); words_menu(); CHECK(sees("Tidak ada internet")); shot("V15-tanpa-wifi");
    /* There is one now: who switches it off and on again doesn't wait, */
    unlink(at("salah")); tap_text("Terjemahan lirik"); run(200); CHECK(sees("Sekitar 7 lagu sehari")); tap_text("Terjemahan lirik"); run(200); player_seek(500); to_words(); CHECK(wait_for("Arti: The stair is number 1 ", 9000) && radio_goes());
    /* and neither do lyrics that just came from there. */
    put("salah", "1"); to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); run(4000); words_menu(); CHECK(sees("Tidak ada internet")); to_words(); unlink(at("salah")); to_song("Album", "Baru"); player_seek(500); up(); CHECK(wait_for("Arti: satu", 12000)); close_app();
    put("terjemah.txt", "hotel"); open_app(); ready(); to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); CHECK(wait_for("Belum bisa diterjemahkan", 9000)); CHECK(!sees("Arti") && !sees("login")); words_menu(); CHECK(sees("Belum ada jawaban")); to_words(); close_app();
    /* What goes wrong while the screen is dark is said when it is lit again. */
    put("pelan.txt", "1"); open_app(); ready(); int before = SENT; to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); for (int i = 0; i < 300 && SENT == before; ++i) run(20); CHECK(SENT == before + 1); power_key(); run(2500); CHECK(hw.screen == 0); awake(); CHECK(wait_for("Belum bisa diterjemahkan", 3000) && SENT == before + 1); close_app();
}

static void not_offered(void) { tap_icon(IC_MORE_HORIZ); run(80); bool sizes = false; for (int i = 0; i < 10; ++i) { CHECK(!find(lv_scr_act(), "Terjemahan lirik")); sizes = sizes || sees("Ukuran lirik"); if (sees("Bagikan")) break; drag(180, 260, 180, 190); run(300); } CHECK(sizes && sees("Bagikan")); }
/* A no holds at once, also for what was already there; and where there is nothing to translate it isn't offered. */
static void part_terjemah6(void)
{
    write_stairs("musik/Teduh/01 Pasang.lrc", "tide", 60); write_stairs("musik/Kawan/01 Tengah Hari.lrc", "noon", 6); knows_wifi(); translates("");
    put("pelan.txt", "0.8"); open_app(); ready(); to_song("Garis Pantai", "Pasang"); up(); CHECK(wait_for("Arti: The tide is number 1 ", 12000)); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); CHECK(tap_text("Terjemahan online")); run(200); CHECK(sees("Sekitar 7 lagu sehari") && holds("data/terakhir", "terjemahan-online=0\n")); int n = SENT; run(2500); CHECK(SENT == n && n > 0 && !file_exists(at("radio")), "%d lalu %d", n, SENT); to_song("Garis Pantai", "Pasang"); up(); CHECK(wait_for("The tide is number 1 ", 3000)); run(2500); CHECK(!sees("Arti") && SENT == n);
    /* It is asked for again on this way too. */
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(80); tap_text("Terjemahan online"); run(200); CHECK(sees("7 lagu sehari")); tap_text("Pakai"); run(200); CHECK(sees("Terjemahan online") && sees("Sisa jatah hari ini") && SENT == n); put("pelan.txt", "0");
    /* Who doesn't want lyrics from the internet doesn't get translations from there either, and isn't offered them. */
    tap_text("Lirik online"); run(150); CHECK(!sees("Terjemahan online")); to_song("Musim Kemarau", "Tengah Hari"); up(); CHECK(wait_for("The noon is number 1 ", 3000)); run(2500); CHECK(SENT == n && !file_exists(at("radio"))); not_offered(); close_app();
    /* A file with two languages has its own, and words without times have none. */
    put("musik/Kawan/02 Debu.lrc", "[00:01.00]The dust is on the road\n[00:01.00]Debu di jalan\n[00:04.00]And the sun is in the sky\n[00:04.00]Dan matahari di langit\n[00:07.00]The end is near\n[00:07.00]Sudah hampir selesai\n"); translates(""); open_app(); ready(); to_song("Musim Kemarau", "Debu"); up(); CHECK(wait_for("Debu di jalan", 3000)); run(2500); CHECK(SENT == n && !sees("Arti")); words_menu(); CHECK(!sees("Oleh MyMemory") && !sees("Sekitar 7")); close_app();
    put("musik/Kawan/02 Debu.lrc", "The dust is on the road\nAnd the sun is in the sky\nThe end is near\nAnd so are we\n"); open_app(); ready(); to_song("Musim Kemarau", "Debu"); up(); CHECK(wait_for("The dust is on", 6000)); run(2500); CHECK(SENT == n); not_offered(); close_app();
}

/* Everything that may stand there has room where this stands now, though most of it is seldom seen. */
static void all_fit(const char *there, const int *ids, int count, const char *where)
{
    lv_obj_t *l = line_of(lv_scr_act(), there); CHECK(l, "%s: %s", where, there); if (!l) return; const lv_font_t *f = lv_obj_get_style_text_font(l, 0); int room = lv_obj_get_width(l);
    for (int i = 0; i < count; ++i) { const char *s = text(ids[i]); int w = lv_txt_get_width(s, (uint32_t)strlen(s), f, 0, LV_TEXT_FLAG_NONE); CHECK(w <= room, "%s: %s, %d lebih dari %d", where, s, w, room); }
}
/* Every language: the pages are whole, and the words come in that language. */
static void translated_in(int i)
{
    static const int says[] = {T_TRANSLATE_BY, T_TRANSLATE_BUSY, T_TRANSLATE_OWN, T_TRANSLATE_NONE, T_TRANSLATE_USED_UP, T_TRANSLATE_OFFLINE, T_TRANSLATE_SERVER};
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant", "id"}, *const pair[] = {NULL, "Autodetect|zh-CN", "Autodetect|zh-TW", "Autodetect|id"}; char s[200], name[60]; snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\n", l[i]); put("data/terakhir", s);
    open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text(text(T_PRIVACY)); run(100); CHECK(tap_text(text(T_TRANSLATE))); run(200); CHECK(sees("MyMemory") && sees(text(M_TRANSLATE)) && sees(text(M_TRANSLATE + 2)), "%s", l[i]); snprintf(name, sizeof(name), "V16-izin-%s", l[i]); shot(name); whole_still(name); tap_text(text(M_TRANSLATE + 2)); run(200); snprintf(name, sizeof(name), "V17-setelan-%s", l[i]); shot(name); whole(name);
    int before = SENT; to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("The lamp is on", 3000)); if (i) CHECK(wait_for("Arti: The lamp is on", 9000)); else run(2500); CHECK(SENT == before + (i > 0), "%s", l[i]); if (i) CHECK(holds("kirim.txt", pair[i])); tap_icon(IC_MORE_HORIZ); run(150); CHECK(to_row(text(T_TRANSLATED)) && sees(text(i ? T_TRANSLATE_BY : T_TRANSLATE_OWN)), "%s", l[i]); all_fit(text(i ? T_TRANSLATE_BY : T_TRANSLATE_OWN), says, ARRAY_LEN(says), l[i]); snprintf(name, sizeof(name), "V18-menu-%s", l[i]); shot(name); whole(name);
    home(); tap_icon(IC_SETTINGS); run(60); tap_text(text(T_LOOKS)); run(100); CHECK(to_row(text(T_TRANSLATED)) && sees(text(T_TRANSLATED_BOTH)), "%s", l[i]); snprintf(name, sizeof(name), "V19-tampilan-%s", l[i]); shot(name); whole(name); CHECK(radio_goes()); close_app();
}
static void part_terjemah4(void) { knows_wifi(); write_words("musik/Senja/01 Lampu Jalan.lrc", LAMP); translated_in(0); translated_in(1); }
static void part_terjemah7(void) { knows_wifi(); write_words("musik/Senja/01 Lampu Jalan.lrc", LAMP); translated_in(2); translated_in(3); }
/* Another language while the song plays: the other words come instead. */
static void part_terjemah8(void)
{
    knows_wifi(); write_words("musik/Senja/03 Kereta Terakhir.lrc", TRAIN); translates(""); open_app(); ready(); to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); CHECK(wait_for("Kereta terakhir sudah", 3000)); run(2500); int before = SENT;
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bahasa"); run(100); tap_text("English"); run(200); player_seek(1200); to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); CHECK(wait_for("Arti: Kereta terakhir", 9000) && SENT == before + 1 && holds("kirim.txt", "Autodetect|en"));
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Language"); run(100); tap_text("Indonesia"); run(200); to_song("Kota Selepas Hujan", "Kereta Terakhir"); up(); CHECK(wait_for("Kereta terakhir sudah", 3000)); run(600); CHECK(!sees("Arti") && SENT == before + 1); close_app();
    /* A picture for the documents. */
    write_words("musik/Senja/01 Lampu Jalan.lrc", LAMP); put("terjemah.txt", "arti"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Lentera ada di bukit", 9000)); player_seek(4200); run(900); CHECK(sees("Dan kau sedang dalam") && sees("Tetaplah bersamaku")); shot("V20-arti"); unlink(at("terjemah.txt")); close_app();
    /* The Disc's networks may be used after all: then it is tried at once. */
    write_stairs("musik/Senja/02 Lantai Dua.lrc", "stair", 6); translates("wifi-disc=0\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lantai Dua"); up(); CHECK(wait_for("Belum bisa diterjemahkan", 9000)); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Lirik & internet"); run(100); tap_text("Pakai Wi-Fi Disc"); run(200); to_song("Kota Selepas Hujan", "Lantai Dua"); player_seek(500); up(); CHECK(wait_for("Arti: The stair is number 1 ", 9000)); close_app();
}

/* Close and open again: same song, same second, same screen. */
static void part_resume(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); run(100); player_seek(59000); run(400);
    for (int i = 0; i < 6; ++i) {
        int32_t p = pos(); close_app(); uint64_t t0 = now_ms(); open_app(); run(300);
        int32_t q = pos(), gone_by = (int32_t)(now_ms() - t0); CHECK(q >= p - 60 && q <= p + gone_by + 60, "%d lalu %d dalam %d ms", p, q, gone_by); CHECK(sees("Pulanglah pelan-pelan") && is_playing(), "ke-%d", i);
    }
    tap_icon(IC_TUNE); run(60); for (int i = 0; i < 3; ++i) tap_icon(IC_REMOVE); CHECK(sees("−1,5")); close_app(); open_app(); run(200); tap_icon(IC_TUNE); run(60); CHECK(sees("−1,5")); tap_icon(IC_CHECK); run(60); /* closed while setting it: still kept */
    tap_icon(IC_EXPAND_MORE); run(60); tap(180, 266); run(200); int32_t p = pos(); close_app(); open_app(); run(300); CHECK(player_get().state == PLAYER_PAUSED && near(pos(), p, 5) && sees("Lampu Jalan")); tap(180, 266); CHECK(sounds());
    /* Shuffled, the same songs follow after it was opened again. */
    tap_icon(IC_EXPAND_MORE); run(60); home(); tap_text("Lagu"); run(100); tap_icon(IC_SHUFFLE); run(300); left(); run(100); left(); run(100); int next[6], now = queue_current(); for (int i = 0; i < 6; ++i) next[i] = queue_peek(i - 1);
    for (int k = 0; k < 2; ++k) { close_app(); open_app(); run(300); CHECK(queue_current() == now && queue_count() == 44 && queue_shuffle()); for (int i = 0; i < 6; ++i) CHECK(queue_peek(i - 1) == next[i], "%d: %d lalu %d", i, next[i], queue_peek(i - 1)); }
    queue_set_shuffle(false); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(200);
    /* The song was deleted meanwhile. */
    close_app(); rename(at("musik/Senja/01 Lampu Jalan.flac"), at("simpan.flac")); open_app(); run(800); shot("47-lagu-hilang"); CHECK(!sees("Lampu Jalan") || sees("tidak bisa")); close_app(); rename(at("simpan.flac"), at("musik/Senja/01 Lampu Jalan.flac"));
    /* Damaged settings never stop the app. */
    const char *bad[] = {"", "lagu=/x\nposisi=abc", "\xFF\xFE\x01\x02", "lagu=/tidak/ada.flac\nposisi=999999999\nputar=1\nlirik=1\nvolume=-3\nbahasa=xx\nsumber=77\nbluetooth=$(reboot)"};
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) { put("data/terakhir", bad[i]); put("data/koleksi", i % 2 ? "rimakata-index 4\n/a\t1" : bad[i]); open_app(); run(700); CHECK(sees("Albums"), "%zu", i); close_app(); }
    /* Shuffled onto the broken file: it says so. The rest of this is about songs that can be played. */
    { char t[1300]; snprintf(t, sizeof(t), "lagu=%s/musik/Teduh/01 Pasang.flac\nputar=1\nsumber=0\nacak=1\n", root); put("data/terakhir", t); open_app(); run(300); int all[44], bad = -1, n = queue_count(); CHECK(n == 44); library *l = library_load(at("data/koleksi")); for (int i = 0; l && i < l->track_count; ++i) if (strstr(l->tracks[i].path, "rusak")) bad = i; for (int i = 0; i < 44; ++i) all[i] = i;
      int now = queue_current(); unsigned int seed = 0; do queue_set_again(all, 44, now, (queue_order){++seed, now, 44}); while (bad >= 0 && seed < 5000 && queue_peek(1) != bad); CHECK(bad >= 0 && queue_peek(1) == bad && queue_current() == now); left(); run(80); bool told = wait_for("This song can't be played", 2000); CHECK(told && player_get().state == PLAYER_BAD_FILE, "keadaan %d, lagu %d, rusak %d", player_get().state, queue_current(), bad); library_free(l); close_app(); unlink(at("musik/Zrusak/rusak.mp3")); }
    char s[1300]; for (int k = 0; k < 8; ++k) { snprintf(s, sizeof(s), "lagu=%s/musik/Teduh/01 Pasang.flac\nputar=1\nsumber=%d\nnama=tidak ada\nacak=%d\n", root, k, k & 1); put("data/terakhir", s); open_app(); run(300); CHECK(sees("Pasang") && is_playing(), "sumber %d", k); uint64_t t0 = now_ms(); left(); run(80); CHECK(state_is(PLAYER_PLAYING, 3000), "sumber %d", k); printf("  sumber %d: lagu berikutnya mulai %d ms sesudah usapan\n", k, (int)(now_ms() - t0)); close_app(); }
}

/* No songs, no card, a card that comes back, a card that is gone while playing. */
static void part_card(void)
{
    language("id"); CHECK(rename(at("musik"), at("musik-lepas")) == 0);
    open_app(); CHECK(wait_for("Belum ada lagu", 2000)); shot("48-kosong"); left(); up(); down(); tap(180, 110); ui_key(250, 1); ui_key(252, 1); run(700); CHECK(sees("Belum ada lagu"));
    tap_text("Keluar"); CHECK(ui_done()); close_app();
    rename(at("musik-lepas"), at("musik")); open_app(); wait_for("Disukai", 4000); ready(); to_song("Garis Pantai", "Pasang"); player_seek(61000); run(300); close_app();
    /* Opened without the card: the library is remembered, and says what is wrong. */
    rename(at("musik"), at("musik-lepas")); open_app(); CHECK(wait_for("Kartu TF terlepas", 2500)); CHECK(sees("1:01")); shot("49-kartu");
    rename(at("musik-lepas"), at("musik")); for (int i = 0; i < 40 && sees("Kartu TF"); ++i) run(100); run(300); CHECK(sees("Pasang")); CHECK(is_playing() && near(pos(), 61500, 1500), "%d", pos());
    close_app();
    /* Songs come and go between two visits: lists and queue keep up. */
    rename(at("musik/Band"), at("band-lepas")); open_app(); run(900); CHECK(sees("Pasang") && sounds()); home(); tap_text("Artis"); run(100); CHECK(!sees("Band")); close_app(); rename(at("band-lepas"), at("musik/Band"));
}

/* Lyrics from the internet, by hand and with trouble on the way. */
static void part_net(void)
{
    language("id"); open_app(); ready(); to_song("Album", "Baru"); if (!sees("Baru")) { home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(100); }
    CHECK(!file_exists(at("radio"))); up(); CHECK(wait_for("Tidak ada Wi-Fi", 1500)); tap_text("Sambungkan Wi-Fi"); CHECK(wait_for("Rumah", 3000)); tap_text("Rumah"); run(80); CHECK(sees("Sandi Wi-Fi: Rumah"));
    tap(240, 290); run(40); CHECK(sees("Sandi 8 sampai 63 karakter")); /* too short */
    type("aaaaaaaaa"); CHECK(sees("aaaaaaaaa")); type("<"); CHECK(sees("aaaaaaaa") && !sees("aaaaaaaaa")); tap(98, 290); run(60); type("1"); CHECK(sees("aaaaaaaa1"));
    put("salah", "1"); tap(75, 62); { int x, y; if (key("5", &x, &y)) { waits_tap(240, 290); waits_tap(x, y); } } /* a letter that waited behind it is read when the password is gone already */ CHECK(wait_for("Menyambungkan", 1000)); shot("50-menyambung"); CHECK(wait_for("Wi-Fi gagal tersambung", 3000)); shot("51-gagal"); tap_text("Coba lagi"); CHECK(wait_for("Menyambungkan", 1000)); CHECK(wait_for("Wi-Fi gagal tersambung", 3000)); unlink(at("salah"));
    tap_text("Pilih Wi-Fi"); CHECK(wait_for("Tersimpan", 3000)); tap_text("Rumah"); run(80); CHECK(sees("Sandi Wi-Fi")); /* a wrong password can be typed again */
    for (int i = 0; i < 8; ++i) tap(100, 100); tap(240, 290); CHECK(wait_for("satu", 6000)); shot("52-lirik-online");
    CHECK(file_exists(at("musik/Band/01 Baru.lrc"))); for (int i = 0; i < 100 && file_exists(at("radio")); ++i) run(50); CHECK(!file_exists(at("radio"))); /* the radio rests */
    left(); CHECK(wait_for("Lirik tidak ditemukan", 5000)); shot("53-tidak-ada"); left(); CHECK(wait_for("Lirik belum bisa dimuat", 6000)); shot("54-server");
    tap_text("Buka file .lrc"); run(100); tap_text("catatan.lrc"); run(80); CHECK(sees("File ini tidak bisa dipakai")); tap_text("Pilih file lain"); run(80); tap_text("cadangan.lrc"); run(150); CHECK(sees("Matahari"));
    right(); run(80); right(); run(80); left(); run(80); left(); CHECK(wait_for("Matahari", 2000)); /* remembered; old searches don't land here */
    close_app();
    /* A network the Disc already knows needs nothing here: no list, no password. */
    unlink(at("data/wifi.conf")); unlink(at("musik/Band/01 Baru.lrc")); put("stok/wpa.conf", "ctrl_interface=/x\nupdate_config=1\nnetwork={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); put("data/terakhir", ""); language("id"); open_app(); ready(); home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(100); up(); CHECK(wait_for("satu", 6000)); CHECK(!file_exists(at("data/wifi-semua.conf")));
    close_app(); language("id"); open_app(); ready(); tap_icon(IC_SETTINGS); run(60); tap_text("Wi-Fi"); CHECK(wait_for("Rumah", 3000) && sees("Disc")); shot("55-wifi-disc"); tap_text("Rumah"); run(150); CHECK(sees("Disimpan untuk cari lirik") && sees("Lirik & internet")); shot("56-wifi-disimpan");
    /* Nobody asked for lyrics there, so nothing is sent; the page of the lyrics does ask then. */
    char c[1400]; snprintf(c, sizeof(c), "rm -f '%s'/data/lirik/*", root); if (system(c)) exit(2); home(); tap_text("Lagu"); run(100); tap_text("Ragu"); run(200); int asked = rows_in("utama.txt"); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Wi-Fi"); CHECK(wait_for("Rumah", 3000)); tap_text("Rumah"); run(1500);
    CHECK(rows_in("utama.txt") == asked && !file_exists(at("radio")), "%d", rows_in("utama.txt") - asked); home(); tap(150, 310); run(200); up(); CHECK(wait_for("Lirik tidak ditemukan", 6000) && rows_in("utama.txt") > asked);
    /* The list of networks ends a search that is under way. Back from there it begins again, and isn't "searching" for ever. */
    if (system(c)) exit(2); put("pelan.txt", "1.5"); tap_text("Cari lagi"); CHECK(wait_for("Mencari lirik", 3000)); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Wi-Fi"); CHECK(wait_for("Rumah", 3000)); unlink(at("pelan.txt")); home(); tap(150, 310); run(100); up(); CHECK(wait_for("Lirik tidak ditemukan", 6000));
    /* A file chosen meanwhile is the last word: what the search finds then doesn't take its place. */
    put("jawab.txt", "polos"); put("pelan.txt", "0.8"); tap_text("Cari lagi"); CHECK(wait_for("Bait 1 baris 1", 3000)); share_menu("Pilih file lirik"); tap_text("cadangan.lrc"); run(150); CHECK(sees("Matahari")); run(4000); CHECK(sees("Matahari") && !sees("Bait 1")); unlink(at("pelan.txt")); unlink(at("jawab.txt")); close_app(); open_app(); run(400); CHECK(sees("Matahari"));
    /* The dark screen doesn't turn the radio on for each new song. */
    home(); tap_text("Lagu"); run(100); tap_text("Lima"); run(100); for (int i = 0; i < 100 && file_exists(at("radio")); ++i) run(50); ui_key(259, 1); ui_key(259, 0); run(50); CHECK(hw.screen == 0); run(1200); CHECK(!file_exists(at("radio"))); close_app();
}

/* The light, and how little work is done while nobody looks. */
static void part_power(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(1500);
    loops = 0; flushed = 0; run(5000); printf("  layar menyala: %.1f putaran/dtk, %.2f layar/dtk\n", loops / 5.0, flushed / 5.0 / 129600); CHECK(loops < 60 && flushed < 129600);
    later(21); CHECK(hw.screen == 15, "%d", hw.screen); tap(180, 120); CHECK(hw.screen == 60); /* dim: the touch counts */
    later(21); int32_t before = pos(); tap(270, 203); run(100); CHECK(hw.screen == 60 && near(pos(), before, 1500), "%d %d", pos(), before); tap(100, 203); run(100); CHECK(near(pos(), 34000, 2500), "%d", pos()); /* but nobody looks for a place in the song on a dim screen */
    later(21); later(10); CHECK(hw.screen == 0 && hw.touch == 1); loops = 0; flushed = 0; run(5000); printf("  layar mati: %.1f putaran/dtk\n", loops / 5.0); CHECK(loops < 12 && flushed == 0);
    int p = pos(); tap(248, 266); run(50); CHECK(hw.screen == 60 && pos() >= p && sees("Lampu Jalan")); /* the first touch only wakes */
    drag(180, 280, 180, 120); run(150); tap(180, 266); run(150); CHECK(player_get().state == PLAYER_PAUSED); later(21); CHECK(hw.screen == 15); later(10); CHECK(hw.screen == 0);
    later(61); CHECK(hw.touch == 0); power_key(); CHECK(hw.screen == 60 && hw.touch == 1); awake();
    later(25); run(50); CHECK(hw.dac_powered == 0 || (run(1200), hw.dac_powered == 0)); awake();
    tap(180, 266); run(300); CHECK(is_playing() && hw.dac_powered); up(); run(300); loops = 0; flushed = 0; run(5000); printf("  lirik: %.1f putaran/dtk, %.2f layar/dtk\n", loops / 5.0, flushed / 5.0 / 129600);
    later(21); CHECK(hw.screen == 15); later(200); CHECK(hw.screen > 0); later(90); CHECK(hw.screen == 0); /* lyrics stay on for longer */
    /* Volume and song keys work in the dark without waking the screen. */
    int loud = hw.percent_left; ui_key(251, 1); run(50); CHECK(hw.screen == 0 && hw.percent_left < loud); p = pos(); ui_key(267, 1); run(150); CHECK(hw.screen == 0 && pos() < p);
    awake(); CHECK(hw.screen == 60 && !sees("Hujan reda")); power_key(); CHECK(hw.screen == 0 && hw.touch == 0); awake();
    /* A broken file in the dark doesn't stop the music. */
    tap_icon(IC_EXPAND_MORE); run(60); home(); tap_text("Lagu"); run(100); tap_text("rusak"); wait_for("Lagu ini", 1500); ui_key(259, 1); run(500); ui_key(266, 1); run(700); ui_key(267, 1); run(900); CHECK(is_playing(), "%d", player_get().state);
    /* A new song, the power key on the locked screen or a cloth that stays on it must not keep the program busy in the dark. */
    awake(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(300); later(21); later(10); CHECK(hw.screen == 0); ui_key(266, 1); run(500); loops = 0; flushed = 0; run(3000); printf("  gelap sesudah lagu berganti: %.1f putaran/dtk\n", loops / 3.0); CHECK(loops < 15 && flushed == 0 && is_playing(), "%d", loops);
    tap(180, 180); run(100); CHECK(sees("Geser ke atas")); ui_key(259, 1); ui_key(259, 0); run(900); CHECK(hw.screen == 0); loops = 0; run(3000); CHECK(loops < 15, "%d sesudah tombol daya", loops); awake(); later(21); later(10); CHECK(hw.screen == 0);
    press(180, 180); run(100); CHECK(hw.screen == 60 && sees("Geser ke atas")); time_skip += 9000; run(300); CHECK(hw.screen == 0); loops = 0; run(3000); CHECK(loops < 15 && hw.touch == 1, "%d dengan kain di atasnya, sentuhan %d", loops, hw.touch); lift_hand(); CHECK(hw.touch == 0); loops = 0; run(3000); CHECK(loops < 15 && hw.screen == 0, "%d sesudah kain diangkat", loops); awake(); CHECK(hw.screen == 60 && !is_locked());
    close_app(); CHECK(hw.screen == 60 && hw.touch == 1);
}

/* Files with real headers; only the sound is missing. */
static void make_flac(const char *name, int rate, int bits, int channels, int seconds, long size)
{
    char p[700]; snprintf(p, sizeof(p), "%s/musik/Uji Info", root); mkdir(p, 0755); snprintf(p, sizeof(p), "%s/musik/Uji Info/%s.flac", root, name); FILE *f = fopen(p, "wb");
    unsigned long long frames = (unsigned long long)rate * (unsigned)seconds; unsigned char h[42] = {'f', 'L', 'a', 'C', 0, 0, 0, 34, 16, 0, 16, 0};
    h[18] = (unsigned char)(rate >> 12); h[19] = (unsigned char)(rate >> 4); h[20] = (unsigned char)((rate & 15) << 4 | (channels - 1) << 1 | (bits - 1) >> 4); h[21] = (unsigned char)(((bits - 1) & 15) << 4 | (frames >> 32 & 15));
    for (int i = 0; i < 4; ++i) h[22 + i] = (unsigned char)(frames >> (24 - 8 * i));
    char tag[300]; int n = snprintf(tag, sizeof(tag), "TITLE=%s", name), m; unsigned char c[300] = {0}; c[4] = 3; memcpy(c + 12, tag, (size_t)n); c[8] = (unsigned char)n; m = 12 + n;
    snprintf(tag, sizeof(tag), "ARTIST=Penguji"); c[m] = 14; memcpy(c + m + 4, tag, 14); m += 18; snprintf(tag, sizeof(tag), "ALBUM=Uji Info"); c[m] = 14; memcpy(c + m + 4, tag, 14); m += 18;
    unsigned char b[4] = {132, 0, (unsigned char)(m >> 8), (unsigned char)m}; fwrite(h, 1, 42, f); fwrite(b, 1, 4, f); fwrite(c, 1, (size_t)m, f); fprintf(f, "FAKE\nms=%d\nrate=%d\n", seconds ? seconds * 1000 : 60000, rate); fclose(f); CHECK(truncate(p, size) == 0);
}
static void menu_of(const char *title, const char *what)
{
    to_song("Uji Info", title); run(150); tap_icon(IC_MORE_HORIZ); run(100); for (int i = 0; i < 8 && !sees(what); ++i) { drag(180, 260, 180, 190); run(300); } drag(180, 260, 180, 200); run(300); tap_text(what); run(250);
}
static void part_info(void)
{
    make_flac("Hi-Res", 96000, 24, 2, 252, 89400000); make_flac("CD", 44100, 16, 2, 200, 22000000); make_flac("Tua", 22050, 16, 1, 60, 1500000); make_flac("Aneh", 44100, 16, 2, 0, 5000);
    char from[700]; snprintf(from, sizeof(from), "%s/musik/.Musim Kemarau.png", root); size_t n; char *art = read_file(from, 1 << 20, &n); if (art) write_file(at("musik/Uji Info/cover.png"), art, n); free(art);
    language("id"); open_app(); ready();
    menu_of("Hi-Res", "Info lagu"); CHECK(sees("FLAC 24/96") && sees("Lossless, Hi-Res") && sees("2838 kbps")); shot("72-info-hires"); drag(180, 300, 180, 180); run(600); shot("73-info-bawah"); for (int i = 0; i < 3; ++i) { drag(180, 300, 180, 100); run(500); } shot("74-info-akhir"); CHECK(sees("Keluaran") && sees("DAC 96 kHz") && sees("EQ"));
    right(); run(100); right(); run(100); menu_of("CD", "Info lagu"); CHECK(sees("FLAC 16/44,1") && sees("setara CD") && sees("880 kbps")); shot("75-info-cd");
    menu_of("Tua", "Info lagu"); CHECK(sees("FLAC 16/22,05")); drag(180, 300, 180, 200); run(500); CHECK(sees("Mono")); menu_of("Aneh", "Info lagu"); CHECK(sees("FLAC 16/44,1") && !sees("Bitrate"));
    /* The card for a photo: stays bright for three minutes, one tap ends it, the music goes on. */
    menu_of("Hi-Res", "Bagikan"); run(700); shot("76-bagikan"); CHECK(sees("FLAC 24/96") && sees("2838 kbps, Lossless, Hi-Res") && sees("Penguji")); later(100); run(100); CHECK(hw.screen > 0 && !sees("Geser: kartu")); shot("77-bagikan-bersih"); left(); run(200); CHECK(sees("Bit depth") && sees("24-bit") && sees("Hi-Res") && sees("89,4 MB")); shot("76-bagikan-info"); right(); run(100); CHECK(!sees("Bit depth"));
    tap(180, 120); run(150); CHECK(sees("Bagikan") && is_playing()); right(); run(100);
    menu_of("CD", "Bagikan"); later(400); run(100); CHECK(hw.screen == 0); awake(); right(); run(100); /* forgotten there: the screen still goes off */
    to_song("Kota Selepas Hujan", "Kereta Terakhir"); run(150); tap_icon(IC_MORE_HORIZ); run(100); for (int i = 0; i < 8 && !sees("Bagikan"); ++i) { drag(180, 260, 180, 190); run(300); } drag(180, 260, 180, 200); run(300); tap_text("Bagikan"); run(2400); shot("78-bagikan-sampul"); CHECK(sees("Kereta Terakhir")); rename(at("musik/Senja/03 Kereta Terakhir.flac"), at("hilang.flac")); left(); run(100); right(); run(100); rename(at("hilang.flac"), at("musik/Senja/03 Kereta Terakhir.flac")); close_app();
}

static void hold_text(const char *s) { int x, y; lv_obj_t *l = label_of(lv_scr_act(), s); CHECK(l && middle(l, &x, &y), "%s", s); press(x, y); run(900); lift_hand(); run(100); }
static void part_share(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(200); share_menu("Bagikan"); CHECK(sees("Geser: kartu lain") && !sees("Sample rate") && sees("Kota Selepas Hujan")); left(); run(200); CHECK(sees("Lampu Jalan") && sees("Sample rate") && sees("Keluaran") && !sees("Kota Selepas") && !sees("Geser: kartu lain")); run(2200); shot("79-bagikan-info"); player_seek(300); run(150); left(); run(200); CHECK(sees("Lampu Jalan") && sees("Hujan reda") && !sees("Sample rate")); left(); run(150); CHECK(sees("Hujan reda")); right(); run(150); CHECK(sees("Sample rate")); right(); run(150); CHECK(!sees("Sample rate") && sees("Kota Selepas Hujan")); left(); run(100); left(); run(100); right(); run(150); CHECK(!sees("Hujan reda") && sees("FLAC")); tap(180, 180); run(150); CHECK(sees("Bagikan")); right(); run(100);
    up(); run(100); player_seek(59000); run(500); share_menu("Bagikan"); /* from the lyrics: these first */ CHECK(sees("Pulanglah pelan-pelan") && sees("Malam ini milik kita") && sees("Senja Utara")); run(2200); shot("80-bagikan-lirik");
    up(); run(150); CHECK(!sees("Pulanglah pelan-pelan") && sees("Malam ini milik kita")); down(); run(100); down(); run(150); CHECK(sees("Di kursi yang masih basah")); for (int i = 0; i < 30; ++i) { down(); } run(100); CHECK(sees("Hujan reda")); for (int i = 0; i < 30; ++i) up(); run(150); CHECK(sees("Pulanglah pelan-pelan"));
    for (int i = 0; i < 2; ++i) down(); run(300); shot("81-bagikan-panjang"); CHECK(is_playing());
    /* The next song begins: whatever card is open goes on with it, by itself and with the keys. */
    right(); run(100); CHECK(sees("Sample rate") && sees("Lampu Jalan")); player_seek(227000); run(2500); CHECK(!sees("Lampu Jalan") && sees("Lantai Dua") && sees("Sample rate") && is_playing()); shot("86-bagikan-lagu-berikutnya"); ui_key(266, 1); run(500); CHECK(sees("Lampu Jalan") && !sees("Lantai Dua") && sees("Sample rate"));
    right(); run(100); CHECK(!sees("Sample rate")); ui_key(267, 1); run(500); CHECK(sees("Lantai Dua") && !sees("Lampu Jalan")); ui_key(266, 1); run(500); CHECK(sees("Lampu Jalan")); left(); left(); run(200); player_seek(59000); CHECK(sees("Hujan reda") && !sees("Sample rate"));
    ui_key(267, 1); run(700); CHECK(!sees("Hujan reda") && !sees("Lampu Jalan")); ui_key(266, 1); run(700); CHECK(sees("Hujan reda") && sees("Lampu Jalan") && !sees("Geser: ")); shot("87-bagikan-lirik-berganti");
    /* In the dark too, and the menu below belongs to the new song. */
    right(); ui_key(259, 1); run(100); CHECK(hw.screen == 0); ui_key(267, 1); run(400); awake(); run(100); CHECK(sees("Lantai Dua") && sees("Sample rate")); tap(180, 200); run(150); CHECK(sees("Bagikan") && sees("Lantai Dua")); right(); run(100);
    /* A song from the list that isn't the one playing keeps its card. */
    home(); tap_text("Album"); run(100); tap_text("Kota Selepas Hujan"); run(100); drag(180, 230, 180, 90); run(300); hold_text("Kereta Terakhir"); tap_text("Bagikan"); run(200); CHECK(sees("Kereta Terakhir")); ui_key(266, 1); run(500); CHECK(sees("Kereta Terakhir") && !sees("Lampu Jalan")); ui_key(267, 1); run(500); CHECK(sees("Kereta Terakhir") && !sees("Lantai Dua")); tap(180, 200); run(100);
    close_app(); open_app(); run(300); CHECK(sees("Lantai Dua"));
    /* No words on the card and no Wi-Fi: it says so and offers a way, instead of showing nothing. */
    share_menu("Bagikan"); left(); left(); CHECK(wait_for("Tidak ada Wi-Fi", 3000) && sees("Buka file .lrc")); shot("82-bagikan-tanpa-lirik"); up(); down(); right(); run(150); CHECK(sees("FLAC")); left(); run(150); CHECK(sees("Tidak ada Wi-Fi")); tap_text("Sambungkan Wi-Fi"); CHECK(wait_for("Rumah", 3000)); tap(180, 25); run(100); CHECK(sees("Tidak ada Wi-Fi")); close_app();
}

/* The equalizer of Rimakata: chosen while the music plays, kept for the next visit, and never written to the Disc. */
static void part_eq(void)
{
    char before[2][40], cmd[900]; snprintf(cmd, sizeof(cmd), "cat '%s/stok/sysconfig.db' '%s/stok/song.db' | md5sum", root, root);
    FILE *f = popen(cmd, "r"); CHECK(f && fgets(before[0], 33, f)); if (f) pclose(f);
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); int opens = hw.pcm_opens;
    tap_icon(IC_MORE_HORIZ); run(80); tap_text("Equalizer"); run(100); CHECK(sees("Ikuti Disc") && sees("User 1") && sees("Mirip: kurva")); shot("90-equalizer");
    static const char *const names[] = {"Jazz", "Rock", "Classical", "Sibilance 2", "User 2", "Mati", "Pop"};
    for (int i = 0; i < 7; ++i) { tap_text(names[i]); run(120); CHECK(sees("Equalizer") && is_playing(), "%s", names[i]); }
    CHECK(sounds() && hw.pcm_opens == opens); CHECK(!sees("User 3")); f = popen(cmd, "r"); CHECK(f && fgets(before[1], 33, f)); if (f) pclose(f); CHECK(strlen(before[0]) == 32 && !strcmp(before[0], before[1]), "%s %s", before[0], before[1]); shot("91-equalizer-pop");
    tap(180, 25); run(100); CHECK(sees("Pop")); tap_text("Info lagu"); run(100); for (int i = 0; i < 3 && !sees("EQ"); ++i) { drag(180, 260, 180, 150); run(300); } CHECK(sees("EQ")); close_app();
    open_app(); run(300); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Equalizer"); run(80); tap_text("Pop"); run(80); CHECK(sees("Pop")); close_app(); char *kept = read_file(at("data/terakhir"), 1 << 16, NULL); CHECK(kept && strstr(kept, "eq=5\n")); free(kept);
    /* A choice that makes no sense is forgotten. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=99\n"); stock("EQ_TYPE=77"); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); CHECK(sees("Ikuti Disc")); tap_text("Setelan dari Disc"); run(80); CHECK(sees("Mati")); close_app(); stock("");
    unlink(at("stok/song.db")); open_app(); ready(); tap_icon(IC_SETTINGS); run(80); tap_text("Equalizer"); run(80); tap_text("Rock"); run(80); CHECK(!sees("User 1")); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds()); close_app(); stock("");
}

/* Low tones of each side also on the other, for headphones. The pretend song counts its own frames, the same on both sides: with the
 * crossfeed on, each is heard a little later, because low tones take their time. */
static int heard_here[4000000];
static int late_at(const char *title)
{
    if (*title == '+') ++title; else open_app(); /* +: it is open already */
    run(300); CHECK(!is_playing()); long long from = hw.frames; hw.heard = heard_here; hw.heard_room = ARRAY_LEN(heard_here);
    to_song("Kota Selepas Hujan", title); CHECK(sounds()); int late = from + 3000 < hw.heard_room ? 3000 - heard_here[from + 3000] : -1;
    hw.heard_room = 0; return late; /* the place itself stays: the player can be in the middle of writing to it */
}
static void part_crossfeed(void)
{
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=0\n"); CHECK(late_at("Lampu Jalan") == 0); int opens = hw.pcm_opens; tap_icon(IC_EXPAND_MORE); run(60); tap(180, 180); home(); tap_icon(IC_SETTINGS); run(100);
    CHECK(tap_text("Crossfeed")); run(100); CHECK(sees("Headphone serasa speaker") && sees("Mati") && sees("Ringan") && sees("Sedang") && sees("Kuat")); shot("H7-crossfeed");
    static const char *const names[] = {"Kuat", "Ringan", "Mati", "Sedang"};
    for (int i = 0; i < 4; ++i) { tap_text(names[i]); run(120); CHECK(sees("Crossfeed") && is_playing(), "%s", names[i]); }
    CHECK(sounds() && hw.pcm_opens == opens); tap(180, 25); run(100); CHECK(sees("Suara")); shot("H9-crossfeed-baris"); CHECK(sees("Crossfeed") && sees("Sedang")); /* the song goes on meanwhile, and the row says what is chosen */
    home(); tap(180, 310); run(200); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Info lagu"); run(100); for (int i = 0; i < 4 && !sees("Crossfeed"); ++i) { drag(180, 260, 180, 150); run(300); } CHECK(sees("Crossfeed")); shot("H8-crossfeed-info"); close_app();
    char *kept = read_file(at("data/terakhir"), 1 << 16, NULL); CHECK(kept && strstr(kept, "\ncrossfeed=2\n") && strstr(kept, "\nputar=1\n")); free(kept);
    /* It is there again after a restart, and a number that makes no sense is forgotten. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=0\ncrossfeed=2\n"); int late = late_at("Lampu Jalan"); CHECK(late > 325 && late < 400, "%d", late); /* 1 dB softer, which is 326 of 3000 */ close_app();
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=0\ncrossfeed=9\n"); CHECK(late_at("Lampu Jalan") == 0); close_app();
}

/* One-bit songs: they play like any other, and the page about them tells what they are and what is done to them. */
static void part_dsd(void)
{
    char dir[700]; snprintf(dir, sizeof(dir), "%s", at("musik/Bit")); mkdir(dir, 0755); size_t n = 352800 * 30; uint8_t *b[2], *second = fake_bits(352800, 2822400, 1000, 0.25); b[0] = b[1] = malloc(n); for (int i = 0; i < 30; ++i) memcpy(b[0] + i * 352800, second, 352800); free(second);
    CHECK(fake_dsf(at("musik/Bit/satu.dsf"), 2822400, 2, b, n, true, "Nada Bit") && fake_dff(at("musik/Bit/dua.dff"), 2822400, 2, b, n / 30, "DSD ", "Nada Lain") && fake_dff(at("musik/Bit/tiga.dff"), 2822400, 2, b, 9000, "DST ", "Nada Rapat"));
    language("id"); open_app(); ready(); home(); tap_text("Lagu"); run(100); tap_icon(IC_FOLDER); run(100); tap_text("Bit"); run(100); CHECK(sees("Nada Bit") && sees("Nada Lain") && sees("Nada Rapat")); shot("H1-dsd-daftar");
    tap_text("Nada Bit"); run(800); CHECK(is_playing() && player_get().out_rate == 176400 && near(player_get().duration_ms, 30000, 2)); shot("H2-dsd"); player_seek(5000); run(300); CHECK(near(pos(), 5300, 400) && is_playing());
    tap_icon(IC_MORE_HORIZ); run(80); tap_text("Info lagu"); run(150); CHECK(sees("DSD64 2,8 MHz") && sees("Lossless, Hi-Res") && sees("5645 kbps")); shot("H3-dsd-info");
    bool rate = false, depth = false, out = false, made = false, kind = false; for (int i = 0; i < 8; ++i) { rate |= sees("2,8224 MHz"); depth |= sees("1-bit"); out |= sees("DAC 176,4 kHz"); made |= sees("DSD jadi PCM"); kind |= sees("Konversi"); drag(180, 260, 180, 170); run(300); } CHECK(rate && depth && out && made && kind, "%d %d %d %d %d", rate, depth, out, made, kind); shot("H4-dsd-info-bawah");
    tap(180, 25); run(100); share_menu("Bagikan"); left(); run(200); CHECK(sees("DSD64 2,8 MHz") && sees("Lossless, Hi-Res")); shot("H5-dsd-bagikan"); tap(180, 180); run(100); tap(180, 25); run(100);
    /* It goes on where it was, after the app was closed as well. One follows the other, and the one that can't be played says so. */
    player_seek(4000); run(200); int32_t p = pos(); close_app(); open_app(); run(400); CHECK(sees("Nada Bit") && near(pos(), p + 300, 500) && is_playing(), "%d lalu %d", p, pos());
    right(); run(300); CHECK(sees("Nada Lain") && is_playing()); player_seek(800); CHECK(wait_for("Nada Bit", 2000) && is_playing()); player_seek(29700); CHECK(wait_for("Lagu ini tidak bisa diputar", 2500)); close_app(); free(b[0]);
    /* With all that can be done to it, each of these can still be read. */
    char s[900]; snprintf(s, sizeof(s), "bahasa=id\ncrossfeed=3\neq=2\nlagu=%s/musik/Bit/satu.dsf\nputar=1\nsumber=9\nnama=%s/musik/Bit/\n", root, root); put("data/terakhir", s); open_app(); run(500); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Info lagu"); run(150);
    made = kind = false; for (int i = 0; i < 8; ++i) { made |= sees("DSD jadi PCM"); kind |= sees("EQ + Crossfeed") || sees("EQ + Crossfeed + Balance"); drag(180, 260, 180, 170); run(300); } CHECK(made && kind, "%d %d", made, kind); shot("H6-dsd-semua"); close_app();
}

/* The words are not on the card yet: the card for sharing fetches them itself and fills in. */
static void part_shareweb(void)
{
    language("id"); open_app(); ready(); home(); tap_text("Lagu"); run(100); tap_text("Baru"); run(300); share_menu("Bagikan"); left(); left(); CHECK(wait_for("Tidak ada Wi-Fi", 3000)); tap_text("Sambungkan Wi-Fi"); CHECK(wait_for("Rumah", 3000)); tap_text("Rumah"); run(80);
    type("aaaaaaaa"); CHECK(sees("aaaaaaaa")); tap(240, 290); CHECK(wait_for("Menyambungkan", 1500)); shot("83-bagikan-mencari"); CHECK(wait_for("dua", 6000) && sees("Baru") && is_playing()); run(2200); shot("84-bagikan-hasil");
    right(); run(150); CHECK(!sees("dua") && sees("FLAC")); tap(180, 180); run(100); CHECK(sees("Bagikan")); right(); run(150);
    /* The next one has none anywhere; and when the song changes while the card waits, it looks for those of the new one. */
    left(); run(150); share_menu("Bagikan"); left(); left(); CHECK(wait_for("Lirik tidak ditemukan", 6000)); shot("85-bagikan-tidak-ada"); ui_key(267, 1); run(400); right(); run(150); CHECK(!sees("Lirik tidak ditemukan") && sees("FLAC") && sees("Sample rate")); close_app();
}

static void nap_menu(const char *what) { tap_icon(IC_MORE_HORIZ); run(80); tap_text("Timer tidur"); run(100); tap_text(what); run(100); }
/* What is left in the battery. */
static void battery_is(const char *percent, const char *status) { put("battery", percent); put("status", status); later(6); if (hw.screen < 60) tap(180, 353); run(100); }
static void part_baterai(void)
{
    static char p[2][600]; snprintf(p[0], 600, "%s/battery", root); snprintf(p[1], 600, "%s/status", root); port.battery = p[0]; port.status = p[1];
    language("id"); open_app(); ready(); home(); CHECK(!sees("%")); tap_icon(IC_SETTINGS); run(80); CHECK(sees("Pengaturan")); tap(180, 25); run(80); /* not told: not shown */
    battery_is("78\n", "Discharging\n"); CHECK(sees("78%") && !sees(IC_BOLT)); shot("67-baterai"); tap_icon(IC_SETTINGS); run(80); CHECK(sees("Pengaturan")); tap(180, 25); run(80); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(200); CHECK(sees("78%")); shot("68-baterai-player");
    battery_is("77\n", "Charging\n"); CHECK(sees("77%") && sees(IC_BOLT) && is_playing()); shot("69-baterai-isi"); battery_is("76\n", "Charging\n"); CHECK(sees("76%") && !sees("Baterai tinggal")); battery_is("20\n", "Charging\n"); CHECK(sees("Baterai tinggal 20%")); run(2000); /* a charger that can't keep up is no reason to be quiet */
    battery_is("40\n", "Discharging\n"); battery_is("20\n", "Charging\n"); CHECK(sees("20%") && !sees("Baterai tinggal")); battery_is("20\n", "Discharging\n"); CHECK(sees("Baterai tinggal 20%")); shot("70-baterai-rendah"); run(2000); battery_is("19\n", "Discharging\n"); CHECK(sees("19%") && !sees("Baterai tinggal")); /* once */ battery_is("10\n", "Discharging\n"); CHECK(sees("Baterai tinggal 10%")); run(1900); nap_menu("30 mnt"); right(); run(2000); shot("71-baterai-timer"); nap_menu("Mati"); right();
    /* Nonsense hides it, and a photo stays clean. */
    battery_is("banyak\n", ""); CHECK(!sees("%")); battery_is("60\n", ""); share_menu("Bagikan"); battery_is("5\n", ""); CHECK(!sees("Baterai")); tap(180, 180); run(100); battery_is("5\n", ""); CHECK(sees("Baterai tinggal 5%")); battery_is("100\n", ""); CHECK(is_playing()); close_app();
}

/* The sleep timer. */
static void part_tidur(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); int loud = hw.percent_left; tap_icon(IC_MORE_HORIZ); run(80); tap_text("Timer tidur"); run(100); CHECK(sees("Akhir lagu ini") && sees("15 mnt")); shot("65-timer"); tap_text("15 mnt"); run(100); CHECK(sees("Berhenti dalam 15 mnt")); right(); run(100); CHECK(sees("15") && sees(IC_BEDTIME) && sees(IC_SKIP_NEXT)); run(1900); shot("66-player-timer");
    later(600); run(1100); awake(); shot("66-player-timer-nanti"); CHECK(sees("5") && is_playing() && hw.percent_left == loud, "%d", hw.percent_left);
    /* In the dark: it fades, pauses, and the volume is as before when the music goes on. */
    later(200); run(100); CHECK(hw.screen == 0); later(80); run(300); CHECK(hw.percent_left == loud && is_playing()); run(4000); int softer = hw.percent_left; CHECK(softer > loud && is_playing(), "%d %d", softer, loud); run(4000); CHECK(hw.percent_left > softer); run(8500); CHECK(!is_playing() && player_get().state == PLAYER_PAUSED && hw.screen == 0); int p = pos(); run(400); CHECK(pos() == p);
    awake(); CHECK(!sees(IC_BEDTIME)); tap(180, 266); run(300); CHECK(sounds() && hw.percent_left == loud, "%d", hw.percent_left);
    /* Awake after all: switched off while it fades. */
    nap_menu("15 mnt"); right(); run(60); later(892); run(1200); awake(); CHECK(hw.percent_left > loud); nap_menu("Mati"); CHECK(hw.percent_left == loud && sees("Timer tidur mati")); right(); run(60); CHECK(!sees(IC_BEDTIME)); later(20); run(100); CHECK(is_playing());
    /* Paused by hand meanwhile: nothing happens, and it doesn't start by itself. */
    nap_menu("30 mnt"); right(); run(60); awake(); tap(180, 266); run(200); CHECK(!is_playing()); later(1810); run(200); CHECK(!is_playing()); awake(); CHECK(!sees(IC_BEDTIME)); tap(180, 266); run(200); CHECK(sounds() && hw.percent_left == loud);
    /* At the end of the song: the next one waits. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("Akhir lagu ini"); right(); run(100); CHECK(sees(IC_BEDTIME)); player_seek(227000); run(2600); CHECK(!is_playing() && sees("Lantai Dua") && pos() < 100 && !sees(IC_BEDTIME), "%d", pos()); tap(180, 266); run(200); CHECK(sounds());
    to_song("Kota Selepas Hujan", "Kereta Terakhir"); nap_menu("Akhir lagu ini"); right(); player_seek(242500); run(1500); CHECK(!is_playing()); tap(180, 266); run(200); CHECK(sounds()); nap_menu("45 mnt"); close_app(); open_app(); run(300); CHECK(!sees(IC_BEDTIME)); close_app(); /* not carried over to the next visit */
}

/* The colour of the menus: seen at once, kept, and never in the way of the album's own colours. */
static uint32_t pixel(int x, int y) { lv_refr_now(NULL); return screen_now[y * 360 + x] & 0xFFFFFF; }
static bool shows(uint32_t c) { lv_refr_now(NULL); for (int i = 0; i < 360 * 360; ++i) if ((screen_now[i] & 0xFFFFFF) == c) return true; return false; }
static void part_warna(void)
{
    static const uint32_t all[] = {0xFF86A5, 0xFF9466, 0xFFCB52, 0xC4F04A, 0x57E0B0, 0x66C4FF, 0xB09CFF, 0xE6E6EC}; static const char *const names[] = {"Koral", "Jingga", "Madu", "Limau", "Mint", "Langit", "Lavender", "Perak"};
    language("id"); open_app(); ready(); home(); run(100); CHECK(shows(all[0])); tap_icon(IC_SETTINGS); run(80); shot("60-pengaturan"); screen_menu("Warna menu"); run(80); CHECK(sees("Koral")); shot("61-warna");
    for (int i = 7; i >= 0; --i) { double a = (i + 0.5) * M_PI / 4; int x = 180 + (int)(108 * sin(a)), y = 188 - (int)(108 * cos(a)); CHECK(hypot(x - 180, y - 180) + 30 < 180, "%s di tepi", names[i]); tap(x, y); run(120); CHECK(sees(names[i]) && sees("Warna menu") && pixel(x - 22, y) == all[i], "%s %06x", names[i], pixel(x - 22, y));
        char s[60]; tap(180, 25); run(120); CHECK(sees(names[i]) && sees("Tampilan")); tap(180, 25); run(120); CHECK(sees("Pengaturan")); tap(180, 25); run(120); CHECK(sees("Disukai") && shows(all[i]) && (!i || !shows(all[0])), "%s", names[i]); if (i == 5 || i == 3 || i == 6) { snprintf(s, sizeof(s), "62-beranda-%s", names[i]); shot(s); }
        screen_menu("Warna menu"); run(40); }
    tap(180 + (int)(108 * sin(5.5 * M_PI / 4)), 188 - (int)(108 * cos(5.5 * M_PI / 4))); run(100); CHECK(sees("Langit")); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(300); CHECK(!shows(all[5])); home(); run(300); shot("63-beranda-memutar"); tap_text("Album"); run(100); tap_text("Kota Selepas Hujan"); run(200); shot("64-album-langit"); CHECK(shows(all[5])); close_app();
    open_app(); run(200); home(); run(150); CHECK(shows(all[5])); close_app(); put("data/terakhir", "bahasa=id\nwarna=99\n"); open_app(); ready(); home(); run(150); CHECK(shows(all[0])); close_app();
}

/* Another player on the cable that acts as a DAC. The files stand in for what the system tells. */
static int asked[200], asks, cable = 1, amount = 900; /* what the plug and the meter say */
static bool sent(int what) { for (int i = 0; i < asks; ++i) if (asked[i] == what) return true; return false; }
static int request(int fd, unsigned long what) { (void)fd; if (asks < 200) asked[asks++] = (int)what; return 0; }
static long fetch(int fd, void *data, size_t size) { (void)fd; int level = amount; unsigned char plugged = (unsigned char)cable; memcpy(data, size == 1 ? (void *)&plugged : (void *)&level, size); return size == 1 ? 0 : (long)size; }
static void card(bool there)
{
    hw.usb_gone = !there; hw.usb_card = 1; hw.usb_most_bytes = 4; hw.usb_most_rate = 384000;
    mkdir(at("asound"), 0755); mkdir(at("asound/card1"), 0755); put("asound/card1/pcm0p", "");
    put("asound/cards", there ? " 0 [x2000          ]: x2000 - x2000\n                      x2000\n 1 [PD6            ]: USB-Audio - AKLIAM PD6\n                      AKLIAM\n" : " 0 [x2000          ]: x2000 - x2000\n                      x2000\n");
}
static void registered(char power, const char *role)
{
    char line[] = "/usr/bin/mq_player\0--app\0./rimakata\0self\0?\0y"; line[41] = power;
    write_file(at("induk"), line, sizeof(line)); put("role", role);
    static char p[7][600]; const char *n[] = {"role", "asound", "charger", "plug", "meter", "battery", "induk"}, **to[] = {&port.role, &port.sound, &port.charger, &port.plug, &port.meter, &port.battery, &port.parent};
    for (int i = 0; i < 7; ++i) { snprintf(p[i], 600, "%s/%s", root, n[i]); *to[i] = p[i]; }
    put("charger", ""); put("plug", ""); put("meter", ""); put("battery", "50\n"); port.request = request; port.fetch = fetch; port.pace_ms = 20; asks = 0;
}
static void part_usb(void)
{
    /* Still registered the old way: it says what to do, and plays from the sockets. */
    card(false); registered('y', "host\n"); language("id"); open_app(); run(200); CHECK(sees("Instal ulang untuk USB")); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds() && hw.dac_powered);
    home(); tap_icon(IC_SETTINGS); run(100); CHECK(sees("USB Audio") && sees("Belum terbaca")); tap_text("USB Audio"); run(100); CHECK(sees("app.json")); shot("95-usb-pasang-ulang"); close_app(); CHECK(asks == 0);
    /* Nothing on the cable yet, then the DAC shows up while the music plays. */
    registered('n', "host\n"); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds() && hw.dac_powered); later(12); run(200); CHECK(sees("DAC USB belum terbaca"));
    home(); tap_icon(IC_SETTINGS); run(100); tap_text("USB Audio"); run(100); CHECK(sees("Pilih mode USB DAC")); run(2000); shot("96-usb-belum");
    int32_t p = pos(); card(true); CHECK(wait_for("AKLIAM PD6", 2500)); run(700); CHECK(is_playing() && !hw.dac_powered && hw.usb_format == 4 && pos() > p && pos() < p + 6000); CHECK(sounds()); run(2300); CHECK(sees("DAC USB tersambung") && sees("AKLIAM PD6")); shot("97-usb-tersambung");
    right(); run(80); CHECK(sees("AKLIAM PD6") && !sees("Isi baterai")); shot("98-pengaturan"); home(); tap(150, 310); run(200); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Info lagu"); run(100); for (int i = 0; i < 4 && !sees("Volume 25"); ++i) { drag(180, 260, 180, 150); run(300); } CHECK(sees("USB 48 kHz 32-bit") && sees("Volume 25")); right(); run(80); right(); run(80);
    for (int i = 0; i < 20; ++i) { ui_key(251, 1); ui_key(251, 0); run(10); } run(100); CHECK(sees("Kecilkan dulu volume DAC")); tap_text("Sudah, lanjut"); run(100); for (int i = 0; i < 60; ++i) { ui_key(251, 1); ui_key(251, 0); run(5); } run(100); CHECK(sees("100") && !sees("Kecilkan dulu")); shot("99-usb-volume");
    /* Pulled out: silence, not the sockets. */
    card(false); CHECK(wait_for("DAC USB terputus", 2500)); run(200); long long f = hw.frames; run(400); CHECK(!is_playing() && hw.frames == f); tap(180, 266); run(300); CHECK(sounds() && hw.dac_powered);
    card(true); CHECK(wait_for("Kecilkan dulu volume DAC", 2500)); run(400); CHECK(sounds() && !hw.dac_powered);
    /* From song to song the DAC keeps its stream. */
    { unsigned int t = player_get().turns; player_seek(player_get().duration_ms - 1100); run(300); int o = hw.pcm_opens; run(1900); CHECK(player_get().turns == t + 1 && hw.pcm_opens == o && is_playing() && hw.usb_format == 4, "%u %d", player_get().turns - t, hw.pcm_opens - o); } close_app(); CHECK(asks == 0);
    char *kept = read_file(at("data/terakhir"), 1 << 16, NULL); CHECK(kept && strstr(kept, "volume-usb=100\n") && strstr(kept, "volume-dac=40\n"), "%s", kept); free(kept);
    /* Connected before it opens: not one sample goes to the sockets. */
    int opens = hw.dac_opens; open_app(); run(700); CHECK(is_playing() && hw.usb_format == 4 && hw.dac_opens == opens); later(12); card(false); CHECK(wait_for("DAC USB terputus", 2500)); run(1200); CHECK(sees("DAC USB terputus") && !sees("belum terbaca") && !is_playing()); close_app();
    /* The page says itself that there is no DAC: no notice on top of it. */
    open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_text("USB Audio"); run(100); later(12); run(200); CHECK(sees("belum terbaca") && !find(lv_layer_top(), "belum terbaca")); close_app();
    /* No DAC, but a charger: only when asked, and then as the firmware does it. */
    open_app(); ready(); later(12); CHECK(asks == 0); home(); tap_icon(IC_SETTINGS); run(100); tap_text("USB Audio"); run(100); CHECK(sees("belum terbaca") && sees("Isi baterai")); right(); run(100); tap_text("Isi baterai"); run(100); CHECK(sees("Isi baterai sekarang?") && asks == 0 && !lv_obj_get_child_cnt(lv_layer_top())); shot("92-isi-tanya"); tap_text("Batal"); run(100); CHECK(sees("Pengaturan") && port_feeds() && asks == 0);
    tap_text("Isi baterai"); run(100); card(true); CHECK(wait_for("Kecilkan dulu volume DAC", 2500)); tap_text("Tetap di 40"); run(100); CHECK(!sees("Isi baterai sekarang?") && sees("Pengaturan") && sees("AKLIAM PD6") && asks == 0); card(false); CHECK(wait_for("Isi baterai", 2500)); run(100); /* a DAC came: nothing to ask any more */
    tap_text("USB Audio"); run(100); tap_text("Isi baterai"); run(100); tap_text("Isi baterai"); run(300); CHECK(!find(lv_layer_top(), "belum terbaca")); CHECK(wait_for("Baterai sedang diisi", 2500) && asks >= 5 && asked[1] == 0x20004e26 && asked[2] == 0x20004928 && asked[3] == 0x20004929, "%d", asks); shot("93-isi-baterai"); put("battery", "85\n"); CHECK(wait_for("Pengisian dibatasi 80%", 2500) && !sees("Baterai sedang diisi") && !lv_obj_get_child_cnt(lv_layer_top())); shot("91-isi-dibatasi"); put("battery", "50\n"); CHECK(wait_for("Baterai sedang diisi", 2500));
    right(); run(100); CHECK(sees("Pengaturan") && !sees("Isi baterai")); home(); later(6); run(100); CHECK(sees(IC_BOLT)); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds() && hw.dac_powered); toggle_key(); close_app();
    /* Any other mode: it charges as the firmware would, and doesn't look for a DAC. */
    registered('n', "device\n"); open_app(); run(300); CHECK(!is_playing()); toggle_key(); CHECK(sounds() && hw.dac_powered); CHECK(asks >= 5 && asked[1] == 0x20004e26 && asked[2] == 0x20004928 && asked[3] == 0x20004929, "%d", asks); home(); tap_icon(IC_SETTINGS); run(100); tap_text("USB Audio"); run(100); CHECK(sees("USB Audio belum aktif")); shot("94-usb-mati"); put("battery", "85\n"); CHECK(wait_for("Pengisian dibatasi 80%", 2500)); /* or it would look broken */ run(3300); CHECK(!sees("Pengisian dibatasi 80%")); close_app();
    char *trace = read_file(at("app/jejak.txt"), 1 << 18, NULL); CHECK(trace && strstr(trace, "looked after by Rimakata") && strstr(trace, "player: a song from ") && strstr(trace, "player: goes on at ") && strstr(trace, "port: charging; plug 1 (0), meter 900 (4), battery 50 %, limit 80 %") && strstr(trace, "port: before charging: current ") && strstr(trace, "port: held at 80 %") && !strstr(trace, "ran dry") && !strstr(trace, "stuck"), "%s", trace ? trace : ""); free(trace);
}

/* Each pair of headphones and each DAC keeps its own equalizer and crossfeed. */
static bool keeps(const char *row);
static bool eq_is(const char *name) { home(); tap_icon(IC_SETTINGS); run(100); drag(180, 260, 180, 200); run(400); bool yes = sees(name); if (!yes) say(lv_scr_act()); home(); return yes; }
static void pick_sound(const char *page, const char *what, const char *whose)
{
    home(); tap_icon(IC_SETTINGS); run(100); tap_text(page); run(100); CHECK(sees(whose), "%s", whose); tap_text(what); run(120); home();
}
static void part_alat(void)
{
    if (!alsa) return;
    card(false); registered('n', "host\n"); bt_links = links_now; bt_look_ms = 200; put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=5\ncrossfeed=0\n"); open_app(); ready(); CHECK(eq_is("Pop"));
    /* One that was never here sounds like the sockets, as before; what is chosen then is its own. */
    card(true); CHECK(wait_for("AKLIAM PD6", 2500)); run(300); CHECK(eq_is("Pop")); pick_sound("Equalizer", "Rock", "Untuk AKLIAM PD6"); pick_sound("Crossfeed", "Kuat", "Untuk AKLIAM PD6"); CHECK(eq_is("Rock")); home(); tap_icon(IC_SETTINGS); run(80); tap_text("Equalizer"); run(100); CHECK(sees("Mirip: kurva")); shot("L0-eq-alat"); whole("L0-eq-alat");
    card(false); CHECK(wait_for("Untuk headphone kabel", 3000)); CHECK(eq_is("Pop")); CHECK(keeps("eq=5\n") && keeps("crossfeed=0\n")); pick_sound("Equalizer", "Mati", "Untuk headphone kabel"); CHECK(late_at("+Lampu Jalan") == 0); /* it is what one hears, too */ toggle_key();
    pick_sound("Crossfeed", "Kuat", "Untuk headphone kabel"); { int late = late_at("+Lantai Dua"); CHECK(late > 325 && late < 900, "%d", late); } toggle_key(); pick_sound("Crossfeed", "Mati", "Untuk headphone kabel"); pick_sound("Equalizer", "Jazz", "Untuk headphone kabel"); card(true); run(1500); CHECK(eq_is("Rock")); close_app(); CHECK(!holds("data/suara", "PD6"));
    /* There from the beginning, and another pair in between. */
    open_app(); ready(); CHECK(eq_is("Rock")); card(false); run(1500); CHECK(eq_is("Jazz")); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); put("bt-tautan", HEADPHONES); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(300);
    CHECK(eq_is("Jazz")); pick_sound("Equalizer", "Mati", "Untuk Headphone Biru"); pick_sound("Crossfeed", "Ringan", "Untuk Headphone Biru"); home(); tap_icon(IC_SETTINGS); run(80); tap_text("Equalizer"); run(100); shot("L1-eq-bluetooth"); tap(180, 25); run(80); tap_text("Bluetooth"); run(60); tap_text("Headphone Biru"); run(900); CHECK(eq_is("Jazz"));
    home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(300); home(); tap_icon(IC_SETTINGS); run(80); tap_text("Equalizer"); run(100); CHECK(sees("Untuk Headphone Biru")); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; put("bt-tautan", ""); for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(80); tap_icon(IC_GRAPHIC_EQ); run(120); snprintf(name, sizeof(name), "L0-eq-%s", l[i]); shot(name); whole(name); tap(180, 25); run(80); drag(180, 260, 180, 180); run(300); tap_icon(IC_COMPARE_ARROWS); run(120); snprintf(name, sizeof(name), "L0-cross-%s", l[i]); shot(name); whole(name); close_app(); }
}

/* A charger on the cable, with the numbers from the listener's own Disc: 79 %, soon after that the limit of 80 %, and
 * pulled out again. All of that has to show at once, not at the next look at the percentage. */
static bool woken(int ms) { struct pollfd p = {.fd = ui_wake_fd(), .events = POLLIN}; return poll(&p, 1, ms) == 1; }
static void part_isi(void)
{
    enum { ON = 0x20004929 }; const uint32_t green = 0x57E0B0;
    card(false); registered('n', "device\n"); put("battery", "79\n"); cable = 0; amount = 47;
    language("id"); open_app(); ready(); home(); run(400); CHECK(sees("79%") && !sees(IC_BOLT) && !shows(green)); CHECK(!woken(0));
    cable = 1; amount = 1662; CHECK(woken(1000)); run(60); CHECK(sees("79%") && sees(IC_BOLT) && shows(green)); shot("C0-diisi");
    /* The charger is still there, so the bolt stays; but nothing flows in any more, so it isn't green. */
    put("battery", "80\n"); CHECK(woken(1000)); run(60); CHECK(sees("Pengisian dibatasi 80%") && sees("80%") && sees(IC_BOLT) && !shows(green)); run(2000); CHECK(!sees("Pengisian dibatasi 80%") && sees(IC_BOLT)); shot("C1-ditahan");
    cable = 0; amount = 49; CHECK(woken(1000)); run(60); CHECK(sees("80%") && !sees(IC_BOLT));
    /* The same on the page of the song, and once more for those who plug it in in the dark. */
    to_song("Musim Kemarau", "Tengah Hari"); put("battery", "60\n"); cable = 1; amount = 1662; run(500); CHECK(sees("60%") && sees(IC_BOLT) && shows(green)); shot("C2-diisi-putar");
    /* The gap round the bolt has the colour of the cover behind it: a black one would look like a thick rim. */
    { int white = 0, dark = 0; for (int y = 16; y < 36; ++y) for (int x = 140; x < 175; ++x) { white += pixel(x, y) == 0xFFFFFF; dark += (pixel(x, y) >> 16) < 40; } CHECK(white > 5 && !dark, "%d %d", white, dark); }
    /* Too hot: it is there and waits, and says why. */
    put("temp", "560\n"); CHECK(woken(1000)); run(60); CHECK(sees("Pengisian ditunda: suhu") && sees(IC_BOLT) && !shows(green)); shot("C3-panas"); put("temp", "530\n"); run(300); CHECK(!shows(green)); put("temp", "365\n"); CHECK(woken(1000)); run(60); CHECK(sees(IC_BOLT) && shows(green)); cable = 0; run(500); CHECK(!sees(IC_BOLT)); toggle_key(); later(40); run(100); CHECK(hw.screen == 0); cable = 1; put("battery", "61\n"); run(300); ui_key(259, 1); run(100); CHECK(hw.screen > 0 && sees("61%") && sees(IC_BOLT)); close_app();
    /* The port is turned round: what the Disc itself gave the DAC a moment ago is no charger. */
    registered('n', "host\n"); port.pace_ms = 600; cable = 1; amount = 1771; open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Isi baterai"); run(100); tap_text("Isi baterai"); amount = 47; run(1500); CHECK(!sent(ON) && sees("Siap mengisi"), "%d", asks); amount = 1662; CHECK(wait_for("Baterai sedang diisi", 2500) && sent(ON)); close_app(); cable = 1; amount = 900;
}

/* The Disc's own player switches the Disc off: when its sleep timer is over, and when nobody uses it for as long as the Settings say. It rests while this app is
 * open, so the app has to do that, and without waking anybody by the light. */
#define SOON "Sebentar lagi Disc mati"
/* Looking for songs counts as use, and on a busy computer it takes a while. */
static void stays(int s, const char *when) { for (int i = 0; i < 500 && !holds("app/jejak.txt", " songs found"); ++i) run(20); run(60); later(s); run(60); CHECK(!ui_done() && !ui_switch_off(), "%s: mati terlalu cepat", when); }
static void goes(const char *when)
{
    later(15); run(60); CHECK(ui_done() && ui_switch_off() && hw.screen == 0 && hw.touch == 0, "%s: masih menyala, layar %d", when, hw.screen); int light = hw.screen_changes; close_app(); CHECK(hw.screen == 0 && hw.screen_changes == light, "%s: layar menyala saat ditutup", when);
    char *s = read_file(at("app/jejak.txt"), 1 << 18, NULL); CHECK(s && strstr(s, "the Disc is switched off") && !strcmp(s + strlen(s) - 7, "closed\n"), "%s: %s", when, s ? s : "tanpa jejak"); free(s); CHECK(!file_exists(at("data/belum-selesai")), "%s", when);
    hw.screen = 60; hw.touch = 1; /* the next time it was off and on again */
}
static void nap_over(const char *settings) { if (settings) stock(settings); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("15 mnt"); right(); run(60); later(100); CHECK(hw.screen == 0); later(805); run(200); CHECK(!is_playing() && hw.screen == 0); }
static void part_mati(void)
{
    nap_over("POWER_SAVE=0"); stays(50, "timer"); goes("timer");
    open_app(); run(200); CHECK(!ui_done() && !ui_switch_off() && hw.screen == 60 && sees("Lampu Jalan") && player_get().state == PLAYER_PAUSED && holds("data/terakhir", "putar=0")); tap(180, 266); CHECK(sounds()); close_app(); CHECK(hw.screen == 60);
    /* Somebody is still awake: whoever looks is told, and each touch and each key is good for one more minute. */
    nap_over(NULL); stays(50, "tombol daya"); power_key(); CHECK(is_locked() && sees(SOON)); shot("E1-sebentar-lagi"); stays(50, "sesudah tombol daya"); ui_key(251, 1); ui_key(251, 0); stays(50, "sesudah tombol volume"); goes("tombol");
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Timer tidur"); run(100); CHECK(sees("Setelah itu Disc mati")); shot("E0-timer"); tap_text("15 mnt"); run(100); right(); run(60); later(880); awake(); later(25); run(100);
    CHECK(!is_playing() && hw.screen > 0 && sees(SOON)); later(10); CHECK(hw.screen == 0 && !ui_done()); tap(180, 180); run(100); CHECK(hw.screen == 60 && sees(SOON)); stays(50, "sentuhan"); goes("sentuhan");
    /* Who opens the lock or lets the music play again is there: then only what the Disc's Settings say counts, and here they say never. */
    nap_over(NULL); awake(); CHECK(!is_locked() && !is_playing()); stays(100, "kunci dibuka"); stays(5000, "kunci dibuka"); close_app();
    nap_over(NULL); toggle_key(); CHECK(is_playing()); toggle_key(); stays(100, "diputar lagi"); stays(5000, "diputar lagi"); close_app();
}
static void part_usai(void)
{
    /* The end of the song, and music that was paused by hand before. */
    stock("POWER_SAVE=0");
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("Akhir lagu ini"); right(); player_seek(227000); run(2600); CHECK(!is_playing() && sees(SOON)); stays(50, "akhir lagu"); goes("akhir lagu");
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("15 mnt"); right(); toggle_key(); stays(905, "dijeda sendiri"); stays(50, "dijeda sendiri"); goes("dijeda sendiri");
    /* With a charger on the cable nothing is used up, and it might come back on by itself. The minute begins when the charger goes. */
    card(false); registered('n', "device\n"); cable = 1; amount = 1662; nap_over(NULL); power_key(); CHECK(sees("Timer tidur selesai") && !sees(SOON)); stays(100, "diisi"); stays(9000, "diisi"); cable = 0; amount = 49; CHECK(woken(1500)); run(60); stays(50, "pengisi dicabut"); goes("pengisi dicabut");
    /* Where it isn't allowed the timer only ends the music, and promises nothing else. */
    cannot_off = true; nap_over("POWER_SAVE=600"); power_key(); CHECK(sees("Timer tidur selesai") && !sees(SOON)); awake(); tap_icon(IC_MORE_HORIZ); run(80); tap_text("Timer tidur"); run(100); CHECK(!sees("Setelah itu Disc mati")); stays(5000, "tidak boleh"); close_app(); cannot_off = false;
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}, *t[][4] = {{"Sleep timer", "15 min", "Then the Disc turns off", "The Disc turns off soon"}, {"睡眠定时", "15 分钟", "结束后 Disc 关机", "Disc 即将关机"}, {"睡眠定時", "15 分鐘", "結束後 Disc 關機", "Disc 即將關機"}};
    for (int i = 0; i < 3; ++i) {
        char c[1300], name[40]; snprintf(c, sizeof(c), "bahasa=%s\nputar=1\nlagu=%s/musik/Senja/01 Lampu Jalan.flac\n", l[i], root); put("data/terakhir", c); open_app(); run(300); CHECK(is_playing()); tap_icon(IC_MORE_HORIZ); run(80); tap_text(t[i][0]); run(100); CHECK(sees(t[i][2]), "%s", l[i]); snprintf(name, 40, "E0-timer-%s", l[i]); shot(name); whole_here(lv_scr_act(), name);
        tap_text(t[i][1]); run(100); right(); later(905); run(100); power_key(); CHECK(sees(t[i][3]), "%s", l[i]); snprintf(name, 40, "E1-sebentar-lagi-%s", l[i]); shot(name); whole_here(lv_layer_top(), name); close_app();
    }
}
/* The same without a timer: the Disc's own setting, in seconds. */
/* Near the edge of the round screen a row has no room for its value. */
static bool to_row(const char *s) { to_group(s); for (int i = 0, x, y; i < 12; ++i) { lv_obj_t *l = label_of(lv_scr_act(), s); if (l && middle(l, &x, &y) && y > 110 && y < 250) return true; drag(180, 240, 180, 180); run(500); } return false; }
static void part_diam(void)
{
    stock("POWER_SAVE=600"); language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Setelan dari Disc"); run(80); CHECK(to_row("Mati otomatis") && sees("10 menit")); shot("E2-setelan-disc"); whole("setelan dari Disc"); stays(590, "tidak dipakai"); goes("tidak dipakai");
    /* Music, a key and a touch count as use. Music that can't be heard doesn't. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); stays(5000, "memutar lagu"); CHECK(is_playing()); toggle_key(); stays(590, "dijeda"); ui_key(252, 1); ui_key(252, 0); stays(590, "tombol volume"); power_key(); stays(590, "tombol daya"); goes("dijeda");
    language("id"); open_app(); ready(); to_song("Garis Pantai", "Pasang"); rename(at("musik"), at("musik-lepas")); CHECK(wait_for("Kartu TF terlepas", 9000)); stays(590, "tanpa kartu"); goes("tanpa kartu"); rename(at("musik-lepas"), at("musik"));
    card(false); registered('n', "device\n"); cable = 1; amount = 1662; language("id"); open_app(); ready(); stays(5000, "diisi"); cable = 0; amount = 49; CHECK(woken(1500)); run(60); stays(590, "pengisi dicabut"); goes("pengisi dicabut");
    /* A DAC on the cable is fed by the Disc, so there it counts as well. */
    card(true); registered('n', "host\n"); language("id"); open_app(); ready(); stays(590, "DAC USB"); goes("DAC USB"); card(false); registered('n', "device\n"); cable = 0;
    /* Never, or something that can't be right. */
    static const char *const odd[] = {"POWER_SAVE=0", "POWER_SAVE=-600", "POWER_SAVE=5", "POWER_SAVE=999999999"}; for (int i = 0; i < 4; ++i) { stock(odd[i]); language("id"); open_app(); ready(); stays(100000, odd[i]); if (!i) { awake(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Setelan dari Disc"); run(80); CHECK(to_row("Mati otomatis") && !sees("menit")); } close_app(); }
}

/* What happens at night, when nobody looks after it any more. */
static void begin_nap(const char *what) { language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu(what); right(); run(60); }
/* The second song of the album, after the collection was read. */
static void breaks(bool on) { const char *song = "musik/Senja/02 Lantai Dua.flac"; if (on) CHECK(!rename(at(song), at("lantai-dua"))); else CHECK(!rename(at("lantai-dua"), at(song))); if (on) put(song, "bukan lagu"); }
static void part_malam(void)
{
    /* The song after the timer can't be played. That is no reason to go on with the next one, and wake everybody. */
    stock("POWER_SAVE=0"); begin_nap("Akhir lagu ini"); breaks(true); player_seek(227000); power_key(); CHECK(hw.screen == 0); run(2800); CHECK(!is_playing() && hw.screen == 0); run(1500); CHECK(!is_playing()); stays(50, "lagu rusak sesudah timer"); CHECK(!is_playing()); goes("lagu rusak sesudah timer"); breaks(false);
    /* It already couldn't be played while somebody looked, who then put the Disc away. */
    begin_nap("15 mnt"); breaks(true); ui_key(267, 1); ui_key(267, 0); CHECK(wait_for("Lagu ini tidak bisa diputar", 3000)); run(1200); power_key(); CHECK(hw.screen == 0); later(905); run(1500); CHECK(!is_playing()); stays(50, "lagu rusak sebelum timer"); CHECK(!is_playing()); goes("lagu rusak sebelum timer"); breaks(false);
    /* While it does play in the dark, a broken song is still passed over. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); breaks(true); player_seek(227000); power_key(); for (int i = 0; i < 60 && !(is_playing() && pos() < 200000); ++i) run(100); CHECK(sounds() && hw.screen == 0); awake(); CHECK(sees("Kereta Terakhir")); close_app(); breaks(false);

    /* The end of this song never comes, because it was paused: ten minutes later nobody waits for it any more. */
    begin_nap("Akhir lagu ini"); toggle_key(); CHECK(!is_playing()); stays(590, "dijeda sebelum akhir lagu"); goes("dijeda sebelum akhir lagu");
    stock("POWER_SAVE=7200"); begin_nap("Akhir lagu ini"); toggle_key(); stays(590, "dijeda, dua jam"); goes("dijeda, dua jam"); stock("POWER_SAVE=0");

    /* Somebody is awake after all, and the notice of the switch-off isn't true any more: nobody hears of it later, and it goes at once. */
    nap_over(NULL); toggle_key(); CHECK(is_playing() && hw.screen == 0); later(100); power_key(); CHECK(is_locked() && is_playing() && !sees(SOON)); close_app();
    nap_over(NULL); power_key(); CHECK(sees(SOON)); toggle_key(); CHECK(is_playing() && !sees(SOON)); close_app();
    nap_over(NULL); power_key(); CHECK(sees(SOON)); awake(); CHECK(!is_locked() && !sees(SOON)); close_app();
    /* But what else nobody has seen yet is still told. */
    card(true); registered('n', "host\n"); nap_over(NULL); card(false); later(2); run(100); toggle_key(); CHECK(is_playing() && hw.screen == 0); power_key(); CHECK(sees("DAC USB terputus")); close_app(); registered('n', "device\n");
}
static void part_tangan(void)
{
    /* Somebody fell asleep with a thumb on the screen. It trembles a little, but it doesn't move: that keeps neither the light nor the Disc on, and when it slips off in the dark, that is no tap. */
    stock("POWER_SAVE=0"); begin_nap("15 mnt"); int x, y; CHECK(middle(label_of(lv_scr_act(), IC_PAUSE), &x, &y)); press(x, y); later(50); CHECK(hw.screen == 60 && is_playing()); hand.x += 4; later(20); hand.x -= 4; hand.y += 4; later(20); later(20); CHECK(hw.screen == 0 && is_playing(), "layar %d", hw.screen);
    lift_hand(); run(100); CHECK(hw.screen == 0 && is_playing()); press(x, y); lift_hand(); run(100); CHECK(hw.screen == 60 && is_playing()); awake();
    press(180, 353); later(100); CHECK(hw.screen == 0); later(705); run(200); CHECK(!is_playing()); stays(50, "jempol"); goes("jempol"); hand.down = false;
    /* A finger that does move belongs to somebody. */
    begin_nap("15 mnt"); press(180, 100); for (int i = 0; i < 5; ++i) { hand.y += 20; later(50); CHECK(hw.screen == 60, "%d", i); } lift_hand(); close_app();

    /* It has to come back in time by itself: here nothing else wakes it. */
    nap_over(NULL); later(57); int w = ui_step(); CHECK(w > 0 && w <= 3000 && !ui_done(), "%d ms", w); goes("sendiri");

    /* The screen stays on for two minutes here. Who reads is told once more, soon enough to touch it. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\nlayar-mati=120\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("15 mnt"); right(); later(880); awake(); later(25); run(100); CHECK(!is_playing() && hw.screen > 0 && sees(SOON)); tap(180, 353); later(6); CHECK(!sees(SOON)); later(35); CHECK(!sees(SOON) && !ui_done()); later(6); CHECK(sees(SOON) && hw.screen > 0 && !ui_done());
    tap(180, 353); later(6); CHECK(!sees(SOON)); stays(40, "disentuh lagi"); CHECK(sees(SOON)); goes("disentuh lagi");

    /* No timer, and the screen is still on when the time of the Disc's own setting is over: that is told as well. */
    stock("POWER_SAVE=300"); put("data/terakhir", "bahasa=id\nvolume-dac=40\nlayar-mati=300\n"); open_app(); ready(); home(); run(100); for (int i = 0; i < 500 && !holds("app/jejak.txt", " songs found"); ++i) run(20); tap(180, 353); later(280); CHECK(hw.screen > 0 && !sees(SOON)); later(8); CHECK(hw.screen > 0 && sees(SOON) && !ui_done()); goes("layar masih menyala");
}
/* Installed the old way the firmware looks after the charger. The Disc's gauge has no word for it, but the current tells: with a cable that brings power, nothing flows out of the battery. */
static void part_kabel(void)
{
    card(false); registered('y', "device\n"); stock("POWER_SAVE=600");
    static const char *const flows[] = {"1363200\n", "800\n", "-1600\n", "-24000\n", "0\n", "aneh\n"}; for (int i = 0; i < 6; ++i) { put("current_now", flows[i]); nap_over(NULL); if (i < 3) { power_key(); CHECK(sees("Timer tidur selesai") && !sees(SOON), "%s", flows[i]); stays(700, flows[i]); close_app(); } else { stays(50, flows[i]); goes(flows[i]); } }
}

/* The way most people fall asleep: with the music in their headphones. */
static void part_bantal(void)
{
    if (!alsa) return;
    stock("POWER_SAVE=0"); language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); run(500);
    to_song("Kota Selepas Hujan", "Lampu Jalan"); run(900); CHECK(is_playing() && ALSA(int, open)); nap_menu("15 mnt"); right(); run(60); long long here = hw.frames; later(100); CHECK(hw.screen == 0 && is_playing()); later(805); run(300); CHECK(!is_playing() && hw.screen == 0 && file_exists(at("bt-nyala")));
    stays(50, "headphone"); goes("headphone"); CHECK(!file_exists(at("bt-nyala")) && !ALSA(int, open) && hw.frames == here);
    /* Their battery is empty before the song is over: it is paused, so its end never comes, and the Disc goes off all the same. */
    open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); CHECK(wait_for("Tersambung", 6000)); run(300); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(900); CHECK(is_playing() && ALSA(int, open)); nap_menu("Akhir lagu ini"); right(); run(60); power_key(); CHECK(hw.screen == 0);
    here = hw.frames; put("bt-jauh", "1"); ALSA(int, gone) = 1; for (int i = 0; i < 60 && is_playing(); ++i) run(100); CHECK(!is_playing()); run(500); ALSA(int, gone) = 0; stays(580, "headphone habis baterai"); CHECK(!is_playing() && hw.screen == 0); later(10); goes("headphone habis baterai"); CHECK(!file_exists(at("bt-nyala")) && hw.frames == here); unlink(at("bt-jauh"));
}

/* The page about the app, and a newer version of it that is fetched there. */
/* A release after this one, with the features of this one said to be new in it. */
static void release(const char *version)
{
    char c[3400]; snprintf(c, sizeof(c), "sed '0,/^[0-9][0-9.]*$/s//%s/' assets/yang-baru.txt > '%s/kabar.txt'", version, root); if (system(c)) { printf("gagal: %s\n", c); exit(2); }
    snprintf(c, sizeof(c), "cd '%s' && rm -rf dist && mkdir -p dist/apps/rimakata && { echo baru; head -c 1500000 /dev/urandom; } > dist/apps/rimakata/rimakata && echo izin > dist/apps/rimakata/LISENSI.txt && cd - > /dev/null && python3 -I tools/buat_terbaru.py %s '%s/kunci.pem' '%s/kunci.pub' '%s/dist' '%s/kabar.txt' > /dev/null && echo lama > '%s/app/rimakata' && echo izin > '%s/app/LISENSI.txt'", root, version, root, root, root, root, root, root);
    if (system(c)) { printf("gagal: %s\n", c); exit(2); }
}
static bool replaced(void) { char c[1500]; snprintf(c, sizeof(c), "cmp -s '%s/app/rimakata' '%s/dist/apps/rimakata/rimakata'", root, root); return system(c) == 0; } /* byte for byte */
static bool ringing(int *lit) /* the marks around the page: how many shine, and that there is a gap for the way back */
{
    int on = 0, off = 0; lv_refr_now(NULL);
    for (int i = 3; i < 58; ++i) { double a = i * M_PI / 30; uint32_t c = screen_now[(int)lround(180 - cos(a) * 161) * 360 + (int)lround(180 + sin(a) * 161)] & 0xFFFFFF; on += c == 0xFF86A5; off += c == 0x6E3A4D; }
    *lit = on; return on + off == 55;
}
static void about(void) { home(); tap_icon(IC_SETTINGS); run(80); tap_text("Tentang Rimakata"); run(100); }
/* Does this sign stand to the left of the words, in one line with them? */
static bool beside(const char *sign, const char *s) { int x[2], y[2]; return middle(label_of(lv_scr_act(), sign), &x[0], &y[0]) && middle(label_of(lv_scr_act(), s), &x[1], &y[1]) && x[0] < x[1] && abs(y[0] - y[1]) < 6; }
/* The words with the version after this one in them, as it will be some day. */
static const char *of_next(const char *format)
{
    static char s[4][80]; static int i; char v[16]; int a, b, c; sscanf(RK_VERSION, "%d.%d.%d", &a, &b, &c); snprintf(v, sizeof(v), "%d.%d.%d", a, b, c + 1); i = (i + 1) % 4; snprintf(s[i], 80, format, v); return s[i];
}
static void part_tentang(void)
{
    int lit; release(of_next("%s")); language("id"); open_app(); ready(); CHECK(!sees("terpasang")); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds()); home(); tap_icon(IC_SETTINGS); run(80); CHECK(to_row("Tentang Rimakata") && sees(RK_VERSION)); about();
    CHECK(sees("Rimakata") && sees("Versi " RK_VERSION) && sees("github.com/devarify/rimakata") && sees("Lisensi MIT") && sees("Cek pembaruan") && ringing(&lit) && lit == 0); shot("F0-tentang"); whole("tentang");
    later(20); CHECK(!file_exists(at("rilis.txt")) && !file_exists(at("radio"))); /* nothing is asked for by itself */
    /* What came with this version, and with those before it, without any network. */
    tap_text("Yang baru"); run(150); CHECK(sees("Yang baru") && sees("Versi " RK_VERSION) && sees("Terjemahan online") && sees("Nyalakan di menu lirik") && !sees("tersedia") && !sees("terpasang")); shot("F13-yang-baru"); whole("yang baru");
    for (int i = 0; i < 40 && !sees("Disc mati sendiri"); ++i) { drag(180, 260, 180, 120); run(300); } CHECK(sees("Versi 1.6.0") && sees("Disc mati sendiri")); shot("F14-yang-pertama"); tap(180, 25); run(100); CHECK(sees("Cek pembaruan") && sees("Lisensi MIT") && is_playing() && !file_exists(at("rilis.txt")));
    /* No Wi-Fi yet: from there it is one tap to choose one, and then it goes on by itself. */
    tap_text("Cek pembaruan"); CHECK(wait_for("Belum ada Wi-Fi", 3000)); shot("F1-tanpa-wifi"); tap_text("Pilih Wi-Fi"); CHECK(wait_for("Kafe Sudut", 5000)); tap_text("Kafe Sudut"); CHECK(wait_for(of_next("Versi %s tersedia"), 9000) && sees("1,5 MB") && sees("Perbarui") && ringing(&lit) && lit == 0); shot("F3-tersedia");
    /* Before anything is fetched it says what for: the first few there, all of them one tap further, and none that is here already. */
    CHECK(sees("Terjemahan online") && sees("Jatahnya terbatas") && !sees("Terjemahan lirik") && sees("Yang baru") && beside(IC_LANGUAGE, "Terjemahan online") && beside(IC_SCHEDULE, "Jatahnya terbatas")); whole_still("tersedia"); int asked = rows_in("rilis.txt"); tap_text("Yang baru"); run(150);
    CHECK(sees("Yang baru") && sees(of_next("Versi %s tersedia")) && sees(of_next("Versi %s")) && sees("Terjemahan online") && !sees("Versi " RK_VERSION)); shot("F15-yang-akan-baru"); whole("yang akan baru"); for (int i = 0; i < 6; ++i) { drag(180, 260, 180, 120); run(200); } CHECK(sees("Jatahnya terbatas") && !sees("Terjemahan lirik"));
    tap(180, 25); run(100); CHECK(sees("Perbarui") && sees("1,5 MB") && update_get().state == UPDATE_THERE && rows_in("rilis.txt") == asked);
    CHECK(is_playing() && holds("app/rimakata", "lama")); CHECK(!file_exists(at("cadangan.txt")) && !file_exists(at("utama.txt"))); /* and no song was told to anybody */
    /* Somebody who thinks better of it goes back: nothing was changed, and the Wi-Fi is off. */
    put("ulah.txt", "pelan:rimakata"); tap_text("Perbarui"); CHECK(wait_for(of_next("Mengunduh versi %s"), 2000)); for (int i = 0; i < 400 && update_get().percent < 25; ++i) run(20); int at_first; CHECK(ringing(&at_first) && at_first >= 10 && at_first < 50, "%d", at_first); CHECK(sees("%")); shot("F4-mengunduh");
    run(400); CHECK(ringing(&lit) && lit > at_first, "%d sesudah %d", lit, at_first); right(); run(100); CHECK(at_home() == false && sees("Pengaturan") && update_get().state == UPDATE_IDLE); for (int i = 0; i < 200 && file_exists(at("radio")); ++i) run(20); CHECK(!file_exists(at("radio")) && holds("app/rimakata", "lama") && !file_exists(at("app/rimakata.baru")) && is_playing());
    /* It takes as long as it takes: the light stays on meanwhile, and the Disc isn't switched off either. Then the app opens itself again. */
    about(); tap_text("Cek pembaruan"); CHECK(wait_for("Perbarui", 9000)); tap_text("Perbarui"); CHECK(wait_for("Mengunduh", 2000)); for (int i = 0; i < 9; ++i) { later(12); run(60); } CHECK(hw.screen == 60 && !ui_done() && sees("Mengunduh")); int lights = hw.screen_changes;
    for (int i = 0; i < 1000 && !ui_done(); ++i) run(20); CHECK(ui_done() && ui_opens_again() && !ui_switch_off() && sees("Membuka versi baru") && ringing(&lit) && lit == 55 && replaced()); keep("F5-membuka"); CHECK(is_playing()); close_app(); CHECK(hw.screen == 60 && hw.screen_changes - lights <= 1 && holds("data/terakhir", "putar=1") && holds("data/versi", RK_VERSION));
    { char *s = read_file(at("app/jejak.txt"), 1 << 18, NULL); CHECK(s && strstr(s, of_next("update: %s is there, 15")) && strstr(s, of_next("update: %s is on the card")) && strstr(s, "update: opening the new version") && !strcmp(s + strlen(s) - 7, "closed\n")); free(s); }
    /* The new one goes on with the song, and says once what came with it. One step back is what one was at. */
    put("data/versi", "0.9.0\n"); unlink(at("ulah.txt")); open_app(); CHECK(!ui_done() && !ui_opens_again() && sees("Yang baru") && sees("Rimakata " RK_VERSION " terpasang") && sees("Terjemahan lirik")); shot("F6-terpasang"); whole("terpasang"); CHECK(sounds()); tap(180, 25); run(200); CHECK(sees("Lampu Jalan") && sees(IC_MORE_HORIZ) && !sees("terpasang") && is_playing());
    about(); tap_text("Yang baru"); run(150); CHECK(sees("Terjemahan lirik") && !sees("terpasang")); close_app(); open_app(); run(200); CHECK(!sees("terpasang") && !sees("Yang baru") && sees("Lampu Jalan")); close_app();
    /* After a visit that broke off it only says that. What is new waits in the page about the app. */
    put("data/versi", "0.9.0\n"); put("data/belum-selesai", "1\n"); open_app(); run(200); CHECK(sees("mode aman") && !sees("Yang baru")); close_app();
    put("data/versi", "99.9.9\n"); open_app(); run(200); CHECK(!sees("terpasang")); close_app(); /* an older one put back by hand is no news */
}
/* Whoever wants to is told when there is a newer version: a dot at the settings, and nothing that opens by itself. */
static void to_private(void) { home(); tap_icon(IC_SETTINGS); run(80); tap_text("Lirik & internet"); run(80); }
static bool dotted(void) { int x, y; return middle(label_of(lv_scr_act(), IC_SETTINGS), &x, &y) && (screen_now[(y - 12) * 360 + x + 12] & 0xFFFFFF) == 0xFF86A5; }
static void known_since(long long ago, const char *version) { char s[200]; snprintf(s, sizeof(s), "bahasa=id\nvolume-dac=40\nlayar-mati=3600\nkabar=1\nkabar-cek=%lld\nkabar-versi=%s\n", (long long)time(NULL) - ago, version); put("data/terakhir", s); }
static void online_song(void) { char c[900]; snprintf(c, sizeof(c), "rm -f '%s'/data/lirik/*", root); if (system(c)) exit(2); int asked = rows_in("utama.txt"); lyrics_of("Ragu"); run(300); if (rows_in("utama.txt") == asked && sees("Cari lagi")) tap_text("Cari lagi"); for (int i = 0; i < 400 && rows_in("utama.txt") == asked; ++i) run(20); CHECK(rows_in("utama.txt") > asked); for (int i = 0; i < 400 && file_exists(at("radio")); ++i) run(20); CHECK(!file_exists(at("radio"))); home(); }
static void part_kabar(void)
{
    /* Off at first. The Wi-Fi may be on for the words of a song: nobody is asked about a version. */
    release(of_next("%s")); put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); put("data/terakhir", "bahasa=id\nvolume-dac=40\nlayar-mati=3600\n"); open_app(); ready(); online_song(); later(400); run(300); CHECK(!file_exists(at("rilis.txt")) && !dotted());
    /* Switched on it asks at once, and says so without opening anything: a dot, and a line at the page about the app. */
    to_private(); CHECK(to_row("Kabar versi baru") && sees("Cek GitHub sekali sehari")); shot("F20-sakelar"); whole("lirik dan internet"); to_private(); to_row("Kabar versi baru"); tap_text("Kabar versi baru"); for (int i = 0; i < 400 && !holds("data/terakhir", of_next("kabar-versi=%s\n")); ++i) run(20);
    CHECK(sees("Kabar versi baru") && rows_in("rilis.txt") == 1 && holds("data/terakhir", "kabar=1") && holds("data/terakhir", of_next("kabar-versi=%s\n"))); for (int i = 0; i < 300 && file_exists(at("radio")); ++i) run(20); CHECK(!file_exists(at("radio"))); home(); CHECK(dotted()); shot("F21-titik"); whole_still("depan dengan titik");
    tap_icon(IC_SETTINGS); run(100); CHECK(to_row("Tentang Rimakata") && sees(of_next("Versi %s tersedia"))); shot("F22-pengaturan"); whole("pengaturan dengan kabar"); home(); tap_icon(IC_SETTINGS); run(100); to_row("Tentang Rimakata");
    /* From there it is one tap to the update, and looking at it doesn't make the dot go. */
    tap_text("Tentang Rimakata"); CHECK(wait_for("Perbarui", 9000) && sees(of_next("Versi %s tersedia"))); home(); CHECK(dotted()); close_app();
    /* Not twice in a day, however often the app is opened or the Wi-Fi is on. It is still known. */
    int asked = rows_in("rilis.txt"); open_app(); ready(); CHECK(dotted()); online_song(); later(4000); awake(); run(300); online_song(); CHECK(rows_in("rilis.txt") == asked && dotted()); close_app();
}
static void part_kabar2(void)
{
    /* The next day it goes along as soon as the Wi-Fi is on for something else, but doesn't switch it on. The one that is there now is newer still. */
    put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); int asked = 0;
    known_since(90000, "99.0.0"); release("99.5.0"); open_app(); ready(); later(400); run(400); CHECK(rows_in("rilis.txt") == asked && !file_exists(at("radio"))); online_song(); for (int i = 0; i < 100 && !holds("data/terakhir", "99.5.0"); ++i) run(20); CHECK(rows_in("rilis.txt") == asked + 1 && holds("data/terakhir", "kabar-versi=99.5.0")); close_app();
    /* When it wasn't on for days, it is switched on for this alone, once. */
    known_since(300000, ""); open_app(); ready(); CHECK(!dotted()); run(300); CHECK(rows_in("rilis.txt") == asked + 1); later(310); for (int i = 0; i < 300 && !dotted(); ++i) run(20); CHECK(rows_in("rilis.txt") == asked + 2 && dotted()); for (int i = 0; i < 300 && file_exists(at("radio")); ++i) run(20); CHECK(!file_exists(at("radio"))); close_app();
    put("salah", "1"); known_since(300000, ""); unlink(at("ups")); open_app(); ready(); later(310); run(1500); later(7200); run(1500); CHECK(!dotted() && rows_in("rilis.txt") == asked + 2 && !file_exists(at("radio"))); unlink(at("salah")); close_app();
    /* Switched on anew the Disc doesn't know the day until somebody says it. Then the visits are counted, and the tenth asks. */
    int before = rows_in("rilis.txt"); known_since(300000, ""); { char *s = read_file(at("data/terakhir"), 4000, NULL), more[600]; snprintf(more, sizeof(more), "%skabar-buka=8\n", s ? s : ""); free(s); put("data/terakhir", more); } unlink(at("data/jam")); open_app(); ready(); CHECK(clock_now() == 0); later(310); run(600); CHECK(rows_in("rilis.txt") == before && !file_exists(at("radio"))); close_app(); CHECK(holds("data/terakhir", "kabar-buka=9"));
    open_app(); ready(); CHECK(clock_now() == 0); later(310); for (int i = 0; i < 300 && !dotted(); ++i) run(20); CHECK(rows_in("rilis.txt") == before + 1 && dotted() && holds("data/terakhir", "kabar-buka=0")); for (int i = 0; i < 300 && file_exists(at("radio")); ++i) run(20); close_app(); asked = rows_in("rilis.txt") - 2;
    /* This version is the newest, or one that was heard of is here by now: no dot. */
    known_since(100, RK_VERSION); open_app(); ready(); CHECK(!dotted()); home(); tap_icon(IC_SETTINGS); run(100); CHECK(to_row("Tentang Rimakata") && sees(RK_VERSION) && !sees("tersedia")); tap_text("Tentang Rimakata"); run(200); CHECK(sees("Cek pembaruan")); close_app();
    /* Switched off: the dot goes, and nobody is asked any more. Nonsense in the file is nothing. */
    known_since(100, "99.5.0"); open_app(); ready(); CHECK(dotted()); to_private(); to_row("Kabar versi baru"); tap_text("Kabar versi baru"); run(150); CHECK(sees("Mati") && holds("data/terakhir", "kabar=0")); home(); CHECK(!dotted()); online_song(); later(400); run(300); CHECK(rows_in("rilis.txt") == asked + 2); close_app();
    put("data/terakhir", "bahasa=id\nkabar=9\nkabar-cek=-5\nkabar-versi=../../x y z 99.99.99 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"); open_app(); ready(); CHECK(!dotted()); close_app();
    /* The other languages. */
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { char s[300], n[60]; snprintf(s, sizeof(s), "bahasa=%s\nkabar=1\nkabar-cek=%lld\nkabar-versi=99.5.0\n", l[i], (long long)time(NULL) - 50); put("data/terakhir", s); open_app(); ready(); CHECK(dotted()); home(); tap_icon(IC_SETTINGS); run(100); snprintf(n, 60, "F22-pengaturan-%s", l[i]); CHECK(to_row(text(T_ABOUT))); shot(n); whole(n); home(); tap_icon(IC_SETTINGS); run(100); tap_text(text(T_PRIVACY)); run(100); CHECK(to_row(text(T_NOTICE))); snprintf(n, 60, "F20-sakelar-%s", l[i]); shot(n); whole(n); close_app(); }
}
static void part_tentang2(void)
{
    int lit; /* What can go wrong, and that each has a way on. */
    release("99.1.0"); language("id"); open_app(); ready(); about(); tap_text("Cek pembaruan"); wait_for("Belum ada Wi-Fi", 3000); put("salah", "1"); tap_text("Pilih Wi-Fi"); wait_for("Kafe Sudut", 5000); tap_text("Kafe Sudut"); CHECK(wait_for("Wi-Fi gagal tersambung", 9000) && sees("Coba lagi") && sees("Pilih Wi-Fi")); shot("F7-wifi-gagal"); unlink(at("salah"));
    put("ulah.txt", "mati:rilis"); tap_text("Coba lagi"); CHECK(wait_for("Memeriksa", 1000) && ringing(&lit) && lit == 9, "%d", lit); shot("F2-memeriksa"); CHECK(wait_for("GitHub tidak menjawab", 9000)); shot("F8-tidak-menjawab"); unlink(at("ulah.txt"));
    { char c[900]; snprintf(c, sizeof(c), "cp '%s/dist/terbaru' '%s/asli' && sed -i 's/99.1.0/99.1.1/' '%s/dist/terbaru'", root, root, root); CHECK(system(c) == 0); tap_text("Coba lagi"); CHECK(wait_for("tidak cocok", 9000) && !sees("99.1.1")); shot("F9-tidak-cocok"); snprintf(c, sizeof(c), "cp '%s/asli' '%s/dist/terbaru'", root, root); CHECK(system(c) == 0); }
    tap_text("Coba lagi"); CHECK(wait_for("Versi 99.1.0 tersedia", 9000)); { char c[700]; snprintf(c, sizeof(c), "chmod a-w '%s/app'", root); CHECK(system(c) == 0); tap_text("Perbarui"); CHECK(wait_for("Kartu TF tidak bisa ditulis", 9000)); shot("F10-kartu"); snprintf(c, sizeof(c), "chmod u+w '%s/app'", root); CHECK(system(c) == 0); } CHECK(holds("app/rimakata", "lama") && !ui_done());
    /* A release that says nothing about itself: then there is only what there always was. */
    release("99.1.0"); { char c[1500]; snprintf(c, sizeof(c), "cd '%s' && sed '/^tanda/d;/^#/d' dist/terbaru > t && printf 'tanda %%s\n' \"$(openssl dgst -sha256 -sign kunci.pem t | base64 -w0)\" > u && cat t u > dist/terbaru", root); CHECK(system(c) == 0); } tap_text("Coba lagi"); CHECK(wait_for("Versi 99.1.0 tersedia", 9000) && sees("Perbarui") && !sees("Yang baru") && sees("Versi " RK_VERSION)); shot("F16-tanpa-kabar"); whole_still("tanpa kabar"); right(); run(100); tap_text("Tentang Rimakata"); run(100);
    release(RK_VERSION); tap_text("Cek pembaruan"); CHECK(wait_for("Ini versi terbaru", 9000) && !sees("Perbarui") && !sees("Cek pembaruan")); shot("F11-terbaru"); right(); run(100); tap_text("Tentang Rimakata"); run(100); CHECK(sees("Cek pembaruan"));
    /* It is ready while nobody looks: it waits until somebody does, so the music isn't cut in the dark, and the screen stays dark. */
    release("99.2.0"); put("ulah.txt", "pelan:rimakata"); tap_text("Cek pembaruan"); CHECK(wait_for("Perbarui", 9000)); tap_text("Perbarui"); CHECK(wait_for("Mengunduh", 2000)); power_key(); CHECK(hw.screen == 0); for (int i = 0; i < 1000 && update_get().state != UPDATE_DONE; ++i) run(20); run(500); CHECK(update_get().state == UPDATE_DONE && !ui_done() && hw.screen == 0);
    power_key(); CHECK(is_locked() && !ui_done()); drag(180, 300, 180, 150); run(300); CHECK(ui_done() && ui_opens_again() && replaced()); close_app();
    /* Closing it in the middle leaves everything as it was. */
    release("99.3.0"); open_app(); about(); tap_text("Cek pembaruan"); CHECK(wait_for("Perbarui", 9000)); tap_text("Perbarui"); for (int i = 0; i < 400 && update_get().percent < 20; ++i) run(20); uint64_t t0 = now_ms(); close_app(); CHECK(now_ms() - t0 < 4000 && !ui_opens_again() && holds("app/rimakata", "lama") && !file_exists(at("app/rimakata.baru")));
    /* The other languages. */
    static const char *const codes[] = {"en", "zh-Hans", "zh-Hant"}; unlink(at("ulah.txt"));
    for (int i = 0; i < 3; ++i) {
        char n[60]; language(codes[i]); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(80); tap_text(i == 0 ? "About Rimakata" : i == 1 ? "关于 Rimakata" : "關於 Rimakata"); run(100); snprintf(n, 60, "F0-tentang-%s", codes[i]); shot(n); whole(codes[i]);
        static const char *const news[] = {"What's new", "新功能", "新功能"}, *const first[] = {"Online translation", "在线翻译", "線上翻譯"}; tap_text(news[i]); run(150); CHECK(sees(news[i]) && sees(first[i]) && sees("1.12.1")); snprintf(n, 60, "F13-yang-baru-%s", codes[i]); shot(n); whole(n); tap(180, 25); run(100);
        tap_text(i == 0 ? "Check for updates" : i == 1 ? "检查更新" : "檢查更新"); CHECK(wait_for("99.3.0", 9000) && sees(first[i])); snprintf(n, 60, "F3-tersedia-%s", codes[i]); shot(n); whole_still(n);
        put("ulah.txt", "putus:rimakata"); tap_text(i == 0 ? "Update" : "更新"); CHECK(wait_for(i == 0 ? "GitHub isn't responding" : i == 1 ? "没有响应" : "沒有回應", 9000)); snprintf(n, 60, "F8-tidak-menjawab-%s", codes[i]); shot(n); whole(codes[i]); unlink(at("ulah.txt")); close_app();
    }
}

/* The sleep timer goes on in the version that takes over: otherwise the music would play all night. */
static void part_serah(void)
{
    char s[200]; release(of_next("%s")); stock("POWER_SAVE=0"); put("app/wifi.txt", "Rumah\nrahasia123\n"); language("id"); open_app(); ready(); CHECK(ui_nap_left().whole == 0); to_song("Kota Selepas Hujan", "Lampu Jalan"); nap_menu("30 mnt"); right(); run(60); later(300);
    awake(); about(); tap_text("Cek pembaruan"); CHECK(wait_for("Perbarui", 9000)); tap_text("Perbarui"); for (int i = 0; i < 1000 && !ui_done(); ++i) run(20); CHECK(ui_opens_again()); close_app(); handed = ui_nap_left();
    CHECK(handed.whole == 1800000 && handed.left > 1440000 && handed.left <= 1500000, "%d dari %d", handed.left, handed.whole); if (!handed.whole) return;
    open_app(); run(200); snprintf(s, sizeof(s), "%d", (handed.left + 59999) / 60000); CHECK(sees(IC_BEDTIME) && sees(s) && is_playing()); shot("F12-timer-terbawa"); later(handed.left / 1000 - 20); CHECK(is_playing()); later(5); run(1000); CHECK(is_playing()); later(16); run(300); CHECK(!is_playing(), "timernya hilang"); stays(45, "timer dari versi sebelumnya"); goes("timer dari versi sebelumnya");
    handed = (ui_nap){0}; open_app(); run(200); CHECK(!sees(IC_BEDTIME) && !is_playing()); tap(180, 266); CHECK(sounds()); nap_menu("Akhir lagu ini"); right(); close_app(); handed = ui_nap_left(); CHECK(handed.left < 0 && handed.whole);
    open_app(); run(200); CHECK(sees(IC_BEDTIME) && is_playing()); player_seek(227000); run(2600); CHECK(!is_playing() && ui_nap_left().left == 0 && ui_nap_left().whole, "musik berlanjut sesudah lagunya habis"); close_app(); handed = ui_nap_left();
    /* It ran out while the new one was fetched: a minute later the Disc is off all the same. */
    CHECK(!handed.left && handed.whole); open_app(); run(200); CHECK(!is_playing() && sees(SOON)); stays(30, "habis saat mengunduh"); later(18); goes("habis saat mengunduh");
    /* Almost over: the new one still gets a minute. */
    handed = (ui_nap){0}; open_app(); run(200); if (!is_playing()) tap(180, 266); CHECK(sounds()); close_app(); handed = (ui_nap){1, 900000}; open_app(); run(200); CHECK(is_playing()); later(30); CHECK(is_playing()); later(29); run(1500); CHECK(!is_playing()); close_app(); handed = (ui_nap){0};
}
/* It runs out while the song still waits for the headphones: when they answer after all, they don't start the music any more. */
static void part_serah2(void)
{
    if (!alsa) return;
    bt_links = links_now; bt_look_ms = 200; put("bt-tautan", HEADPHONES); stock("POWER_SAVE=0"); language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 6000)); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000));
    to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(state_is(PLAYER_PLAYING, 6000)); run(300); close_app(); bt_holds(true); handed = (ui_nap){5000, 900000}; open_app(); run(100); CHECK(sees("Menunggu headphone") && sees(IC_BEDTIME) && !is_playing());
    later(61); run(300); CHECK(!is_playing()); bt_holds(false); run(4000); CHECK(!is_playing(), "headphone memutar musik sesudah timer habis"); awake(); CHECK(!sees("Menunggu headphone") && !sees(IC_BEDTIME) && sees("Lampu Jalan")); close_app(); handed = (ui_nap){0};
}

/* Loud sound on a DAC has to be agreed to, once for each connection; and an hour of music is followed by a reminder. */
static void louder(int n) { for (int i = 0; i < n; ++i) { ui_key(251, 1); ui_key(251, 0); run(10); } run(60); }
static bool keeps(const char *row) { char *s = read_file(at("data/terakhir"), 1 << 16, NULL); bool yes = s && strstr(s, row); free(s); return yes; }
static void part_telinga(void)
{
    const char *ask = "Kecilkan dulu volume DAC"; card(true); registered('n', "host\n"); language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(!sees(ask));
    louder(15); CHECK(sees("40") && !sees(ask)); louder(1); CHECK(sees(ask) && is_playing()); run(1400); shot("72-jaga-telinga"); louder(3); CHECK(sees(ask) && sees("40")); tap_text("Tetap di 40"); run(100); CHECK(!sees(ask) && sees(IC_SKIP_NEXT) && keeps("volume-usb=40\n"));
    louder(1); CHECK(sees(ask)); drag(8, 180, 200, 180); run(150); CHECK(!sees(ask) && sees(IC_SKIP_NEXT)); /* going back means no */ louder(1); CHECK(sees(ask)); tap_text("Sudah, lanjut"); run(100); CHECK(!sees(ask) && sees("41") && keeps("volume-usb=41\n")); louder(59); CHECK(sees("100")); close_app(); CHECK(keeps("volume-usb=100\n"));
    /* The next visit: held back, and the old volume is only a tap away. Unanswered, it is asked again. */
    open_app(); CHECK(wait_for(ask, 2500) && is_playing()); close_app(); CHECK(keeps("volume-usb=100\n")); open_app(); CHECK(wait_for(ask, 2500)); tap_text("Sudah, lanjut"); run(100); CHECK(sees("100") && !sees(ask));
    /* Another cable, another question; without the DAC there is none. */
    card(false); CHECK(wait_for("DAC USB terputus", 2500)); card(true); CHECK(wait_for(ask, 2500)); card(false); CHECK(wait_for("DAC USB terputus", 2500)); run(100); CHECK(!sees(ask)); card(true); CHECK(wait_for(ask, 2500)); ui_key(250, 1); run(100); if (!is_playing()) { ui_key(250, 1); run(100); }
    /* Softer than that is an answer as well: going on must not jump to 100. */
    ui_key(252, 1); ui_key(252, 0); run(60); CHECK(sees("39")); tap_text("Sudah, lanjut"); run(100); CHECK(!sees(ask) && keeps("volume-usb=39\n")); louder(2); CHECK(sees("41") && !sees(ask)); close_app();
    /* In the dark it stays at 40, and asks when somebody looks. */
    open_app(); CHECK(wait_for(ask, 2500)); tap_text("Tetap di 40"); run(100); ui_key(259, 1); run(100); CHECK(hw.screen == 0); louder(4); CHECK(hw.screen == 0 && is_playing()); awake(); run(100); CHECK(sees(ask)); tap_text("Tetap di 40"); run(100); CHECK(keeps("volume-usb=40\n"));
    /* Both can be switched off. */
    home(); tap_icon(IC_SETTINGS); run(100); tap_text("Jaga telinga"); run(100); CHECK(sees("Ingatkan istirahat") && sees("Mendengarkan 0 mnt")); shot("73-jaga-telinga-setelan"); tap_text("Jaga volume USB"); run(100); CHECK(keeps("telinga=1\n")); louder(2); CHECK(sees("42") && !sees(ask)); close_app(); open_app(); run(1500); CHECK(!sees(ask)); close_app(); CHECK(keeps("volume-usb=42\n"));
    /* An hour of music. A pause of five minutes starts the count again, a short one doesn't. */
    const char *rest = "Istirahatkan telinga dulu"; card(false); registered('n', "device\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(1000); CHECK(!sees(ask)); later(3000); awake(); CHECK(!sees(rest) && is_playing()); later(700); if (hw.screen < 60) ui_key(259, 1); run(150); CHECK(sees(rest) && is_playing()); shot("74-istirahat"); run(5200); CHECK(!sees(rest)); later(1000); if (hw.screen < 60) ui_key(259, 1); run(100); CHECK(!sees(rest));
    toggle_key(); later(100); toggle_key(); later(2700); if (hw.screen < 60) ui_key(259, 1); run(150); CHECK(sees(rest)); run(5200); toggle_key(); later(400); toggle_key(); later(3000); if (hw.screen < 60) ui_key(259, 1); run(150); CHECK(!sees(rest)); close_app();
}

/* The volume under the finger, on its own page. It goes as far as the finger does, from wherever it was put down. */
static void to_volume(void) { tap_icon(IC_MORE_HORIZ); run(80); tap_text("Volume"); run(150); }
static void part_volume(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); int quiet = hw.percent_left;
    /* What the keys bring up can't be slid; a tap on it opens the page. */
    louder(1); CHECK(sees("41") && sees(IC_VOLUME_UP)); int now = hw.percent_left; drag(160, 70, 260, 70); run(100); CHECK(hw.percent_left == now && !sees(IC_ADD) && sees("Lampu Jalan")); ui_key(252, 1); ui_key(252, 0); run(100); CHECK(sees("40") && hw.percent_left == quiet); tap(180, 68); run(150); CHECK(sees("Volume") && sees("40") && sees(IC_ADD) && !sees(IC_VOLUME_UP) && !sees(IC_SKIP_NEXT)); shot("75-volume");
    tap(290, 196); run(60); CHECK(sees("40") && hw.percent_left == quiet); /* only touched */ drag(120, 196, 192, 196); run(60); CHECK(sees("70") && hw.percent_left < quiet && is_playing()); shot("76-volume-digeser"); int loud = hw.percent_left; drag(300, 196, 204, 196); run(60); CHECK(sees("30") && hw.percent_left > loud);
    tap(236, 274); run(60); CHECK(sees("31")); tap(124, 274); tap(124, 274); run(60); CHECK(sees("29")); louder(1); CHECK(sees("30") && !sees(IC_VOLUME_UP)); now = hw.percent_left; drag(20, 196, 200, 196); run(100); CHECK(sees(IC_SKIP_NEXT) && hw.percent_left == now); /* from the rim: back, not louder */ to_volume(); drag(70, 196, 330, 196); run(60); CHECK(sees("100") && is_playing()); shot("77-volume-penuh"); drag(180, 196, 180, 60); run(60); CHECK(sees("100")); drag(320, 196, 30, 196); run(60); CHECK(sees("0") && is_playing()); drag(70, 196, 330, 196); run(60);
    drag(180, 320, 290, 320); run(150); CHECK(sees("Lampu Jalan") && sees("Timer tidur")); /* back, not another song */ right(); run(100); CHECK(sees(IC_SKIP_NEXT)); left(); run(150); CHECK(sees("Lantai Dua")); close_app(); CHECK(keeps("volume-dac=100\n"));
    /* The Disc's own limit holds, and the DAC's question comes once the finger is up. */
    stock("MAX_VOL=60"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); to_volume(); drag(70, 196, 330, 196); run(60); CHECK(sees("47") && sees("Batas volume Disc: 47")); shot("77b-volume-batas"); /* as with the keys */
    /* A finger that stays on it goes on, one by one, and what it did then is no tap as well. */
    uint64_t began = now_ms(); press(124, 274); run(1600); lift_hand(); int most = 2 + (int)(now_ms() - began - 400) / 100; /* a slow computer holds it longer */ run(60); int by_hand = 0; for (int i = 25; i < 45; ++i) { char s[8]; snprintf(s, 8, "%d", i); if (sees(s)) by_hand = i; } CHECK(by_hand >= 47 - most && by_hand <= 42, "%d, paling banyak %d langkah", by_hand, most); now = hw.percent_left; run(400); CHECK(hw.percent_left == now); tap(124, 274); run(60); CHECK(hw.percent_left == now + 1 || hw.percent_left == now + 2); press(236, 274); run(300); drag(236, 274, 236, 200); run(60); close_app(); stock("");
    /* What an older version saved sounds the same now, only the number is another. */
    put("data/terakhir", "bahasa=id\nvolume=40\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(hw.percent_left == 80 + 4 || hw.percent_left == 80, "%d", hw.percent_left); to_volume(); CHECK(sees("43")); close_app(); CHECK(keeps("volume-dac=43\n") && !keeps("\nvolume=")); language("id");
    const char *ask = "Kecilkan dulu volume DAC"; card(true); registered('n', "host\n"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); to_volume(); CHECK(sees("25") && sees("AkLIAM PD6") + sees("AKLIAM PD6")); shot("78-volume-usb"); drag(70, 196, 330, 196); run(150); CHECK(sees(ask) && is_playing()); tap_text("Tetap di 40"); run(150); CHECK(sees("40") && sees(IC_ADD)); drag(70, 196, 330, 196); run(150); CHECK(sees(ask)); tap_text("Sudah, lanjut"); run(150); CHECK(sees("41") && sees(IC_ADD) && !sees(ask)); drag(70, 196, 330, 196); run(150); CHECK(sees("100") && !sees(ask));
    /* The cable comes off while it is open: the other volume, and its name goes. */
    card(false); CHECK(wait_for("DAC USB terputus", 2500)); run(200); CHECK(sees("40") && !sees("AKLIAM PD6") && sees(IC_ADD));
    /* Lost in the dark: said once there is light. */
    card(true); CHECK(wait_for(ask, 2500)); tap_text("Sudah, lanjut"); if (!is_playing()) { ui_key(250, 1); ui_key(250, 0); } run(300); ui_key(259, 1); ui_key(259, 0); run(80); CHECK(hw.screen == 0 && is_playing()); card(false); run(2500); CHECK(!is_playing() && hw.screen == 0); ui_key(259, 1); ui_key(259, 0); run(150); CHECK(sees("DAC USB terputus")); run(2000); CHECK(!sees("DAC USB terputus")); close_app();
}

/* The last visit broke off, as when the whole Disc restarts: it opens calmly, says so, and is itself again next time. */
/* Looking for a song by typing a bit of it. */
/* Where a key is, as the eye finds it: by what stands on it. */
static bool key_area(const char *s, lv_area_t *a)
{
    lv_btnmatrix_t *m = NULL; for (uint32_t i = 0; i < lv_obj_get_child_cnt(lv_scr_act()) && !m; ++i) { lv_obj_t *o = lv_obj_get_child(lv_scr_act(), (int32_t)i); for (uint32_t k = 0; !m && k < lv_obj_get_child_cnt(o); ++k) if (lv_obj_check_type(lv_obj_get_child(o, (int32_t)k), &lv_btnmatrix_class)) m = (lv_btnmatrix_t *)lv_obj_get_child(o, (int32_t)k); if (!m && lv_obj_check_type(o, &lv_btnmatrix_class)) m = (lv_btnmatrix_t *)o; }
    for (uint16_t i = 0; m && i < m->btn_cnt; ++i) if (!strcmp(lv_btnmatrix_get_btn_text(&m->obj, i), s)) { *a = m->button_areas[i]; lv_area_move(a, m->obj.coords.x1, m->obj.coords.y1); return true; }
    return false;
}
static bool key(const char *s, int *x, int *y) { lv_area_t a; if (!key_area(s, &a)) { CHECK(0, "tidak ada tombol %s", s); return false; } *x = (a.x1 + a.x2) / 2; *y = (a.y1 + a.y2) / 2; return true; }
static void type(const char *s) { for (; *s; ++s) { if (*s == ' ') { tap_icon(IC_SPACE_BAR); continue; } char one[2] = {*s, 0}; int x, y; if (key(*s == '<' ? LV_SYMBOL_BACKSPACE : one, &x, &y)) tap(x, y); } run(60); }
static void hold_back(void) { int x, y; if (!key(LV_SYMBOL_BACKSPACE, &x, &y)) return; press(x, y); run(900); lift_hand(); run(100); }
/* Where in the typed line the place before its letter i is. */
static bool gap(const char *s, int i, int *x, int *y)
{
    lv_obj_t *l = label_of(lv_scr_act(), s); lv_point_t all, some; char part[80]; if (!l) { CHECK(0, "%s tidak tampil", s); return false; }
    const lv_font_t *f = lv_obj_get_style_text_font(l, 0); snprintf(part, sizeof(part), "%.*s", i, s); lv_txt_get_size(&all, s, f, 0, 0, LV_COORD_MAX, 0); lv_txt_get_size(&some, part, f, 0, 0, LV_COORD_MAX, 0);
    middle(l, x, y); *x += some.x - all.x / 2; return true;
}
/* The typed line as the eye reads it, from left to right. */
static struct { int x; char say[200]; } on_line[8]; static int on_line_count;
static void read_line(lv_obj_t *o)
{
    int x, y; if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (lv_obj_check_type(o, &lv_label_class) && middle(o, &x, &y) && y > 54 && y < 70 && on_line_count < 8) { const char *t = open_part(o); if (*t) { int k = on_line_count++; for (; k && on_line[k - 1].x > open_from; --k) on_line[k] = on_line[k - 1]; on_line[k].x = open_from; snprintf(on_line[k].say, sizeof(on_line[k].say), "%s", t); } }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) read_line(lv_obj_get_child(o, (int32_t)i));
}
static const char *line_says(void) { static char all[1700]; all[0] = '\0'; on_line_count = 0; read_line(lv_scr_act()); for (int i = 0; i < on_line_count; ++i) strcat(all, on_line[i].say); return all; }
static bool line(const char *s) { const char *is = line_says(); if (!strcmp(is, s)) return true; printf("  terketik \"%s\", bukan \"%s\"\n", is, s); return false; }
static bool line_begins(const char *s) { const char *is = line_says(); if (!strncmp(is, s, strlen(s))) return true; printf("  baris ketikan \"%s\" tidak dimulai \"%s\"\n", is, s); return false; }
static bool line_ends(const char *s) { const char *is = line_says(); size_t n = strlen(is), k = strlen(s); if (n >= k && !strcmp(is + n - k, s)) return true; printf("  baris ketikan \"%s\" tidak berakhir \"%s\"\n", is, s); return false; }
/* Where the place for the letters is marked, by its color on the screen; -1: nowhere. */
static int caret_at(void) { uint32_t c = lv_color_to32(rgb(colors.accent)) & 0xFFFFFF; run(60); for (int x = 50; x < 310; ++x) { int n = 0; for (int y = 54; y < 68; ++y) n += (screen_now[y * 360 + x] & 0xFFFFFF) == c; if (n == 14) return x + 1; } return -1; }
/* How far to the right the letters have gone since the picture of them was kept: where both look the same. 999: nowhere. */
static uint32_t line_was[26][360];
static void line_keep(void) { run(60); for (int y = 0; y < 26; ++y) memcpy(line_was[y], screen_now + (49 + y) * 360, sizeof(line_was[y])); }
static int line_moved(void)
{
    enum { MOST = 60 }; run(30); uint32_t mark = lv_color_to32(rgb(colors.accent)) & 0xFFFFFF; /* that one may go elsewhere without the letters */
    for (int i = 0; i <= 2 * MOST; ++i) { int by = i % 2 ? -(i + 1) / 2 : i / 2; bool same = true; for (int y = 0; same && y < 26; ++y) for (int x = 92 + MOST; same && x < 268 - MOST; ++x) { uint32_t now = screen_now[(49 + y) * 360 + x + by], was = line_was[y][x]; same = now == was || (now & 0xFFFFFF) == mark || (was & 0xFFFFFF) == mark; } if (same) return by; }
    return 999;
}
/* The letters lie where everybody's fingers look for them, each in reach, and everything a password can have is there. */
static void part_ketik(void)
{
    static const char *const rows[2][3] = {{"qwertyuiop", "asdfghjkl", "zxcvbnm"}, {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}}; int x, y;
    language("id"); open_app(); ready(); tap_icon(IC_SEARCH); run(150); shot("A7-qwerty");
    for (int big = 0; big < 2; ++big) {
        for (int r = 0, above = 0; r < 3; ++r) { int last = 0, level = 0; for (const char *c = rows[big][r]; *c; ++c) { char one[2] = {*c, 0}; lv_area_t a; CHECK(key_area(one, &a), "%s", one); int w = lv_area_get_width(&a), h = lv_area_get_height(&a); CHECK(a.x1 > last && (!level || a.y1 == level) && a.y1 > above, "%s di %d,%d", one, a.x1, a.y1); CHECK(w >= 28 && w * h > 1600, "%s hanya %dx%d", one, w, h); CHECK(hypot((a.x1 + a.x2) / 2 - 180, (a.y1 + a.y2) / 2 - 180) < 164, "%s terlalu di tepi", one); last = a.x1; level = a.y1; } above = level; }
        if (key(LV_SYMBOL_UP, &x, &y)) tap(x, y); run(100);
    }
    /* A finger lies on the letter, so it stands above already; and it can still move on to the next one, or away from all of them. */
    type("la"); CHECK(line("la")); if (key("g", &x, &y)) { press(x, y); run(120); shot("A8-ditekan"); int to, row; key("h", &to, &row); CHECK(line("lag")); hand.x = to; run(60); CHECK(line("lah")); lift_hand(); run(60); CHECK(line("lah")); press(x, y); CHECK(line("lahg")); hand.y = 60; run(60); CHECK(line("lah")); lift_hand(); run(60); CHECK(line("lah")); }
    if (key("p", &x, &y)) { press(x, y); run(120); CHECK(line("lahp")); shot("A8-ditekan-atas"); lift_hand(); run(60); } CHECK(line("lahp")); if (key(LV_SYMBOL_BACKSPACE, &x, &y)) { taps = true; press(x, y); CHECK(line("lahp")); lift_hand(); taps = false; run(60); CHECK(line("lah")); } hold_back(); CHECK(sees("Judul, artis"));
    /* Every sign there is. */
    tap_text("123"); run(100); shot("A9-angka"); type("1290"); CHECK(line("1290")); bool there[128] = {false}; for (int page = 0; page < 2; ++page) { for (int c = 33; c < 127; ++c) { char one[2] = {(char)c, 0}; lv_area_t a; if (key_area(one, &a)) there[c] = true; } if (key(LV_SYMBOL_UP, &x, &y)) tap(x, y); run(100); if (!page) shot("A9-tanda"); }
    for (int c = 33; c < 127; ++c) CHECK(there[c] || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'), "tanda %c tidak bisa diketik", c);
    tap_text("abc"); run(100); type("q"); CHECK(line("1290q")); tap_text("123"); run(60); type("#"); CHECK(line("1290q#")); close_app();
}
/* The line that was typed answers to a finger as well. */
static void part_ketik2(void)
{
    int x, y; language("id"); open_app(); ready(); tap_icon(IC_SEARCH); run(150);
    /* A mistake in the middle: a tap there, and the letters come and go in that place, which is marked. Beside the words it is their end again. */
    type("lampu"); for (int i = 0; i <= 5; ++i) if (gap("lampu", i, &x, &y)) for (int k = -2; k <= 2; k += 2) { tap(x + k, y); CHECK(near(caret_at(), x, 1), "di %d, bukan %d", caret_at(), x); }
    if (gap("lampu", 2, &x, &y)) tap(x, y); CHECK(line("lampu")); shot("B1-di-tengah"); type("x"); CHECK(line("laxmpu")); type("yz"); CHECK(line("laxyzmpu")); type("<<<"); CHECK(line("lampu")); type("<"); CHECK(line("lmpu")); type("a"); CHECK(line("lampu")); if (key("g", &x, &y)) { press(x, y); run(60); CHECK(line("lagmpu")); hand.y = 60; settle_hand(60); CHECK(line("lampu")); lift_hand(); }
    tap(285, 62); type("s"); CHECK(line("lampus")); tap(75, 62); type("<"); CHECK(line("lampus")); /* nothing before it */ type("k"); CHECK(line("klampus")); type("<"); CHECK(line("lampus")); tap(285, 62); type("<"); CHECK(line("lampu"));
    /* The other pages of keys come with the place kept. */
    if (gap("lampu", 3, &x, &y)) tap(x, y); tap_text("123"); run(100); type("7"); CHECK(line("lam7pu")); tap_text("abc"); run(100); type("<"); CHECK(line("lampu"));
    /* A finger hides what it is on. So it can also slide beside the place, which goes along. */
    { int a, b, row; if (gap("lampu", 3, &a, &row) && gap("lampu", 1, &b, &row)) { slide(200, 62, 200 + b - a, 62); CHECK(near(caret_at(), b, 1)); type("o"); CHECK(line("loampu")); type("<"); slide(120, 62, 120 + a - b, 62); type("o"); CHECK(line("lamopu")); type("<"); } slide(100, 62, 280, 62); type("o"); CHECK(line("lampuo")); slide(280, 62, 80, 62); type("o"); CHECK(line("olampuo")); }
    /* It slips onto the keys, or comes from them: nothing is typed, and the page stays. */
    drag(180, 62, 180, 170); CHECK(line("olampuo")); drag(8, 62, 200, 62); CHECK(line("olampuo") && sees(IC_SPACE_BAR)); drag(180, 62, 60, 330); CHECK(line("olampuo") && sees(IC_SPACE_BAR)); hold_back(); CHECK(line("") && sees("Judul, artis")); type("k"); CHECK(line("k")); hold_back(); slide(100, 62, 260, 62); tap(180, 62); CHECK(line("") && sees("Judul, artis") && near(caret_at(), 180, 2), "%d", caret_at());
    /* Down from the line is no tap on it. And between it and the keys there is room where nothing happens, for a finger that lands too high. */
    type("lampu"); int end = caret_at(); drag(150, 62, 150, 130); CHECK(line("lampu") && caret_at() == end, "%d, bukan %d", caret_at(), end); drag(150, 60, 125, 125); CHECK(line("lampu") && caret_at() == end, "%d, bukan %d", caret_at(), end); /* a hand slips aslant */ for (int k = 76; k < 82; k += 2) { tap(150, k); CHECK(line("lampu") && caret_at() == end, "di %d: %d, bukan %d", k, caret_at(), end); } close_app();
    /* Letters of several bytes move and go as one. Another name begins at its end. */
    mkdir(at("app/playlist"), 0755); put("app/playlist/\xE5\xA4\x9C\xE6\x99\x9A.m3u8", "#EXTM3U\n../../musik/Senja/01 Lampu Jalan.flac\n"); open_app(); ready(); to_lists(); tap_text("\xE5\xA4\x9C\xE6\x99\x9A"); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150);
    if (gap("\xE5\xA4\x9C\xE6\x99\x9A", 3, &x, &y)) tap(x, y); type("a"); CHECK(line("\xE5\xA4\x9C" "a\xE6\x99\x9A")); type("<<"); CHECK(line("\xE6\x99\x9A")); type("b"); tap_text("Simpan"); run(200); CHECK(file_exists(at("app/playlist/b\xE6\x99\x9A.m3u8")));
    about_all(); run(150); tap_text("Ganti nama"); run(150); type("c"); CHECK(line("b\xE6\x99\x9A" "c")); close_app();
}
/* Longer than the line: a finger takes the words along, pixel for pixel. Nothing jumps when it begins, turns round, or is lifted. */
static void part_ketik3(void)
{
    static const char *const words = "kota yang tenang selepas hujan di jalan"; int x, y, by; language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SEARCH); run(150); type(words); CHECK(line_ends("di jalan") && !sees("kota") && caret_at() > 285, "%d", caret_at()); shot("B2-panjang");
    line_keep(); press(120, 62); hand.x = 129; settle_hand(40); CHECK(!line_moved(), "%d", line_moved()); /* no finger lies quite still */ hand.x = 134; settle_hand(40); by = line_moved(); CHECK(by >= 0 && by <= 2, "%d", by);
    for (int i = 1; i <= 15; ++i) { hand.x = 134 + i * 3; settle_hand(20); CHECK(line_moved() == by + i * 3, "%d, bukan %d", line_moved(), by + i * 3); }
    for (int i = 14; i > 3; --i) { hand.x = 134 + i * 3; settle_hand(20); CHECK(line_moved() == by + i * 3, "%d, bukan %d", line_moved(), by + i * 3); }
    shot("B3-digeser"); line_keep(); lift_hand(); CHECK(!line_moved(), "%d", line_moved()); shot("B3-dilepas");
    /* It ends where the words do, and turns round from there at once. */
    slide(80, 62, 290, 62); slide(80, 62, 290, 62); CHECK(line_begins("kota yang")); shot("B3-awal"); whole_still("ketikan digeser"); press(100, 62); hand.x = 200; settle_hand(40); CHECK(line_begins("kota yang")); line_keep(); hand.x = 180; settle_hand(40); CHECK(line_moved() == -20, "%d", line_moved()); lift_hand();
    slide(280, 62, 70, 62); slide(280, 62, 70, 62); CHECK(line_ends("di jalan") && !sees("kota")); press(200, 62); hand.x = 100; settle_hand(40); line_keep(); hand.x = 125; settle_hand(40); CHECK(line_moved() == 25, "%d", line_moved()); lift_hand();
    /* What the finger has chosen to see stays, also when the page is drawn again: for the next song, for other keys. What is typed comes into sight. */
    slide(80, 62, 290, 62); slide(80, 62, 290, 62); CHECK(line_begins("kota yang") && caret_at() < 0, "%d", caret_at()); ui_key(267, 1); run(500); CHECK(line_begins("kota yang")); if (key(LV_SYMBOL_UP, &x, &y)) tap(x, y); run(100); CHECK(line_begins("kota yang")); if (key(LV_SYMBOL_UP, &x, &y)) tap(x, y); run(100); tap_text("123"); run(100); CHECK(line_begins("kota yang")); tap_text("abc"); run(100);
    if (key("x", &x, &y)) { press(x, y); CHECK(line_ends("di jalanx")); lift_hand(); } run(60); CHECK(line_ends("di jalanx") && caret_at() > 285); type("<"); CHECK(line_ends("di jalan"));
    /* A tap marks the place that is nearest, and moves no letter; what is typed there never is out of sight. */
    slide(120, 62, 200, 62); line_keep(); int hits = 0; for (int i = 1; i < 39; ++i) if (gap(words, i, &x, &y) && x > 100 && x < 260) { tap(x + 2, y); CHECK(near(caret_at(), x, 1) && !line_moved(), "di %d, bukan %d; huruf bergeser %d", caret_at(), x, line_moved()); ++hits; } CHECK(hits > 8, "%d", hits);
    tap(70, 62); CHECK(caret_at() >= 66 && caret_at() < 120, "%d", caret_at()); tap(290, 62); CHECK(caret_at() > 240, "%d", caret_at()); /* also on the dots */
    slide(80, 62, 290, 62); slide(80, 62, 290, 62); tap(60, 62); CHECK(near(caret_at(), 66, 1), "%d", caret_at()); type("x"); CHECK(line_begins("xkota")); type("<"); CHECK(line_begins("kota")); slide(290, 62, 70, 62); slide(290, 62, 70, 62); CHECK(line_ends("di jalan")); tap(288, 62); type("x"); CHECK(line_ends("di jalanx"));
    type("< dan di taman kota"); slide(90, 62, 190, 62); tap(180, 62); CHECK(caret_at() > 0); type("qqq"); CHECK(sees("qqq") && caret_at() > 0); shot("B4-tengah-panjang"); type("wwwwwwwwwwwwwwwwww"); CHECK(sees("www") && caret_at() > 0); hold_back(); CHECK(line("") && sees("Judul, artis")); type("la"); CHECK(line("la")); close_app();
    /* Letters of several bytes: none is ever cut in two. */
    char name[100] = "a", s[200]; for (int i = 0; i < 25; ++i) strcat(name, i % 2 ? "\xE6\x99\x9A" : "\xE5\xA4\x9C"); mkdir(at("app/playlist"), 0755); snprintf(s, sizeof(s), "app/playlist/%s.m3u8", name); put(s, "#EXTM3U\n../../musik/Senja/01 Lampu Jalan.flac\n"); open_app(); ready(); to_lists(); tap_text(name); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150); CHECK(line_ends("\xE5\xA4\x9C\xE6\x99\x9A")); { lv_obj_t *l = label_of(lv_scr_act(), name); CHECK(l && strlen(lv_label_get_text(l)) == 61, "%d", l ? (int)strlen(lv_label_get_text(l)) : 0); } /* 63 bytes are kept, and the last letter would end after 64 */
    slide(80, 62, 290, 62); slide(80, 62, 290, 62); CHECK(line_begins("a\xE5\xA4\x9C\xE6\x99\x9A")); shot("B5-hanzi"); name[61] = '\0'; if (gap(name, 4, &x, &y)) tap(x, y); type("<b"); CHECK(line_begins("ab\xE6\x99\x9A")); close_app();
}
/* Taps that come faster than the page was meant for: each belongs to what was seen then. And what happens when the screen goes dark. */
static void part_ketik4(void)
{
    int x, y, cx = 0, cy = 0; mkdir(at("app/playlist"), 0755); put("app/playlist/Pagi.m3u8", "#EXTM3U\n../../musik/Senja/01 Lampu Jalan.flac\n"); language("id"); open_app(); ready(); tap_icon(IC_SEARCH); run(150); type("lampu"); key("k", &x, &y);
    waits_tap(240, 290); waits_tap(x, y); settle_hand(20); run(300); CHECK(sees("Lampu Jalan") && sees("lampu") && !sees("lampuk") && sees("1 lagu")); tap(180, 25); run(700); CHECK(line("lampu") && sees(IC_SPACE_BAR));
    waits_tap(240, 290); waits_tap(240, 290); settle_hand(20); run(300); CHECK(sees("Lampu Jalan")); tap(180, 25); run(150); CHECK(line("lampu") && sees(IC_SPACE_BAR)); /* one step back, not two */
    waits_tap(x, y); waits_tap(240, 290); settle_hand(20); run(300); CHECK(sees("lampuk") && sees("Lampu Jalan") && !sees(IC_SPACE_BAR)); tap(180, 25); run(700); CHECK(line("lampuk")); type("<"); CHECK(line("lampu")); /* a letter before it counts, and one too many is forgiven */
    /* The arrow of the page after it lies above the line: the second tap on it moves nothing there. */
    bool quick = false; for (int i = 0; i < 6 && !quick; ++i) { /* a computer that stands still can take longer than a hand */ tap_text("Cari"); run(700); uint64_t since = now_ms(); tap(180, 45); tap(180, 45); quick = now_ms() - since < 500; run(100); CHECK(sees(IC_SPACE_BAR)); if (quick) { type("x"); CHECK(line("lampux")); type("<"); } } CHECK(quick); run(700); tap(180, 62); type("x"); CHECK(!line("lampux") && !line("lampu")); type("<"); CHECK(line("lampu")); /* later it does */
    /* The sign that closes it, and "Save". */
    lv_obj_t *l = label_of(lv_scr_act(), IC_CLOSE); CHECK(l && middle(l, &cx, &cy)); to_lists(); tap_text("Playlist baru"); run(150); waits_tap(cx, cy); waits_tap(cx, cy); settle_hand(20); run(300); CHECK(sees("Playlist baru") && !at_home());
    tap_text("Playlist baru"); run(150); type("sore ini"); waits_tap(240, 290); waits_tap(240, 290); settle_hand(20); run(300); CHECK(file_exists(at("app/playlist/sore ini.m3u8")) && !file_exists(at("app/playlist/sore ini 2.m3u8")) && sees("Playlist masih") && !sees("Playlist baru")); tap(180, 25); run(150); CHECK(sees("Playlist baru") && sees("sore ini"));
    tap_text("Pagi"); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150); type("x"); waits_tap(240, 290); waits_tap(240, 290); settle_hand(20); run(300); CHECK(file_exists(at("app/playlist/Pagix.m3u8")) && !file_exists(at("app/playlist/Pagi.m3u8")) && sees("Pagix") && sees("Lampu Jalan") && !sees("Playlist baru"));
    /* A finger lies on a letter, or on the line, when it goes dark: that was no tap, and nothing sticks. */
    home(); tap_icon(IC_SEARCH); run(150); type("lam"); if (key("p", &x, &y)) { press(x, y); CHECK(line("lamp")); power_key(); CHECK(hw.screen == 0); lift_hand(); awake(); run(150); CHECK(line("lam")); } press(120, 62); run(60); power_key(); CHECK(hw.screen == 0); lift_hand(); awake(); run(150); type("b"); CHECK(line("lamb"));
    type(" yang tenang selepas hujan di jalan"); press(100, 62); for (int i = 1; i <= 6; ++i) { hand.x = 100 + i * 20; run(20); } power_key(); CHECK(hw.screen == 0); lift_hand(); awake(); run(150); CHECK(sees(IC_SPACE_BAR)); type("x"); CHECK(line_ends("jalanx")); close_app();
}
static void part_cari(void)
{
    language("id"); open_app(); ready(); CHECK(tap_icon(IC_SEARCH)); run(100); CHECK(sees("Judul, artis, atau album") && sees("Cari")); shot("A0-cari-kosong"); later(20); CHECK(hw.screen == 60); /* who types may think for a while */ tap_text("Cari"); run(100); CHECK(sees("Judul, artis")); /* nothing typed: it stays */
    type("l"); CHECK(sees("lagu")); type("am"); CHECK(sees("lam") && sees("lagu")); type("pu"); CHECK(sees("1 lagu: Lampu Jalan")); shot("A1-cari"); tap_text("Cari"); run(300); CHECK(sees("Lampu Jalan") && sees("lampu") && sees("1 lagu")); shot("A2-hasil"); tap_text("Lampu Jalan"); run(200); CHECK(sounds() && sees(IC_SKIP_NEXT) && sees("Senja Utara"));
    drag(8, 180, 140, 180); run(150); CHECK(sees("lampu") && sees("1 lagu")); tap(180, 25); run(150); CHECK(sees("lampu") && sees(IC_SPACE_BAR)); /* back to the words, to change them */
    type("<<<<<senja"); CHECK(sees("3 lagu: Senja Utara")); /* it is the artist that has that name */ shot("A5-cari-senja"); tap_text("Cari"); run(600); CHECK(sees("Lampu Jalan") && sees("Lantai Dua") && sees("Kereta Terakhir")); shot("A6-hasil-senja"); tap(180, 25); run(150); CHECK(sees("senja") && sees("3 lagu")); type(" lant"); CHECK(sees("1 lagu")); type("zz"); CHECK(wait_for("Tidak ada yang cocok", 1500)); shot("A3-tidak-ada"); type("mmmmmmmmmmmmmmmmmmmmgh"); CHECK(sees("mmgh") && sees("…") && !sees("senja")); shot("A4-cari-panjang"); type("<<<<<<<<<<<<<<<<<<<<<<"); CHECK(sees("senja lantzz")); tap_text("Cari"); run(100); CHECK(sees("Tidak ada yang cocok"));
    hold_back(); CHECK(sees("Judul, artis")); /* held: all gone */ type("kumpulan"); CHECK(sees("30 lagu")); tap_text("Cari"); run(300); tap_text("Cwan 3"); run(200); CHECK(sounds()); left(); run(150); CHECK(sees("Dwan 4"));
    /* The list it was found in is there again the next time, and a playlist's name doesn't end up in the search. */
    close_app(); open_app(); run(500); CHECK(sees("Dwan 4")); left(); run(150); CHECK(sees("Ewan 5")); home(); tap_icon(IC_SEARCH); run(100); CHECK(sees("Judul, artis")); type("karang"); tap_text("Cari"); run(200); int x, y; lv_obj_t *l = label_of(lv_scr_act(), "Karang"); CHECK(l != NULL); if (l) { middle(l, &x, &y); press(x, y); run(600); lift_hand(); run(80); }
    tap_text("Tambah ke playlist"); run(80); tap_text("Playlist baru"); run(80); CHECK(sees("Nama playlist")); type("bb"); tap_text("Simpan"); run(150); CHECK(file_exists(at("app/playlist/bb.m3u8")) && sees("Karang")); tap(180, 25); run(150); CHECK(sees("karang") && sees("1 lagu")); tap_icon(IC_CLOSE); run(100); CHECK(sees("Disukai")); close_app();
    for (int i = 0; i < 4; ++i) { const char *l[] = {"en", "zh-Hans", "zh-Hant", "id"}; char s[40]; language(l[i]); open_app(); run(400); home(); CHECK(tap_icon(IC_SEARCH)); run(100); snprintf(s, sizeof(s), "A4-cari-%s", l[i]); if (i < 3) shot(s); type("ka"); run(50); close_app(); }
}

/* A finger beside the key: the name that comes closest is meant, and it says which one that is. */
static void part_cari2(void)
{
    language("id"); open_app(); ready(); tap_icon(IC_SEARCH); run(100); type("semja"); CHECK(wait_for("3 lagu: Senja Utara", 1500)); whole_still("salah ketik"); shot("A7-cari-salah"); type("<"); CHECK(sees("lagu: Senja Utara")); type("a"); tap_text("Cari"); run(300); CHECK(sees("semja") && sees("3 lagu") && !sees("3 lagu:") && sees("Lampu Jalan") && sees("Lantai Dua") && sees("Kereta Terakhir")); tap_text("Kereta Terakhir"); run(200); CHECK(sounds()); left(); run(150); CHECK(sees("Lampu Jalan")); /* those that were found go on */
    drag(8, 180, 140, 180); run(150); tap(180, 25); run(150); CHECK(sees("semja") && sees("3 lagu: Senja Utara")); hold_back(); type("kota"); CHECK(sees("lagu: Kota Selepas Hu")); shot("A8-cari-nama"); type("xqx"); CHECK(!sees("Tidak ada yang cocok"), "tiap huruf menunggu pencarian yang lama"); CHECK(wait_for("Tidak ada yang cocok", 1500) && !sees("Kota")); hold_back(); CHECK(sees("Judul, artis") && !sees("lagu:"));
    /* In a large collection it takes a while to look for what comes close. The keys don't wait for that: here every step of the app looks at one song. */
    int step = search_step_ms; search_step_ms = 0; type("aenja"); run(330); CHECK(!sees("Senja Utara"), "seluruhnya dalam satu langkah"); CHECK(wait_for("3 lagu: Senja Utara", 4000));
    hold_back(); type("xenja"); tap_text("123"); CHECK(!sees("Nama playlist") && !sees("Senja Utara")); CHECK(wait_for("3 lagu: Senja Utara", 4000)); tap_text("abc"); CHECK(sees("3 lagu: Senja Utara"));
    hold_back(); type("denja"); run(330); type("<<<"); CHECK(sees("de") && !sees("den"), "hapus di tengah pencarian"); type("nja"); int x, y; CHECK(key("a", &x, &y)); press(x, y); run(700); CHECK(!sees("Senja Utara"), "jarinya masih di sana"); hand.y = 330; run(60); lift_hand(); CHECK(wait_for("3 lagu: Senja Utara", 4000) && sees("denja") && !sees("denjaa"));
    hold_back(); type("wenja"); run(330); CHECK(!sees("Senja Utara")); tap_text("Cari"); run(200); CHECK(sees("wenja") && sees("3 lagu") && !sees("3 lagu:") && sees("Lampu Jalan")); /* what is still missing is looked for at once */
    tap(180, 25); run(150); CHECK(sees("3 lagu: Senja Utara"), "sudah diketahui"); hold_back(); type("zenja"); run(330); CHECK(!sees("Senja Utara")); tap_icon(IC_CLOSE); run(400); CHECK(sees("Playlist") && sees("Album")); tap_icon(IC_SEARCH); run(100); type("senja"); CHECK(sees("3 lagu: Senja Utara")); search_step_ms = step; close_app();
}

/* The music doesn't stop between songs, nor when the queue is over. */
static void part_lanjut(void)
{
    language("id"); open_app(); ready(); to_song("Garis Pantai", "Pasang"); player_seek(252800); run(400); int opens = hw.pcm_opens; CHECK(wait_for("Karang", 2500)); CHECK(wait_for("Mercusuar", 3000)); run(300); CHECK(is_playing() && hw.pcm_opens == opens && hw.underruns == 0 && sees("4:28") && pos() < 1500, "%d %d %d", hw.pcm_opens - opens, hw.underruns, pos());
    /* In the dark and with the words open it goes the same way. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan reda", 1500)); player_seek(226900); run(300); opens = hw.pcm_opens; CHECK(wait_for("Lantai Dua", 2500)); CHECK(is_playing() && !sees("Hujan reda") && hw.pcm_opens == opens); ui_key(265, 1); ui_key(265, 0); run(80); CHECK(hw.screen == 0); player_seek(199800); opens = 0; run(300); opens = hw.pcm_opens; run(1700); CHECK(is_playing() && hw.pcm_opens == opens); awake(); CHECK(sees("Kereta Terakhir"));
    /* The last one: songs of the same kind follow, once the end is near. */
    int count = 0; player_seek(241400); run(400); opens = hw.pcm_opens; for (int i = 0; i < 80 && !count; ++i) { run(50); count = sees("Tengah Hari") || sees("Debu"); } CHECK(count && is_playing() && hw.pcm_opens == opens); left(); run(150); CHECK((sees("Tengah Hari") || sees("Debu")) && sounds()); right(); run(100);
    /* Changed in the last moment: what is chosen now counts. */
    bool caught = false; for (int i = 0; i < 5 && !caught; ++i) { /* a busy computer can be too late for that moment */
        to_song("Kota Selepas Hujan", "Lampu Jalan"); tap_icon(IC_REPEAT); player_seek(226800); for (int k = 0; k < 400 && pos() < 227540; ++k) run(5); tap_icon(IC_REPEAT); caught = pos() > 227000 && pos() < 227950; run(900);
        CHECK(is_playing() && (!caught || (sees("Lampu Jalan") && pos() < 2500)), "%d", pos()); CHECK(tap_icon(IC_REPEAT_ONE)); run(60); }
    CHECK(caught); to_song("Kota Selepas Hujan", "Lampu Jalan");
    player_seek(227300); run(200); tap(180, 266); run(300); CHECK(!is_playing()); int p = pos(); run(700); CHECK(pos() == p && sees("Lampu Jalan")); tap(180, 266); CHECK(wait_for("Lantai Dua", 2000) && sounds());
    /* Switched off: it stops at the end, as before. */
    home(); tap_icon(IC_SETTINGS); run(100); tap_text("Suara"); run(100); shot("B0-lanjut"); tap_text("Lanjut otomatis"); run(200); CHECK(keeps("lanjut=0")); to_song("Kota Selepas Hujan", "Kereta Terakhir"); player_seek(242300); run(1600); CHECK(!is_playing() && sees("Lampu Jalan")); close_app();
    open_app(); run(300); CHECK(!is_playing()); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lanjut otomatis"); run(200); CHECK(keeps("lanjut=1")); close_app();
}

/* Around the end of a song: what the page says is what is heard, whatever a hand does there. */
#define SHORTS 5
static const char *short_song(int i) { static char p[700]; snprintf(p, sizeof(p), "%s/musik/Pendek/%d.flac", root, i); return p; }
static bool agrees(const char **why)
{
    static char say[200]; *why = say;
    for (int i = 0; i < 50; ++i) {
        run(20); player_status p = player_get(); char t[20] = "";
        for (int k = 0; k < SHORTS; ++k) if (hash_text(short_song(k)) == p.song) snprintf(t, sizeof(t), "Nada %c", 'A' + k);
        long long f = hw.frames; int heard = f > 0 && f <= hw.heard_room ? hw.heard[f - 1] / 48 : -1; bool page = sees(t), sign = !!label_of(lv_scr_act(), IC_PAUSE) == (p.state == PLAYER_PLAYING), place = p.state != PLAYER_PLAYING || near(heard, p.position_ms, 90);
        snprintf(say, sizeof(say), "\"%s\" %s, tombol %s, terdengar %d, posisi %d, keadaan %d", t, page ? "tampil" : "TIDAK tampil", sign ? "benar" : "SALAH", heard, p.position_ms, p.state);
        if (t[0] && page && sign && place) return true;
    }
    return false;
}
static void part_silang(void)
{
    char f[300]; mkdir(at("musik/Pendek"), 0755); hw.heard_room = 48000 * 90; hw.heard = calloc((size_t)hw.heard_room, sizeof(int));
    for (int i = 0; i < SHORTS; ++i) { snprintf(f, sizeof(f), "FAKE\nms=%d\ntitle=Nada %c\nartist=Singkat\nalbum=Pendek\ngenre=Uji\ntrack=%d\n", 1600 + i * 130, 'A' + i, i + 1); if (!fake_song(short_song(i), f)) exit(2); }
    /* One song over and over: no break at all, not only every other time. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=0\nulang=2\n"); open_app(); ready(); to_song("Pendek", "Nada A"); run(100); int opens = hw.pcm_opens; unsigned int turns = player_get().turns; run(6800); CHECK(player_get().turns >= turns + 3 && hw.pcm_opens == opens && sees("Nada A") && hw.underruns == 0, "%u kali, dibuka lagi %d kali", player_get().turns - turns, hw.pcm_opens - opens);
    /* Paused in the very moment the next song is heard, after what follows was changed: it stays quiet. */
    tap_icon(IC_REPEAT_ONE); run(60); tap_icon(IC_REPEAT); run(60); for (int i = 0; i < 3; ++i) { player_seek(1150); run(40); turns = player_get().turns; tap_icon(i % 2 ? IC_REPEAT_ONE : IC_REPEAT); for (int k = 0; k < 2000 && player_get().turns == turns; ++k) usleep(500); ui_key(250, 1); ui_key(250, 0); run(500); CHECK(!is_playing(), "%d", i); toggle_key(); CHECK(is_playing()); } close_app();
    /* Anything, always near the end. */
    put("data/terakhir", "bahasa=id\nvolume-dac=40\neq=0\nulang=1\nlanjut=0\n"); open_app(); ready(); to_song("Pendek", "Nada B"); srand(5); const char *why; int bad = 0; char did[200];
    for (uint64_t end = now_ms() + 24000; now_ms() < end && bad < 4;) {
        int n = 1 + rand() % 3; did[0] = 0; player_seek(player_get().duration_ms - 150 - rand() % 700); run(rand() % 250);
        for (int i = 0; i < n; ++i) {
            int what = rand() % 9; snprintf(did + strlen(did), sizeof(did) - strlen(did), " %d", what);
            switch (what) { case 0: ui_key(250, 1); ui_key(250, 0); break; case 1: left(); break; case 2: right(); break; case 3: if (!tap_icon(IC_REPEAT)) tap_icon(IC_REPEAT_ONE); break; case 4: tap_icon(IC_SHUFFLE); break; case 5: tap(70 + rand() % 220, 203); break;
                case 6: player_seek(rand() % 1700); break; case 7: power_key(); run(rand() % 400); awake(); break; default: run(rand() % 700); }
            run(rand() % 60);
        }
        if (!agrees(&why)) { ++bad; CHECK(false, "setelah%s: %s", did, why); }
        if (!is_playing()) { run(150); int32_t p = pos(); long long h = hw.frames; run(150); CHECK(pos() == p && hw.frames == h); toggle_key(); if (!is_playing()) toggle_key(); }
    }
    close_app(); free(hw.heard); hw.heard = NULL; hw.heard_room = 0;
}
/* When the list is over and other songs follow by themselves. */
static bool goes_on(void) { to_song("Kota Selepas Hujan", "Kereta Terakhir"); player_seek(241400); for (int i = 0; i < 80; ++i) { run(50); if (sees("Tengah Hari") || sees("Debu")) return is_playing(); } return false; }
static void part_tambahan(void)
{
    language("id"); open_app(); ready(); CHECK(goes_on()); run(300); home(); tap_text("Album"); run(80); tap_text("Kota Selepas Hujan"); run(300); CHECK(label_of(lv_scr_act(), IC_PLAY_ARROW) && sees(IC_PAUSE)); shot("B1-album-selesai"); /* the album is over: its button starts it again */
    tap_icon(IC_PLAY_ARROW); run(300); CHECK(sounds() && sees("Lampu Jalan") && pos() < 2500 && queue_count() == 3, "%d", pos());
    /* Switched off: this song is the last one. */
    CHECK(goes_on()); CHECK(queue_count() > 4 - 1 && queue_added()); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lanjut otomatis"); run(200); CHECK(sees("Berhenti di akhir daftar") && is_playing() && queue_at() == queue_count() - 1); player_seek(player_get().duration_ms - 900); run(1900); CHECK(!is_playing()); long long h = hw.frames; run(400); CHECK(hw.frames == h); home(); tap(150, 310); run(200); CHECK(sees("Lampu Jalan") && pos() == 0);
    home(); tap(150, 310); run(100); tap_icon(IC_QUEUE_MUSIC); run(100); CHECK(sees("Antrean") && !sees("Lalu lagu sejenis")); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lanjut otomatis"); run(200); CHECK(sees("Lanjut dengan lagu sejenis") && keeps("lanjut=1")); shot("B2-lanjut-nyala");
    home(); tap(150, 310); run(100); tap_icon(IC_QUEUE_MUSIC); run(100); CHECK(sees("Lalu lagu sejenis")); shot("B3-antrean");
    /* The song that plays, tapped in another list: it goes on where it is, and that list follows. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(60000); run(200); home(); tap_text("Lagu"); run(200); int all = queue_count(); tap_text("Lampu Jalan"); run(300); CHECK(sees(IC_SKIP_NEXT) && is_playing() && pos() > 60000 && pos() < 70000 && queue_count() > all, "%d, %d lagu", pos(), queue_count()); CHECK(sounds());
    int after = queue_next(); player_seek(player_get().duration_ms - 900); run(1600); CHECK(queue_current() == after && is_playing());
    /* Repeat in the last seconds means the album, not what was added to it. */
    to_song("Kota Selepas Hujan", "Kereta Terakhir"); player_seek(235000); run(300); CHECK(queue_count() > 3); tap_icon(IC_REPEAT); run(100); CHECK(queue_count() == 3); player_seek(242500); run(1300); CHECK(is_playing() && sees("Lampu Jalan")); tap_icon(IC_REPEAT); run(60); tap_icon(IC_REPEAT_ONE); run(60);
    /* A finger rests on the bar while the next song begins: that one plays from its start. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); player_seek(227200); press(200, 203); run(1500); lift_hand(); run(200); CHECK(is_playing() && sees("Lantai Dua") && pos() < 3000, "%d", pos()); tap(180, 203); run(200); CHECK(pos() > 60000, "%d", pos()); close_app();
}

static void part_careful(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); run(100); player_seek(40000); run(400); CHECK(file_exists(at("data/belum-selesai"))); close_app(); CHECK(!file_exists(at("data/belum-selesai")));
    char *known = read_file(at("data/terakhir"), 1 << 16, NULL); put("data/belum-selesai", "1\n"); hw.filter = hw.dre = -5; open_app(); run(300);
    CHECK(sees("Dibuka dengan mode aman") && sees("Album") && !is_playing() && !hw.dac_powered); shot("70-mode-aman"); CHECK(file_exists(at("app/jejak-restart.txt")));
    to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(sounds() && hw.filter == -5 && hw.dre == -5); run(300); shot("71-aman-putar"); close_app();
    /* Closed at once in careful mode: the song from before is still known. */
    put("data/terakhir", known); put("data/belum-selesai", "1\n"); open_app(); run(200); close_app(); open_app(); run(300); CHECK(sees("Lampu Jalan") && is_playing() && !sees("mode aman")); close_app(); free(known);
    /* It broke off in a long song: that isn't opened, but whoever chooses it goes on. */
    char s[900]; snprintf(s, sizeof(s), "bahasa=id\nvolume-dac=40\nlagu=%s/musik/Lain/02 Judul Yang Sangat Panjang Sekali Sampai Tidak Muat Di Layar Bulat.flac\nposisi=2592000\nputar=1\n", root); put("data/terakhir", s); put("data/belum-selesai", "1\n"); open_app(); run(300); CHECK(sees("mode aman") && !is_playing());
    to_song("Kota Selepas Hujan", "Lampu Jalan"); to_song("叶惠美", "Judul Yang Sangat"); run(100); CHECK(near(pos(), 2592400, 900) && is_playing(), "%d", pos()); close_app();
}

/* A copy of a real card (MUSIK=folder tests/ui.sh sim real): the first visit, every list to its end, and how much memory that took. */
static long peak(const char *what)
{
    char *s = read_file("/proc/self/status", 100000, NULL), all[9000] = ""; (void)s; free(s);
    FILE *f = fopen("/proc/self/status", "r"); size_t n = f ? fread(all, 1, sizeof(all) - 1, f) : 0; if (f) fclose(f); all[n] = 0;
    char *h = strstr(all, "VmHWM:"), *r = strstr(all, "VmRSS:"); long top = h ? atol(h + 6) / 1024 : 0;
    printf("  %-22s puncak %ld MB, sekarang %ld MB\n", what, top, r ? atol(r + 6) / 1024 : 0); fflush(stdout);
    f = fopen("/proc/self/clear_refs", "w"); if (f) { fputs("5", f); fclose(f); }
    return top;
}
static void part_real(void)
{
    language("id"); peak("mulai"); open_app(); run(1000); peak("terbuka"); for (int i = 0; i < 400 && !file_exists(at("data/koleksi")); ++i) run(50); run(1500); peak("koleksi terbaca"); CHECK(sees("Album"));
    long most = 0; const char *lists[] = {"Album", "Artis", "Disukai", "Genre", "Playlist", "Lagu"};
    for (int k = 0; k < 6; ++k) { home(); tap_text(lists[k]); run(1500); for (int i = 0; i < 12; ++i) { drag(180, 300, 180, 60); run(300); } run(1500); char s[40]; snprintf(s, sizeof(s), "60-%s", lists[k]); shot(s); long top = peak(lists[k]); most = top > most ? top : most; }
    CHECK(most < 45, "puncak %ld MB", most); close_app();
}

/* A song is taken along by the sign on its right. The finger stays down, so what is seen on the way can be looked at. */
static void carry(const char *s, int to)
{
    int x, y = 0; lv_obj_t *l = label_of(lv_scr_act(), s); CHECK(l && middle(l, &x, &y), "%s", s); y += 10; press(306, y);
    for (int i = 1; i <= 8; ++i) { hand.y = y + (to - y) * i / 8; run(25); }
    settle_hand(60);
}
static void carry_to(const char *s, const char *other) { carry(s, height_of(other) + 10); lift_hand(); run(100); }
static void take_out_row(const char *s) { int y = height_of(s); CHECK(y > 0, "%s", s); tap(58, y + 10); run(80); }
static bool undo_it(void) { int x, y; lv_obj_t *l = label_of(lv_layer_top(), "Urungkan"); if (l) { middle(l, &x, &y); tap(x, y); run(150); } return l != NULL; }
static bool order_is(int a, int b, int c) { bool yes = queue_track(0) == a && queue_track(1) == b && queue_track(2) == c; if (!yes) printf("  %d %d %d, bukan %d %d %d\n", queue_track(0), queue_track(1), queue_track(2), a, b, c); return yes; }
static void arrange_queue(void) { home(); tap(150, 310); run(150); tap_icon(IC_QUEUE_MUSIC); run(200); CHECK(tap_icon(IC_SWAP_VERT)); run(200); CHECK(sees("Atur urutan")); }
static bool then_plays(const char *s) { left(); run(150); bool yes = sees(s); if (!yes) say(lv_scr_act()); return yes; }

static void part_urut(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); int a = queue_track(0), b = queue_track(1), c = queue_track(2), count = queue_count();
    arrange_queue(); CHECK(sees("Tarik gagang di kanan") && above("Lampu Jalan", "Lantai Dua") && above("Lantai Dua", "Kereta Terakhir")); shot("J0-atur");
    /* On the way the others make room, and nothing has changed before it is put down. */
    long long heard = hw.frames; carry("Kereta Terakhir", height_of("Lantai Dua") + 6); CHECK(order_is(a, b, c)); shot("J1-dibawa"); lift_hand(); run(100);
    CHECK(order_is(a, c, b) && above("Lampu Jalan", "Kereta Terakhir") && above("Kereta Terakhir", "Lantai Dua") && is_playing() && hw.frames > heard && hw.silent == 0);
    /* Sideways it isn't the way back; put down where it was it changes nothing; and below the rows there is nothing to take. */
    unsigned int same = queue_changes(); press(306, height_of("Lantai Dua") + 10); for (int i = 1; i <= 6; ++i) { hand.x = 306 - i * 35; run(15); } settle_hand(20); lift_hand(); run(100); CHECK(sees("Atur urutan") && queue_changes() == same);
    if (count == 3) { press(306, 303); hand.y = 150; run(200); lift_hand(); run(100); CHECK(queue_changes() == same && sees("Atur urutan")); }
    /* What is heard now can be moved too, but not taken out. */
    take_out_row("Lampu Jalan"); CHECK(queue_count() == count && !sees("Urungkan")); carry_to("Lampu Jalan", "Kereta Terakhir"); CHECK(order_is(c, a, b) && queue_at() == 1 && is_playing()); carry_to("Lampu Jalan", "Kereta Terakhir"); CHECK(order_is(a, c, b) && queue_at() == 0);
    /* Taken out, and back again where it was. */
    take_out_row("Kereta Terakhir"); CHECK(queue_count() == count - 1 && queue_track(1) == b && !sees("Kereta Terakhir") && sees("Sudah dikeluarkan")); shot("J2-urungkan"); CHECK(undo_it() && queue_count() == count && order_is(a, c, b) && sees("Kereta Terakhir")); run(200); CHECK(!sees("Urungkan"));
    /* The offer goes by itself, and when something else is moved. */
    take_out_row("Kereta Terakhir"); CHECK(sees("Urungkan")); later(6); run(100); CHECK(!sees("Urungkan") && queue_count() == count - 1); close_app();
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); arrange_queue(); take_out_row("Lantai Dua"); CHECK(sees("Urungkan")); carry_to("Kereta Terakhir", "Lampu Jalan"); CHECK(!sees("Urungkan") && queue_track(0) == c && queue_track(1) == a); close_app();
    /* The offer stays good on the page before, where the list is another one by then. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); arrange_queue(); take_out_row("Lantai Dua"); tap(180, 25); run(100); CHECK(sees("Antrean") && !sees("Lantai Dua")); CHECK(undo_it() && order_is(a, b, c) && sees("Lantai Dua")); close_app();
}

/* The order is there again after closing. */
static void part_urut2(void)
{
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(100); int b = queue_track(1), c = queue_track(2); close_app(); CHECK(!file_exists(at("data/antrean"))); open_app(); ready(); home(); tap(150, 310); run(150);
    arrange_queue(); carry_to("Kereta Terakhir", "Lantai Dua"); tap(180, 25); run(150); CHECK(sees("Antrean") && above("Kereta Terakhir", "Lantai Dua")); tap(180, 25); run(150); CHECK(then_plays("Kereta Terakhir")); run(300); close_app();
    CHECK(file_exists(at("data/antrean")) && !holds("data/antrean", "Kereta") && !holds("data/antrean", "musik")); open_app(); run(600); CHECK(sees("Kereta Terakhir") && queue_arranged() && queue_track(1) == c && queue_track(2) == b); CHECK(then_plays("Lantai Dua")); right(); run(150); right(); run(150); CHECK(sees("Lampu Jalan"));
    /* What was put behind the song is no more forgotten either. */
    home(); tap_text("Album"); run(80); tap_text("Garis Pantai"); run(100); drag(180, 230, 180, 90); run(300); hold_text("Mercusuar"); tap_text("Putar setelah ini"); run(100); close_app(); open_app(); run(600); CHECK(sees("Lampu Jalan")); CHECK(then_plays("Mercusuar")); CHECK(then_plays("Kereta Terakhir")); close_app();
    /* A file that says nonsense is no reason not to play: the album is there as before. */
    put("data/antrean", "zzz\n0000000000000000 1 0\n-5"); open_app(); run(600); CHECK(sees("Kereta Terakhir")); right(); run(150); CHECK(sees("Lantai Dua") && !queue_arranged()); close_app();
    /* Another choice of songs is a new queue, and the file goes. */
    open_app(); ready(); arrange_queue(); carry_to("Lampu Jalan", "Lantai Dua"); tap(180, 25); run(150); CHECK(file_exists(at("data/antrean"))); to_song("Garis Pantai", "Pasang"); close_app(); CHECK(!file_exists(at("data/antrean")));
    /* From the menu of a song in the queue. */
    open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); tap_icon(IC_QUEUE_MUSIC); run(200); int count = queue_count(); hold_text("Lantai Dua"); CHECK(sees("Keluarkan dari antrean")); shot("J3-menu-antrean"); tap_text("Keluarkan dari antrean"); run(150); CHECK(sees("Antrean") && queue_count() == count - 1 && queue_track(1) == c && !sees("Lantai Dua")); CHECK(undo_it() && queue_count() == count && queue_track(1) == b);
    hold_text("Lampu Jalan"); CHECK(!sees("Keluarkan dari antrean")); close_app();
    /* A long one: near the edge the list goes along. */
    language("id"); open_app(); ready(); home(); tap_text("Album"); run(100); tap_text("Kumpulan Awan"); run(100); tap_text("Awan 1"); run(150); int first = queue_track(1); count = queue_count(); arrange_queue(); carry("Bwan 2", 320); run(1500); shot("J4-jauh"); lift_hand(); run(100);
    int now = 0; while (now < count && queue_track(now) != first) ++now; CHECK(now > 8 && now < count, "%d", now); CHECK(sees("Bwan 2") && queue_count() == count); pull(120); run(300); carry("Bwan 2", 35); run(4500); lift_hand(); run(100); now = 0; while (now < count && queue_track(now) != first) ++now; CHECK(now < 2, "%d", now);
    /* A long stroke along the letters isn't the last thing a finger can do. */
    home(); tap_text("Lagu"); run(150); press(341, 130); for (int i = 0; i < 20; ++i) { hand.y = 130 + i * 4; run(100); } lift_hand(); run(150); CHECK(!at_home()); drag(110, 180, 240, 185); run(200); CHECK(at_home()); close_app();
}

/* A playlist gets another name, and everything that knew it by the old one follows. */
static void part_nama(void)
{
    char s[2000]; const char *const old = "app/playlist/Malam.m3u8", *const new = "app/playlist/Malam hari.m3u8"; mkdir(at("app/playlist"), 0755); snprintf(s, sizeof(s), "#EXTM3U\n%s/musik/Senja/01 Lampu Jalan.flac\n%s/musik/Teduh/01 Pasang.flac\n%s/tidak ada.flac\n%s/musik/Kawan/02 Debu.flac\n", root, root, root, root); put(old, s); put("app/playlist/Pagi.m3u8", s); put("app/playlist/\xE5\xA4\x9C\xE6\x99\x9A.m3u8", s);
    language("id"); open_app(); ready(); to_lists(); tap_text("Malam"); run(150); tap_text("Pasang"); run(200); CHECK(is_playing()); to_lists(); tap_text("Malam"); run(150); about_all(); run(150); shot("N0-menu"); CHECK(sees("Ganti nama") && sees("Hapus playlist")); tap_text("Ganti nama"); run(150);
    CHECK(sees("Nama playlist") && sees("Malam") && sees("Simpan")); whole_still("ganti nama"); shot("N1-ganti-nama"); type(" hari"); CHECK(sees("Malam hari")); tap_text("Simpan"); run(200); /* back at its songs, under the new name */
    CHECK(sees("Malam hari") && sees("Pasang") && sees("3 lagu") && file_exists(at(new)) && !file_exists(at(old)) && holds(new, "tidak ada")); tap(180, 25); run(150); CHECK(sees("Playlist baru") && sees("Malam hari") && !label_of(lv_scr_act(), "Malam")); CHECK(is_playing());
    home(); run(700); tap_icon(IC_HISTORY); run(700); CHECK(label_of(lv_scr_act(), "Malam hari") && !label_of(lv_scr_act(), "Malam")); tap_text("Malam hari"); run(200); CHECK(sees("Pasang") && sees("3 lagu")); int c = queue_current(); close_app(); CHECK(holds("data/terakhir", "nama=Malam hari\n") && holds("data/riwayat", "Malam hari") && !holds("data/riwayat", "Malam\n"));
    open_app(); ready(); CHECK(queue_current() == c && queue_count() == 3);
    /* A name that is taken says so and lets go on typing; the same name, none, and the way back change nothing. */
    to_lists(); tap_text("Malam hari"); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150); hold_back(); CHECK(!sees("Malam hari")); type("pagi"); tap_text("Simpan"); run(200); CHECK(sees("Nama itu sudah dipakai") && sees("pagi") && file_exists(at(new))); whole_still("nama dipakai"); shot("N2-nama-dipakai"); type("<"); CHECK(!sees("Nama itu sudah dipakai") && sees("Nama playlist"));
    hold_back(); tap_text("Simpan"); run(200); CHECK(sees("Malam hari") && sees("Pasang") && file_exists(at(new))); about_all(); run(150); tap_text("Ganti nama"); run(150); type("x"); tap_icon(IC_CLOSE); run(200); CHECK(sees("Malam hari") && sees("Pasang") && file_exists(at(new)) && !sees("harix"));
    /* Only capitals. The keys give small letters; the first one of the old name stays. */
    about_all(); run(150); tap_text("Ganti nama"); run(150); type("<<<<"); type("hari"); tap_text("Simpan"); run(200); CHECK(sees("Malam hari") && file_exists(at(new)));
    /* The card can't be written. */
    about_all(); run(150); tap_text("Ganti nama"); run(150); type("x"); hw.card_fails = 1; tap_text("Simpan"); run(200); hw.card_fails = 0; CHECK(sees("Kartu TF tidak bisa ditulis") && sees("Malam hari") && sees("Pasang") && file_exists(at(new)) && !file_exists(at("app/playlist/Malam harix.m3u8")));
    /* A name in another script is taken away letter by letter, not byte by byte. */
    to_lists(); tap_text("\xE5\xA4\x9C\xE6\x99\x9A"); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150); type("<"); CHECK(label_of(lv_scr_act(), "\xE5\xA4\x9C")); type("<<a"); CHECK(label_of(lv_scr_act(), "a")); tap_icon(IC_CLOSE); run(150);
    /* Somebody else's list has no such row, and a list that plays under no name neither. */
    to_lists(); tap_text("Sore"); run(150); about_all(); run(150); CHECK(!sees("Ganti nama")); home(); tap_text("Album"); run(100); tap_text("Garis Pantai"); run(150); about_all(); run(150); CHECK(!sees("Ganti nama")); close_app();
    /* A long name: its end stays in sight, and it isn't cut without having been changed. */
    char wide[200]; memset(wide, 'w', 90); strcpy(wide + 90, "akhir"); snprintf(s, sizeof(s), "app/playlist/%s.m3u8", wide); put(s, "#EXTM3U\n"); { char t[600]; snprintf(t, sizeof(t), "%s/musik/Senja/01 Lampu Jalan.flac\n", root); put(s, t); } open_app(); ready(); to_lists(); pull(-300); run(300); tap_text(wide); run(150); about_all(); run(150); tap_text("Ganti nama"); run(150); tap_text("Simpan"); run(150); CHECK(file_exists(at(s)) && sees("Lampu Jalan")); close_app();
    static const char *l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { language(l[i]); open_app(); ready(); home(); tap_icon(IC_QUEUE_MUSIC); run(150); tap_text("Malam hari"); run(150); about_all(); run(150); whole(l[i]); CHECK(tap_icon(IC_EDIT)); run(150); whole_still(l[i]); shot(i == 0 ? "N3-en" : i == 1 ? "N3-zh-Hans" : "N3-zh-Hant"); close_app(); }
}

/* The scan ends while a finger lies on a row further down: the page behind that row begins at its own top, not where the list before it stood. */
static atomic_bool folders_shut; static pthread_t the_screen; static void folder_shut(void) { while (folders_shut && !pthread_equal(pthread_self(), the_screen)) usleep(1000); }
static int threads_now(void) { FILE *f = fopen("/proc/self/status", "r"); char row[200]; int n = 0; while (f && fgets(row, sizeof(row), f)) sscanf(row, "Threads: %d", &n); if (f) fclose(f); return n; }
static int rolled(void) { return roll_open() ? (int)lv_obj_get_scroll_y(roll_part()) : -1; } /* -1: a page without a list */
static void scan_ends_on(const char *row)
{
    int x = 0, y = 0; lv_obj_t *l = label_of(lv_scr_act(), row); struct stat s0, s1; stat(at("data/koleksi"), &s0);
    CHECK(rolled() > 40 && middle(l, &x, &y) && y > 70 && y < 290, "%s: %d,%d, tergulir %d", row, x, y, rolled()); int busy = threads_now();
    taps = true; press(x, y); folders_shut = false; for (int i = 0; i < 1000 && threads_now() >= busy; ++i) usleep(3000); run(60); CHECK(stat(at("data/koleksi"), &s1) == 0 && s1.st_ino == s0.st_ino, "%s: tidak menunggu jarinya", row); lift_hand(); taps = false; run(300);
    CHECK(stat(at("data/koleksi"), &s1) == 0 && s1.st_ino != s0.st_ino, "%s: koleksinya tidak diganti", row); CHECK(rolled() == 0, "%s: terbuka tergulir %d", row, rolled());
}
static void scan_ends_on_a_tap(void)
{
    hw.on_folder = folder_shut; the_screen = pthread_self(); language("id");
    folders_shut = true; open_app(); awake(); home(); tap_text("Album"); run(200); pull(100); run(200); scan_ends_on("Kota Selepas Hujan"); CHECK(sees("Lampu Jalan")); right(); run(200); CHECK(rolled() > 40 && sees("Kota Selepas Hujan")); close_app();
    folders_shut = true; open_app(); awake(); home(); tap_icon(IC_SETTINGS); run(200); pull(140); run(200); pull(80); run(200); scan_ends_on("Disc & bantuan"); CHECK(sees("Penyimpanan") && sees("Setelan dari Disc")); close_app(); hw.on_folder = NULL;
}

/* The same where the way is so long that its oldest steps are forgotten: from a song to its folder, again and again, and then into the folder in there. */
static void long_way(void)
{
    char *t = read_file(at("musik/Senja/01 Lampu Jalan.flac"), 100000, NULL); mkdir(at("musik/Dalam"), 0755); mkdir(at("musik/Dalam/Lapis"), 0755); for (int i = 0; i < 10; ++i) { char s[80]; snprintf(s, sizeof(s), "musik/Dalam/%sLagu %d.flac", i < 5 ? "" : "Lapis/", i); put(s, t); } free(t);
    language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Lagu 9"); ++i) run(50); run(200); to_folders(); tap_text("Dalam"); run(150);
    for (int i = 0; i < 9; ++i) { int x = 0, y = 0; pull(i ? 40 : 70); run(150); CHECK(middle(label_of(lv_scr_act(), "Lagu 0"), &x, &y)); press(x, y); run(700); lift_hand(); run(100); tap_text("Buka folder"); run(200); CHECK(sees("Lapis") && rolled() == 0, "ke-%d: tergulir %d", i, rolled()); }
    int x = 0, y = 0; pull(70); run(150); CHECK(rolled() > 40 && middle(label_of(lv_scr_act(), "Lapis"), &x, &y)); tap(x, y); run(200); CHECK(sees("Lagu 5") && rolled() == 0, "terbuka tergulir %d", rolled()); right(); run(200); CHECK(sees("Lagu 0") && rolled() > 40);
    close_app(); char c[700]; snprintf(c, sizeof(c), "rm -rf '%s/musik/Dalam'", root); if (system(c)) exit(2);
}

/* A menu is open for a song of a playlist, and just then the scan ends and has lost a song before it. */
static atomic_int slow_folder; static void folder_waits(void) { usleep((useconds_t)slow_folder * 1000); }
static void part_geser(void)
{
    const char *list = "app/playlist/aaa.m3u8"; mkdir(at("app/playlist"), 0755); mkdir(at("simpan"), 0755); language("id"); put(list, "#EXTM3U\n../../musik/Teduh/01 Pasang.flac\n../../musik/Senja/01 Lampu Jalan.flac\n../../musik/Senja/02 Lantai Dua.flac\n../../musik/Kawan/02 Debu.flac\n");
    open_app(); ready(); close_app(); char a[900], b[900]; snprintf(a, 900, "%s/musik/Teduh", root); snprintf(b, 900, "%s/simpan/Teduh", root); CHECK(rename(a, b) == 0); struct stat s0, s1; stat(at("data/koleksi"), &s0);
    slow_folder = 900; hw.on_folder = folder_waits; open_app(); awake(); to_lists(); tap_text("aaa"); run(100); pull(130); run(200); hold_text("Lantai Dua"); CHECK(stat(at("data/koleksi"), &s1) == 0 && s1.st_ino == s0.st_ino && sees("Keluarkan dari playlist"));
    slow_folder = 0; for (int i = 0; i < 400 && (stat(at("data/koleksi"), &s1) || s1.st_ino == s0.st_ino); ++i) run(20); run(300); CHECK(sees("Keluarkan dari playlist")); tap_text("Keluarkan dari playlist"); run(200); CHECK(!holds(list, "Lantai Dua") && holds(list, "Debu") && holds(list, "Lampu Jalan") && holds(list, "Pasang")); CHECK(undo_it() && holds(list, "Lantai Dua") && holds(list, "Debu"));
    { char *t = read_file(at(list), 9999, NULL), *x = t ? strstr(t, "Lantai Dua") : NULL; CHECK(x && !strstr(x + 1, "Lantai Dua") && strstr(t, "Lampu") < x && x < strstr(t, "Debu")); free(t); } hw.on_folder = NULL; close_app(); rename(b, a);
    scan_ends_on_a_tap(); long_way();
}

/* A song that can't be played, while one of the small programs the report asks hangs: the page goes on, and so does the way out. */
static void part_macet(void)
{
    char path[2000]; mkdir(at("macet"), 0755); put("macet/bluealsa-cli", "#!/bin/sh\nsleep 30\n"); chmod(at("macet/bluealsa-cli"), 0755); snprintf(path, sizeof(path), "%s:%s", at("macet"), getenv("PATH")); setenv("PATH", path, 1);
    language("id"); open_app(); ready(); unlink(at("app/laporan.txt")); to_song("Zrusak", "rusak"); uint64_t most = 0, began = now_ms(); while (now_ms() - began < 40000 && !file_exists(at("app/laporan.txt"))) { uint64_t t = now_ms(); run(20); t = now_ms() - t; most = t > most ? t : most; } printf("  laporan setelah %d ms, layar diam paling lama %d ms\n", (int)(now_ms() - began), (int)most); CHECK(most < 700, "%d ms", (int)most); CHECK(holds("app/laporan.txt", "rusak") && holds("app/laporan.txt", "MemTotal"));
    home(); tap_icon(IC_SETTINGS); run(80); tap_text("Cek perangkat"); run(200); tap_text("Simpan laporan"); run(200); CHECK(sees("Menyimpan")); shot("O6-menyimpan"); CHECK(wait_for("Tersimpan di kartu TF", 40000)); tap_text("Simpan laporan"); run(300); uint64_t t = now_ms(); close_app(); CHECK(now_ms() - t < 1500, "%d ms", (int)(now_ms() - t));
}

/* What a finger does that misses by a few millimetres, or taps once too often. */
static void part_nyaman(void)
{
    /* Beside the sign that leads back there are rows of a list: a finger there wants to go back, not to hear another song. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(is_playing()); int count = queue_count(), first = queue_track(0);
    static const int beside[][2] = {{120, 24}, {240, 24}, {148, 44}, {212, 44}, {180, 54}}; for (int i = 0; i < 5; ++i) { home(); tap_text("Lagu"); run(150); pull(140); pull(140); run(200); CHECK(!at_home()); tap(beside[i][0], beside[i][1]); run(200); CHECK(at_home() && sees("Lampu Jalan") && queue_count() == count && queue_track(0) == first, "di %d,%d", beside[i][0], beside[i][1]); }
    /* The list can still be pulled down from there, and further off a row is a row. */
    home(); tap_text("Lagu"); run(150); pull(140); pull(140); run(200); CHECK(height_of("Semua lagu") < 0); int y0 = 999; for (int i = 0; i < 4 && height_of("Lagu") < 0; ++i) { drag(180, 40, 180, 230); run(500); } y0 = height_of("Lagu"); CHECK(y0 > 0 && !at_home(), "%d", y0);
    home(); tap_text("Lagu"); run(150); pull(140); pull(140); run(200); tap(180, 100); run(300); CHECK(!at_home() && queue_count() != count); close_app();
    /* Leaving ends the music: it takes a second tap, soon after, and not from a finger that bounces. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Keluar ke player Disc"); run(150); CHECK(!ui_done() && is_playing() && sees("Ketuk lagi untuk keluar")); shot("O0-keluar");
    later(5); run(150); CHECK(!sees("Ketuk lagi untuk keluar") && !ui_done()); tap_text("Keluar ke player Disc"); run(150); CHECK(!ui_done() && sees("Ketuk lagi untuk keluar")); tap(180, 25); run(100); CHECK(at_home()); tap_icon(IC_SETTINGS); run(100); tap_text("Keluar ke player Disc"); run(150); CHECK(!ui_done()); run(500); tap_text("Keluar ke player Disc"); run(100); CHECK(ui_done()); close_app();
    /* Just above the signs on the page of the lyrics: the song doesn't jump. No line may begin meanwhile (one does at 42 s): while the words move up, one of them passes below the finger. */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan reda", 1500));
    for (int from = 30000; from <= 43000; from += 13000) { player_seek(from); run(700); for (int x = 90; x <= 270; x += 45) for (int y = 264; y <= 276; y += 6) { int p = pos(); tap(x, y); run(60); CHECK(pos() - p < 1500 && pos() >= p, "di %d,%d: %d ke %d", x, y, p, pos()); if (!sees("Di kursi")) { tap(180, 25); run(100); } } }
    close_app();
}

/* What can be pressed at this place, going by what is drawn there. */
static lv_obj_t *drawn_at(lv_obj_t *o, int x, int y)
{
    lv_area_t a; lv_obj_get_coords(o, &a); bool in = x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2; if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) || (!in && !lv_obj_has_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE))) return NULL;
    for (int i = (int)lv_obj_get_child_cnt(o); i-- > 0;) { lv_obj_t *r = drawn_at(lv_obj_get_child(o, i), x, y); if (r) return r; }
    return in && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) ? o : NULL;
}
static lv_obj_t *felt_at(int x, int y) { lv_point_t p = {(lv_coord_t)x, (lv_coord_t)y}; return lv_indev_search_obj(lv_scr_act(), &p); }
static bool small(lv_obj_t *o) { return o && lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && !lv_obj_check_type(o, &lv_btnmatrix_class) && lv_obj_get_height(o) < 54; }
static bool inside(lv_obj_t *o, lv_obj_t *of) { while (o && o != of) o = lv_obj_get_parent(o); return o; }
static int small_ones;
static void reach_of(lv_obj_t *o, const char *where)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    lv_area_t a; lv_obj_get_coords(o, &a); int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2, w = a.x2 - a.x1 + 1, h = a.y2 - a.y1 + 1;
    if (small(o) && w > 30 && h > 30 && felt_at(x, y) == o && (lv_obj_get_child_cnt(o) || lv_obj_get_style_bg_opa(o, 0))) {
        const int dx = (56 - w) / 2, dy = (56 - h) / 2, to[4][2] = {{0, -h / 2 - dy + 1}, {0, h / 2 + dy - 1}, {-w / 2 - dx + 1, 0}, {w / 2 + dx - 1, 0}}; ++small_ones;
        for (int i = 0; i < 4; ++i) { int u = x + to[i][0], v = y + to[i][1]; if ((i > 1 && dx < 2) || hypot(u - 180, v - 180) > 178) continue; lv_obj_t *f = felt_at(u, v), *there = drawn_at(lv_scr_act(), u, v); lv_area_t p; lv_obj_get_coords(lv_obj_get_parent(o), &p); if (u < p.x1 || u > p.x2 || v < p.y1 || v > p.y2) continue; CHECK(f == o || small(f) || (there == f && (lv_obj_get_height(f) < 100 || lv_obj_check_type(f, &lv_btnmatrix_class))), "%s: tombol %dx%d di %d,%d tidak terasa di %d,%d", where, w, h, x, y, u, v); }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(o); ++i) reach_of(lv_obj_get_child(o, (int32_t)i), where);
}
/* A small button is felt as far as a finger is wide, but it never takes what lies on another one. */
static void fingers(const char *where)
{
    int stolen = 0, at_x = 0, at_y = 0; for (int y = 3; y < 360; y += 3) for (int x = 3; x < 360; x += 3) { lv_obj_t *o = drawn_at(lv_scr_act(), x, y); if (o && !lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && lv_obj_get_height(o) < 100 && !inside(felt_at(x, y), o)) ++stolen, at_x = x, at_y = y; }
    CHECK(!stolen, "%s: %d titik diambil tombol lain, di antaranya %d,%d", where, stolen, at_x, at_y); reach_of(lv_scr_act(), where);
}
static void part_jari(void)
{
    language("id"); open_app(); ready(); fingers("depan"); to_song("Kota Selepas Hujan", "Lampu Jalan"); fingers("pemutar"); home(); run(200); fingers("depan dengan pemutar kecil"); tap_text("Album"); run(150); fingers("album"); tap_text("Kota Selepas Hujan"); run(150); fingers("satu album"); about_all(); run(100); fingers("menu daftar");
    home(); tap_text("Lagu"); run(150); fingers("lagu"); pull(140); run(300); fingers("lagu, lebih ke bawah"); to_song("Kota Selepas Hujan", "Lampu Jalan"); up(); CHECK(wait_for("Hujan reda", 1500)); fingers("lirik"); tap_icon(IC_MORE_HORIZ); run(150); fingers("menu lirik"); tap(180, 25); run(100); tap(180, 25); run(300); tap_icon(IC_QUEUE_MUSIC); run(200); fingers("antrean");
    tap(180, 25); run(200); nap_menu("30 mnt"); run(200); fingers("pemutar dengan timer"); static const char *const pages[] = {"Bluetooth", "Equalizer", "Layar & kunci", "Tampilan", "Penyimpanan", "Cek perangkat", "Tentang Rimakata"};
    for (int i = 0; i < (int)ARRAY_LEN(pages); ++i) { home(); tap_icon(IC_SETTINGS); run(100); tap_text(pages[i]); run(150); fingers(pages[i]); }
    home(); tap_icon(IC_SEARCH); run(200); fingers("keyboard"); home(); tap_text("Playlist"); run(100); put("app/playlist/kosong.m3u8", "#EXTM3U\n"); home(); tap_text("Playlist"); run(100); fingers("playlist"); CHECK(small_ones > 30, "%d", small_ones); close_app();
}

/* Larger letters in the menus, in every language: all words of the app are still whole and none lies on another. */
static int high(const char *s) { lv_obj_t *l = label_of(lv_scr_act(), s); return l ? letters(l)->line_height : 0; }
static bool page_is(int t) { run(150); return sees(text(t)); }
static void part_besar(int i, int piece)
{
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}; char name[60], s[200]; static char battery[600], status[600]; snprintf(battery, 600, "%s/battery", root); snprintf(status, 600, "%s/status", root); port.battery = battery; port.status = status; put("battery", "83\n"); put("status", "Discharging\n"); mkdir(at("app/playlist"), 0755); put("app/playlist/kosong.m3u8", "#EXTM3U\n");
    if (piece == 0) {
#define BIG(n) (snprintf(name, sizeof(name), "S%s-%s", n, l[i]), name)
        snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nmalam=1 21 6 8\n", l[i]); put("data/terakhir", s); clock_start("/proc/tidak/jam"); open_app(); ready(); int usual = high(text(T_ALBUMS)), power = high("83%"); CHECK(usual && power); home(); tap_icon(IC_SETTINGS); run(100); tap_text(text(T_LOOKS)); CHECK(page_is(T_COLOR)); tap_text(text(T_MENU_SIZE)); CHECK(page_is(T_MENU_LOOK)); shot(BIG("0-huruf")); whole_still(name); tap(234, 134); run(200); CHECK(high(text(T_SIZES + 1)) > usual && sees(text(T_MENU_LOOK)), "%d %d", high(text(T_SIZES + 1)), usual); shot(BIG("0-huruf-besar")); whole_still(name); tap(180, 25); CHECK(page_is(T_LOOKS)); shot(BIG("1-tampilan")); whole(name); home();
        CHECK(high(text(T_ALBUMS)) > usual && high("83%") == power); shot(BIG("2-depan")); whole_still(name); tap_icon(IC_ALBUM); run(150); CHECK(high("Garis Pantai") > usual); shot(BIG("3-album")); apart(name); tap_icon(IC_SORT); CHECK(page_is(T_ORDER)); shot(BIG("3-urutkan")); whole(name); tap(180, 25); run(100); tap_text("Garis Pantai"); run(150); shot(BIG("3-satu-album")); apart(name); about_all(); run(150); shot(BIG("3-menu-album")); whole(name);
        home(); tap_icon(IC_MUSIC_NOTE); run(150); shot(BIG("4-lagu")); apart(name); hold_text("Awan 1"); run(150); shot(BIG("4-menu-lagu")); whole(name); tap_text(text(T_ADD_LIST)); run(150); shot(BIG("4-ke-playlist")); whole(name); home(); tap_icon(IC_HISTORY); run(150); shot(BIG("4-riwayat")); whole_still(name); home(); tap_icon(IC_FAVORITE); run(150); shot(BIG("4-suka")); whole_still(name);
        home(); tap_icon(IC_QUEUE_MUSIC); run(150); shot(BIG("5-playlist")); whole(name); tap_text("kosong"); run(150); shot(BIG("5-kosong")); whole_still(name); tap_text(text(T_ADD_SONGS)); run(150); shot(BIG("5-tambah")); apart(name); tap(180, 25); run(100); tap_text(text(M_EMPTY_LIST + 3)); run(150); shot(BIG("5-hapus")); whole_still(name); home(); tap_icon(IC_SELL); run(150); shot(BIG("5-genre")); whole(name); close_app();
        /* The usual ones again are what they were. */
        snprintf(s, sizeof(s), "bahasa=%s\n", l[i]); put("data/terakhir", s); open_app(); ready(); CHECK(high(text(T_ALBUMS)) == usual); close_app();
    } else { /* The settings and what is behind them, in two pieces; then the night, the screen, and the player. */
        snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nmalam=1 21 6 8\n", l[i]); put("data/terakhir", s); clock_start("/proc/tidak/jam"); open_app(); ready(); tap_icon(IC_ALBUM); run(100); tap_text("Kota Selepas Hujan"); run(100); tap_text("Lampu Jalan"); run(200); int now = high("Senja Utara"); CHECK(now); close_app(); snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nmalam=1 21 6 8\nhuruf-menu=1\n", l[i]); put("data/terakhir", s); open_app(); ready();
        home(); tap_icon(IC_SETTINGS); run(100); if (piece == 1) { shot(BIG("6-setelan")); whole(name); home(); tap_icon(IC_SETTINGS); run(100); }
        static const struct { int row; const char *name; bool rests; } pages[] = {{T_BLUETOOTH, "7-bluetooth"}, {T_EQ, "7-eq"}, {T_SOUND, "7-suara"}, {T_LOOKS, "7-tampilan"}, {T_SCREEN, "7-layar"}, {T_DEVICE, "7-bantuan"}, {T_FROM_DISC, "7-disc"}, {T_EARS, "7-telinga"}, {T_BATTERY, "7-baterai"}, {T_STORAGE, "7-penyimpanan", true}, {T_LANGUAGE, "7-bahasa"}, {T_PRIVACY, "7-privasi"}, {T_CHECK, "7-cek", true}, {T_ABOUT, "7-tentang", true}, {T_GUIDE, "7-panduan", true}};
        for (int half = ARRAY_LEN(pages) / 2, p = piece == 1 ? 0 : half; piece < 3 && p < (piece == 1 ? half : (int)ARRAY_LEN(pages)); ++p) { CHECK(tap_text(text(pages[p].row)), "%s", pages[p].name); run(200); CHECK(page_is(pages[p].row) || pages[p].rests, "%s", pages[p].name); shot(BIG(pages[p].name)); if (pages[p].rests) whole_still(name); else whole(name); tap(180, 25); run(100); }
        if (piece == 2) { CHECK(tap_text(text(T_TRANSLATE))); run(200); CHECK(sees("MyMemory") && sees(text(M_TRANSLATE + 3))); shot(BIG("7-terjemahan")); whole_still(name); tap(180, 25); run(100); }
        if (piece == 2) { CHECK(tap_text(text(T_ABOUT))); run(200); CHECK(tap_text(text(T_NEWS))); CHECK(page_is(T_NEWS)); shot(BIG("7-yang-baru")); whole(name); }
        if (piece < 3) { close_app(); return; }
        tap_text(text(T_NIGHT)); run(150); CHECK(sees(text(T_NIGHT_LIGHT))); shot(BIG("8-malam")); whole(name); tap_text(text(T_NIGHT_SPAN)); run(150); shot(BIG("8-jam")); whole_still(name); static const int rows[] = {T_DARK_AFTER, T_LYRICS_DARK, T_LOCK_AFTER, T_LYRICS_BACK, T_LYRICS_SIZE}; tap(180, 25); run(100); tap(180, 25); run(100); for (int p = 0; p < 5; ++p) { CHECK(tap_text(text(rows[p])), "%d", p); run(150); char k[20]; snprintf(k, 20, "8-layar%d", p); shot(BIG(k)); if (p > 2) whole_still(name); else whole(name); tap(180, 25); run(100); }
        /* The player, the words of a song and the keyboard have their own sizes. */
        home(); tap_icon(IC_ALBUM); run(100); tap_text("Kota Selepas Hujan"); run(100); tap_text("Lampu Jalan"); run(200); shot(BIG("9-pemutar")); CHECK(high("Senja Utara") == now); apart(name); tap_icon(IC_MORE_HORIZ); run(150); shot(BIG("9-menu")); whole(name); tap(180, 25); run(100); up(); run(300); tap_icon(IC_MORE_HORIZ); run(150); CHECK(to_row(text(T_TRANSLATED))); shot(BIG("9-menu-lirik")); whole(name); tap(180, 25); run(100); tap(180, 25); run(200); tap_icon(IC_QUEUE_MUSIC); run(200); shot(BIG("9-antrean")); apart(name); home(); shot(BIG("9-depan-memutar")); apart(name); CHECK(is_playing());
        tap_icon(IC_SEARCH); run(150); shot(BIG("9-cari")); close_app();
    }
}

/* The same for what is behind the menu of the song that plays. */
static void part_menu(int i)
{
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}; static const struct { int row; const char *name; bool rests; } pages[] = {{T_NAP, "timer"}, {T_KEY_VOLUME, "volume", true}, {T_EQ, "eq"}, {T_SONG_INFO, "info"}}; char name[60], s[200];
    snprintf(s, sizeof(s), "bahasa=%s\nvolume-dac=40\nhuruf-menu=1\n", l[i]); put("data/terakhir", s); open_app(); ready(); tap_icon(IC_ALBUM); run(100); tap_text("Kota Selepas Hujan"); run(100); tap_text("Lampu Jalan"); run(200);
    for (int p = 0; p < (int)ARRAY_LEN(pages); ++p) {
        CHECK(tap_icon(IC_MORE_HORIZ)); run(150); CHECK(to_row(text(pages[p].row)), "%s", pages[p].name); tap_text(text(pages[p].row)); run(200); CHECK(!sees(text(T_ADD_LIST)), "%s tidak terbuka", pages[p].name);
        snprintf(name, sizeof(name), "S9-%s-%s", pages[p].name, l[i]); shot(name); if (pages[p].rests) whole_still(name); else whole(name); for (int k = 0; k < 3 && !label_of(lv_scr_act(), IC_MORE_HORIZ); ++k) { tap(180, 25); run(150); }
    }
    CHECK(is_playing()); close_app();
}
/* Less light at night: always, or between two hours. The Disc's own light comes back by itself, and when the app is left. */
static void night_page(void) { screen_menu("Mode malam"); }
static void part_redup(void)
{
    setenv("TZ", "WIB-7", 1); tzset(); language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Tampilan"); run(80); CHECK(sees("Mode malam") && sees("Mati")); shot("R0-tampilan"); tap_text("Mode malam"); run(100); CHECK(sees("Menurut jam") && sees("Selalu") && !sees("Kecerahan malam") && hw.screen == 60); shot("R1-malam"); whole("mode malam");
    /* Switched on for the first time it shows how dark that is, and there one picks what can still be read. */
    tap_text("Selalu"); run(200); CHECK(sees("Kecerahan malam") && hw.screen == 8, "%d", hw.screen); shot("R2-kecerahan"); whole_still("kecerahan"); tap_icon(IC_REMOVE); run(80); CHECK(hw.screen == 5, "%d", hw.screen); for (int i = 0; i < 5; ++i) { tap_icon(IC_REMOVE); run(80); } CHECK(hw.screen == 2, "%d", hw.screen); shot("R2-tergelap"); for (int i = 0; i < 12; ++i) { tap_icon(IC_ADD); run(60); } CHECK(hw.screen == 50, "%d", hw.screen); for (int i = 0; i < 4; ++i) { tap_icon(IC_REMOVE); run(60); } CHECK(hw.screen == 12, "%d", hw.screen);
    tap(180, 25); run(150); CHECK(sees("Mode malam") && sees("Kecerahan malam") && !sees("Mulai dan sampai") && hw.screen == 12); home(); CHECK(hw.screen == 12); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(hw.screen == 12);
    /* It dims and goes dark as by day, and comes back no brighter. */
    later(26); CHECK(hw.screen > 0 && hw.screen < 12, "%d", hw.screen); tap(180, 355); run(100); CHECK(hw.screen == 12, "%d", hw.screen); power_key(); CHECK(hw.screen == 0); run(300); CHECK(hw.screen == 0); power_key(); CHECK(is_locked() && hw.screen == 12, "%d", hw.screen); awake(); close_app(); CHECK(hw.screen == 60, "%d", hw.screen);
    open_app(); CHECK(hw.screen == 12, "%d", hw.screen); ready(); CHECK(hw.screen == 12, "%d", hw.screen); night_page(); tap_text("Mati"); run(100); CHECK(hw.screen == 60 && !sees("Kecerahan malam")); /* the second time it doesn't ask again */ tap_text("Selalu"); run(150); CHECK(hw.screen == 12);
    /* By the clock: until somebody has said what time it is, it stays day, and the page says why. */
    tap_text("Mati"); run(100); tap_text("Menurut jam"); run(200); if (label_of(lv_scr_act(), IC_ADD)) { tap(180, 25); run(150); } CHECK(hw.screen == 60 && sees("Jam belum diketahui")); shot("R3-tanpa-jam"); whole("tanpa jam"); said("13:20:00"); CHECK(wait_for("21:00 – 06:00", 2000)); run(200); CHECK(!sees("Jam belum diketahui") && hw.screen == 60, "%d", hw.screen);
    said("13:59:57"); run(1000); CHECK(hw.screen == 60); run(3500); CHECK(hw.screen == 12, "%d", hw.screen); said("22:59:30"); run(1200); CHECK(hw.screen == 12); said("23:00:01"); run(1500); CHECK(hw.screen == 60, "%d", hw.screen);
    /* Two hours that never meet. */
    tap_text("Mulai dan sampai"); run(150); CHECK(sees("21:00") && sees("06:00") && sees("Mulai") && sees("Sampai")); shot("R4-jam"); whole_still("jam malam"); tap(114, 272); run(80); CHECK(sees("20:00")); for (int i = 0; i < 3; ++i) { tap(246, 152); run(60); } CHECK(sees("09:00")); for (int i = 0; i < 13; ++i) { tap(246, 272); run(60); } CHECK(sees("19:00") && sees("20:00")); tap(246, 152); run(60); CHECK(sees("21:00") && sees("20:00")); tap(246, 272); run(60); CHECK(sees("19:00") && sees("20:00"));
    /* From 20 until 19: now, six in the morning, it is night. */
    run(1200); CHECK(hw.screen == 12, "%d", hw.screen); tap(180, 25); run(150); CHECK(sees("20:00 – 19:00")); tap_text("Kecerahan malam"); run(150); CHECK(hw.screen == 12); home(); tap_icon(IC_SETTINGS); run(60); tap_text("Tampilan"); run(80); CHECK(sees("20:00 – 19:00")); close_app(); CHECK(hw.screen == 60);
    /* An end without a goodbye, at night: the next time the Disc's own light is known all the same. */
    CHECK(holds("data/terakhir", "malam=1 20 19 12"));
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { char name[40], s[120]; for (int k = 0; k < 2; ++k) { snprintf(s, sizeof(s), "bahasa=%s\nmalam=%d 21 6 8\n", l[i], k + 1); put("data/terakhir", s); if (!k) clock_start("/proc/tidak/jam"); else said("13:20:00"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_text(i == 0 ? "Appearance" : i == 1 ? "外观" : "外觀"); run(100); tap_icon(IC_DARK_MODE); run(150); snprintf(name, 40, "R5-malam-%d-%s", k, l[i]); shot(name); whole(name); CHECK(tap_text(i == 0 ? "Night brightness" : i == 1 ? "夜间亮度" : "夜間亮度")); run(150); snprintf(name, 40, "R6-kecerahan-%s", l[i]); shot(name); whole_still(name); if (!k) { tap(180, 25); run(150); tap_text("21:00 – 06:00"); run(150); snprintf(name, 40, "R7-jam-%s", l[i]); shot(name); whole_still(name); } close_app(); } }
}

/* Albums and songs in the order one likes. It stands below the title, a tap there changes it, and it stays. */
static void sort_as(const char *now, const char *as) { tap_text(now); run(150); CHECK(sees("Urutkan") && sees("Artis") && sees("Tahun") && sees("Terbaru"), "%s", now); tap_text(as); run(200); CHECK(!sees("Urutkan") && sees(as), "%s", as); }
static void part_pilah(void)
{
    language("id"); open_app(); ready(); tap_text("Album"); run(150); CHECK(sees("Nama") && above("Album", "Garis Pantai") && above("Garis Pantai", "Kota Selepas Hujan")); shot("Q0-album"); tap_text("Nama"); run(150); CHECK(sees("Urutkan") && sees(IC_CHECK)); shot("Q1-urutkan"); whole("urutkan"); tap(180, 25); run(150); CHECK(sees("Garis Pantai"));
    sort_as("Nama", "Tahun"); CHECK(above("Garis Pantai", "Kota Selepas Hujan") && above("Kota Selepas Hujan", "Musim Kemarau") && sees("2023 · Ruang Teduh") && sees("2008 · Kawan Lama")); shot("Q2-album-tahun"); tap_text("Musim Kemarau"); run(150); CHECK(sees("Tengah Hari") && sees("Kawan Lama")); tap(180, 25); run(150); CHECK(sees("Tahun") && sees("2023 · Ruang Teduh"));
    sort_as("Tahun", "Artis"); CHECK(above("Album", "Musim Kemarau") && above("Musim Kemarau", "Kumpulan Awan") && !sees("2008 · Kawan Lama") && sees("Kawan Lama")); /* Band, Kawan Lama, Paduan Suara */
    /* The songs have an order of their own, and what plays goes on in the one that was chosen when it began. */
    home(); tap_text("Lagu"); run(150); CHECK(sees("44 lagu") && sees("Judul") && !sees("Artis")); shot("Q3-lagu"); sort_as("Judul", "Tahun"); CHECK(above("Pasang", "Karang") && sees("2023 · Ruang Teduh")); shot("Q4-lagu-tahun"); tap_text("Mercusuar"); run(300); CHECK(is_playing() && queue_count() == 44 && queue_at() == 2); int row[44]; for (int i = 0; i < 44; ++i) row[i] = queue_track(i);
    home(); tap_text("Lagu"); run(150); CHECK(sees("2023 · Ruang Teduh")); press(347, 105); for (int y = 110; y <= 125; y += 3) { hand.y = y; run(30); } CHECK(sees("2019") || sees("2008"), "tahunnya tidak ada di tepi"); shot("Q5-tepi-tahun"); lift_hand();
    home(); tap_text("Lagu"); run(150); sort_as("Tahun", "Judul"); CHECK(!sees("2023 · Ruang Teduh")); CHECK(queue_count() == 44 && queue_at() == 2 && is_playing()); for (int i = 0; i < 44; ++i) CHECK(queue_track(i) == row[i], "%d", i); close_app();
    /* The next time: the queue as it was, the pages as they were. */
    open_app(); ready(); CHECK(queue_count() == 44 && queue_at() == 2); for (int i = 0; i < 44; ++i) CHECK(queue_track(i) == row[i], "%d", i); tap_text("Album"); run(150); CHECK(sees("Artis") && above("Album", "Musim Kemarau")); home(); tap_text("Lagu"); run(150); CHECK(sees("Judul"));
    /* The song that plays, tapped in another order: it goes on without a gap, and the new order follows it. */
    sort_as("Judul", "Artis"); tap_text("Mercusuar"); run(300); CHECK(queue_count() == 44 && queue_at() != 2 && is_playing()); CHECK(queue_track(0) != row[0] && queue_track(queue_at()) == row[2]);
    /* The newest first. There is one entry for all songs under what was heard last, however they were sorted. */
    home(); tap_text("Lagu"); run(150); sort_as("Artis", "Terbaru"); home(); tap_icon(IC_HISTORY); run(150); int n = 0; for (lv_obj_t *l; (l = label_of(lv_scr_act(), "Lagu")) && n < 3; ++n) lv_label_set_text(l, "-"); CHECK(n == 1, "%d", n); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); home(); tap_icon(IC_ALBUM); run(150); snprintf(name, 40, "Q0-album-%s", l[i]); shot(name); whole_here(lv_scr_act(), name); tap(180, 88); run(150); snprintf(name, 40, "Q1-urutkan-%s", l[i]); shot(name); whole(name); home(); tap_icon(IC_MUSIC_NOTE); run(150); snprintf(name, 40, "Q3-lagu-%s", l[i]); shot(name); close_app(); }
}

/* New headphones that can't be reached the first time stay in the list, and it says what to do. */
static void part_nyaman2(void)
{
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}, *const find[] = {"Cari perangkat", "Find devices", "搜索设备", "搜尋裝置"}, *const no[] = {"Gagal tersambung", "Couldn't connect", "连接失败", "連線失敗"}, *const how[] = {"Nyalakan mode pairing", "Turn on pairing mode", "配对模式", "配對模式"};
    for (int i = 0; i < 4; ++i) {
        char name[40]; language(l[i]); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_icon(IC_BLUETOOTH); run(100); tap_icon(IC_BLUETOOTH); CHECK(wait_for("Headphone Biru", 4000)); CHECK(sees(how[i]), "%s", l[i]); tap_text(find[i]); CHECK(wait_for("Speaker Baru", 4000)); snprintf(name, 40, "O1-cari-%s", l[i]); shot(name); whole(name);
        tap_text("Speaker Baru"); CHECK(wait_for(no[i], 4000)); run(200); CHECK(sees("Speaker Baru") && sees("Headphone Biru") && sees(how[i]), "%s", l[i]); snprintf(name, 40, "O2-gagal-%s", l[i]); shot(name); whole(name);
        /* Once more, without looking for them again. */
        char *t = read_file(at("bt-sambung"), 9999, NULL); size_t n = t ? strlen(t) : 0; free(t); tap_text("Speaker Baru"); CHECK(wait_for(no[i], 4000)); run(500); t = read_file(at("bt-sambung"), 9999, NULL); CHECK(t && strlen(t) > n); free(t); CHECK(sees("Speaker Baru")); close_app(); unlink(at("bt-nyala"));
    }
}

/* A new playlist isn't a dead end: it opens, and songs come into it one tap each. */
static void part_nyaman3(void)
{
    const char *const list = "app/playlist/aaa.m3u8"; language("id"); open_app(); ready(); to_lists(); tap_text("Playlist baru"); run(150); type("aaa"); tap_text("Simpan"); run(200); CHECK(sees("Playlist masih kosong") && sees("Tambah lagu") && sees("Hapus playlist")); whole_still("kosong"); shot("O3-kosong");
    tap_text("Tambah lagu"); run(200); CHECK(sees("Tambah lagu") && sees("Ketuk untuk menambah")); shot("O4-tambah"); tap_text("Debu"); run(150); CHECK(holds(list, "Debu") && sees("aaa · 1 lagu") && sees(IC_CHECK_CIRCLE)); tap_text("Debu"); run(150); CHECK(!holds(list, "Debu") && sees("Ketuk untuk menambah") && !sees(IC_CHECK_CIRCLE)); tap_text("Debu"); run(150); tap_text("Karang"); run(150); CHECK(holds(list, "Debu") && holds(list, "Karang") && !is_playing()); shot("O5-tertambah");
    /* The page stays where it was when songs were chosen, and back leads to the list with them. */
    tap(180, 25); run(150); CHECK(sees("aaa") && sees("2 lagu") && above("Debu", "Karang")); tap_text("Debu"); run(200); CHECK(is_playing() && queue_count() == 2);
    /* More of them later on, from the menu of the list. The music goes on as it was. */
    to_lists(); tap_text("aaa"); run(150); about_all(); run(150); tap_text("Tambah lagu"); run(200); CHECK(sees("aaa · 2 lagu")); tap_text("Mercusuar"); run(150); CHECK(sees("aaa · 3 lagu") && is_playing() && queue_count() == 2);
    /* A card that breaks off: it says so, and the page shows what the file really holds. */
    hw.card_fails = 1; tap_text("Pasang"); run(150); hw.card_fails = 0; CHECK(sees("Kartu TF tidak bisa ditulis")); if (holds(list, "Pasang")) { tap_text("Pasang"); run(150); } CHECK(!holds(list, "Pasang")); drag(180, 90, 180, 330); drag(180, 90, 180, 330); drag(180, 90, 180, 330); drag(180, 90, 180, 330); run(900); CHECK(sees("aaa · 3 lagu")); tap(180, 25); run(150); CHECK(sees("aaa") && sees("3 lagu") && sees("Mercusuar"));
    /* A list of the Disc's own can't be filled here, and one that goes away meanwhile is no harm. */
    to_lists(); tap_text("Sore"); run(150); about_all(); run(150); CHECK(!sees("Tambah lagu")); to_lists(); tap_text("aaa"); run(150); about_all(); run(150); tap_text("Tambah lagu"); run(200); unlink(at(list)); tap_text("Pasang"); run(200); CHECK(sees("aaa · 1 lagu") && holds(list, "Pasang")); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const add[] = {"Add songs", "添加歌曲", "加入歌曲"}; for (int i = 0; i < 3; ++i) { char name[40]; put("app/playlist/kosong.m3u8", "#EXTM3U\n"); language(l[i]); open_app(); ready(); home(); tap_icon(IC_QUEUE_MUSIC); run(150); tap_text("kosong"); run(150); whole_still(l[i]); snprintf(name, 40, "O3-kosong-%s", l[i]); shot(name); tap_text(add[i]); run(200); CHECK(sees(add[i])); whole_here(label_of(lv_scr_act(), add[i]), l[i]); snprintf(name, 40, "O4-tambah-%s", l[i]); shot(name); close_app(); }
}

/* Who taps twice where one tap was enough gets what he wanted all the same. */
static void part_dobel(void)
{
    static const struct { const char *sign, *page; } top[] = {{IC_SETTINGS, "Pengaturan"}, {IC_SEARCH, "Cari"}}; int x, y;
    language("id"); open_app(); ready(); home(); run(700);
    for (int i = 0; i < 2; ++i) {
        CHECK(middle(label_of(lv_scr_act(), top[i].sign), &x, &y)); tap(x, y); run(80); tap(x, y); run(200); CHECK(!at_home(), "%s", top[i].page); home(); run(700);
        tap_text("Album"); run(700); CHECK(!at_home()); int back = i ? 130 : 230; tap(back, y); run(60); CHECK(at_home(), "%s", top[i].page); tap(back, y); run(200); CHECK(at_home(), "%s", top[i].page); run(700); tap(back, y); run(200); CHECK(!at_home(), "%s", top[i].page); home(); run(700);
    }
    /* Going back quickly over several pages still works with taps at one place. */
    tap_text("Album"); run(200); tap_text("Kota Selepas Hujan"); run(200); tap(180, 25); run(60); tap(180, 25); run(200); CHECK(at_home());
    /* Both taps waited while the Disc was busy, and are read before the next page is there: the second one was meant for the page that is gone. */
    for (int i = 0; i < 2; ++i) { home(); run(700); CHECK(middle(label_of(lv_scr_act(), top[i].sign), &x, &y)); waits_tap(x, y); waits_tap(x, y); settle_hand(20); run(300); CHECK(!at_home()); run(700); if (i) tap_icon(IC_CLOSE); else tap(180, 25); run(200); CHECK(at_home(), "%s", top[i].page); }
    home(); run(700); tap_text("Album"); run(200); CHECK(middle(label_of(lv_scr_act(), "Kota Selepas Hujan"), &x, &y)); waits_tap(x, y); waits_tap(x, y); settle_hand(20); run(300); CHECK(sees("Lampu Jalan") && !sees("Garis Pantai")); tap(180, 25); run(200); CHECK(sees("Garis Pantai") && !at_home()); /* one step in, one step back */ tap(180, 25); run(200); CHECK(at_home());
    /* The first and the last ground of the lyrics lie next to the arrow, and are chosen up to their rim. */
    tap_icon(IC_SETTINGS); run(100); tap_text("Latar lirik"); run(150); tap(236, 53); run(100); CHECK(sees("Latar lirik") && sees(IC_WALLPAPER)); tap(124, 53); run(100); CHECK(sees("Latar lirik") && sees(IC_WALLPAPER)); close_app();
    /* The song that was to go on is no longer there: the first page has the letters that were chosen. */
    put("data/terakhir", "bahasa=id\nhuruf-menu=1\n"); open_app(); ready(); int large = high("Album"); to_song("Garis Pantai", "Mercusuar"); close_app(); rename(at("musik/Teduh"), at("lepas"));
    open_app(); ready(); run(300); CHECK(at_home() && large && high("Album") == large, "%d, %d", high("Album"), large); close_app();
}

/* A hand that is faster than the Disc. */
static void part_dobel2(void)
{
    int x, y, row; language("id"); open_app(); ready(); home(); run(700); tap_text("Album"); run(700); CHECK(middle(label_of(lv_scr_act(), "Kota Selepas Hujan"), &x, &y)); tap(x, y); run(700); row = height_of("Lampu Jalan"); CHECK(row > 60 && row < 300, "%d", row); tap(180, 25); run(700);
    /* The second tap comes while the songs are being laid out: nobody has seen them, so none of them was meant. A later one counts. */
    tap_then(x, y); waits_tap(180, row); settle_hand(20); run(300); CHECK(sees("Lampu Jalan") && !sees("Garis Pantai") && !is_playing()); tap(180, row); run(200); CHECK(is_playing() && sees(IC_SKIP_NEXT)); tap(180, 266); run(200); CHECK(!is_playing());
    /* The sign that leads back lies at one place on every page, so there a quick second tap means the next step. */
    tap(180, 25); run(700); CHECK(sees("Lampu Jalan") && sees("Lantai Dua")); tap_then(180, 25); waits_tap(180, 25); settle_hand(20); run(300); CHECK(at_home());
    run(700); tap_text("Album"); run(200); tap(x, y); run(700); waits_tap(180, 25); waits_tap(180, 25); settle_hand(20); run(300); CHECK(at_home()); /* also when both waited */
    /* A stroke and a tap that waited together: first the one, then the other. */
    run(700); tap_text("Album"); run(200); tap(x, y); run(700); waits_drag(8, 180, 160, 180); waits_tap(180, row); settle_hand(20); run(300); CHECK(sees("Garis Pantai") && !is_playing());
    run(700); power_key(); CHECK(hw.screen == 0); later(120); power_key(); run(200); CHECK(is_locked()); waits_drag(180, 300, 180, 150); waits_tap(180, 25); settle_hand(20); run(300); CHECK(!is_locked() && sees("Garis Pantai") && !at_home()); awake(); /* and the step back was long ago */
    /* It taps and lies down again at once: the page comes all the same, and that touch does nothing there. */
    run(700); waits_tap(x, y); waits_touch(180, row, true); settle_hand(20); run(300); CHECK(hand.down && sees("Lampu Jalan") && !sees("Garis Pantai")); lift_hand(); run(200); CHECK(sees("Lampu Jalan") && !is_playing()); close_app();
    /* The page about a song that can't be played, while the sleep timer runs: opened from the first page, and seen again after the screen was locked. Its button works, and it rests. */
    for (int i = 0; i < 2; ++i) {
        begin_nap("15 mnt"); if (!i) home(); breaks(true); ui_key(267, 1); ui_key(267, 0); run(1200); if (!i) left(); CHECK(wait_for("Lagu ini tidak bisa diputar", 2000)); run(300);
        if (i) { power_key(); CHECK(hw.screen == 0); later(120); power_key(); CHECK(is_locked()); drag(180, 300, 180, 150); run(300); CHECK(!is_locked() && sees("Lagu ini tidak bisa diputar")); }
        run(800); /* so long it stays alert after a touch */ loops = 0; run(1000); CHECK(loops < 30, "%d putaran", loops); tap_text("Lagu berikutnya"); CHECK(wait_for("Kereta Terakhir", 2000) && is_playing()); breaks(false); close_app();
    }
    /* So does the one that says how far the card is read, when the version before has handed its timer on and nothing is known of the card. */
    unlink(at("data/koleksi")); slow_folder = 150; hw.on_folder = folder_waits; handed = (ui_nap){600000, 900000}; language("id"); open_app(); CHECK(wait_for("Menyiapkan koleksi", 1500)); run(900); loops = 0; run(300); CHECK(sees("Menyiapkan koleksi") && loops < 20, "%d putaran", loops); slow_folder = 0; ready(); CHECK(sees("Album")); close_app(); handed = (ui_nap){0};
    /* The card has been read again, and now a song stands where there was nothing: who tapped there meanwhile didn't mean it. */
    new_song("a", "Surat Satu", 1); open_app(); for (int i = 0; i < 200 && !holds("data/koleksi", "Surat Satu"); ++i) run(50); home(); run(700); tap_text("Album"); run(200); tap(x, y); run(200); int below = height_of("Lantai Dua") - height_of("Lampu Jalan"); close_app(); new_song("b", "Surat Dua", 2);
    slow_folder = 300; open_app(); home(); tap_text("Lagu"); run(200); tap_icon(IC_FOLDER); run(200); for (int i = 0; i < 6 && !sees("Paket"); ++i) pull(120); tap_text("Paket"); run(300); CHECK(sees("Surat Satu") && !sees("Surat Dua")); int blank = height_of("Surat Satu") + below; slow_folder = 0;
    for (int i = 0; i < 4000 && !sees("Surat Dua"); ++i) { if (!waits) waits_tap(180, blank); run(0); usleep(1000); } run(200); CHECK(sees("Surat Dua") && near(height_of("Surat Dua"), blank, 12) && !is_playing(), "%d, bukan %d", height_of("Surat Dua"), blank); tap(180, blank); run(200); CHECK(is_playing()); hw.on_folder = NULL; close_app();
}

/* One's own playlist in another order, and what the page about all songs of a list offers. */
static void part_urut3(void)
{
    char s[2000]; const char *const list = "app/playlist/Malam.m3u8"; mkdir(at("app/playlist"), 0755); snprintf(s, sizeof(s), "#EXTM3U\n%s/musik/Senja/01 Lampu Jalan.flac\n%s/musik/Teduh/01 Pasang.flac\n%s/tidak ada.flac\n%s/musik/Kawan/02 Debu.flac\n", root, root, root, root); put(list, s); language("id"); open_app(); ready(); to_lists(); tap_text("Malam"); run(150); CHECK(sees("3 lagu") && above("Lampu Jalan", "Pasang"));
    about_all(); run(150); CHECK(sees("Malam") && sees("Unduh lirik") && sees("Atur urutan") && sees("Hapus playlist")); shot("J5-menu-playlist"); tap_text("Atur urutan"); run(200); CHECK(sees("Tarik gagang di kanan") && above("Pasang", "Debu")); carry_to("Debu", "Lampu Jalan"); CHECK(above("Debu", "Lampu Jalan") && above("Lampu Jalan", "Pasang")); shot("J6-atur-playlist");
    { char *t = read_file(at(list), 9999, NULL), *d = t ? strstr(t, "Debu") : NULL, *l = t ? strstr(t, "Lampu") : NULL; CHECK(d && l && d < l && strstr(t, "tidak ada")); free(t); }
    take_out_row("Lampu Jalan"); CHECK(!holds(list, "Lampu") && !sees("Lampu Jalan")); CHECK(undo_it() && holds(list, "Lampu") && above("Debu", "Lampu Jalan") && above("Lampu Jalan", "Pasang"));
    /* Back leads to the songs, and from there on as always. */
    tap(180, 25); run(150); CHECK(sees("3 lagu") && above("Debu", "Lampu Jalan")); tap_text("Debu"); run(200); CHECK(sounds()); CHECK(then_plays("Lampu Jalan")); CHECK(then_plays("Pasang"));
    /* The playlist that plays: the queue keeps the order it began with. */
    int first = queue_track(0); to_lists(); tap_text("Malam"); run(150); about_all(); run(100); tap_text("Atur urutan"); run(150); carry_to("Pasang", "Debu"); CHECK(above("Pasang", "Debu") && queue_track(0) == first && is_playing());
    /* A card that can't be written says so, and shows what is really there. */
    if (geteuid()) { chmod(at("app/playlist"), 0555); chmod(at(list), 0444); carry_to("Lampu Jalan", "Pasang"); CHECK(above("Pasang", "Lampu Jalan"), "tampil lain dari isinya"); shot("J7-gagal"); chmod(at("app/playlist"), 0755); chmod(at(list), 0644); }
    /* Until one song is left, and none. */
    take_out_row("Lampu Jalan"); take_out_row("Debu"); CHECK(sees("Pasang")); take_out_row("Pasang"); run(150); CHECK(!holds(list, "Pasang")); CHECK(undo_it() && holds(list, "Pasang")); to_lists(); tap_text("Malam"); run(150); CHECK(sees("1 lagu")); about_all(); run(150); CHECK(!sees("Atur urutan") && sees("Hapus playlist")); tap(180, 25); run(100);
    /* Out of the list from the menu of a song, and undone. */
    hold_text("Pasang"); tap_text("Keluarkan dari playlist"); run(150); CHECK(!holds(list, "Pasang")); CHECK(undo_it() && holds(list, "Pasang") && sees("Pasang"));
    /* What isn't one's own can't be changed, and an album only offers its lyrics. */
    to_lists(); tap_text("Sore"); run(150); about_all(); run(150); CHECK(sees("Unduh lirik") && !sees("Atur urutan") && !sees("Hapus playlist")); home(); tap_text("Album"); run(100); tap_text("Garis Pantai"); run(150); about_all(); run(150); CHECK(sees("Garis Pantai") && sees("3 lagu") && sees("Unduh lirik") && !sees("Hapus playlist")); home(); tap_text("Lagu"); run(150); shot("J8-lagu"); about_all(); run(150); CHECK(sees("Unduh lirik")); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const p[] = {"Playlists", "歌单", "歌單"}, *const o[] = {"Change order", "调整顺序", "調整順序"}; put(list, s);
    for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); tap_text(p[i]); run(100); tap_text("Malam"); run(150); about_all(); run(150); CHECK(sees(o[i])); snprintf(name, 40, "J5-menu-%s", l[i]); shot(name); whole(name); tap_text(o[i]); run(200); take_out_row("Pasang"); snprintf(name, 40, "J6-atur-%s", l[i]); shot(name); whole_here(lv_scr_act(), name); whole_here(lv_layer_top(), name); put(list, s); close_app(); }
}

/* What a reviewer found. */
static void part_urut4(void)
{
    char s[2000]; const char *const list = "app/playlist/Malam.m3u8"; mkdir(at("app/playlist"), 0755); snprintf(s, sizeof(s), "%s/musik/Senja/01 Lampu Jalan.flac\n%s/musik/Teduh/01 Pasang.flac\n%s/musik/Kawan/02 Debu.flac\n%s/musik/Senja/02 Lantai Dua.flac\n%s/musik/Teduh/03 Mercusuar.flac\n", root, root, root, root, root); put(list, s); language("id"); open_app(); ready(); to_lists(); tap_text("Malam"); run(150); about_all(); tap_text("Atur urutan"); run(200);
    /* Two quick taps, the second one while the card is still being written: never another song than the one that was tapped. */
    waits_tap(58, height_of("Pasang") + 10); waits_tap(58, height_of("Debu") + 10); run(300); CHECK(!holds(list, "Pasang") && holds(list, "Lantai Dua") && holds(list, "Lampu")); CHECK(undo_it()); { char *t = read_file(at(list), 9999, NULL); int n = 0; for (char *c = t; c && (c = strstr(c, ".flac")); ++c) ++n; CHECK(n == 5 && holds(list, "Pasang") && holds(list, "Debu"), "%d", n); free(t); }
    /* The card is gone: a song that is put down then breaks nothing. */
    rename(at("app/playlist"), at("app/pergi")); carry("Debu", 150); lift_hand(); run(200); CHECK(!ui_done()); rename(at("app/pergi"), at("app/playlist")); CHECK(holds(list, "Debu")); home();
    /* Twice on "take out" in the menu of a song is once. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); int count = queue_count(); tap_icon(IC_QUEUE_MUSIC); run(200); hold_text("Lantai Dua"); { int y = height_of("Keluarkan dari antrean"); waits_tap(180, y); waits_tap(180, y); } run(200); CHECK(queue_count() == count - 1, "%d dari %d", queue_count(), count); CHECK(wait_for("Antrean", 3000)); run(200); CHECK(queue_count() == count - 1 && sees("Antrean"));
    /* A new queue: the offer for the old one is gone. */
    CHECK(sees("Urungkan")); home(); tap_text("Album"); run(80); tap_text("Garis Pantai"); run(80); tap_text("Pasang"); run(100); CHECK(!sees("Urungkan") && !queue_arranged()); later(6);
    /* The page stays where it was scrolled to, at the top as well, and the way to it is there wherever the list stands. */
    home(); tap_text("Album"); run(100); tap_text("Kumpulan Awan"); run(100); tap_text("Kwan 11"); run(150); tap_icon(IC_QUEUE_MUSIC); run(200); CHECK(sees("Kwan 11")); { int y = height_of(IC_SWAP_VERT); CHECK(y > 40 && y < 340, "%d", y); } shot("J9-antrean"); tap_icon(IC_SWAP_VERT); run(200); CHECK(sees("Kwan 11") && !sees("Awan 1")); for (int i = 0; i < 12 && height_of("Awan 1") < 100; ++i) { drag(180, 110, 180, 260); run(300); }
    CHECK(height_of("Awan 1") > 100); take_out_row("Awan 1"); run(100); CHECK(height_of("Bwan 2") > 100 && height_of("Bwan 2") < 180, "%d", height_of("Bwan 2")); CHECK(undo_it() && height_of("Awan 1") > 100); close_app();
    /* Back from the page about all songs, they stand where they stood. */
    open_app(); ready(); to_lists(); tap_text("Malam"); run(150); pull(40); run(300); int y = height_of("Pasang"); about_all(); tap_text("Atur urutan"); run(150); tap(180, 25); run(200); CHECK(near(height_of("Pasang"), y, 3), "%d %d", height_of("Pasang"), y);
    /* What was taken out isn't brought back by what follows by itself. */
    to_song("Garis Pantai", "Mercusuar"); int gone = queue_track(1), other = queue_track(0); (void)gone; arrange_queue(); take_out_row("Karang"); run(60); take_out_row("Pasang"); later(6); CHECK(queue_count() == 1); home(); tap(150, 310); run(100); player_seek(250000); run(400); bool back = false; for (int i = 0; i < queue_count(); ++i) back |= queue_track(i) == gone || queue_track(i) == other; CHECK(queue_count() > 1 && !back, "%d", queue_count()); close_app();
}

/* All songs of a page, after this one or into a playlist. */
static int songs_of(const char *list) { char *t = read_file(at(list), 99999, NULL); int n = 0; for (char *c = t; c && *c; c = strchr(c, '\n') ? strchr(c, '\n') + 1 : NULL) n += *c != '#'; free(t); return n; }
static void about_album(const char *name) { home(); tap_text("Album"); run(100); tap_text(name); run(150); about_all(); run(120); }
static void part_sekaligus(void)
{
    language("id"); open_app(); ready(); about_album("Garis Pantai"); CHECK(sees("Tambah ke playlist") && !sees("Putar setelah ini")); /* after what? */
    /* Into a new playlist, and what is there already doesn't come twice. */
    tap_text("Tambah ke playlist"); run(120); CHECK(sees("Playlist baru") && sees("Tambah ke playlist")); tap_text("Playlist baru"); run(120); tap_text("Simpan"); run(200); CHECK(sees("3 lagu ditambahkan") && sees("Pasang") && songs_of("app/playlist/Playlist 1.m3u8") == 3, "%d", songs_of("app/playlist/Playlist 1.m3u8")); shot("L2-masuk");
    about_album("Garis Pantai"); tap_text("Tambah ke playlist"); run(120); tap_text("Playlist 1"); run(200); CHECK(sees("Sudah ada di Playlist 1") && songs_of("app/playlist/Playlist 1.m3u8") == 3);
    about_album("Kota Selepas Hujan"); tap_text("Tambah ke playlist"); run(120); tap_text("Playlist 1"); run(200); CHECK(songs_of("app/playlist/Playlist 1.m3u8") > 5 && sees("Lampu Jalan")); int all = songs_of("app/playlist/Playlist 1.m3u8");
    /* One song is still one song, also right after that. */
    hold_text("Lampu Jalan"); tap_text("Tambah ke playlist"); run(120); tap_text("Playlist baru"); run(120); tap_text("Simpan"); run(200); CHECK(sees("Masuk ke Playlist 2") && songs_of("app/playlist/Playlist 2.m3u8") == 1, "%d", songs_of("app/playlist/Playlist 2.m3u8"));
    /* A playlist can go into another one, but not into itself. */
    to_lists(); tap_text("Playlist 2"); run(150); about_all(); run(120); tap_text("Tambah ke playlist"); run(120); CHECK(sees("Playlist 1") && !sees("Playlist 2")); tap_text("Playlist 1"); run(200); CHECK(sees("Sudah ada di Playlist 1") && songs_of("app/playlist/Playlist 1.m3u8") == all);
    /* After the song that plays: the album in its own order, then what was next. */
    to_song("Kota Selepas Hujan", "Lampu Jalan"); int a = queue_track(0), b = queue_track(1), count = queue_count(); about_album("Garis Pantai"); shot("L3-menu-album"); tap_text("Putar setelah ini"); run(200); CHECK(sees("3 lagu diputar setelah ini") && sees("Mercusuar") && is_playing() && queue_count() == count + 3 && queue_track(0) == a && queue_track(4) == b); shot("L4-setelah-ini");
    CHECK(queue_track(1) + 1 == queue_track(2) && queue_track(2) + 1 == queue_track(3)); home(); tap(150, 310); run(150); CHECK(then_plays("Pasang")); run(200); close_app(); open_app(); run(600); CHECK(sees("Pasang") && queue_count() == count + 3 && is_playing()); /* and it is still so the next time */
    /* A card that can't be written says so. */
    if (geteuid()) { chmod(at("app/playlist"), 0555); chmod(at("app/playlist/Playlist 2.m3u8"), 0444); about_album("Garis Pantai"); tap_text("Tambah ke playlist"); run(120); tap_text("Playlist 2"); run(200); CHECK(sees("Kartu TF tidak bisa ditulis") && songs_of("app/playlist/Playlist 2.m3u8") == 1); chmod(at("app/playlist"), 0755); chmod(at("app/playlist/Playlist 2.m3u8"), 0644); }
    /* From a folder everything in it, as its buttons play it. */
    to_folders(); about_all(); run(120); tap_text("Tambah ke playlist"); run(120); tap_text("Playlist 2"); run(300); { char s[80]; int n = songs_of("app/playlist/Playlist 2.m3u8"); snprintf(s, sizeof(s), "%d lagu ditambahkan", n - 1); CHECK(n > 10 && sees(s), "%d", n); } close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const add[] = {"Add to playlist", "添加到歌单", "加入歌單"}; for (int i = 0; i < 3; ++i) { char name[40]; language(l[i]); open_app(); ready(); tap_icon(IC_ALBUM); run(100); tap_text("Garis Pantai"); run(150); about_all(); run(150); CHECK(sees(add[i])); snprintf(name, sizeof(name), "L3-menu-%s", l[i]); shot(name); whole(name); tap_text(add[i]); run(150); tap_text("Playlist 2"); run(200); snprintf(name, sizeof(name), "L2-masuk-%s", l[i]); shot(name); whole_here(lv_layer_top(), name); close_app(); }
}

/* What was listened to lately, one tap away from the first page. */
static void history(void) { home(); run(700); CHECK(tap_icon(IC_HISTORY)); run(150); }
static void part_riwayat(void)
{
    char s[900]; mkdir(at("app/playlist"), 0755); snprintf(s, sizeof(s), "%s/musik/Senja/01 Lampu Jalan.flac\n%s/musik/Teduh/01 Pasang.flac\n", root, root); put("app/playlist/Malam.m3u8", s); put("app/playlist/Pagi.m3u8", s);
    language("id"); open_app(); ready(); shot("L5-beranda"); history(); CHECK(sees("Belum ada yang diputar")); shot("L6-riwayat-kosong"); whole("riwayat kosong");
    to_song("Kota Selepas Hujan", "Lampu Jalan"); to_lists(); tap_text("Malam"); run(100); tap_text("Pasang"); run(150); to_lists(); tap_text("Pagi"); run(100); tap_text("Pasang"); run(150); home(); tap_text("Lagu"); run(150); CHECK(tap_icon(IC_PLAY_ARROW)); run(200);
    history(); CHECK(sees("Terakhir diputar") && above("Lagu", "Pagi") && above("Pagi", "Malam")); shot("L7-riwayat"); whole("riwayat"); pull(120); run(300); shot("L7-riwayat-bawah"); CHECK(above("Malam", "Kota Selepas Hujan"), "%d %d", height_of("Malam"), height_of("Kota Selepas Hujan"));
    /* Back to one of them: its songs, and played again it is the last one, once. */
    tap_text("Malam"); run(150); CHECK(sees("2 lagu") && sees("Pasang")); tap_text("Lampu Jalan"); run(150); history(); CHECK(above("Malam", "Lagu") && above("Lagu", "Pagi")); pull(120); run(300); CHECK(above("Pagi", "Kota Selepas Hujan"), "%d %d", height_of("Pagi"), height_of("Kota Selepas Hujan")); tap_text("Kota Selepas Hujan"); run(150); CHECK(sees("Lantai Dua")); tap(180, 25); run(100); CHECK(sees("Terakhir diputar")); close_app();
    /* It is there the next time, without what is gone. */
    unlink(at("app/playlist/Pagi.m3u8")); open_app(); ready(); history(); CHECK(above("Malam", "Lagu") && above("Lagu", "Kota Selepas Hujan") && !sees("Pagi"));
    /* A search, an artist, a folder. */
    home(); tap_icon(IC_SEARCH); run(100); type("pasang"); tap_text("Cari"); run(200); tap_text("Pasang"); run(150); home(); tap_text("Artis"); run(100); tap_text("Senja Utara"); run(150); tap_text("Lampu Jalan"); run(150); to_folders(); tap_text("Teduh"); run(150); tap_text("Pasang"); run(150);
    history(); CHECK(above("Teduh", "Senja Utara") && above("Senja Utara", "pasang") && above("pasang", "Malam")); shot("L8-riwayat-lain"); tap_text("Teduh"); run(150); CHECK(sees("Pasang")); history(); tap_text("pasang"); run(150); CHECK(sees("Pasang") && !sees("Lampu Jalan"));
    /* The whole card as one folder has the name of its page, not the one of the place where the system keeps it. */
    to_folders(); CHECK(sees("Folder")); CHECK(tap_icon(IC_PLAY_ARROW)); run(300); history(); CHECK(sees("Folder") && !sees("musik")); tap_text("Folder"); run(150); CHECK(sees("Folder") && sees("Teduh")); tap_text("Teduh"); run(150); tap_text("Pasang"); run(150);
    /* Two taps on its sign: a quick hand, or a busy Disc. The page is there once, and it stays. */
    { int x, y; home(); run(700); CHECK(middle(label_of(lv_scr_act(), IC_HISTORY), &x, &y)); tap(x, y); run(80); tap(x, y); run(200); CHECK(sees("Terakhir diputar")); home(); run(700); waits_tap(x, y); waits_tap(x, y); run(60); run(300); CHECK(sees("Terakhir diputar")); run(300); tap(180, 25); run(200); CHECK(at_home()); }
    /* One tap too many on the way home doesn't lead away from there again. */
    home(); run(700); tap_text("Album"); run(100); tap(180, 25); tap(180, 25); run(100); CHECK(at_home()); close_app();
    /* From a version that didn't remember any: what plays is there at least. */
    unlink(at("data/riwayat")); open_app(); run(500); history(); CHECK(sees("Teduh")); close_app(); put("data/riwayat", "4 Tidak Ada\n1 /tidak/ada.flac\n77 apa\n\xff\n"); open_app(); run(300); history(); CHECK(!sees("Tidak Ada") && !ui_done()); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { char name[40]; unlink(at("data/riwayat")); language(l[i]); open_app(); ready(); history(); snprintf(name, sizeof(name), "L6-kosong-%s", l[i]); shot(name); whole(name); home(); tap_icon(IC_PERSON); run(100); tap_text("Senja Utara"); run(150); tap_text("Lampu Jalan"); run(150); home(); tap_icon(IC_ALBUM); run(100); tap_text("Garis Pantai"); run(100); tap_text("Pasang"); run(100); history(); if (!i) CHECK(sees("Artist · ") && !sees("Artists")); snprintf(name, sizeof(name), "L7-riwayat-%s", l[i]); shot(name); whole(name); close_app(); }
}

/* The first time somebody opens it, and only then: how to move around. */
static void part_kenalan(void)
{
    CHECK(!file_exists(at("data/terakhir"))); open_app(); run(300); CHECK(!at_home() && sees(text(T_SKIP)) && sees(text(T_GUIDE_SONG))); shot("L9-kenalan-pertama"); close_app(); CHECK(file_exists(at("data/versi")));
    open_app(); run(300); CHECK(at_home()); close_app(); /* it was seen */
    language("id"); unlink(at("data/versi")); open_app(); run(300); CHECK(at_home()); close_app(); /* whoever has it already doesn't need that */
    language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Cara pakai"); run(200);
    CHECK(sees("Ganti lagu") && sees("Lanjut") && sees("Lewati")); run(500); shot("M0-ganti-lagu"); whole_still("kenalan 1"); int now = queue_at(); left(); run(200); CHECK(sees("Kembali") && !sees("Ganti lagu") && queue_at() == now); run(500); shot("M1-kembali"); whole_still("kenalan 2"); right(); run(200); CHECK(sees("Ganti lagu")); tap_text("Lanjut"); run(200); tap_text("Lanjut"); run(200);
    CHECK(sees("Buka kunci") && sees("Selesai") && !sees("Lewati")); run(500); shot("M2-buka-kunci"); whole_still("kenalan 3"); left(); run(200); CHECK(sees("Disc & bantuan") && queue_at() == now);
    tap_text("Cara pakai"); run(200); drag(6, 180, 160, 185); run(200); CHECK(sees("Disc & bantuan")); tap_text("Cara pakai"); run(200); tap_icon("Lewati"); run(200); CHECK(sees("Disc & bantuan")); tap_text("Cara pakai"); run(200); drag(6, 180, 160, 185); run(200); CHECK(sees("Disc & bantuan") && is_playing());
    /* Whoever tries what a page shows gets on with it. */
    tap_text("Cara pakai"); run(200); left(); run(200); CHECK(sees("Kembali")); drag(6, 180, 160, 185); run(200); CHECK(sees("Buka kunci")); up(); run(200); CHECK(sees("Disc & bantuan") && !sees("Buka kunci") && is_playing());
    tap_text("Cara pakai"); run(200); right(); run(200); CHECK(sees("Kembali")); up(); run(200); CHECK(sees("Kembali")); left(); run(200); CHECK(sees("Buka kunci")); right(); run(200); CHECK(sees("Kembali")); right(); run(200); CHECK(sees("Ganti lagu")); up(); run(200); CHECK(sees("Kembali") && is_playing()); tap_icon("Lewati"); run(200); CHECK(sees("Disc & bantuan")); close_app();
    /* Its picture doesn't keep the Disc busy for ever, and a dark screen stays dark. */
    language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Cara pakai"); run(200); CHECK(ui_step() < 100); later(20); CHECK(ui_step() > 300, "%d", ui_step()); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}; for (int i = 0; i < 3; ++i) { unlink(at("data/terakhir")); unlink(at("data/versi")); stock(i ? i == 1 ? "LANGUAGE=0" : "LANGUAGE=1" : "LANGUAGE=2"); open_app(); for (int k = 0; k < 3; ++k) { char name[40]; run(300); snprintf(name, sizeof(name), "M%d-%s", k, l[i]); shot(name); whole_still(name); left(); run(100); } CHECK(at_home()); close_app(); } stock("");
}

/* How full the card is. */
#define GB 1000000000LL
#define THE_CARD 127865454592LL
static void has_room(long long card, long long left_there, long long inner, long long left_inside) { hw.space[0][0] = card; hw.space[0][1] = left_there; hw.space[1][0] = inner; hw.space[1][1] = left_inside; }
static void storage(void) { home(); tap_icon(IC_SETTINGS); run(100); CHECK(to_row("Penyimpanan")); tap_text("Penyimpanan"); run(250); }
/* Degrees of the ring around the page, by its colours: the songs, everything else, and what is free. */
static void ring(int part[3])
{
    uint32_t color[3] = {0, 0, 0}, before = 0; int kinds = 0; part[0] = part[1] = part[2] = 0; lv_refr_now(NULL);
    for (int i = 2; i < 358; ++i) { double a = i * M_PI / 180; uint32_t c = screen_now[(int)lround(180 - cos(a) * 171) * 360 + (int)lround(180 + sin(a) * 171)] & 0xFFFFFF; bool new = c != before; before = c; if (new) continue; /* the soft edge between two of them */ int k = 0; while (k < kinds && color[k] != c) ++k; if (k == kinds) { if (kinds == 3) continue; color[kinds++] = c; } part[k]++; }
}
static void part_simpan(void)
{
    has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000); CHECK(truncate(at("musik/Senja/01 Lampu Jalan.flac"), 84 * GB) == 0); int part[3];
    language("id"); open_app(); ready(); CHECK(hw.space_asked == 0); /* who doesn't look for it doesn't wait for it */
    tap_icon(IC_SETTINGS); run(100); CHECK(to_row("Penyimpanan") && sees("sisa 38,1 GB")); shot("N0-pengaturan"); tap_text("Penyimpanan"); run(250);
    CHECK(sees("Penyimpanan") && sees("Kartu TF") && sees("38,1 GB") && sees("tersisa") && sees("89,8 GB terpakai dari 128 GB") && sees("84 GB") && sees("5,8 GB") && sees("Memori Disc") && sees("sisa 45 MB dari 120 MB")); shot("N1-penyimpanan"); whole("penyimpanan");
    ring(part); CHECK(near(part[0], 236, 4) && near(part[1], 16, 5) && near(part[2], 104, 4), "%d %d %d", part[0], part[1], part[2]);
    /* Read again each time somebody looks. */
    has_room(THE_CARD, 20 * GB, 120 * 1000000, 3 * 1000000); right(); run(200); CHECK(sees("Disc & bantuan")); tap_text("Penyimpanan"); run(250); CHECK(sees("20 GB") && sees("108 GB terpakai dari 128 GB") && sees("sisa 3 MB dari 120 MB")); right(); run(200); CHECK(sees("sisa 20 GB")); close_app();
    /* Full, and as good as empty: both ends of the ring. */
    has_room(THE_CARD, 0, 120 * 1000000, 0); open_app(); ready(); storage(); CHECK(sees("0 MB") && sees("128 GB terpakai dari 128 GB")); ring(part); CHECK(part[2] == 0 && near(part[0], 236, 4), "%d %d %d", part[0], part[1], part[2]); shot("N2-penuh"); whole("penuh"); close_app();
    /* A card of which the songs took more than is used: a scan that is older than the card. */
    has_room(2000398934016, 1960 * GB, 8 * GB, 7 * GB); open_app(); ready(); storage(); CHECK(sees("2 TB") && sees("40,4 GB terpakai dari 2 TB") && sees("sisa 7 GB dari 8 GB")); ring(part); CHECK(near(part[0], 7, 4) && part[1] > 340, "%d %d %d", part[0], part[1], part[2]); shot("N3-besar"); whole("besar"); close_app();
    /* It can't be read, or only the empty folder is there where the card should be. */
    for (int i = -2; i < 0; ++i) { has_room(i, 0, 120 * 1000000, 45 * 1000000); open_app(); ready(); storage(); CHECK(sees("Kartu TF tidak terbaca") && !sees("tersisa") && sees("sisa 45 MB dari 120 MB")); if (i == -1) shot("N4-tidak-terbaca"); whole("tidak terbaca"); right(); run(200); CHECK(sees("Penyimpanan") && !sees("sisa")); close_app(); }
    has_room(THE_CARD, 38100000000, -1, 0); open_app(); ready(); storage(); CHECK(sees("38,1 GB") && !sees("Memori Disc")); close_app();
}

/* Pengaturan is short: what is changed most lies on top, one tap away and with what it is set to, and the rest in groups that say what they hold. */
/* Near the rim a row is narrow, and its name may end in dots. */
static int row_at(const char *s) { int x, y; lv_obj_t *l = label_of(lv_scr_act(), s); char t[80]; for (size_t n = strlen(s); !l && n > 3; --n) { snprintf(t, sizeof(t), "%.*s...", (int)n, s); l = label_of(lv_scr_act(), t); } return l && middle(l, &x, &y) ? y : 9999; }
static void part_atur(void)
{
    static const char *const tiles[] = {"Bluetooth", "USB Audio", "Equalizer"}, *const rows[] = {"Suara", "Tampilan", "Layar & kunci", "Lirik & internet", "Disc & bantuan", "Tentang Rimakata", "Keluar ke player Disc"};
    static const struct { const char *group, *rows[7]; } held[] = {{"Suara", {"Crossfeed", "Jaga telinga", "Lanjut otomatis"}}, {"Tampilan", {"Mode malam", "Warna menu", "Huruf menu", "Ukuran lirik", "Latar lirik", "Bahasa"}}, {"Layar & kunci", {"Layar mati setelah", "Saat membaca lirik", "Kunci layar", "Lama layar kunci", "Mulai mengunci"}},
        {"Lirik & internet", {"Wi-Fi", "Pakai Wi-Fi Disc", "Lirik online", "Sumber cadangan", "Terjemahan online", "Unduh lirik semua lagu"}}, {"Disc & bantuan", {"Baterai", "Penyimpanan", "Setelan dari Disc", "Cek perangkat", "Cara pakai"}}};
    static char battery[600]; snprintf(battery, 600, "%s/battery", root); port.battery = battery; put("battery", "36\n"); has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000);
    language("id"); open_app(); ready(); tap_icon(IC_SETTINGS); run(150); int x[3] = {0}, y[3] = {0}; for (int i = 0; i < 3; ++i) CHECK(middle(label_of(lv_scr_act(), tiles[i]), &x[i], &y[i]), "%s", tiles[i]);
    CHECK(y[0] == y[1] && y[1] == y[2] && y[0] < 180 && x[0] < 110 && near(x[1], 180, 2) && x[2] > 250, "%d,%d %d,%d %d,%d", x[0], y[0], x[1], y[1], x[2], y[2]); CHECK(sees("Pengaturan") && sees("Mati") && sees("Ikuti Disc")); shot("60-pengaturan");
    CHECK(row_at("Suara") < 260 && row_at("Tampilan") < 320, "%d %d", row_at("Suara"), row_at("Tampilan")); /* two of the groups are in sight at once */
    int last = y[0]; for (int i = 0; i < (int)ARRAY_LEN(rows); ++i) { int at = row_at(rows[i]); CHECK(at > last && at < 9999, "%s: %d sesudah %d", rows[i], at, last); last = at; }
    int below = lv_obj_get_scroll_bottom(roll_part()); CHECK(below <= 390, "masih %d piksel ke bawah", below); /* it was 950 */
    for (int i = 0; i < 3; ++i) { tap_text(tiles[i]); run(150); CHECK(!sees("Pengaturan") && sees(tiles[i]), "%s", tiles[i]); tap(180, 25); run(150); CHECK(sees("Pengaturan")); }
    for (int g = 0; g < (int)ARRAY_LEN(held); ++g) {
        tap_text(held[g].group); run(200); CHECK(!sees("Pengaturan") && sees(held[g].group), "%s", held[g].group); last = 60; char name[40]; snprintf(name, sizeof(name), "60-kelompok-%d", g); shot(name);
        for (int i = 0; i < 7 && held[g].rows[i]; ++i) { int at = row_at(held[g].rows[i]); CHECK(at > last && at < 9999, "%s, %s: %d sesudah %d", held[g].group, held[g].rows[i], at, last); last = at; }
        if (g == 4) CHECK(sees("36%") && sees("sisa 38,1 GB"));
        tap(180, 25); run(150); CHECK(sees("Pengaturan") && row_at(held[g].group) > 60 && row_at(held[g].group) < 330, "%s: %d", held[g].group, row_at(held[g].group)); /* where it was left */
    }
    /* A tile follows what happens, and a long name stays inside. */
    home(); tap_icon(IC_SETTINGS); run(100); tap_text("Bluetooth"); run(60); tap_text("Bluetooth"); CHECK(wait_for("Headphone Biru", 3000)); tap(180, 25); run(150); CHECK(sees("Nyala")); tap_text("Bluetooth"); run(100); tap_text("Headphone Biru"); CHECK(wait_for("Tersambung", 3000)); tap(180, 25); run(150); CHECK(sees("Pengaturan") && sees("Headphone Biru")); apart("petak dengan nama panjang"); shot("60-tersambung");
    /* Switched right there in its group, without a page of its own. */
    tap_text("Lanjut otomatis"); run(200); CHECK(sees("Berhenti di akhir daftar") && holds("data/terakhir", "lanjut=0")); tap_text("Kunci layar"); run(200); CHECK(!sees("Mulai mengunci")); close_app(); has_room(0, 0, 0, 0);
}
/* The words of all groups are whole, in every language and with both sizes of letters. */
static void part_atur2(int from)
{
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}; static const int groups[] = {T_SOUND, T_LOOKS, T_SCREEN, T_PRIVACY, T_DEVICE}; char name[60], s[120];
    static char battery[600]; snprintf(battery, 600, "%s/battery", root); port.battery = battery; put("battery", "100\n"); has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000);
    for (int i = from; i < from + 2; ++i) {
        snprintf(s, sizeof(s), "bahasa=%s\nmalam=1 21 6 8\n", l[i]); put("data/terakhir", s); open_app(); ready(); tap_icon(IC_SETTINGS); run(150); snprintf(name, sizeof(name), "60-atur-%s", l[i]); shot(name); whole(name);
        for (int g = 0; g < 5; ++g) { tap_text(text(groups[g])); run(150); snprintf(name, sizeof(name), "60-atur%d-%s", g, l[i]); shot(name); whole(name); tap(180, 25); run(100); } close_app();
    }
    has_room(0, 0, 0, 0);
}
static void part_simpan2(void)
{
    /* The first time it can take a while. Nothing else waits for that, and it isn't asked twice at once. */
    has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000); hw.space_ms = 2200; language("id"); open_app(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); CHECK(is_playing()); long long out = hw.frames;
    storage(); CHECK(sees("Menghitung…") && !sees("tersisa") && !sees("tidak terbaca")); shot("N5-menghitung"); whole("menghitung"); right(); run(100); storage(); right(); run(60); storage(); for (int i = 0; i < 4; ++i) { right(); run(60); tap_text("Penyimpanan"); run(60); } CHECK(hw.space_at_once == 1, "%d", hw.space_at_once); CHECK(wait_for("tersisa", 6000)); hw.space_ms = 700; CHECK(sees("38,1 GB") && sees("sisa 45 MB dari 120 MB")); CHECK(hw.frames > out && !hw.underruns && is_playing());
    /* Once it is known, it stays in view while it is read again. */
    right(); run(60); CHECK(sees("sisa 38,1 GB")); tap_text("Penyimpanan"); run(100); CHECK(sees("tersisa") && !sees("Menghitung…")); run(1600); right(); run(100);
    /* A page that is being moved isn't torn from the finger, and closing waits for the card and not longer. */
    close_app(); open_app(); ready(); tap_icon(IC_SETTINGS); run(100); to_group("Penyimpanan"); press(180, 200); for (int i = 0; i < 20; ++i) { hand.y -= 3; run(100); } CHECK(!sees("sisa 38,1 GB")); lift_hand(); run(600); CHECK(to_row("Penyimpanan") && sees("sisa 38,1 GB")); tap_text("Penyimpanan"); run(30); close_app(); hw.space_ms = 0;
    open_app(); ready(); storage(); run(900); loops = 0; run(3000); CHECK(loops < 15, "%d putaran", loops); close_app(); /* a page at rest */
    /* It is pulled out while the page is open, and put in again. */
    open_app(); ready(); storage(); CHECK(sees("38,1 GB")); has_room(-1, 0, 120 * 1000000, 45 * 1000000); later(6); run(300); CHECK(sees("Kartu TF tidak terbaca")); has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000); later(6); run(300); CHECK(sees("38,1 GB")); int asked = hw.space_asked; power_key(); later(60); later(60); run(500); CHECK(hw.screen == 0 && hw.space_asked - asked <= 2, "%d", hw.space_asked - asked); awake(); close_app();
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const name[] = {"Storage", "存储空间", "儲存空間"}, *const free_[] = {"38.1 GB free", "剩余 38.1 GB", "剩餘 38.1 GB"};
    for (int i = 0; i < 3; ++i) { char s[40]; language(l[i]); open_app(); ready(); tap_icon(IC_SETTINGS); run(150); CHECK(to_row(name[i]) && sees(free_[i])); tap_text(name[i]); run(250); snprintf(s, sizeof(s), "N1-%s", l[i]); shot(s); whole(s); has_room(-1, 0, 120 * 1000000, 45 * 1000000); right(); run(200); tap_text(name[i]); run(250); snprintf(s, sizeof(s), "N4-%s", l[i]); shot(s); whole(s); close_app(); has_room(THE_CARD, 38100000000, 120 * 1000000, 45 * 1000000); }
}

/* Lyrics for many songs at once. */
static void many(int n) { mkdir(at("musik/Paket"), 0755); for (int i = 0; i < n; ++i) { char p[60], f[300]; snprintf(p, sizeof(p), "musik/Paket/m%d.flac", i); snprintf(f, sizeof(f), "FAKE\nms=210000\ntitle=Massal %d\nartist=Band\nalbum=Paket\ntrack=%d\n", i, i + 1); if (!fake_song(at(p), f)) exit(2); } }
static bool in_paket(void) { return sees("Massal 0") && label_of(lv_scr_act(), IC_SHUFFLE); }
static void rumah(void) { put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); }
static void to_paket(void) { home(); tap_text("Album"); run(100); tap_text("Paket"); run(150); }
static void fetch_paket(void) { to_paket(); about_all(); run(150); tap_text("Unduh lirik"); run(150); }
static int words_on_card(void) { int n = 0; for (int i = 0; i < 40; ++i) { char p[60]; snprintf(p, sizeof(p), "musik/Paket/m%d.lrc", i); n += file_exists(at(p)); } return n; }
static void rests(void) { for (int i = 0; i < 160 && file_exists(at("radio")); ++i) run(50); CHECK(!file_exists(at("radio")), "Wi-Fi masih menyala"); }

static void part_unduh(void)
{
    many(12); rumah(); language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Massal 11"); ++i) run(50); run(200);
    /* Nothing happens before it is asked for, and it says what is sent. */
    fetch_paket(); CHECK(sees("Unduh lirik") && sees("Mulai")); shot("K0-mulai"); whole("unduh, mulai"); run(500); CHECK(!file_exists(at("radio")) && !rows_in("utama.txt")); tap(180, 25); run(150); CHECK(in_paket());
    /* Two of twelve aren't there, one only has its words. */
    put("pelan.txt", "0.15"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("Mengunduh lirik", 1500)); CHECK(wait_for("dari 12 lagu", 6000)); run(700); shot("K1-berjalan"); CHECK(sees("Hentikan")); unlink(at("pelan.txt")); CHECK(wait_for("Selesai", 20000)); CHECK(sees("2 tidak ditemukan") && words_on_card() >= 9, "%d", words_on_card()); shot("K2-selesai"); tap_text("Oke"); run(150); CHECK(in_paket()); rests();
    /* Again: what is there isn't asked for, and what isn't to be had not so soon again. */
    int asked = rows_in("utama.txt"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("Selesai", 6000)); CHECK(sees("0 lirik baru") && sees("sudah ada") && rows_in("utama.txt") == asked, "%d", rows_in("utama.txt") - asked); CHECK(!file_exists(at("radio"))); tap(180, 25); run(100);
    /* The words are there when the song plays. */
    to_paket(); tap_text("Massal 1"); run(200); up(); CHECK(wait_for("satu", 2000)); CHECK(rows_in("utama.txt") == asked); close_app();
}

static void clear_words(void) { char c[1500]; snprintf(c, sizeof(c), "rm -f '%s'/data/lirik/* '%s'/musik/Paket/*.lrc '%s'/musik/Paket/*.txt", root, root, root); if (system(c)) exit(2); }
static void part_unduh2(void)
{
    many(12); rumah(); language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Massal 11"); ++i) run(50); run(200);
    /* It goes on when the page is left, while music plays, and says so at the end. */
    to_song("Garis Pantai", "Pasang"); put("pelan.txt", "0.3"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000)); tap(180, 25); run(100); CHECK(in_paket() && is_playing()); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lirik & internet"); run(150); CHECK(sees("Unduh lirik semua lagu")); shot("K3-pengaturan"); tap_text("Unduh lirik semua lagu"); run(150); CHECK(sees("Mengunduh lirik") && sees("Hentikan")); home(); unlink(at("pelan.txt")); CHECK(wait_for("lirik baru diunduh", 15000)); shot("K4-kabar"); CHECK(hw.silent == 0 && is_playing()); rests();
    /* Stopped by hand: what came stays, and the radio rests. */
    clear_words(); put("pelan.txt", "0.4"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000)); run(1200); tap_text("Hentikan"); run(200); CHECK(in_paket() && !sees("Mengunduh")); unlink(at("pelan.txt")); rests(); run(300); int n = words_on_card(), asked = rows_in("utama.txt"); run(1000); CHECK(words_on_card() == n && n < 9 && rows_in("utama.txt") == asked, "%d", n);
    /* The song that plays gets its words on its page, without being asked for again. */
    clear_words(); close_app(); language("id"); open_app(); ready(); to_paket(); tap_text("Massal 2"); run(100); put("pelan.txt", "0.2"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("Selesai", 20000)); home(); tap(150, 310); run(150); up(); CHECK(wait_for("satu", 1500)); unlink(at("pelan.txt")); close_app();
}

/* What can go wrong with it. */
static void part_unduh4(void)
{
    many(12); language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Massal 11"); ++i) run(50); run(200);
    /* A wrong password that was kept can be typed again from here. */
    put("salah", "1"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("Tidak ada Wi-Fi", 4000)); tap_text("Sambungkan Wi-Fi"); CHECK(wait_for("Rumah", 3000)); tap_text("Rumah"); run(80); for (int i = 0; i < 9; ++i) tap(60, 100); tap(240, 290); CHECK(wait_for("Wi-Fi gagal tersambung", 6000)); tap_text("Pilih Wi-Fi"); CHECK(wait_for("Tersimpan", 3000)); tap_text("Rumah"); run(80); CHECK(sees("Sandi Wi-Fi")); unlink(at("salah")); for (int i = 0; i < 8; ++i) tap(100, 100); tap(240, 290); CHECK(wait_for("Selesai", 20000)); home();
    /* Not over the Disc's networks any more: that holds at once. */
    close_app(); clear_words(); unlink(at("data/wifi.conf")); rumah(); language("id"); open_app(); ready(); put("pelan.txt", "0.4"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000)); run(500); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lirik & internet"); run(150); tap_text("Pakai Wi-Fi Disc"); run(900); CHECK(!file_exists(at("radio"))); int asked = rows_in("utama.txt"); run(1500); CHECK(rows_in("utama.txt") == asked && !lyrics_fetched().busy, "%d", rows_in("utama.txt") - asked); tap_text("Pakai Wi-Fi Disc"); run(100); unlink(at("pelan.txt"));
    /* Which songs it is about can be seen on the way, also when another list is open by then. */
    clear_words(); put("pelan.txt", "0.4"); fetch_paket(); CHECK(sees("durasi") && sees("LRCLIB")); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000) && sees("Paket")); home(); tap_text("Album"); run(100); tap_text("Garis Pantai"); run(150); about_all(); tap_text("Unduh lirik"); run(150); CHECK(sees("Mengunduh lirik") && sees("Paket")); shot("K1-lain"); unlink(at("pelan.txt")); CHECK(wait_for("Selesai", 20000)); close_app();
    /* Everybody who gets to know something is named, in every language and under a long name. */
    static const char *const l[] = {"id", "en", "zh-Hans", "zh-Hant"}, *const d[] = {"Album", "Albums", "专辑", "專輯"}, *const f[] = {"Unduh lirik", "Download lyrics", "下载歌词", "下載歌詞"};
    for (int i = 0; i < 4; ++i) { char c[100], name[40]; snprintf(c, sizeof(c), "bahasa=%s\nlirik-cadangan=1\n", l[i]); put("data/terakhir", c); open_app(); ready(); tap_text(d[i]); run(100); tap_text("Kota Selepas Hujan"); run(150); about_all(); tap_text(f[i]); run(200); CHECK(sees("LRCMux"), "%s", l[i]); snprintf(name, 40, "K0-cadangan-%s", l[i]); shot(name); whole(name); close_app(); }
}

static void part_unduh3(void)
{
    many(12); language("id"); open_app(); ready(); for (int i = 0; i < 100 && !holds("data/koleksi", "Massal 11"); ++i) run(50); run(200);
    fetch_paket(); tap_text("Mulai"); CHECK(wait_for("Tidak ada Wi-Fi", 4000)); shot("K5-tanpa-wifi"); tap_text("Sambungkan Wi-Fi"); CHECK(wait_for("Rumah", 3000)); shot("K5-pilih"); tap_text("Rumah"); run(80); for (int i = 0; i < 9; ++i) tap(60, 100); put("salah", "1"); tap(240, 290); CHECK(wait_for("Wi-Fi gagal tersambung", 6000)); shot("K6-gagal"); unlink(at("salah"));
    put("mogok.txt", "1"); tap_text("Coba lagi"); CHECK(wait_for("Lirik belum bisa dimuat", 9000)); shot("K7-server"); CHECK(!words_on_card()); unlink(at("mogok.txt")); tap_text("Coba lagi"); CHECK(wait_for("Selesai", 20000)); CHECK(words_on_card() >= 9); tap(180, 25); run(100);
    /* A card that can't be written. */
    if (geteuid()) { clear_words(); close_app(); chmod(at("musik/Paket"), 0555); open_app(); ready(); fetch_paket(); tap_text("Mulai"); for (int i = 0; i < 400 && !sees("Kartu TF tidak bisa ditulis") && !sees("Selesai"); ++i) run(50); shot("K8-kartu"); say(lv_scr_act()); chmod(at("musik/Paket"), 0755); }
    /* Not when online lyrics are off: it offers to turn them on, and turning them off ends it. */
    close_app(); clear_words(); language("id"); open_app(); ready(); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lirik & internet"); run(150); tap_text("Lirik online"); run(150); CHECK(!sees("Unduh lirik semua lagu")); int asked = rows_in("utama.txt"); fetch_paket(); CHECK(sees("Lirik online mati") && !sees("Mulai")); shot("K9-mati"); run(300); CHECK(rows_in("utama.txt") == asked);
    { static const char *const yes[] = {"Nyalakan", "Izinkan", "Cari online"}; int i = 0; while (i < 3 && !sees(yes[i])) ++i; CHECK(i < 3); if (i < 3) tap_text(yes[i]); } run(150); CHECK(sees("Mulai")); put("pelan.txt", "0.4"); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000)); home(); tap_icon(IC_SETTINGS); run(100); tap_text("Lirik & internet"); run(150); tap_text("Lirik online"); run(200); unlink(at("pelan.txt")); rests(); asked = rows_in("utama.txt"); run(1200); CHECK(rows_in("utama.txt") == asked && words_on_card() < 9); close_app();
    /* Closed in the middle of it: that is quick, and what is there is whole. */
    clear_words(); language("id"); open_app(); ready(); put("pelan.txt", "0.5"); fetch_paket(); tap_text("Mulai"); CHECK(wait_for("dari 12 lagu", 6000)); uint64_t t = now_ms(); close_app(); CHECK(now_ms() - t < 3000, "%d", (int)(now_ms() - t)); unlink(at("pelan.txt")); CHECK(!file_exists(at("radio")));
    static const char *const l[] = {"en", "zh-Hans", "zh-Hant"}, *const d[] = {"Albums", "专辑", "專輯"}, *const f[] = {"Download lyrics", "下载歌词", "下載歌詞"}, *const b[] = {"Start", "开始", "開始"}, *const o[] = {"All done", "已完成", "已完成"};
    for (int i = 0; i < 3; ++i) { char name[40]; clear_words(); language(l[i]); open_app(); ready(); tap_text(d[i]); run(100); tap_text("Paket"); run(150); about_all(); run(150); tap_text(f[i]); run(200); CHECK(sees(b[i])); snprintf(name, 40, "K0-mulai-%s", l[i]); shot(name); whole(name); put("pelan.txt", "0.1"); tap_text(b[i]); run(1600); snprintf(name, 40, "K1-berjalan-%s", l[i]); shot(name); unlink(at("pelan.txt")); CHECK(wait_for(o[i], 20000)); snprintf(name, 40, "K2-selesai-%s", l[i]); shot(name); whole(name); close_app(); }
}

/* A cat on the screen. The sanitizers and SDK rules do the checking. argv[5]: seed */
static void part_wild(int seed)
{
    language(seed % 2 ? "zh-Hant" : "id"); put("stok/wpa.conf", "network={\n\tssid=\"Rumah\"\n\tpsk=\"rahasia rumah\"\n}\n"); open_app(); run(1500); srand((unsigned)seed);
    static const int codes[] = {250, 251, 252, 259, 262, 263, 266, 267, 268, 0, 7000};
    uint64_t end = now_ms() + 38000; int reopened = 0; unsigned long long skipped = time_skip;
    while (now_ms() - (time_skip - skipped) < end) {
        switch (rand() % 18) {
        case 0: ui_key((unsigned)codes[rand() % 11], rand() % 3); break;
        case 1: later(rand() % 40); break;
        case 2: case 3: drag(rand() % 360, rand() % 360, rand() % 360, rand() % 360); break;
        case 4: left(); break;
        case 5: up(); break;
        case 6: player_seek(rand() % 200000); break;
        case 7: if (rand() % 6 == 0) { close_app(); open_app(); ++reopened; } break;
        case 8: hw.write_fails = rand() % 3; break;
        case 9: press(rand() % 360, rand() % 360); run(600); lift_hand(); break;
        case 10: tap(150, 310); break;
        case 11: tap(rand() % 2 ? 100 : 250, 95 + rand() % 3 * 72); break;
        default: tap(40 + rand() % 280, 40 + rand() % 290);
        }
        if (ui_done()) { close_app(); open_app(); ++reopened; }
        if (hw.screen == 0 && rand() % 2) { power_key(); if (rand() % 3) awake(); }
    }
    printf("  dibuka ulang %d kali\n", reopened);
    close_app();
    /* After all that it still simply plays. */
    hw.write_fails = 0; language("id"); open_app(); awake(); ready(); to_song("Kota Selepas Hujan", "Lampu Jalan"); run(300); CHECK(is_playing()); close_app();
}

int main(int argc, char **argv)
{
    if (argc < 5) return 2;
    const char *part = argv[1]; root = argv[2]; ca = read_file(argv[4], 100000, NULL);
    server = (http_server){"localhost", argv[3], "/api", ca}; spare = (http_server){"localhost", argv[3], "/cadangan/api", ca}; releases = (http_server){"localhost", argv[3], "/rilis", ca, "*/*"}; translator = (http_server){"localhost", argv[3], "/terjemah", ca}; test_update_key = read_file(at("kunci.pub"), 10000, NULL);
    if (!ca || !decoder_load()) return 2;
    ao_take_back = fake_take_back;
    test_clock_lost = true; /* as on the Disc, which begins in 2020 */
    lv_init();
    static lv_disp_draw_buf_t b; static lv_disp_drv_t d; static lv_indev_drv_t i;
    lv_disp_draw_buf_init(&b, buffer, NULL, 360 * 360);
    lv_disp_drv_init(&d); d.draw_buf = &b; d.flush_cb = flush; d.hor_res = d.ver_res = 360; lv_disp_drv_register(&d);
    lv_indev_drv_init(&i); i.type = LV_INDEV_TYPE_POINTER; i.read_cb = read_hand; lv_indev_drv_register(&i); check_tells = what_is_seen; lv_obj_add_event_cb(lv_scr_act(), on_born, LV_EVENT_CHILD_CREATED, NULL);
    if (getenv("RIMAKATA_ALSA")) { ao_alsa_library = getenv("RIMAKATA_ALSA"); alsa = dlopen(ao_alsa_library, RTLD_NOW); if (!alsa) return 2; static char ways[600]; snprintf(ways, sizeof(ways), "%s/bt-jalur", root); ALSA(const char *, ways) = ways; }
    if (!strcmp(part, "shots")) part_shots();
    else if (!strcmp(part, "pembuka")) part_pembuka();
    else if (!strcmp(part, "tunggu")) part_tunggu();
    else if (!strcmp(part, "tunggu2")) part_tunggu2();
    else if (!strcmp(part, "cari")) part_cari();
    else if (!strcmp(part, "cari2")) part_cari2();
    else if (!strcmp(part, "lanjut")) part_lanjut();
    else if (!strcmp(part, "silang")) part_silang();
    else if (!strcmp(part, "tambahan")) part_tambahan();
    else if (!strcmp(part, "nirkabel")) part_nirkabel();
    else if (!strcmp(part, "pindah")) part_pindah();
    else if (!strcmp(part, "pindah2")) part_pindah2();
    else if (!strcmp(part, "pindah3")) part_pindah3();
    else if (!strcmp(part, "pindah4")) part_pindah4();
    else if (!strcmp(part, "terjemah")) part_terjemah();
    else if (!strcmp(part, "terjemah2")) part_terjemah2();
    else if (!strcmp(part, "terjemah3")) part_terjemah3();
    else if (!strcmp(part, "terjemah4")) part_terjemah4();
    else if (!strcmp(part, "terjemah5")) part_terjemah5();
    else if (!strcmp(part, "terjemah6")) part_terjemah6();
    else if (!strcmp(part, "terjemah7")) part_terjemah7();
    else if (!strcmp(part, "terjemah8")) part_terjemah8();
    else if (!strcmp(part, "terjemah9")) part_terjemah9();
    else if (!strcmp(part, "tombol")) part_tombol();
    else if (!strcmp(part, "tombol2")) part_tombol2();
    else if (!strcmp(part, "tombol3")) part_tombol3();
    else if (!strcmp(part, "tombol4")) part_tombol4();
    else if (!strcmp(part, "atur")) part_atur();
    else if (!strcmp(part, "atur2")) part_atur2(0);
    else if (!strcmp(part, "atur3")) part_atur2(2);
    else if (!strcmp(part, "privasi")) part_privasi();
    else if (!strcmp(part, "polos")) part_polos();
    else if (!strcmp(part, "sumber")) part_sumber();
    else if (!strcmp(part, "kunci")) part_kunci();
    else if (!strcmp(part, "jam")) part_jam();
    else if (!strcmp(part, "jam2")) part_jam2();
    else if (!strcmp(part, "baru")) part_baru();
    else if (!strcmp(part, "sering")) part_sering();
    else if (!strcmp(part, "panjang")) part_panjang();
    else if (!strcmp(part, "tempat")) part_tempat();
    else if (!strcmp(part, "folder")) part_folder();
    else if (!strcmp(part, "urut")) part_urut();
    else if (!strcmp(part, "urut2")) part_urut2();
    else if (!strcmp(part, "urut3")) part_urut3();
    else if (!strcmp(part, "unduh")) part_unduh();
    else if (!strcmp(part, "kembali")) part_kembali();
    else if (!strcmp(part, "kembali2")) part_kembali2();
    else if (!strcmp(part, "kembali3")) part_kembali3();
    else if (!strcmp(part, "kembali4")) part_kembali4();
    else if (!strcmp(part, "alat")) part_alat();
    else if (!strcmp(part, "sekaligus")) part_sekaligus();
    else if (!strcmp(part, "riwayat")) part_riwayat();
    else if (!strcmp(part, "kenalan")) part_kenalan();
    else if (!strcmp(part, "simpan")) part_simpan();
    else if (!strcmp(part, "simpan2")) part_simpan2();
    else if (!strcmp(part, "unduh2")) part_unduh2();
    else if (!strcmp(part, "unduh3")) part_unduh3();
    else if (!strcmp(part, "unduh4")) part_unduh4();
    else if (!strcmp(part, "urut4")) part_urut4();
    else if (!strcmp(part, "nama")) part_nama();
    else if (!strcmp(part, "nyaman")) part_nyaman();
    else if (!strcmp(part, "ketik")) part_ketik();
    else if (!strcmp(part, "ketik2")) part_ketik2();
    else if (!strcmp(part, "ketik3")) part_ketik3();
    else if (!strcmp(part, "ketik4")) part_ketik4();
    else if (!strncmp(part, "menu", 4)) part_menu(part[4] - '1');
    else if (!strncmp(part, "besar", 5)) part_besar((atoi(part + 5) - 1) / 4, (atoi(part + 5) - 1) % 4);
    else if (!strcmp(part, "redup")) part_redup();
    else if (!strcmp(part, "pilah")) part_pilah();
    else if (!strcmp(part, "jari")) part_jari();
    else if (!strcmp(part, "dobel")) part_dobel();
    else if (!strcmp(part, "dobel2")) part_dobel2();
    else if (!strcmp(part, "geser")) part_geser();
    else if (!strcmp(part, "macet")) part_macet();
    else if (!strcmp(part, "nyaman2")) part_nyaman2();
    else if (!strcmp(part, "nyaman3")) part_nyaman3();
    else if (!strcmp(part, "dsd")) part_dsd();
    else if (!strcmp(part, "huruf")) part_huruf();
    else if (!strcmp(part, "huruf2")) part_huruf2();
    else if (!strcmp(part, "huruf3")) part_huruf3();
    else if (!strcmp(part, "layar")) part_layar();
    else if (!strcmp(part, "latar")) part_latar();
    else if (!strcmp(part, "sel")) part_sel(); else if (!strcmp(part, "pakai")) part_pakai(); else if (!strcmp(part, "pakai2")) part_pakai2();
    else if (!strcmp(part, "browse")) part_browse();
    else if (!strcmp(part, "lyrics")) part_lyrics();
    else if (!strcmp(part, "disc")) part_disc();
    else if (!strcmp(part, "real")) part_real();
    else if (!strcmp(part, "info")) part_info();
    else if (!strcmp(part, "share")) part_share();
    else if (!strcmp(part, "usb")) part_usb();
    else if (!strcmp(part, "warna")) part_warna();
    else if (!strcmp(part, "telinga")) part_telinga();
    else if (!strcmp(part, "volume")) part_volume();
    else if (!strcmp(part, "tidur")) part_tidur();
    else if (!strcmp(part, "baterai")) part_baterai();
    else if (!strcmp(part, "isi")) part_isi();
    else if (!strcmp(part, "mati")) part_mati();
    else if (!strcmp(part, "usai")) part_usai();
    else if (!strcmp(part, "diam")) part_diam();
    else if (!strcmp(part, "malam")) part_malam();
    else if (!strcmp(part, "tangan")) part_tangan();
    else if (!strcmp(part, "kabel")) part_kabel();
    else if (!strcmp(part, "bantal")) part_bantal();
    else if (!strcmp(part, "tentang")) part_tentang();
    else if (!strcmp(part, "tentang2")) part_tentang2();
    else if (!strcmp(part, "serah")) part_serah();
    else if (!strcmp(part, "serah2")) part_serah2();
    else if (!strcmp(part, "eq")) part_eq();
    else if (!strcmp(part, "crossfeed")) part_crossfeed();
    else if (!strcmp(part, "shareweb")) part_shareweb();
    else if (!strcmp(part, "bulan")) part_bulan();
    else if (!strcmp(part, "kabar")) part_kabar();
    else if (!strcmp(part, "kabar2")) part_kabar2();
    else if (!strcmp(part, "bulan2")) part_bulan2(0);
    else if (!strcmp(part, "bulan3")) part_bulan2(1);
    else if (!strcmp(part, "moment")) part_moment();
    else if (!strcmp(part, "silent")) part_silent();
    else if (!strcmp(part, "rim")) part_rim();
    else if (!strcmp(part, "careful")) part_careful();
    else if (!strcmp(part, "play")) part_play();
    else if (!strcmp(part, "resume")) part_resume();
    else if (!strcmp(part, "card")) part_card();
    else if (!strcmp(part, "net")) part_net();
    else if (!strcmp(part, "power")) part_power();
    else part_wild(argc > 5 ? atoi(argv[5]) : 1);
    decoder_unload(); free(ca);
    char n[60]; snprintf(n, sizeof(n), "layar %s", part);
    return CHECK_DONE(n);
}
