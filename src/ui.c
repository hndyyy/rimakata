#include "ui.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "about.h"
#include "audio_out.h"
#include "bt.h"
#include "cell.h"
#include "clock.h"
#include "disc_hw.h"
#include "draw.h"
#include "eq.h"
#include "face.h"
#include "jpeg.h"
#include "theme.h"
#include "folders.h"
#include "guard.h"
#include "library.h"
#include "lists.h"
#include "logo.h"
#include "lyrics.h"
#include "months.h"
#include "news.h"
#include "player.h"
#include "plays.h"
#include "port.h"
#include "power.h"
#include "queue.h"
#include "remote.h"
#include "report.h"
#include "roll.h"
#include "search.h"
#include "splash.h"
#include "stars.h"
#include "stock.h"
#include "storage.h"
#include "store.h"
#include "scrobble.h"
#include "backup.h"
#include "autoeq.h"
#include "tags.h"
#include "text.h"
#include "translate.h"
#include "update.h"
#include "usage.h"
#include "util.h"

typedef enum { S_HOME, S_ALBUMS, S_ARTISTS, S_GENRES, S_LISTS, S_RECENT, S_TRACKS, S_PLAYER, S_LYRICS, S_QUEUE, S_MENU, S_INFO, S_SHARE, S_ADD, S_FILES, S_BAD_LRC,
               S_DELETE, S_ACTIONS, S_ARRANGE, S_FILL, S_SETTINGS, S_BLUETOOTH, S_USB, S_DISC, S_EQ, S_CROSS, S_LANGUAGE, S_COLOR, S_NAP, S_WIFI, S_KEYS, S_CHECK, S_EARS, S_LOUD, S_VOLUME, S_CHARGE, S_PRIVACY, S_SCREEN, S_PICK, S_BACK, S_BATTERY, S_SPARE, S_ABOUT, S_SIZE, S_FETCH, S_GUIDE, S_STORAGE, S_ORDER, S_NIGHT, S_HOURS, S_LIGHT, S_LETTERS, S_SOUND, S_LOOKS, S_DEVICE, S_NEWS, S_MONTHS, S_MONTH, S_TRANSLATE, S_QUICK, S_FACE, S_ZONE, S_ZONES, S_STARS, S_PREAMP, S_CUSTOM_COLOR, S_FONT, S_ZEN } screen_id;
typedef enum { FINE, BAD_SONG, NO_CARD, NO_SOUND } trouble_id;
typedef enum { FROM_ALL, FROM_ALBUM, FROM_ARTIST, FROM_GENRE, FROM_LIST, FROM_LIKES, FROM_SEARCH, FROM_NEW, FROM_OFTEN, FROM_FOLDER, FROM_STARS, FROM_COLD } source_kind; /* saved by number: new ones come last */

/* Where songs come from. An album is named by the path of one of its songs, a folder by its own path, with a "/" at the end when
 * the folders in it are meant as well, a search by what was typed, the others by their name. */
typedef struct {
    source_kind kind;
    char name[1024];
    unsigned int since; /* a plays_now(), when these songs became the queue: what is heard most changes all the time */
} source;

typedef struct {
    screen_id id;
    source from; /* S_TRACKS and the pages about all of its songs, and S_KEYS when it searches */
    int which; /* S_PICK: one of times; S_ZONES: the region */
    int scroll;
    bool seen; /* its list was moved to where one wants to begin */
} place;

#define SAVE_MS 60000
#define WAIT_MS 600000 /* a message that stays until there is nothing more to wait for */
#define HOLD_MS 600
#define AHEAD 6
#define RESTART_MS 3000 /* later in a song, "previous" first goes back to its beginning */
#define LONG_MS 1200000 /* from here on a song is rather a concert or a podcast: what matters there is the way within it */
#define JUMP_MS 15000
#define LEAD_MS 150     /* a line lights up a moment before it is sung, the time it takes to draw */

static ui_options opt;
static int wake_fd = -1;
static bool done;
static bool careful; /* the last visit broke off: only what the music needs */

static library *lib;
static int current = -1;       /* track that plays */
static lyrics_song song;       /* its details, valid even when the library changes */
static source playing_from;
static bool playing;           /* what the listener wants */
static unsigned int serial, turns; /* of the player: the last song started, and how often it went on by itself */
static char told[1024];        /* what it was told to go on with */
static bool carries;           /* songs like the last one follow when the queue is over */
static trouble_id trouble;
static int32_t stopped_at;     /* position while there is trouble */
static struct {
    uint64_t seen; /* playing, when it was last looked at; 0: not playing */
    uint64_t ms;   /* how much of the song was heard, */
    uint64_t told; /* and how much of that the month knows already */
    bool counted;
} listened;
static int bad_in_a_row;
static uint64_t saved_at, card_checked;

static lrc *lines;
static lyrics_state lyric_state = LYR_WAITING;
static int shift, far_shift;   /* of this song, and of the Bluetooth headphones */
static enum { TUNE_NOT, TUNE_SONG, TUNE_FAR } tuning; /* the timing row is open on the lyrics, for one of them */
static bool lock_on, locked;      /* whether a screen that comes back is locked, and whether it is now */
static int lock_shows, lock_after, dark_after, lyrics_dark; /* seconds */
static int lock_face;              /* what is on the locked screen, one of FACE_ */
static bool lock_stays;            /* on a charger it gets dim, but not dark */

/* A photo on the card, for the locked screen and the lyrics. It is a JPEG, read once and kept. */
static char photo_path[700];       /* empty: none */
static char gif_path[700];         /* a GIF on the card, for the locked screen */
static lv_obj_t *gif_obj;         /* the GIF that is playing, when it is */
static uint32_t *photo_data;       /* ARGB; NULL when not yet read or it failed */
static int photo_w, photo_h;       /* the size it was read at */
static bool photo_tried;           /* it was tried once */

/* Reads the JPEG into ARGB for the picture layer. Done once; if it fails, the words stand on black. */
static uint32_t *photo_load(void)
{
    if (photo_tried)
        return photo_data;
    photo_tried = true;
    if (!photo_path[0])
        return NULL;
    FILE *f = fopen(photo_path, "rb");
    if (!f)
        return NULL;
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || st.st_size <= 0 || st.st_size > 12 << 20) {
        fclose(f);
        return NULL;
    }
    size_t length = (size_t)st.st_size;
    int w, h, full_w, full_h;
    atomic_bool stop = false;
    uint8_t *rgb = jpeg_read(f, length, COVER_FULL, true, &stop, &w, &h, &full_w, &full_h);
    fclose(f);
    if (!rgb || w <= 0 || h <= 0)
        return NULL;
    uint32_t *argb = malloc(sizeof(uint32_t) * (size_t)(w * h));
    if (!argb) {
        free(rgb);
        return NULL;
    }
    for (int i = 0; i < w * h; ++i)
        argb[i] = 0xFF000000 | (uint32_t)rgb[i * 3] << 16 | (uint32_t)rgb[i * 3 + 1] << 8 | rgb[i * 3 + 2];
    free(rgb);
    photo_data = argb;
    photo_w = w;
    photo_h = h;
    return argb;
}

static void photo_forget(void)
{
    free(photo_data);
    photo_data = NULL;
    photo_w = photo_h = 0;
    photo_tried = false;
}
static const zone *own_zone;      /* the clock goes by it; NULL: by what the Disc says */
static bool replay_gain = true;
static int preamp_db;
static int color_choice;
static int lyrics_back;           /* BACK_ALBUM and so on */
static int lyrics_size;           /* one of lyrics_sizes */
static bool translated;           /* the second language is shown as well */
static bool menu_large;           /* larger letters there */
static sort_by album_sort, song_sort;
static enum { NIGHT_OFF, NIGHT_HOURS, NIGHT_ALWAYS } night;
static int night_from, night_to, night_light; /* hours; percent, 0 when none was chosen yet */
static int own_light;     /* by day, in percent; 0: as the Disc is set */
static bool translate_on; /* what isn't in the listener's language may be sent to be translated */
static bool online_on, spare_on, disc_wifi; /* allowed to look for lyrics on the internet, there also in the second source, and to use the Disc's networks */

static place trail[12];        /* the way back; the last one is on the screen */
static int depth;
#define here (trail[depth])
#define screen (trail[depth].id)
/* A card to be photographed: nothing appears on it by itself. */
#define on_photo (screen == S_SHARE || screen == S_MONTH)

static bool dirty;
static int volumes[3]; /* sockets, Bluetooth headphones, USB DAC */
static int color_choice; /* of theme_colors */
static int ears; /* EARS_REST, EARS_USB */

/* Nobody can tell from here how loud a DAC on the cable plays. So a volume above EAR_LINE has to be agreed to once for each
 * connection, after turning the DAC down, and long listening is answered with a reminder. */
#define EAR_LINE 40
#define EAR_LONG_MS (60 * 60000)
#define EAR_REST_MS (5 * 60000)
static struct {
    bool sure;       /* agreed to, until the DAC is gone */
    bool ask;        /* as soon as somebody can see it */
    int wanted;      /* the volume that waits for the answer */
    bool remembered; /* it is the one of the last visit */
    uint64_t seen, heard, rested, told;
} ear;
static int eq_choice = -1; /* as on the Disc, 0 off, or a preset */
static int cross;           /* how strong the crossfeed is, or CROSS_OFF */
static int cable_eq = -1, cable_cross; /* the same for the sockets, and for headphones and DACs that have no choice of their own */
static int chosen_lang = -1, system_lang = -1;
static char settings_seen[2000];
static char routed[18], last_bt[18]; /* headphones or AO_USB in use; headphones to connect again the next time */
static bool bt_let_go; /* the listener wanted the headphones off, so nothing broke */
static uint64_t bt_came; /* when they began to connect without being asked to */
static bool bt_asked;    /* the next time is on request */
static bool bt_first;  /* the music waits for headphones: those of the last visit, or those that were chosen instead of others */
#define BT_SOON_MS 120000
#define BT_HEARD_MS 5000
static struct { /* headphones that left in the middle of a song: when they are back soon, it goes on */
    uint64_t until;
    unsigned int serial, turns;
    bool by_itself; /* that happened, from there on, */
    int32_t from;   /* and nobody touched it since */
    bool in_vain;   /* and hardly anything was heard: it waits for somebody */
    uint64_t since;
    char address[18];
} bt_left;
#define PRESS_KEPT_MS 20000
static uint64_t linked_at; /* the headphones, the last time */
#define HELLO_MS (remote_link_ms + 3000) /* what comes so soon after that, nobody may have pressed: some send it when their buttons are connected */
static uint64_t press_waits; /* "play" was pressed on headphones that are only just coming: until then, or 0 */

static struct { /* the sleep timer */
    uint64_t until, length; /* 0: none by the clock */
    bool at_end;    /* when this song is over */
    bool quiet;     /* faded: the volume comes back as soon as nothing plays any more */
    bool over;      /* it has run out, and nobody has turned up since */
    uint64_t told;  /* until then it is said that the Disc turns off soon */
} nap;
static uint64_t used;   /* when the Disc was last of use to anybody */
static uint64_t off_at; /* if that stays so, it is switched off then; 0: it isn't */
static bool charged;    /* then nothing is used up, and the Disc might come back on by itself */
static bool goes_off;   /* it is to be switched off */
static bool opens_again; /* a newer version of the app is on the card, and takes over */

/* What is known about the DAC on the cable. */
static struct {
    bool found, told;
    bool charges; /* the listener gave up the DAC for it */
    char name[60];
    uint64_t looked, since;
} usb;

static bt_status bt;

/* Where the sound goes, as in volumes. */
static int way(void)
{
    return !routed[0] ? 0 : strcmp(routed, AO_USB) ? 1 : 2;
}
static struct {
    ao_tuning tuning;
    int preset, loudest, mode; /* equalizer; volume limit in percent; working mode */
    int off_after;             /* seconds without use until it switches itself off; 0: never */
    eq_curve curves[21];       /* of the presets that could be read */
    bool equalizing;
    bool keys[3];              /* pressed, twice, held: true is volume, false changes the song */
} disc;

/* ---- library scan ---- */

static pthread_t scan_thread;
static bool scanning, scan_started;
static atomic_bool scan_stop, scan_ready;
static atomic_int scan_found;
static library *scan_result;

static void wake(void)
{
    uint64_t one = 1;
    if (write(wake_fd, &one, sizeof(one)) < 0)
        return;
}

static void *scan_run(void *known)
{
    char path[700];
    guard_step("reading the Disc's lists");
    stock_export(opt.stock_songs, store_path("dari-disc", path, sizeof(path)));
    guard_step("looking for songs");
    scan_result = library_scan(opt.music, known, &scan_found, &scan_stop);
    guard_step("%d songs found", scan_result ? scan_result->track_count : -1);
    scan_ready = true;
    wake();
    return NULL;
}

/* ---- finger ---- */

static struct {
    bool down, swallowed; /* swallowed: this touch only woke the screen, or came too late for its page */
    int x, y, from_x, from_y;
    uint64_t since, last;
    int dx, dy;
    bool swiped; /* a finished stroke waits for take_stroke */
    bool seeking; /* on the progress bar */
    bool on_volume; /* it slides that, or the light */
    enum { PULL_NOT, PULL_MAYBE, PULL_ON } pull; /* it came down at the top rim, and may bring the panel; it has brought it */
    bool on_dim;  /* the screen was dim: who touches it then may only want to see it, so nothing is sought */
    int still_x, still_y; /* the place where it lies, */
    uint64_t still;       /* and since when */
} hand;

#define REST_MS 60000
#define REST_PIXELS 8 /* so much it may tremble */

/* Somebody fell asleep with a finger on the screen: that doesn't count as use any more, until it moves. */
static bool hand_rests(void)
{
    return now_ms() - hand.still >= REST_MS;
}

static void use(void);

static bool too_early(int x, int y);
static void take_stroke(void);
static void hint_hide(void);
static bool panel_moves(void);
static void panel_press(void);
static void panel_follow(void);
static void panel_release(void);

/* It lies there and shows the time, for who wants that while it is charged. */
static bool on_table(void)
{
    return lock_stays && lock_on && charged;
}

/* The dark screen comes back, and it comes back locked, unless it has only just gone dark. */
static void light_up(const char *who)
{
    if (!locked && lock_on && now_ms() - power_dark_since() >= (uint64_t)lock_after * 1000) {
        locked = true;
        guard_soon("locked: %s woke the screen", who);
    }
    if (locked)
        hint_hide();
    dirty |= locked;
    power_wake(locked); /* the page that was open isn't to be seen first */
}

bool ui_touch(bool down, int x, int y)
{
    power_finger(down);
    if (down) {
        bool dim = power_screen_dim(), lit = !power_screen_off();
        if (!hand.down || hypot(x - hand.still_x, y - hand.still_y) > REST_PIXELS) {
            hand.still_x = x;
            hand.still_y = y;
            hand.still = now_ms();
        }
        if (!hand_rests()) {
            use();
            if (!locked) /* there, cloth that rubs over it must not keep the light on */
                power_touch();
        }
        if (!hand.down) { /* what still lies on it when it goes dark is no new touch */
            take_stroke(); /* both may have waited while the app was busy */
            if (!lit)
                light_up("a touch");
            else if (locked && on_table())
                power_touch();
            hand.swallowed = !lit || panel_moves() || too_early(x, y);
            hand.on_dim = dim;
            hand.from_x = x;
            hand.from_y = y;
            hand.since = now_ms();
            hand.seeking = hand.on_volume = false;
            travel = 0;
            panel_press();
        }
        hand.last = now_ms();
        hand.x = x;
        hand.y = y;
        int far = (int)hypot(x - hand.from_x, y - hand.from_y);
        travel = far > travel ? far : travel;
        panel_follow();
    } else if (hand.down) {
        hand.dx = hand.x - hand.from_x;
        hand.dy = hand.y - hand.from_y;
        hand.swiped = !hand.swallowed && hand.pull != PULL_ON && now_ms() - hand.since < (locked ? 4000 : 1500); /* the words on the locked screen move along, which invites to take one's time */
        panel_release();
    }
    bool pass = !hand.swallowed && !locked && hand.pull != PULL_ON;
    hand.down = down;
    if (!down)
        hand.swallowed = false;
    return pass;
}

/* Did the finger come in from the left rim? The screen is round, so the rim lies further in at the top and bottom. */
static bool from_left_rim(void)
{
    enum { RIM = 56 };
    double up = hand.from_y - 180;
    return hand.from_x < 180 - sqrt(fmax(0, 180 * 180 - up * up)) + RIM;
}

/* So quick and so far to the side that it was meant for the song, not for a place in it. */
static bool flicked(void)
{
    return hand.last - hand.since < 250 && abs(hand.x - hand.from_x) >= 50;
}

/* ---- what is on the screen ---- */

static lv_obj_t *page;
static struct parts {
    lv_obj_t *now, *left, *bar, *knob, *shift, *text, *password, *more[2], *caret, *play, *mini_play, *ring, *level, *hint, *clock, *day;
    lv_obj_t *lit, *unlit, *number[2]; /* of the light in the panel: the bright part and the rest, and how much it says on each */
    bool night;       /* it is that of the night */
    lv_obj_t *dial, *plate; /* of the locked screen: the hands instead of a clock, and what lies under the day */
    int face;         /* which one is there */
    bool sample;      /* nobody knows the time: it only shows what that would look like */
    int angle;        /* of the ring */
    int hint_at;      /* where the words on the locked screen rest */
    int sign, words;  /* what the page of the lyrics says about their translation, and for which of them */
    bool facts;       /* the page tells how fast the song goes out: */
    int rate;
    char minutes[60]; /* of the sleep timer, as shown */
} view;
static picture back_picture, mini_picture;
static uint64_t waits_for; /* the page needs this big cover */
static int32_t scrub = -1;

static struct {
    lv_obj_t *obj, *label, *level;
    uint64_t until;
    bool hint;  /* of no use once a card was turned */
    bool limit; /* it says that the volume goes no higher */
    bool soon;  /* it says that the Disc turns off, and goes when that isn't true any more */
    bool undo;  /* a tap on it puts back what was taken out */
} note_pill;

static void go(screen_id s);
static void go_back(int unused);
static void play_track(int i, int32_t position, bool start);
static void toggle(int unused);

static void toast_hide(void)
{
    if (note_pill.obj)
        lv_obj_del(note_pill.obj);
    memset(&note_pill, 0, sizeof(note_pill));
}

/* What a page says about itself goes along with it. */
static void hint_hide(void)
{
    if (note_pill.hint)
        toast_hide();
}

/* Where the time stands on the locked screen, a note comes below it. */
static int note_top(void)
{
    static const int below[FACE_COUNT] = {[FACE_DIGITS] = 192, [FACE_HANDS] = 230, [FACE_COVER] = 44, [FACE_RECORD] = 230};
    return locked && (view.clock || view.dial) ? below[view.face] : 44;
}

/* It goes along when that page comes or goes. */
static void note_move(void)
{
    if (note_pill.obj)
        lv_obj_set_y(note_pill.obj, (lv_coord_t)(note_top() + 2));
}

static void toast(const char *s)
{
    toast_hide();
    if (power_screen_off())
        return;
    lv_point_t size;
    lv_txt_get_size(&size, s, font(F18B), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    bool more = strchr(s, '\n'); /* it says two things */
    int w = size.x + 40 > 260 ? 260 : size.x + 40, rows = 1 + more + (draw_is_larger() && size.x > 236);
    note_pill.obj = filled(lv_layer_top(), 180 - w / 2, note_top() + 2, w, rows == 1 ? 46 : rows * tall(F18B) + 14, 23, 0xFFFFFF);
    lv_obj_center(words(note_pill.obj, 0, 0, w - 24, rows, F18B, 0x000000, s));
    note_pill.until = now_ms() + (more ? 3000 : 1800);
}

#define SOON_MS 5000  /* so long it is said to who turns up that the Disc turns off soon, */
#define LAST_MS 15000 /* and to everybody before it does */

/* Something is said that goes by itself in a moment, and not for as long as something is waited for. */
static bool is_said(void)
{
    return note_pill.obj && note_pill.until <= now_ms() + LAST_MS;
}

/* Somebody is there: the time without use begins anew. */
static void use(void)
{
    used = now_ms();
    if (nap.told > used + SOON_MS)
        nap.told = used + SOON_MS;
}

/* For what must not be missed: when nobody can see it now, it comes with the light. */
static char unseen[100];
static bool of_song; /* it is about the song that plays, so it goes with it */

static void toast_kept(const char *s)
{
    bool nobody = power_unwatched();
    snprintf(unseen, sizeof(unseen), "%s", nobody ? s : "");
    of_song = false;
    if (!nobody) /* in the dim light of the night it would only be bright */
        toast(s);
}

static void set_volume(int value);

static void open_volume(int unused)
{
    (void)unused;
    note_pill.until = 0; /* gone at the next step; it is the one that was tapped */
    if (screen != S_VOLUME && screen != S_LOUD && screen != S_KEYS)
        go(S_VOLUME);
}

/* A finger that comes down here means the volume: it doesn't change the song. */
static void volume_held(lv_event_t *e)
{
    (void)e;
    hand.on_volume = true;
}

#define VOLUME_TRACK 240 /* pixels from silent to full */
#define VOLUME_KNOB 34

/* On its own page it can be slid. Elsewhere it is only shown for a moment, and a tap leads to that page. */
static void volume_show(void)
{
    char s[8];
    int value = volumes[way()];
    snprintf(s, sizeof(s), "%d", value);
    if (screen == S_VOLUME && !locked) {
        if (!view.level) { /* not built yet */
            dirty = true;
            return;
        }
        set_words(view.text, s);
        lv_obj_set_width(view.level, (lv_coord_t)(value * VOLUME_TRACK / 100));
        lv_obj_set_x(view.knob, (lv_coord_t)(60 + value * VOLUME_TRACK / 100 - VOLUME_KNOB / 2));
        return;
    }
    if (!note_pill.level) {
        toast_hide();
        note_pill.obj = solid(button(lv_layer_top(), 76, note_top() - 2, 208, 54, open_volume, 0), 0xFFFFFF);
        lv_obj_set_style_radius(note_pill.obj, 27, 0);
        lv_obj_add_event_cb(note_pill.obj, volume_held, LV_EVENT_PRESSED, NULL);
        lv_obj_align(icon(note_pill.obj, IC_VOLUME_UP, I26, 0x000000), LV_ALIGN_LEFT_MID, 16, 0);
        filled(note_pill.obj, 52, 24, 94, 6, 3, 0xC9C2C5);
        note_pill.level = filled(note_pill.obj, 52, 24, 94, 6, 3, 0x000000);
        note_pill.label = words(note_pill.obj, 150, 14, 50, 1, F21X, 0x000000, s);
    }
    set_words(note_pill.label, s);
    lv_obj_set_width(note_pill.level, (lv_coord_t)(value * 94 / 100));
    note_pill.until = now_ms() + 1800;
}

/* The volume follows the way the finger went, not the place it touched: a stray tap must never make it loud. */
static void volume_event(lv_event_t *e)
{
    static int from;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED && !from_left_rim()) { /* from the rim it leads back, as everywhere */
        from = volumes[way()];
        hand.on_volume = true;
    }
    if (!hand.on_volume)
        return;
    int value = from + (hand.x - hand.from_x) * 100 / VOLUME_TRACK;
    value = value < 0 ? 0 : value > 100 ? 100 : value;
    if (value != volumes[way()])
        set_volume(value);
}

/* One by one. Held, it goes on by itself, and then the finger that leaves is no tap any more. */
static int nudged;

static void nudge_volume(int by)
{
    if (!nudged)
        set_volume(volumes[way()] + by);
    nudged = 0;
}

static void nudge_held(lv_event_t *e)
{
    nudged = lv_event_get_code(e) == LV_EVENT_PRESSED ? 0 : nudged + 1;
    if (nudged)
        set_volume(volumes[way()] + (int)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e)));
}

static void nudge_button(int x, const char *symbol, int by)
{
    lv_obj_t *o = icon_button(page, x, 242, 64, symbol, I34, colors.ink, nudge_volume, by);
    lv_obj_add_event_cb(o, nudge_held, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(o, nudge_held, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(o, nudge_held, LV_EVENT_LONG_PRESSED_REPEAT, NULL);
}

static void clock_text(char *out, size_t size, int32_t ms)
{
    int s = ms / 1000;
    if (s >= 3600)
        snprintf(out, size, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else
        snprintf(out, size, "%d:%02d", s / 60, s % 60);
}

/* The big picture of a song and the one that plays; NULL while it loads. */
static cover_job job_for(int t);
static const cover *big_cover(int t)
{
    cover_job jobs[2] = {job_for(t), job_for(current)};
    if (!jobs[0].id)
        return NULL;
    covers_want(true, jobs, jobs[1].id && jobs[1].id != jobs[0].id ? 2 : 1);
    const cover *c = covers_get(true, jobs[0].id);
    waits_for = c ? 0 : jobs[0].id;
    return c;
}

static int32_t position(void)
{
    return trouble ? stopped_at : player_get().position_ms;
}

static const char *title_of(const char *s) { return *s ? s : text(T_NO_TITLE); }
static const char *artist_of(const char *s) { return *s ? s : text(T_NO_ARTIST); }
static const char *album_of(const char *s) { return *s ? s : text(T_NO_ALBUM); }

/* ---- saving ---- */

static unsigned int queue_kept; /* as it is in the file */
static struct {
    bool on;               /* somebody wants to be told about a newer version; nobody is asked before that */
    int64_t known;         /* when that was asked last, in seconds since 1970 */
    char version[16];      /* the newer one that was there then, or empty */
    uint64_t opened, asked; /* the app, and the last try */
    bool alone;            /* in this visit the Wi-Fi was switched on for it already */
    int visits;            /* of a minute or more, since then or since it was tried */
    bool counted;          /* this one is among them */
} notice;

static void save(void)
{
    saved_state s = {.position_ms = position(), .playing = playing || bt_first, .on_lyrics = screen == S_LYRICS || (screen == S_QUICK && depth && trail[depth - 1].id == S_LYRICS), .volume = volumes[0], .far_volume = volumes[1], .usb_volume = ear.remembered ? ear.wanted : volumes[2], .color = color_choice, .replay_gain = replay_gain, .preamp = preamp_db, .custom_ground = custom_palette.ground, .custom_ink = custom_palette.ink, .custom_accent = custom_palette.accent, .custom_dim = custom_palette.dim, .ears = ears, .eq = cable_eq, .cross = cable_cross,
                     .shuffle = queue_shuffle(), .carry_on = carries, .lock = lock_on, .lock_shows = lock_shows, .lock_after = lock_after, .lock_face = lock_face, .lock_stays = lock_stays, .dark_after = dark_after, .lyrics_dark = lyrics_dark, .lyrics_back = lyrics_back, .lyrics_size = lyrics_size, .translated = translated, .translate = translate_on, .menu_large = menu_large, .album_sort = (int)album_sort, .song_sort = (int)song_sort, .night = (int)night, .night_from = night_from, .night_to = night_to, .night_light = night_light, .light = own_light, .light_then = own_light ? power_of_disc() : 0, .battery_mah = cell_mah(), .used = {usage_of(0), usage_of(1), usage_of(2)}, .online = online_on, .spare = spare_on, .disc_wifi = disc_wifi, .notice = notice.on, .notice_known = notice.known, .notice_visits = notice.visits, .repeat = (int)queue_repeat(), .source = (int)playing_from.kind, .source_since = (int)playing_from.since};
    snprintf(s.path, sizeof(s.path), "%s", song.path);
    snprintf(s.source_name, sizeof(s.source_name), "%s", playing_from.name);
    snprintf(s.bluetooth, sizeof(s.bluetooth), "%s", last_bt);
    snprintf(s.zone, sizeof(s.zone), "%s", own_zone ? own_zone->name : "");
    snprintf(s.notice_version, sizeof(s.notice_version), "%s", notice.version);
    queue_order o = queue_mixed();
    s.list_at = queue_home();
    s.order_seed = o.seed, s.order_first = o.first, s.order_count = o.count;
    if (chosen_lang >= 0)
        snprintf(s.lang, sizeof(s.lang), "%s", lang_tags[chosen_lang]);
    store_save(&s);
    saved_at = now_ms();
    /* A queue that was arranged by hand can't be made anew from where its songs came from. */
    if (queue_kept != queue_changes() && lib) {
        char path[700];
        store_path("antrean", path, sizeof(path));
        if (queue_arranged() && queue_write(path, lib))
            queue_kept = queue_changes();
        else if ((!unlink(path) || errno == ENOENT) && !queue_arranged()) /* better none than one that isn't true any more */
            queue_kept = queue_changes();
    }
}

/* ---- collections of songs ---- */

static groups artists, genres;
static int *all_songs; /* sorted by all_sorted */
static sort_by all_sorted;

/* How all songs are sorted is part of what they are played from, so a queue can be put together again as it was. */
static const char *const sort_words[SORTS] = {"", "artis", "tahun", "terbaru"};

static sort_by sort_of(const source *from)
{
    for (int i = 0; i < SORTS; ++i)
        if (!strcmp(from->name, sort_words[i]))
            return (sort_by)i;
    return SORT_NAME;
}

static void forget_groups(void)
{
    groups_free(&artists);
    groups_free(&genres);
    free(all_songs);
    all_songs = NULL;
    search_forget();
}

static const groups *groups_of(group_kind kind)
{
    groups *g = kind == BY_ARTIST ? &artists : &genres;
    if (!g->list)
        *g = library_groups(lib, kind);
    return g;
}

/* The group a song is really in: "A feat. B" is under A. NULL when the song doesn't say. */
static const group *group_of(group_kind kind, int t)
{
    const groups *g = groups_of(kind);
    for (int i = 0; i < g->count; ++i)
        for (int n = 0; g->list[i].name[0] && n < g->list[i].count; ++n)
            if (g->list[i].tracks[n] == t)
                return &g->list[i];
    return NULL;
}

static const group *group_named(group_kind kind, const char *name)
{
    const groups *g = groups_of(kind);
    for (int i = 0; i < g->count; ++i)
        if (!strcasecmp(g->list[i].name, name))
            return &g->list[i];
    return NULL;
}

static int *copy_of(const int *in, int count)
{
    int *out = malloc(sizeof(int) * (size_t)(count + 1));
    if (out && count)
        memcpy(out, in, sizeof(int) * (size_t)count);
    return out;
}

static int *gather(const source *from, int *count)
{
    *count = 0;
    int *out = NULL;
    if (!lib)
        return NULL;
    switch (from->kind) {
    case FROM_ALL:
        if (!all_songs || all_sorted != sort_of(from)) {
            free(all_songs);
            all_sorted = sort_of(from);
            all_songs = library_songs_by(lib, all_sorted);
        }
        *count = all_songs ? lib->track_count : 0;
        return copy_of(all_songs, *count);
    case FROM_ALBUM: {
        int t = library_find(lib, from->name);
        if (t < 0)
            return NULL;
        const album *a = &lib->albums[lib->tracks[t].group];
        out = malloc(sizeof(int) * (size_t)a->count);
        for (int i = 0; out && i < a->count; ++i)
            out[(*count)++] = a->first + i;
        return out;
    }
    case FROM_ARTIST:
    case FROM_GENRE: {
        const group *g = group_named(from->kind == FROM_ARTIST ? BY_ARTIST : BY_GENRE, from->name);
        *count = g ? g->count : 0;
        return g ? copy_of(g->tracks, g->count) : NULL;
    }
    case FROM_LIST: return lists_tracks(lists_find(from->name), lib, count);
    case FROM_LIKES: return likes_tracks(lib, count);
    case FROM_SEARCH: return search_songs(lib, from->name, count, NULL);
    case FROM_NEW: return library_newest(lib, 100, count);
    case FROM_OFTEN: return plays_tracks(lib, 50, from->since, count);
    case FROM_FOLDER: return folders_tracks(lib, from->name, count);
    case FROM_STARS: return stars_tracks(lib, 4, count);
    case FROM_COLD: return plays_cold(lib, 30, 200, count);
    }
    return NULL;
}

/* The songs of a source in its own order, and never a number without them; caller frees. */
static int *collect(const source *from, int *count)
{
    int *out = gather(from, count);
    if (!out)
        *count = 0;
    return out;
}

static uint64_t art_of(int t)
{
    if (!lib || t < 0 || t >= lib->track_count)
        return 0;
    const track *first = &lib->tracks[lib->albums[lib->tracks[t].group].first];
    uint64_t h = hash_text(first->path) ^ (uint64_t)first->mtime * 31 ^ (uint64_t)first->size;
    return h ? h : 1;
}

static const char *art_path(int t)
{
    return lib->tracks[lib->albums[lib->tracks[t].group].first].path;
}

static cover_job job_for(int t)
{
    cover_job j = {.id = art_of(t)};
    if (j.id)
        snprintf(j.path, sizeof(j.path), "%s", art_path(t));
    return j;
}

/* ---- playing ---- */

static void fetch_lyrics(bool online, bool again)
{
    online = online && online_on;
    static lyrics_song ahead[AHEAD];
    int count = 1;
    ahead[0] = song;
    for (int k = 1; online && lib && k < AHEAD && k < queue_count(); ++k) {
        int next = queue_peek(k);
        if (next < 0 || next >= lib->track_count)
            break;
        const track *t = &lib->tracks[next];
        lyrics_song *s = &ahead[count++];
        snprintf(s->path, sizeof(s->path), "%s", t->path);
        snprintf(s->title, sizeof(s->title), "%s", t->title);
        snprintf(s->artist, sizeof(s->artist), "%s", t->artist);
        snprintf(s->album, sizeof(s->album), "%s", t->album);
        s->duration_ms = t->duration_ms;
    }
    lyric_state = LYR_SEARCHING;
    lyrics_request(ahead, count, online, again);
}

/* Words without times are shown too, but better ones are still welcome. */
static bool timed(void)
{
    return lines && !lines->plain;
}

static void sheet_close(void);

static const char *bt_name(const char *address)
{
    for (int i = 0; i < bt.count; ++i)
        if (!strcasecmp(bt.list[i].address, address))
            return bt.list[i].name;
    return address;
}

/* Words that are late in the headphones are late for every song, so that is remembered for the headphones. */
static const char *far_name(void)
{
    static char name[40];
    snprintf(name, sizeof(name), "bluetooth:%s", routed);
    return name;
}

/* What the sound goes to, under a name that no song has; empty for the sockets, which can't tell what is in them. */
static const char *sound_name(void)
{
    static char name[100];
    snprintf(name, sizeof(name), "usb:%s", usb.name);
    return way() == 2 ? name : way() == 1 ? far_name() : "";
}

static void use_eq(void);

/* Each pair of headphones and each DAC has its own equalizer and crossfeed, once something was chosen for it. */
static void own_sound(void)
{
    int was = eq_choice, was_cross = cross;
    eq_choice = cable_eq;
    cross = cable_cross;
    if (way())
        store_sound(sound_name(), &eq_choice, &cross);
    if (eq_choice != was)
        use_eq();
    if (cross != was_cross)
        eq_cross(cross);
    if (eq_choice != was || cross != was_cross)
        guard_soon("sound: equalizer %d, crossfeed %d", eq_choice, cross);
}

static void keep_sound(void)
{
    if (way())
        store_set_sound(sound_name(), eq_choice, cross);
    else {
        cable_eq = eq_choice;
        cable_cross = cross;
    }
}

static int timing(void)
{
    return shift + (way() == 1 ? far_shift : 0);
}

static void keep_timing(void)
{
    if (tuning == TUNE_SONG)
        store_set_shift(song.path, shift);
    else if (tuning == TUNE_FAR && way() == 1)
        store_set_shift(far_name(), far_shift);
    tuning = TUNE_NOT;
}

/* A song counts once half of it, or four minutes, was really heard: what was skipped wasn't, and a pause isn't music. */
static int32_t heard_enough(void)
{
    return song.duration_ms <= 0 ? 60000 : song.duration_ms > 480000 ? 240000 : song.duration_ms / 2;
}

static struct {
    int y, line; /* how far words without times were read; y is -1 when their size has changed */
    int top;     /* the line under the title, which may be taller than the page, */
    float part;  /* and how much of it has gone by */
    bool asked;  /* the listener asked for better ones and wants to know how that went */
} reading;

static struct {
    bool in_file;  /* the words came with a translation of their own */
    bool there;    /* there is one for some of them at least, from wherever */
    bool asked;    /* these words were handed over, to find what was kept for them */
    language into; /* in this language */
    bool meant;    /* the page that asks for leave was opened for them */
    int serial;    /* another number for other words */
    uint64_t heeds; /* from then on a tap on their sign counts again */
} translation;

static bool has_second(const lrc *l)
{
    for (int i = 0; l && i < l->count; ++i)
        if (l->lines[i].also)
            return true;
    return false;
}

#define TWICE_MS 1000 /* a second tap so soon belongs to the first, */
#define SEEN_MS 400   /* and one right after the sign changed by itself to what stood there before */

static void take_lines(lrc *l)
{
    if (translation.asked && l) /* other words for the same song: nobody reads the old ones any more */
        translate_leave();
    if (translation.asked)
        translate_song(NULL, translation.into);
    translation.asked = translation.meant = false;
    ++translation.serial;
    translation.heeds = now_ms() + SEEN_MS;
    translation.in_file = translation.there = has_second(l);
    sheet_close(); /* the page still shows the old words until it is built again */
    lrc_free(lines);
    lines = l;
    reading.y = reading.line = reading.top = 0;
    reading.part = 0;
    dirty = true;
}

/* So much more of this song was heard, for the summary of the month. */
static void tell_month(bool once)
{
    months_heard(song.path, (int)(listened.ms - listened.told), once);
    listened.told = listened.ms;
}

/* Another song is the current one. The player is told in play_track, or went on to it by itself. */
static void take_song(int i, int32_t at, bool start)
{
    const track *t = &lib->tracks[i];
    bool same = !strcmp(song.path, t->path), goes_on = same && at > 0; /* after the headphones or the card were gone */
    tell_month(false);
    if (tuning) /* another song while the timing row is open: what was set stays with the song it was set for */
        keep_timing();
    current = i;
    snprintf(song.path, sizeof(song.path), "%s", t->path);
    snprintf(song.title, sizeof(song.title), "%s", t->title);
    snprintf(song.artist, sizeof(song.artist), "%s", t->artist);
    snprintf(song.album, sizeof(song.album), "%s", t->album);
    song.duration_ms = t->duration_ms;
    trouble = FINE;
    playing = start;
    stopped_at = at;
    scrub = -1;
    shift = store_shift(song.path);
    if (of_song)
        unseen[0] = '\0';
    if (!goes_on && !(same && translation.asked && translate_get() == TRANSLATE_BUSY)) /* it begins again, and the words stay for what is being fetched */
        take_lines(NULL);
    if (!goes_on)
        memset(&listened, 0, sizeof(listened));
    dirty = true; /* the page may still tell about the trouble */
    reading.asked = false;
    fetch_lyrics(false, false);
}

static bool began_alone; /* the song that plays: nobody chose to hear it from its beginning */

/* A long song goes on there when it is chosen again, unless it was as good as over, or had hardly begun and that was somebody's wish. */
static void keep_place(const char *path, int32_t length, int32_t at)
{
    if (length >= LONG_MS && (at >= 60000 || !began_alone))
        store_set_place(path, at >= 60000 && at < length - 60000 ? at : 0);
}

static void play_track(int i, int32_t at, bool start)
{
    if (!lib || i < 0 || i >= lib->track_count)
        return;
    if (strcmp(song.path, lib->tracks[i].path))
        keep_place(song.path, song.duration_ms, position());
    began_alone = false;
    take_song(i, at, start);
    bt_first &= !start;
    serial = player_play(song.path, at, !start);
    turns = player_get().turns;
    told[0] = '\0';
    save();
}

static void toast_time(int id, int32_t ms)
{
    char s[100], at[24];
    clock_text(at, sizeof(at), ms);
    snprintf(s, sizeof(s), text(id), at);
    toast_kept(s);
    of_song = true;
    note_pill.until += 1200;
}

/* The one of the queue that somebody wants to hear now. When its turn comes by itself, a long song starts at its beginning. */
static void play_chosen(void)
{
    int t = queue_current();
    bool same = lib && t >= 0 && t < lib->track_count && !strcmp(song.path, lib->tracks[t].path);
    if (same) /* it plays already: from here it goes on */
        keep_place(song.path, song.duration_ms, position());
    int32_t at = lib && t >= 0 && t < lib->track_count && lib->tracks[t].duration_ms >= LONG_MS ? store_place(lib->tracks[t].path) : 0;
    play_track(t, at, true);
    listened.counted |= at && at >= heard_enough(); /* the last time */
    if (at)
        toast_time(T_GOES_ON_FROM, at);
}

/* ---- going on ---- */

#define CARRY_MOST 20
#define CARRY_AHEAD_MS 20000 /* early enough to go on without a break */

/* What was taken out of the queue by hand isn't wanted: it doesn't come back by itself. */
static uint64_t unwanted[32];
static int unwanted_count;

static int carry_from(const int *tracks, int count, bool *used, int most)
{
    int *left = malloc(sizeof(int) * (size_t)(count + 1)), n = 0, taken = 0;
    for (int i = 0; left && i < count; ++i) {
        int t = tracks ? tracks[i] : i;
        if (!used[t])
            left[n++] = t;
    }
    for (; taken < most && n > 0; ++taken) {
        int k = rand() % n, t = left[k];
        left[k] = left[--n];
        if (!queue_append(t))
            break;
        used[t] = true;
    }
    free(left);
    return taken;
}

/* The queue is nearly over. Songs like the last one follow: half of them by the same artist, the rest of the same genre,
 * or any when there are none. Never one that is in the queue already, so this ends when everything was played. */
static void carry_on(void)
{
    if (!carries || !lib || current < 0 || queue_repeat() != REPEAT_OFF || queue_at() + 1 < queue_count())
        return;
    bool *used = calloc((size_t)lib->track_count, sizeof(bool));
    if (!used)
        return;
    for (int i = 0; i < queue_count(); ++i)
        used[queue_track(i)] = true;
    for (int i = 0; unwanted_count && i < lib->track_count; ++i) {
        uint64_t name = hash_text(lib->tracks[i].path);
        for (int k = 0; k < unwanted_count && k < (int)ARRAY_LEN(unwanted); ++k)
            used[i] |= unwanted[k] == name;
    }
    const group *artist = group_of(BY_ARTIST, current), *genre = group_of(BY_GENRE, current);
    int n = artist ? carry_from(artist->tracks, artist->count, used, CARRY_MOST / 2) : 0;
    n += genre ? carry_from(genre->tracks, genre->count, used, CARRY_MOST - n) : 0;
    if (!n)
        n = carry_from(NULL, lib->track_count, used, CARRY_MOST);
    free(used);
    if (n) {
        guard_soon("queue: %d songs like the last one follow", n);
        dirty |= screen == S_QUEUE || screen == S_ARRANGE;
    }
}

/* Tells the player what follows, so there is no silence in between. */
static void look_ahead(void)
{
    int32_t length = song.duration_ms;
    if (current >= 0 && playing && !trouble && !nap.at_end && length > 0 && position() > length - CARRY_AHEAD_MS)
        carry_on();
    int t = current >= 0 && !trouble && !nap.at_end ? queue_next() : -1;
    const char *path = lib && t >= 0 && t < lib->track_count ? lib->tracks[t].path : "";
    if (strcmp(path, told)) {
        snprintf(told, sizeof(told), "%s", path);
        player_next(told);
    }
}

static void step_song(int by, bool ended)
{
    if (!lib || current < 0)
        return;
    if (by > 0)
        carry_on();
    else if (!queue_at() && queue_repeat() != REPEAT_ALL) { /* nothing comes before the first one */
        int32_t was = position();
        play_track(current, 0, playing);
        if (song.duration_ms >= LONG_MS && was >= 60000) /* in case that was a mistake */
            toast_time(T_FROM_START, was);
        return;
    }
    int t = queue_step(by, ended);
    if (t >= 0 && !ended)
        play_chosen();
    else if (t >= 0) {
        play_track(t, 0, playing);
        began_alone = true;
    } else if (queue_jump(0)) /* the end: ready to start over */
        play_track(queue_current(), 0, false);
}

static void next_song(int unused)
{
    (void)unused;
    step_song(1, false);
}

static void previous_song(int unused)
{
    (void)unused;
    if (!trouble && player_get().position_ms > RESTART_MS) {
        player_seek(0);
        if (!playing)
            save();
    } else
        step_song(-1, false);
}

static void show_time(int32_t at);

/* The player shows this at once and gets there in its own time, so the next jump starts from there. */
static void jump(int ms)
{
    if (current < 0 || trouble)
        return;
    int32_t to = position() + ms, last = song.duration_ms - 1000;
    to = to < 0 ? 0 : to > last ? last : to;
    player_seek(to);
    show_time(to);
    if (!playing)
        save();
}

static void show_playing(void)
{
    lv_obj_t *const both[] = {view.play, view.mini_play};
    for (int i = 0; i < 2; ++i)
        if (both[i])
            set_words(both[i], playing ? IC_PAUSE : IC_PLAY_ARROW);
}

static void toggle(int unused)
{
    (void)unused;
    if (current < 0)
        return;
    playing = !playing;
    bt_first = bt_left.by_itself = false;
    bt_left.until = 0;
    if (trouble || player_get().state == PLAYER_ENDED)
        play_track(current, position(), playing);
    else
        player_pause(!playing);
    show_playing();
    save();
}

/* ---- what was listened to lately ---- */

static recent_source recent[STORE_RECENT];
static int recent_count;
static bool same_source(const source *a, const source *b);

static source recent_at(int i)
{
    source s = {.kind = (source_kind)recent[i].kind};
    snprintf(s.name, sizeof(s.name), "%s", recent[i].name);
    return s;
}

static void remember(const source *from)
{
    source now = *from;
    size_t n = strlen(now.name);
    if (now.kind == FROM_FOLDER && n > 1 && now.name[n - 1] == '/') /* its page is the same */
        now.name[n - 1] = '\0';
    if (now.kind == FROM_ALL)
        now.name[0] = '\0';
    int i = 0;
    while (i < recent_count) {
        source s = recent_at(i);
        if (same_source(&s, &now))
            break;
        ++i;
    }
    if (!i && recent_count)
        return;
    if (i == recent_count && recent_count < STORE_RECENT)
        ++recent_count;
    i -= i == STORE_RECENT;
    memmove(recent + 1, recent, sizeof(recent[0]) * (size_t)i);
    recent[0].kind = now.kind;
    snprintf(recent[0].name, sizeof(recent[0].name), "%s", now.name);
    store_set_recent(recent, recent_count);
}

/* These songs of a source are next, from the given place on, or from any place when shuffled and start is -1. */
static bool queue_from(const source *from, const int *tracks, int count, int start)
{
    bool ok = tracks && count && queue_set(tracks, count, start >= 0 ? start : queue_shuffle() ? rand() % count : 0);
    if (ok) {
        playing_from = *from;
        playing_from.since = plays_now();
        remember(from);
        unwanted_count = 0;
        if (note_pill.undo) /* it was another queue */
            toast_hide();
    }
    return ok;
}

static bool same_source(const source *a, const source *b)
{
    if (a->kind != b->kind)
        return false;
    if (a->kind == FROM_FOLDER) { /* with the folders in it or without, its page is the same */
        size_t x = strlen(a->name), y = strlen(b->name);
        x -= x && a->name[x - 1] == '/';
        y -= y && b->name[y - 1] == '/';
        return x == y && !strncmp(a->name, b->name, x);
    }
    if (a->kind != FROM_ALBUM)
        return a->kind == FROM_ALL || a->kind == FROM_LIKES || !strcasecmp(a->name, b->name);
    int x = library_find(lib, a->name), y = library_find(lib, b->name);
    return x >= 0 && y >= 0 && lib->tracks[x].group == lib->tracks[y].group;
}

/* The songs that follow a list by themselves don't belong to it any more. */
static bool plays_this(const source *from)
{
    return current >= 0 && !queue_added() && same_source(from, &playing_from);
}

static void retry_sound(int unused)
{
    (void)unused;
    play_track(current, stopped_at, true);
}

/* The Disc's own limit, as the volume counts here. For the sockets it was always taken by the steps of the SDK's example, and it has to
 * stay as loud as it was. A DAC gets every bit at 100: there the limit is not for headphones. */
static int loudest(int where)
{
    return where == 2 ? 100 : where == 1 ? disc.loudest : ao_volume_before_14(disc.loudest);
}

static void loudness(int value)
{
    if (way() == 2)
        ao_set_usb_volume(value);
    else if (way() == 1)
        ao_set_far_volume(value);
    else
        ao_set_volume(value);
}

/* After the music was faded out. The sound may go another way by now, so it is all of them. */
static void loud_again(void)
{
    nap.quiet = false;
    ao_set_volume(volumes[0]);
    ao_set_far_volume(volumes[1]);
    ao_set_usb_volume(volumes[2]);
}

/* Or a key that changes nothing more would seem to be broken. */
static void limit_show(int most)
{
    if (!note_pill.limit) {
        char s[60];
        snprintf(s, sizeof(s), text(T_VOLUME_LIMIT), most);
        toast(s);
        note_pill.limit = true;
    }
    note_pill.until = now_ms() + 1800;
}

static void set_volume(int value)
{
    int most = loudest(way());
    bool too_much = value > most && most < 100;
    value = value < 0 ? 0 : value > most ? most : value;
    if (way() == 2 && value > EAR_LINE && (ears & EARS_USB) && !ear.sure) {
        if (!ear.remembered)
            ear.wanted = EAR_LINE + 1; /* a finger may have slid much farther: the rest is a new decision */
        ear.ask = screen != S_LOUD;
        value = EAR_LINE;
    } else if (way() == 2) {
        ear.wanted = 0;
        ear.remembered = ear.ask = false;
    }
    volumes[way()] = value;
    loudness(value);
    if (power_screen_off())
        return;
    if (!too_much || (screen == S_VOLUME && !locked))
        volume_show();
    if (too_much)
        limit_show(most);
}

/* ---- care for the ears ---- */

static void ear_forget(void)
{
    if (ear.remembered) /* never answered: ask again the next time */
        volumes[2] = ear.wanted;
    ear.sure = ear.ask = ear.remembered = false;
    ear.wanted = 0;
}

/* The sound goes to a DAC from now on, maybe another one or one whose volume was changed. */
static void ear_new(void)
{
    ear_forget();
    if ((ears & EARS_USB) && volumes[2] > EAR_LINE) {
        ear.wanted = volumes[2];
        ear.remembered = ear.ask = true;
        volumes[2] = EAR_LINE;
    }
    ao_set_usb_volume(volumes[2]);
}

static void ear_gone(void)
{
    ear_forget();
    if (screen == S_LOUD)
        go_back(0);
}

static void ear_yes(int unused)
{
    (void)unused;
    int value = ear.wanted;
    ear.sure = true;
    go_back(0);
    if (value && way() == 2)
        set_volume(value);
    save();
}

static void ear_no(int unused)
{
    (void)unused;
    go_back(0);
    save();
}

static void watch_ears(void)
{
    uint64_t now = now_ms(), gone = ear.seen ? now - ear.seen : 0;
    bool seen = !power_unwatched() && !on_photo;
    ear.seen = now;
    if (playing && !trouble) {
        ear.heard += gone;
        ear.rested = 0;
    } else if ((ear.rested += gone) >= EAR_REST_MS)
        ear.heard = ear.told = 0;
    if ((ears & EARS_REST) && playing && seen && !is_said() && ear.heard - ear.told >= EAR_LONG_MS) {
        ear.told = ear.heard;
        toast(text(T_EARS_NOW));
        note_pill.until = now + 5000;
    }
    if (ear.ask && seen && screen != S_KEYS && !hand.down) {
        ear.ask = false;
        if (way() == 2) {
            toast_hide();
            go(S_LOUD);
        }
    }
}

static report_facts facts(void)
{
    return (report_facts){hand.x, hand.y, lib ? lib->track_count : 0, lib ? lib->album_count : 0, settings_seen, *song.path ? path_name(song.path) : "-",
                          opt.app, system_lang};
}

/* The headphones or the DAC are gone: wait for the listener instead of playing out loud. */
static void lost(void)
{
    int32_t at = position();
    /* It went on by itself, and there was hardly anything to hear: the next time would be the same again, and so on until the battery is empty. */
    bool in_vain = bt_left.by_itself && bt_left.serial == serial && bt_left.turns == turns && abs(at - bt_left.from) < BT_HEARD_MS;
    bool cable = way() == 2, soon = way() == 1 && playing && !trouble && !bt_first && !in_vain;
    if (soon)
        snprintf(bt_left.address, sizeof(bt_left.address), "%s", routed);
    if (cable)
        ear_gone();
    if (tuning == TUNE_FAR)
        keep_timing();
    routed[0] = '\0';
    own_sound();
    ao_route("");
    if (current >= 0 && !trouble)
        play_track(current, at, false);
    bt_left.until = soon ? now_ms() + BT_SOON_MS : 0;
    bt_left.serial = serial;
    bt_left.in_vain = in_vain;
    bt_left.since = now_ms();
    toast_kept(text(cable ? T_USB_LOST : T_BT_LOST));
    dirty = true;
}

static void move_sound(const char *address);
static uint64_t report_due; /* 0: there is nothing to report */

/* So the reason is on the card without anybody having to ask for it. */
static void report_now(void)
{
    report_due = 0;
    report_facts f = facts();
    report_begin(&f);
}

static void fail(trouble_id what)
{
    static uint64_t reported;
    if (what == NO_SOUND && way() == 1 && bt_let_go) { /* their sound is gone before the system says that they are: it goes on without them */
        move_sound("");
        return;
    }
    if (what == NO_SOUND && way() == 1) {
        lost();
        bt_again();
        return;
    }
    if (what == NO_SOUND && way() == 2 && port_dac(NULL, 0) < 0) {
        lost();
        return;
    }
    if ((what == BAD_SONG || what == NO_SOUND) && (!reported || now_ms() - reported > 10000)) {
        reported = now_ms();
        report_due = reported + 300; /* the message is on the screen first */
    }
    stopped_at = player_get().position_ms;
    trouble = what;
    guard_soon("trouble %d", (int)what);
    if (what == BAD_SONG && playing && power_unwatched() && ++bad_in_a_row <= 5 && queue_count() > 1) {
        if (report_due)
            report_now(); /* it tells about this song */
        step_song(1, false); /* nobody is looking: just go on */
        return;
    }
    dirty = true;
    save();
}

/* ---- sleep timer ---- */

#define NAP_FADE_MS 12000

static bool nap_text(char *out, size_t size)
{
    uint64_t now = now_ms();
    *out = '\0';
    if (nap.at_end)
        snprintf(out, size, "%s", text(T_NAP_END));
    else if (nap.until)
        snprintf(out, size, text(T_NAP_MINUTES), nap.until > now ? (int)((nap.until - now + 59999) / 60000) : 1);
    return *out;
}

static void nap_off(void)
{
    nap.until = 0;
    nap.at_end = nap.over = false;
}

#define NAP_LAST_MS 60000 /* from there until the Disc goes off */

static void nap_ends(void)
{
    nap_off();
    nap.over = true;
    bt_first = false; /* headphones that turn up now find nothing to play */
    bt_left.until = 0;
    used = now_ms();
    nap.told = used + NAP_LAST_MS;
    charged = port_powered();
    if (charged || !opt.can_switch_off)
        toast_kept(text(T_NAP_DONE));
}

/* The music gets quieter over the last seconds and pauses, so it goes on from there the next day. */
static int watch_nap(int next)
{
    uint64_t now = now_ms();
    if (nap.quiet && (!nap.until || !playing) && player_get().state != PLAYER_PLAYING)
        loud_again();
    if (nap.quiet)
        next = next < 50 ? next : 50;
    if (!nap.until)
        return next;
    int64_t left = (int64_t)(nap.until - now);
    if (left <= 0) {
        nap_off();
        if (playing)
            toggle(0);
        nap_ends();
        dirty = true;
        return 1;
    }
    if (left > NAP_FADE_MS)
        return left - NAP_FADE_MS < next ? (int)(left - NAP_FADE_MS) + 1 : next;
    if (playing) {
        nap.quiet = true;
        loudness((int)(volumes[way()] * left / NAP_FADE_MS));
    }
    return next < 250 ? next : 250;
}

#define FETCH_LEAST 15 /* percent: with less in the battery, words on their way are no reason to stay on */
#define NAP_WAIT_MS 600000 /* so long a timer waits for the end of a song that doesn't play */

/* The Disc's own player switches the Disc off after its sleep timer, and when it wasn't used for as long as the Settings say.
 * It rests while this app is open, so that is done from here. */
static int watch_use(int next)
{
    static uint64_t looked;
    static bool fetches; /* and the battery is good for it */
    uint64_t now = now_ms();
    if (now - looked >= 1000) {
        looked = now;
        charged = port_powered();
        int left = lyrics_fetched().busy ? port_battery() : 0;
        fetches = left < 0 || left > FETCH_LEAST;
    }
    bool heard = playing && !trouble;
    if (heard)
        nap.over = false;
    if (heard || charged || (scanning && !scan_ready) || update_busy() || (!nap.over && !nap.at_end && fetches && lyrics_fetched().busy))
        used = now;
    int64_t limit = nap.over ? NAP_LAST_MS : (int64_t)disc.off_after * 1000;
    if (nap.at_end && (!limit || limit > NAP_WAIT_MS))
        limit = NAP_WAIT_MS;
    off_at = limit && opt.can_switch_off && !charged ? used + (uint64_t)limit : 0;
    if (!off_at || goes_off)
        return next;
    int64_t left = (int64_t)(off_at - now);
    if (left > 0)
        return left < next ? (int)left : next;
    guard_step("%s, and not used for %d s: the Disc is switched off", nap.over ? "the sleep timer is over" : nap.at_end ? "the sleep timer waits for a song that doesn't play" : "nothing plays", (int)(limit / 1000));
    power_dark();
    goes_off = done = true;
    return 1;
}

/* "The Disc turns off soon" is said for as long as it is true and somebody can see it: to who turns up after the sleep timer,
 * and once more at the end. */
static int tell_soon(int next)
{
    uint64_t now = now_ms(), last = off_at - LAST_MS;
    bool seen = off_at && !power_screen_off(), first = nap.over && now < nap.told, say = seen && (first || now >= last);
    if (say && !note_pill.obj) {
        toast(text(T_NAP_LAST));
        note_pill.soon = true;
    } else if (!say && note_pill.soon)
        toast_hide();
    if (note_pill.soon)
        note_pill.until = now + LAST_MS;
    if (!seen || now >= last)
        return next;
    int64_t left = (int64_t)((first && nap.told < last ? nap.told : last) - now);
    return left < next ? (int)left : next;
}

static void song_over(void)
{
    if (nap.at_end) { /* the next one waits at its beginning */
        nap_off();
        int t = queue_step(1, true);
        play_track(t >= 0 || !queue_jump(0) ? t : queue_current(), 0, false);
        nap_ends();
    } else
        step_song(1, true);
}

static void count_play(const player_status *p)
{
    uint64_t now = now_ms();
    if (listened.seen)
        listened.ms += now - listened.seen;
    listened.seen = current >= 0 && !trouble && p->serial == serial && p->state == PLAYER_PLAYING ? now : 0;
    if (!listened.counted && listened.ms >= (uint64_t)heard_enough()) {
        listened.counted = true;
        plays_count(song.path);
        tell_month(true);
    }
}

static void watch_player(void)
{
    player_status p = player_get();
    count_play(&p);
    if (p.serial != serial || trouble || current < 0)
        return;
    if (p.turns != turns) { /* the next song is heard already */
        turns = p.turns;
        int t = nap.at_end ? -1 : queue_next();
        if (t < 0 || hash_text(lib->tracks[t].path) != p.song) { /* changed in the last half second */
            song_over();
            return;
        }
        queue_step(1, true);
        keep_place(song.path, song.duration_ms, song.duration_ms);
        take_song(t, 0, playing);
        began_alone = true;
        told[0] = '\0'; /* it may have to go on with the same song once more */
        save();
    }
    if (p.duration_ms > 0 && p.duration_ms != song.duration_ms) {
        song.duration_ms = p.duration_ms;
        dirty = true;
    }
    if (p.state == PLAYER_PLAYING && p.position_ms > 3000)
        bad_in_a_row = 0;
    if (p.state == PLAYER_BAD_AUDIO)
        fail(NO_SOUND);
    if (p.state == PLAYER_BAD_FILE || (p.state == PLAYER_ENDED && playing)) {
        int next = queue_peek(1);
        if (!file_exists(song.path) && (next < 0 || !file_exists(lib->tracks[next].path)))
            fail(NO_CARD);
        else if (p.state == PLAYER_BAD_FILE)
            fail(BAD_SONG);
        else
            song_over();
    }
}

/* ---- navigation ---- */

/* Where a tap led to another page. The sign that leads back and those on the first page lie at the same place, and a second tap there
 * was meant for the first. */
static struct {
    int x, y;
    bool back;
    uint64_t at; /* that page is there; 0: not yet */
} led;

static void led_to(bool back)
{
    led.x = hand.x;
    led.y = hand.y;
    led.back = back;
    led.at = 0;
}

static bool tapped_twice(bool back, int ms)
{
    return led.back == back && abs(hand.x - led.x) < 40 && abs(hand.y - led.y) < 40 && (!led.at || now_ms() - led.at <= (uint64_t)ms);
}

static screen_id built;
static int built_depth; /* -1: what was built last is the locked screen */

/* Where a list stands belongs to the page it was made for. After a tap that leads on, `here` is the next one already, while the old
 * list is still there. */
static void keep_scroll(void)
{
    if (roll_open() && built_depth == depth && built == screen)
        here.scroll = roll_scroll();
}

static void go(screen_id s)
{
    led_to(false);
    keep_scroll();
    if (depth + 1 == (int)ARRAY_LEN(trail)) { /* very deep: forget the oldest step after home */
        memmove(trail + 1, trail + 2, sizeof(trail[0]) * (ARRAY_LEN(trail) - 2));
        --depth;
        --built_depth; /* the list on the screen went along */
    }
    trail[++depth] = (place){.id = s};
    guard_soon("page %d", (int)s);
    keep_timing(); /* whoever leaves without the tick has set it as well */
    dirty = true;
    if (s == S_LYRICS && !timed() && lyric_state == LYR_WAITING)
        fetch_lyrics(true, false);
    if (s == S_PLAYER || s == S_LYRICS)
        save();
    if (s == S_DEVICE || s == S_STORAGE)
        storage_look();
}

static void share_forget(void);
static bool welcome; /* the page with what is new opened by itself, after an update */

static void leave(screen_id s)
{
    hint_hide();
    if (s == S_LYRICS && song.path[0])
        store_set_shift(song.path, shift);
    if (s == S_WIFI)
        lyrics_rest();
    if (s == S_SHARE)
        share_forget();
    if (s == S_ABOUT)
        update_forget();
    if (s == S_NEWS)
        welcome = false;
    if (s == S_ARRANGE)
        save();
    if (s == S_LOUD && !ear.sure) { /* going back means no */
        ear.wanted = 0;
        ear.remembered = false;
    }
}

static uint64_t came_home;

static void go_back(int unused)
{
    (void)unused;
    if (!depth)
        return;
    if (depth == 1)
        came_home = now_ms();
    led_to(true);
    screen_id was = screen;
    leave(was);
    --depth;
    guard_soon("back to page %d", (int)screen);
    keep_timing();
    dirty = true;
    if (was == S_LYRICS)
        save();
}

/* Back to the nearest page of this kind, or home. */
static void back_to(screen_id s)
{
    while (depth && screen != s)
        go_back(0);
}

static void open_page(int s)
{
    if (s == S_SETTINGS && tapped_twice(true, 600))
        return;
    go((screen_id)s);
}

static void open_source(source from)
{
    go(S_TRACKS);
    here.from = from;
}

static void open_player(int unused)
{
    (void)unused;
    if (current < 0)
        return;
    for (int i = 0; i <= depth; ++i)
        if (trail[i].id == S_PLAYER) { /* it is only one step back */
            back_to(S_PLAYER);
            return;
        }
    go(S_PLAYER);
}

/* ---- parts of pages ---- */

/* The small bar at the bottom of the library: what plays now. */
static void mini_player(void)
{
    if (current < 0)
        return;
    solid(box(page, 0, 311, 360, 49), 0x000000); /* no half rows below the bar */
    lv_obj_t *o = solid(button(page, 74, 284, 212, 54, open_player, 0), raised_color);
    icon(o, IC_ALBUM, I34, SURFACE);
    lv_obj_align(lv_obj_get_child(o, 0), LV_ALIGN_LEFT_MID, 10, 0);
    picture_create(&mini_picture, o, 5, 5);
    int first = 28 - tall(F16);
    lv_obj_t *title = words(o, 58, first, 100, 1, F16, 0xFFFFFF, title_of(song.title)), *artist = words(o, 58, first + tall(F16) - 1, 100, 1, F16, colors.dim, artist_of(song.artist));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(artist, LV_TEXT_ALIGN_LEFT, 0);
    view.mini_play = lv_obj_get_child(icon_button(o, 160, 2, 50, IC_PLAY_ARROW, I34, 0xFFFFFF, toggle, 0), 0);
    show_playing();
}

static void message(int id, const char *body, action first, int first_arg, action second, int second_arg, int top, int height)
{
    const char *all = body ? body : text(id + 1);
    bool larger = draw_is_larger();
    if (larger) { /* as long as everything finds its place with them */
        int rows = fold_lines(all, font(F18), 252);
        draw_larger(rows <= 6 && fold_lines(text(id), font(F25X), 252) * tall(F25X) + 8 + rows * tall(F18) + (*text(id + 2) && first ? 66 : 0) + (*text(id + 3) && second ? 50 : 0) <= height - 16);
    }
    lv_obj_t *col = box(page, 54, top, 252, height);
    lv_obj_t *title = words(col, 0, 0, 252, 3, F25X, colors.ink, text(id));
    uint32_t quiet = screen == S_LYRICS || screen == S_SHARE ? 0xE6DFE2 : colors.dim; /* those lie on the colour of the cover */
    lv_obj_t *note = words(col, 0, 0, 252, 6, F18, quiet, all);
    const char *a = text(id + 2), *b = text(id + 3);
    lv_obj_update_layout(col);
    int h1 = lv_obj_get_height(title), h2 = lv_obj_get_height(note);
    int total = h1 + 8 + h2 + (*a && first ? 14 + 52 : 0) + (*b && second ? 4 + 46 : 0), y = (height - total) / 2;
    lv_obj_set_y(title, (lv_coord_t)y);
    lv_obj_set_y(note, (lv_coord_t)(y + h1 + 8));
    y += top + h1 + 8 + h2 + 14;
    if (*a && first) {
        lv_point_t size;
        lv_txt_get_size(&size, a, font(F18B), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int w = size.x + 48 < 120 ? 120 : size.x + 48 > 252 ? 252 : size.x + 48;
        text_button(page, 180 - w / 2, y, w, 52, 0xFFFFFF, 0x000000, a, first, first_arg);
        y += 56;
    }
    if (*b && second)
        text_button(page, 80, y, 200, 46, NO_COLOR, colors.ink, b, second, second_arg);
    draw_larger(larger);
    view.text = body ? note : NULL;
}

/* ---- option lists: menus and settings ---- */

static int width_in(font_id f, const char *s)
{
    lv_point_t size;
    lv_txt_get_size(&size, s, font(f), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

static int text_width(const char *s)
{
    return width_in(F16, s);
}

static struct {
    char title[300], sub[100], right[60];
    const char *symbol;
    action run;
    int arg;
    bool on;
} options[180];
static int option_count;

static void option(const char *symbol, const char *title, const char *right, bool on, action run, int arg)
{
    if (option_count == (int)ARRAY_LEN(options))
        return;
    snprintf(options[option_count].title, sizeof(options[0].title), "%s", title);
    snprintf(options[option_count].right, sizeof(options[0].right), "%s", right);
    options[option_count].sub[0] = '\0';
    options[option_count].symbol = symbol;
    options[option_count].on = on;
    options[option_count].run = run;
    options[option_count++].arg = arg;
}

/* The last one belongs to something with a name of its own: what there is to say stands under that. */
static void option_sub(const char *s)
{
    if (option_count)
        snprintf(options[option_count - 1].sub, sizeof(options[0].sub), "%s", s);
}

static void describe_option(int i, roll_row *r)
{
    snprintf(r->title, sizeof(r->title), "%s", options[i].title);
    snprintf(r->sub, sizeof(r->sub), "%s", options[i].sub);
    snprintf(r->right, sizeof(r->right), "%s", options[i].on && !options[i].right[0] ? IC_CHECK : options[i].right);
    if (draw_is_larger() && !r->sub[0] && r->right[0] && (unsigned char)r->right[0] != 0xEE) { /* not enough room side by side */
        snprintf(r->sub, sizeof(r->sub), "%s", r->right);
        snprintf(r->right, sizeof(r->right), "%s", options[i].on ? IC_CHECK : "");
    }
    r->own = true;
    r->symbol = options[i].symbol;
    r->on = options[i].on;
    r->off = !options[i].run;
}

static bool rows_old; /* the list has changed under them */
static bool page_new; /* it is built, but nobody has seen it yet */

/* A tap that came while the app was busy is read before the next page is there: it was meant for what was seen then. */
static bool page_old(void)
{
    return rows_old || built != screen || built_depth != depth;
}

/* A touch that nobody can have meant for the page it would reach. Only the sign that leads back lies at one place on all of them:
 * tapped twice, it leads two steps back. */
static bool too_early(int x, int y)
{
    bool on_sign = led.back && depth && y < 58 && abs(x - 180) < 68;
    return !locked && (page_new || (dirty && page_old())) && !on_sign;
}

static void tap_option(int i)
{
    if (options[i].run && !page_old())
        options[i].run(options[i].arg);
}

/* Where so many lines below the title one stands, and where the list begins that follows them. Larger letters push all of it down. */
static int under_title(int line)
{
    return 49 + tall(F22X) + line * tall(F16);
}

static int list_top(int lines)
{
    return lines ? under_title(lines) + 7 : 63 + tall(F22X);
}

static lv_obj_t *fitting(lv_obj_t *label, font_id f, const char *s, int w)
{
    lv_obj_set_style_text_font(label, font_that_fits(f, s, w), 0);
    return label;
}

static void page_title(lv_obj_t *in, const char *title, const char *sub)
{
    fitting(words(in, 60, 50, 240, 1, F22X, colors.ink, title), F22X, title, 240);
    if (sub)
        fitting(words(in, 64, under_title(0), 232, 1, F16, colors.dim, sub), F16, sub, 232);
}

static void show_options(const char *title, const char *sub)
{
    roll_spec spec = {.count = option_count, .head = list_top(sub != NULL), .describe = describe_option, .tap = tap_option};
    page_title(roll_create(page, &spec, here.scroll), title, sub);
}

/* The same for the sound: it says for which headphones that is, and below that there may be something about the choices. The one
 * that was chosen is in sight at first. */
static void show_sounds(const char *title, const char *note)
{
    char whose[160];
    snprintf(whose, sizeof(whose), text(way() ? T_FOR_THIS : T_FOR_CABLE), way() == 2 ? usb.name : way() == 1 ? bt_name(routed) : "");
    roll_spec spec = {.count = option_count, .head = note ? list_top(2) + 1 : list_top(1), .describe = describe_option, .tap = tap_option};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    page_title(in, title, NULL);
    fitting(words(in, 50, under_title(0), 260, 1, F16, colors.ink, whose), F16, whose, 260);
    if (note)
        fitting(words(in, 44, under_title(1), 272, 1, F16, colors.dim, note), F16, note, 272);
    int chosen = 0;
    while (chosen < option_count && !options[chosen].on)
        ++chosen;
    if (!here.seen && chosen > 2 && chosen < option_count)
        roll_show(chosen);
    here.seen = true;
}

/* ---- library pages ---- */

/* In front of the artist while a list is sorted by it, or nobody would see why it stands as it does. */
static void year_and(char *out, size_t size, int year, const char *artist)
{
    if (year > 0)
        snprintf(out, size, "%d · %s", year, artist);
    else
        snprintf(out, size, "%s", artist);
}

static const char *year_name(int year)
{
    static char s[12];
    snprintf(s, sizeof(s), "%d", year);
    return year > 0 ? s : "–";
}

static int *album_rows; /* which album stands where on their page */

/* The latest of its songs, as the sorting takes it. */
static int album_year(int i)
{
    int year = 0;
    for (int k = 0; k < lib->albums[i].count; ++k)
        year = lib->tracks[lib->albums[i].first + k].year > year ? lib->tracks[lib->albums[i].first + k].year : year;
    return year;
}

static void describe_album(int row, roll_row *r)
{
    int i = album_rows[row];
    const album *a = &lib->albums[i];
    const track *t = &lib->tracks[a->first];
    snprintf(r->title, sizeof(r->title), "%s", album_of(t->album));
    year_and(r->sub, sizeof(r->sub), album_sort == SORT_YEAR ? album_year(i) : 0, artist_of(*t->album_artist ? t->album_artist : t->artist));
    r->art = art_of(a->first);
    r->art_path = art_path(a->first);
    r->on = current >= 0 && lib->tracks[current].group == i;
}

static void tap_album(int row)
{
    source s = {.kind = FROM_ALBUM};
    snprintf(s.name, sizeof(s.name), "%s", lib->tracks[lib->albums[album_rows[row]].first].path);
    open_source(s);
}

/* What the edge shows: the first letter of what the list is sorted by, or the year. */
static const char *album_name(int row)
{
    int i = album_rows[row];
    const track *t = &lib->tracks[lib->albums[i].first];
    return album_sort == SORT_YEAR ? year_name(album_year(i)) : album_sort == SORT_ARTIST ? *t->album_artist ? t->album_artist : t->artist : t->album;
}

/* ---- the order of albums and songs ---- */

static screen_id sorting; /* S_ALBUMS or S_TRACKS: the page it is chosen for */

static const char *sort_name(screen_id where, sort_by what)
{
    static const int names[SORTS] = {T_BY_NAME, T_BY_ARTIST, T_BY_YEAR, T_BY_LATEST};
    return text(where == S_TRACKS && what == SORT_NAME ? T_BY_TITLE : names[what]);
}

static void open_order(int where)
{
    sorting = (screen_id)where;
    go(S_ORDER);
}

static void pick_order(int what)
{
    *(sorting == S_ALBUMS ? &album_sort : &song_sort) = (sort_by)what;
    save();
    go_back(0);
    here.scroll = 0; /* the top is what one wants to see now */
}

static void show_order(void)
{
    sort_by now = sorting == S_ALBUMS ? album_sort : song_sort;
    for (int i = 0; i < SORTS; ++i)
        option(NULL, sort_name(sorting, (sort_by)i), "", (int)now == i, pick_order, i);
    show_options(text(T_ORDER), text(sorting == S_ALBUMS ? T_ALBUMS : T_ALL_SONGS));
}

/* Under the title stands how the list is sorted, and a tap there changes it. It goes away with the title. */
static void order_line(lv_obj_t *in, const char *count, screen_id where, sort_by what)
{
    enum { HIGH = 50 };
    const char *name = sort_name(where, what);
    int y = under_title(0);
    int first = *count ? width_in(F16, count) + 14 : 0, w = first + 24 + width_in(F16, name), x = 180 - w / 2;
    button(in, 180 - (w + 60) / 2, y + tall(F16) / 2 - HIGH / 2, w + 60, HIGH, open_order, (int)where);
    if (*count)
        lv_obj_set_style_text_align(words(in, x, y, first, 1, F16, colors.dim, count), LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_align(icon(in, IC_SORT, I20, colors.accent), LV_ALIGN_TOP_LEFT, (lv_coord_t)(x + first), (lv_coord_t)(y + (tall(F16) - tall(I20)) / 2));
    lv_obj_set_style_text_align(words(in, x + first + 24, y, w - first - 24 + 4, 1, F16, colors.ink, name), LV_TEXT_ALIGN_LEFT, 0);
}

static void show_albums(void)
{
    free(album_rows);
    album_rows = library_albums_by(lib, album_sort);
    roll_spec spec = {.count = album_rows ? lib->album_count : 0, .head = list_top(1) + 4, .describe = describe_album, .tap = tap_album, .name = album_sort == SORT_NEWEST ? NULL : album_name, .years = album_sort == SORT_YEAR};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    page_title(in, text(T_ALBUMS), NULL);
    order_line(in, "", S_ALBUMS, album_sort);
}

static void count_text(char *out, size_t size, int count)
{
    snprintf(out, size, count == 1 ? text(T_SONG1) : text(T_SONGS), count);
}

static void describe_artist(int i, roll_row *r)
{
    const group *g = &groups_of(BY_ARTIST)->list[i];
    snprintf(r->title, sizeof(r->title), "%s", artist_of(g->name));
    count_text(r->sub, sizeof(r->sub), g->count);
    r->art = art_of(g->tracks[0]);
    r->art_path = art_path(g->tracks[0]);
    r->round = true;
}

static void tap_artist(int i)
{
    source s = {.kind = FROM_ARTIST};
    snprintf(s.name, sizeof(s.name), "%s", groups_of(BY_ARTIST)->list[i].name);
    open_source(s);
}

static const char *artist_name(int i) { return groups_of(BY_ARTIST)->list[i].name; }

static void describe_genre(int i, roll_row *r)
{
    const group *g = &groups_of(BY_GENRE)->list[i];
    snprintf(r->title, sizeof(r->title), "%s", *g->name ? g->name : text(T_NO_GENRE));
    count_text(r->sub, sizeof(r->sub), g->count);
    r->symbol = IC_SELL;
}

static void tap_genre(int i)
{
    source s = {.kind = FROM_GENRE};
    snprintf(s.name, sizeof(s.name), "%s", groups_of(BY_GENRE)->list[i].name);
    open_source(s);
}

/* These fill themselves. They stand before the others on the page of lists, but no song can be put there by hand. */
static const struct {
    int name;
    const char *symbol;
    source_kind kind;
} auto_lists[] = {{T_LATEST, IC_SCHEDULE, FROM_NEW}, {T_OFTEN, IC_WHATSHOT, FROM_OFTEN}, {T_STARRED, IC_AUTO_AWESOME, FROM_STARS}, {T_COLD, IC_HISTORY, FROM_COLD}};
#define AUTO_LISTS (int)ARRAY_LEN(auto_lists)

/* Which of them these songs are from, or -1: the kinds don't follow the order on the page. */
static int auto_at(source_kind kind)
{
    for (int i = 0; i < AUTO_LISTS; ++i)
        if (auto_lists[i].kind == kind)
            return i;
    return -1;
}
#define FIRST_LIST (AUTO_LISTS + 2) /* before it there are also the row for a new one, and what was heard in each month */
static int auto_count[ARRAY_LEN(auto_lists)];
static month_sum month_rows[MONTHS_KEPT + 1]; /* the latest first */
static int month_count;
static void open_months(void);

/* Row 0 makes a new list, on the page of lists as well as when a song looks for one. */
static int writable[200], writable_count;
static char menu_path[1024]; /* the song a menu is about */
static int menu_place = -1;  /* its place in the list it was opened from, */
static int menu_queued = -1; /* or in the queue */
static enum { FOR_WIFI, FOR_LIST, FOR_LIST_AND_SONG, FOR_SEARCH, FOR_RENAME } typing;
static char typed[64], untouched[64]; /* untouched: the name before anything was typed */
static size_t after;     /* so many of its bytes follow the place where the letters come */
static int slid;         /* so many pixels of it are out of sight at its beginning, */
static bool slid_by_hand; /* because a finger wanted it so: that stays until something is typed */
static int key_page;

static void type_anew(const char *s)
{
    snprintf(typed, sizeof(typed), "%.*s", (int)whole_letters(s, sizeof(typed) - 1), s);
    after = 0;
    slid = 0;
    slid_by_hand = false;
    key_page = 0;
}

static void new_list(bool with_song)
{
    typing = with_song ? FOR_LIST_AND_SONG : FOR_LIST;
    type_anew("");
    go(S_KEYS);
}

static void open_search(int unused)
{
    (void)unused;
    if (tapped_twice(true, 600))
        return;
    typing = FOR_SEARCH;
    type_anew("");
    go(S_KEYS);
    here.from.kind = FROM_SEARCH; /* what is typed stays with the page, for the way back from the songs */
}

static void describe_list(int i, roll_row *r)
{
    if (i == 0) {
        snprintf(r->title, sizeof(r->title), "%s", text(T_NEW_LIST));
        r->own = true;
        r->symbol = IC_ADD;
        return;
    }
    int k = screen == S_ADD ? writable[i - 1] : i - FIRST_LIST;
    if (k == -1) {
        snprintf(r->title, sizeof(r->title), "%s", text(T_MONTHS));
        snprintf(r->sub, sizeof(r->sub), "%s", text(T_OFTEN_FILLS));
        if (month_count)
            text_month(r->sub, sizeof(r->sub), month_rows[0].month);
        r->own = true;
        r->symbol = IC_CALENDAR_MONTH;
        return;
    }
    if (k < 0) {
        snprintf(r->title, sizeof(r->title), "%s", text(auto_lists[i - 1].name)); /* names follow the order on the page */
        count_text(r->sub, sizeof(r->sub), auto_count[i - 1]);
        if (!auto_count[i - 1])
            snprintf(r->sub, sizeof(r->sub), "%s", text(T_OFTEN_FILLS));
        r->own = true;
        r->symbol = auto_lists[i - 1].symbol; /* the same */
        return;
    }
    snprintf(r->title, sizeof(r->title), "%s", lists_name(k));
    count_text(r->sub, sizeof(r->sub), lists_size(k));
    if (lists_from_disc(k))
        snprintf(r->right, sizeof(r->right), "Disc");
    r->symbol = IC_QUEUE_MUSIC;
}

static bool adds_all;     /* not one song, but all of */
static source adds_from;

/* All that the buttons of a page mean: in a folder that is more than its own songs. */
static int *songs_of(source *from, int *count)
{
    size_t n = strlen(from->name);
    if (from->kind == FROM_FOLDER && n + 1 < sizeof(from->name) && (!n || from->name[n - 1] != '/'))
        strcat(from->name, "/");
    return collect(from, count);
}

static void add_to_list(int k)
{
    char s[300];
    int count = 1, added;
    if (adds_all) {
        int *all = songs_of(&adds_from, &count);
        added = all ? lists_add_all(k, lib, all, count) : -1;
        free(all);
    } else
        added = lists_add(k, menu_path) ? 1 : -1;
    if (added == 1)
        snprintf(s, sizeof(s), text(T_ADDED), lists_name(k));
    else if (!added)
        snprintf(s, sizeof(s), text(T_ALL_IN), lists_name(k));
    else if (added > 1)
        snprintf(s, sizeof(s), text(T_ADDED_MANY), added);
    toast(added < 0 ? text(T_REPORT_FAILED) : s);
}

static void tap_list(int i)
{
    if (i == 0)
        new_list(screen == S_ADD);
    else if (screen == S_ADD) {
        add_to_list(writable[i - 1]);
        go_back(0);
    } else if (i <= AUTO_LISTS)
        open_source((source){.kind = auto_lists[i - 1].kind});
    else if (i < FIRST_LIST)
        open_months();
    else {
        source s = {.kind = FROM_LIST};
        snprintf(s.name, sizeof(s.name), "%s", lists_name(i - FIRST_LIST));
        open_source(s);
    }
}

/* ---- the songs of an album, artist, genre or list ---- */

static int *shown, shown_count;

static folders inside; /* the folder that is looked at: the ones in it */

static void forget_shown(void)
{
    free(shown);
    folders_free(&inside);
    shown = NULL;
    shown_count = 0;
}

static void describe_song(int i, roll_row *r)
{
    const track *t = &lib->tracks[shown[i]];
    snprintf(r->title, sizeof(r->title), "%s", title_of(t->title));
    r->on = shown[i] == current;
    r->more = true;
    if (screen == S_TRACKS && here.from.kind == FROM_ALBUM) {
        if (t->duration_ms > 0)
            clock_text(r->sub, sizeof(r->sub), t->duration_ms);
        return;
    }
    bool years = screen == S_TRACKS && here.from.kind == FROM_ALL && song_sort == SORT_YEAR;
    year_and(r->sub, sizeof(r->sub), years ? t->year : 0, artist_of(t->artist));
    r->art = art_of(shown[i]);
    r->art_path = art_path(shown[i]);
}

static const char *song_name(int i)
{
    const track *t = &lib->tracks[shown[i]];
    return song_sort == SORT_YEAR ? year_name(t->year) : song_sort == SORT_ARTIST ? *t->artist ? t->artist : t->album_artist : t->title;
}

/* What stands on the page is what plays, even if its source has other songs by now: what is heard most changes meanwhile. */
static bool play_from_page(int start)
{
    source from = here.from;
    int *all = NULL, count = shown_count;
    if (from.kind == FROM_FOLDER && start < 0)
        all = songs_of(&from, &count);
    bool ok = queue_from(&from, all ? all : shown, count, start);
    free(all);
    if (ok)
        play_chosen();
    return ok;
}

static void tap_song(int i)
{
    /* The song that plays just goes on; tapped in another list, that one follows it from now on. */
    if (shown[i] == current && began_alone && position() < 60000 && song.duration_ms >= LONG_MS && store_place(song.path)) {
        if (play_from_page(i)) /* unless it began by itself, and that isn't where somebody left it */
            open_player(0);
    } else if (shown[i] == current && !trouble && ((plays_this(&here.from) && (here.from.kind != FROM_ALL || sort_of(&here.from) == sort_of(&playing_from))) || queue_from(&here.from, shown, shown_count, i))) {
        if (!playing) /* who taps a song wants to hear it */
            toggle(0);
        open_player(0);
    } else if (play_from_page(i))
        open_player(0);
}

static void more_song(int i)
{
    snprintf(menu_path, sizeof(menu_path), "%s", lib->tracks[shown[i]].path);
    menu_place = screen == S_TRACKS && here.from.kind == FROM_LIST && lists_ours(lists_find(here.from.name)) ? i : -1;
    menu_queued = -1;
    go(S_MENU);
}

/* ---- a folder: first the ones in it, then its songs ---- */

static void describe_inside(int i, roll_row *r)
{
    if (i >= inside.count) {
        describe_song(i - inside.count, r);
        return;
    }
    const folder *f = &inside.list[i];
    size_t up = strlen(here.from.name), n = strlen(f->name);
    snprintf(r->title, sizeof(r->title), "%s", f->name);
    count_text(r->sub, sizeof(r->sub), f->songs);
    r->symbol = IC_FOLDER;
    r->on = current >= 0 && !strncmp(song.path, here.from.name, up) && song.path[up] == '/' && !strncmp(song.path + up + 1, f->name, n) && song.path[up + 1 + n] == '/';
}

static void tap_inside(int i)
{
    if (i >= inside.count) {
        tap_song(i - inside.count);
        return;
    }
    source s = here.from;
    size_t up = strlen(s.name);
    if ((size_t)snprintf(s.name + up, sizeof(s.name) - up, "/%s", inside.list[i].name) < sizeof(s.name) - up)
        open_source(s);
}

static void more_inside(int i)
{
    if (i >= inside.count)
        more_song(i - inside.count);
}

static void open_folders(int unused)
{
    (void)unused;
    source s = {.kind = FROM_FOLDER};
    folders_top(lib, opt.music, s.name, sizeof(s.name));
    open_source(s);
}

/* What the big button of the page would play is what plays: in a folder with others in it that is more than its own songs. */
static bool plays_page(void)
{
    size_t n = strlen(playing_from.name);
    return plays_this(&here.from) && (!inside.count || (n && playing_from.name[n - 1] == '/'));
}

static void play_shown(int unused)
{
    (void)unused;
    if (!trouble && plays_page()) {
        toggle(0);
        dirty = true;
    } else if (play_from_page(-1))
        open_player(0);
}

static void shuffle_shown(int unused)
{
    (void)unused;
    queue_set_shuffle(true);
    if (play_from_page(-1))
        open_player(0);
}

/* From its menu the way back leads to the songs. */
static void open_about_all(int s)
{
    source from = here.from;
    toast_hide(); /* it would lie on a question */
    bool menu = screen == S_ACTIONS;
    int scroll = 0;
    if (menu)
        scroll = trail[--depth].scroll;
    go((screen_id)s);
    here.from = from;
    if (menu) /* that of the songs, not of the menu */
        trail[depth - 1].scroll = scroll;
}

static void ask_delete(int unused)
{
    (void)unused;
    open_about_all(S_DELETE);
}

static void ask_name(int unused)
{
    (void)unused;
    open_about_all(S_KEYS);
    typing = FOR_RENAME;
    type_anew(here.from.name);
    snprintf(untouched, sizeof(untouched), "%s", typed);
}

/* Everything that knows a playlist by its name goes on doing so. */
static void rename_source(source *s, const char *old, const char *name)
{
    if (s->kind == FROM_LIST && !strcasecmp(s->name, old))
        snprintf(s->name, sizeof(s->name), "%s", name);
}

static void list_renamed(const char *before, const char *after)
{
    char old[200], name[200]; /* they may lie in what is changed here */
    snprintf(old, sizeof(old), "%s", before);
    snprintf(name, sizeof(name), "%s", after);
    int kept = 0;
    for (int i = 0; i < recent_count; ++i) {
        bool list = recent[i].kind == FROM_LIST, mine = list && !strcasecmp(recent[i].name, old);
        if (list && !mine && !strcasecmp(recent[i].name, name))
            continue; /* one that is gone was called like that */
        recent[kept] = recent[i];
        if (mine)
            snprintf(recent[kept].name, sizeof(recent[kept].name), "%s", name);
        ++kept;
    }
    recent_count = kept;
    store_set_recent(recent, recent_count);
    for (int i = 0; i <= depth; ++i)
        rename_source(&trail[i].from, old, name);
    rename_source(&playing_from, old, name);
    save();
}

static void open_fill(int unused);

static char all_name[1100], all_count[60]; /* what the page with the songs is called, for the pages about all of them */

static void open_fetch(int unused);

static void add_all(int unused)
{
    (void)unused;
    adds_all = true;
    adds_from = here.from;
    open_about_all(S_ADD);
}

static void all_next(int unused)
{
    (void)unused;
    source from = here.from;
    int count = 0, *all = songs_of(&from, &count);
    char s[100];
    if (current >= 0 && all && count && queue_insert_all(all, count)) {
        snprintf(s, sizeof(s), text(T_NEXT_MANY), count);
        toast(count == 1 ? text(T_NEXT_NOW) : s);
        save();
    }
    free(all);
    go_back(0);
}

static void show_actions(void)
{
    int k = here.from.kind == FROM_LIST ? lists_find(here.from.name) : -1;
    if (current >= 0)
        option(IC_QUEUE_PLAY_NEXT, text(T_PLAY_NEXT), "", false, all_next, 0);
    option(IC_PLAYLIST_ADD, text(T_ADD_LIST), "", false, add_all, 0);
    option(IC_FILE_DOWNLOAD, text(T_FETCH), "", false, open_fetch, 0);
    if (lists_ours(k))
        option(IC_ADD, text(T_ADD_SONGS), "", false, open_fill, 0);
    if (lists_ours(k) && lists_size(k) > 1)
        option(IC_SWAP_VERT, text(T_ARRANGE), "", false, open_about_all, S_ARRANGE);
    if (lists_ours(k))
        option(IC_EDIT, text(T_RENAME), "", false, ask_name, 0);
    if (lists_ours(k))
        option(IC_DELETE, text(T_DELETE_LIST), "", false, ask_delete, 0);
    show_options(all_name, all_count);
}

static void delete_list(int unused)
{
    (void)unused;
    bool ok = lists_delete(lists_find(here.from.name));
    if (!ok)
        toast(text(T_REPORT_FAILED));
    go_back(0);
    if (ok)
        go_back(0);
}

/* ---- songs for a list of one's own: a tap puts one in, another takes it out again ---- */

static bool *held; /* of each song: whether it is in the list */
static int held_count;

static void open_fill(int unused)
{
    (void)unused;
    open_about_all(S_FILL);
}

static void describe_fill(int i, roll_row *r)
{
    const track *t = &lib->tracks[shown[i]];
    snprintf(r->title, sizeof(r->title), "%s", title_of(t->title));
    snprintf(r->sub, sizeof(r->sub), "%s", artist_of(t->artist));
    r->art = art_of(shown[i]);
    r->art_path = art_path(shown[i]);
    r->on = held[shown[i]];
    snprintf(r->right, sizeof(r->right), "%s", r->on ? IC_CHECK_CIRCLE : IC_ADD);
}

static void fill_head(void)
{
    char s[400], count[60];
    count_text(count, sizeof(count), held_count);
    snprintf(s, sizeof(s), "%s · %s", here.from.name, count);
    set_words(view.text, held_count ? s : text(T_FILL_HINT));
}

/* What the list holds now. False when that can't be read. */
static bool look_held(void)
{
    int *in = lists_tracks(lists_find(here.from.name), lib, &held_count);
    memset(held, 0, (size_t)lib->track_count);
    for (int i = 0; in && i < held_count; ++i)
        held[in[i]] = true;
    free(in);
    return in != NULL;
}

static void tap_fill(int i)
{
    int k = lists_find(here.from.name), t = shown[i], count = 0, *in = lists_tracks(k, lib, &count);
    bool ok = in != NULL, there = false;
    for (int p = count - 1; ok && p >= 0; --p) /* it may be in there more than once */
        if (in[p] == t) {
            there = true;
            ok = lists_remove(k, lib, p);
        }
    if (ok && !there)
        ok = lists_add(k, lib->tracks[t].path);
    free(in);
    if (!ok)
        toast(text(T_REPORT_FAILED));
    if (!look_held())
        dirty = true; /* the page tells it, and goes */
    fill_head();
    roll_update();
}

static const char *fill_name(int i)
{
    return lib->tracks[shown[i]].title;
}

static void show_fill(void)
{
    held = calloc((size_t)lib->track_count + 1, sizeof(bool));
    shown = library_songs_by(lib, SORT_NAME);
    shown_count = lib->track_count;
    if (!held || !shown || !look_held()) {
        toast(text(T_LIST_UNREAD));
        go_back(0);
        return;
    }
    roll_spec spec = {.count = shown_count, .head = list_top(1), .describe = describe_fill, .tap = tap_fill, .name = fill_name};
    lv_obj_t *head = roll_create(page, &spec, here.scroll);
    page_title(head, text(T_ADD_SONGS), NULL);
    view.text = words(head, 70, under_title(0), 220, 1, F16, colors.dim, "");
    fill_head();
}

static void show_tracks(void)
{
    const source *from = &here.from;
    if (from->kind == FROM_ALL)
        snprintf(here.from.name, sizeof(here.from.name), "%s", sort_words[song_sort]);
    shown = collect(from, &shown_count);
    bool folder = from->kind == FROM_FOLDER;
    if (folder)
        inside = folders_in(lib, from->name);
    if (!shown_count && !inside.count) {
        if (!shown && (from->kind == FROM_LIKES || (from->kind == FROM_LIST && lists_find(from->name) >= 0))) {
            toast(text(T_LIST_UNREAD)); /* not the same as an empty one, which nobody minds losing */
            go_back(0);
        } else if (from->kind == FROM_LIKES)
            message(M_NO_LIKES, NULL, NULL, 0, NULL, 0, 56, 226);
        else if (from->kind == FROM_OFTEN)
            message(M_NO_OFTEN, NULL, NULL, 0, NULL, 0, 56, 226);
        else if (from->kind == FROM_LIST) {
            bool ours = lists_ours(lists_find(from->name));
            message(M_EMPTY_LIST, ours ? NULL : "", ours ? open_fill : NULL, 0, ours ? ask_delete : NULL, 0, 46, 246);
        }
        else /* its songs left the card */
            go_back(0);
        return;
    }
    const track *t = shown_count ? &lib->tracks[shown[0]] : NULL;
    bool all = from->kind == FROM_ALL || from->kind == FROM_SEARCH || folder;
    const char *name = folder ? path_name(from->name) : from->kind == FROM_ALL ? text(T_ALL_SONGS) : from->kind == FROM_LIKES ? text(T_LIKED) : auto_at(from->kind) >= 0 ? text(auto_lists[auto_at(from->kind)].name) : from->kind == FROM_ALBUM ? album_of(t->album)
                     : from->kind == FROM_ARTIST ? artist_of(from->name) : from->kind == FROM_GENRE && !from->name[0] ? text(T_NO_GENRE) : from->name;
    int songs = shown_count;
    for (int i = 0; i < inside.count; ++i)
        songs += inside.list[i].songs;
    if (folder) {
        char top[sizeof(from->name)];
        folders_top(lib, opt.music, top, sizeof(top));
        if (!strcmp(from->name, top))
            name = text(T_FOLDERS);
    }
    char sub[300], count[60];
    count_text(count, sizeof(count), songs);
    snprintf(all_name, sizeof(all_name), "%s", name);
    snprintf(all_count, sizeof(all_count), "%s", count);
    snprintf(sub, sizeof(sub), "%s", from->kind == FROM_ALBUM ? artist_of(*t->album_artist ? t->album_artist : t->artist) : count);

    int lower = under_title(1) - 99; /* 0 with the usual letters */
    roll_spec spec = {.count = shown_count, .head = (all ? 176 : 220) + lower, .describe = describe_song, .tap = tap_song, .more = more_song, .name = from->kind == FROM_ALL && song_sort != SORT_NEWEST ? song_name : NULL, .years = song_sort == SORT_YEAR};
    if (folder)
        spec = (roll_spec){.count = inside.count + shown_count, .head = 176 + lower, .describe = describe_inside, .tap = tap_inside, .more = more_inside};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    int y = 50;
    if (!all) {
        /* The album's colour fades into the black of the list. */
        lv_obj_t *glow = solid(box(in, 0, 0, 360, 230), 0);
        lv_obj_move_background(glow);
        const cover *c = big_cover(shown[0]);
        lv_obj_set_style_bg_color(glow, rgb(c ? c->colors.wash : plain_colors.wash), 0);
        lv_obj_set_style_bg_grad_color(glow, rgb(0x000000), 0);
        lv_obj_set_style_bg_grad_dir(glow, LV_GRAD_DIR_VER, 0);
        lv_obj_t *tile = filled(in, 122, 46, COVER_MID, COVER_MID, 12, SURFACE);
        if (from->kind == FROM_ALBUM || from->kind == FROM_ARTIST) {
            icon(tile, IC_ALBUM, I44, raised_color);
            picture_create(&back_picture, tile, 0, 0);
            picture_set(&back_picture, c ? c->mid : NULL, COVER_MID, true);
        } else {
            solid(tile, plain_colors.accent);
            icon(tile, from->kind == FROM_LIKES ? IC_FAVORITE : from->kind == FROM_GENRE ? IC_SELL : auto_at(from->kind) >= 0 ? auto_lists[auto_at(from->kind)].symbol : IC_QUEUE_MUSIC, I44, plain_colors.wash);
        }
        y = 170;
    }
    fitting(words(in, all ? 50 : 74, y, all ? 260 : 212, 1, F22X, 0xFFFFFF, name), F22X, name, all ? 260 : 212);
    if (from->kind == FROM_ALL)
        order_line(in, sub, S_TRACKS, song_sort);
    else
        words(in, 60, y + tall(F22X) - 1, 240, 1, F16, 0xCFC4C9, sub);
    y = all ? 104 + lower : 74;
    int left = all ? 94 : 58, right = all ? 150 : 254;
    if (from->kind == FROM_ALL) {
        left = 66, right = 122;
        solid(icon_button(in, 190, y + 6, 48, IC_FOLDER, I26, 0xFFFFFF, open_folders, 0), raised_color);
    }
    bool this_one = plays_page();
    solid(icon_button(in, left, y + 6, 48, IC_SHUFFLE, I26, queue_shuffle() ? colors.accent : 0xFFFFFF, shuffle_shown, 0), raised_color);
    icon_button(solid(box(in, right, y, 60, 60), 0), 0, 0, 60, this_one && playing ? IC_PAUSE : IC_PLAY_ARROW, I34, 0x000000, play_shown, 0);
    lv_obj_t *play = lv_obj_get_child(in, -1);
    lv_obj_set_style_radius(play, 30, 0);
    lv_obj_set_style_bg_color(play, rgb(plain_colors.accent), 0);
    if (all)
        solid(icon_button(in, right + 68 + (from->kind == FROM_ALL ? 56 : 0), y + 6, 48, IC_MORE_HORIZ, I26, 0xFFFFFF, open_about_all, S_ACTIONS), raised_color);
    else
        icon_button(in, 288, 172, 48, IC_MORE_HORIZ, I26, 0xCFC4C9, open_about_all, S_ACTIONS);
}

/* ---- queue and song menu ---- */

static void describe_queued(int i, roll_row *r)
{
    int t = queue_track(i);
    snprintf(r->title, sizeof(r->title), "%s", title_of(lib->tracks[t].title));
    snprintf(r->sub, sizeof(r->sub), "%s", artist_of(lib->tracks[t].artist));
    r->art = art_of(t);
    r->art_path = art_path(t);
    r->on = i == queue_at();
}

static void tap_queued(int i)
{
    if (i == queue_at() && !trouble) {
        if (!playing)
            toggle(0);
        go_back(0);
    } else if (queue_jump(i))
        play_chosen();
}

static void more_queued(int i)
{
    snprintf(menu_path, sizeof(menu_path), "%s", lib->tracks[queue_track(i)].path);
    menu_place = -1;
    menu_queued = i;
    go(S_MENU);
}

/* ---- another order ---- */

static struct { /* what was taken out last */
    char list[200], path[1024]; /* list empty: out of the queue */
    int place;
    queue_item item;
} undo;

static void put_back(int unused)
{
    (void)unused;
    bool ok = undo.list[0] ? lists_put(lists_find(undo.list), lib, undo.place, undo.path) : queue_put_back(undo.place < queue_count() ? undo.place : queue_count(), undo.item);
    note_pill.undo = false;
    note_pill.until = now_ms();
    if (!undo.list[0] && unwanted_count)
        --unwanted_count;
    if (!undo.list[0] && screen != S_ARRANGE)
        save();
    if (!ok)
        toast(text(T_REPORT_FAILED));
    dirty = rows_old = true;
}

/* A slip of the finger is made good with a tap. */
static void toast_undo(void)
{
    const char *said = text(T_REMOVED), *back = text(T_UNDO);
    toast_hide();
    if (power_screen_off())
        return;
    lv_point_t a, b;
    bool larger = draw_is_larger();
    if (width_in(F16, said) + width_in(F18B, back) + 50 > 272)
        draw_larger(false);
    lv_txt_get_size(&a, said, font(F16), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_txt_get_size(&b, back, font(F18B), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int w = a.x + b.x + 50 > 272 ? 272 : a.x + b.x + 50, x = 180 - w / 2;
    note_pill.obj = filled(lv_layer_top(), x, 52, w, 50, 25, 0xFFFFFF);
    lv_obj_t *left = words(note_pill.obj, 18, 0, w - b.x - 46, 1, F16, 0x555555, said), *right = words(note_pill.obj, w - b.x - 22, 0, b.x + 4, 1, F18B, 0x000000, back);
    lv_obj_align(left, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_align(right, LV_ALIGN_RIGHT_MID, -16, 0);
    button(note_pill.obj, 0, 0, w, 50, put_back, 0);
    draw_larger(larger);
    note_pill.undo = true;
    note_pill.until = now_ms() + 5000;
}

static void take_out(const char *list, int place, const char *path)
{
    snprintf(undo.list, sizeof(undo.list), "%s", list);
    snprintf(undo.path, sizeof(undo.path), "%s", path);
    undo.place = place;
    int t = *list ? -1 : queue_track(place);
    bool ok = *list ? lists_remove(lists_find(list), lib, place) : queue_remove(place, &undo.item);
    if (ok)
        toast_undo();
    else
        toast(text(T_REPORT_FAILED));
    if (ok && t >= 0)
        unwanted[unwanted_count++ % (int)ARRAY_LEN(unwanted)] = hash_text(lib->tracks[t].path);
    if (!*list && screen != S_ARRANGE)
        save();
    dirty = rows_old = true;
}

static bool arranges_queue(void)
{
    return depth && trail[depth - 1].id == S_QUEUE;
}

static void describe_arranged(int i, roll_row *r)
{
    bool queued = arranges_queue();
    int t = queued ? queue_track(i) : shown && i < shown_count ? shown[i] : -1;
    if (t < 0)
        return;
    snprintf(r->title, sizeof(r->title), "%s", title_of(lib->tracks[t].title));
    snprintf(r->sub, sizeof(r->sub), "%s", artist_of(lib->tracks[t].artist));
    r->on = queued && i == queue_at(); /* what is heard can't be taken out from under itself */
    r->symbol = r->on ? IC_GRAPHIC_EQ : IC_REMOVE_CIRCLE_OUTLINE;
    snprintf(r->right, sizeof(r->right), IC_DRAG_HANDLE);
}

static void put_there(int from, int to)
{
    if (page_old())
        return;
    if (note_pill.undo) /* its place isn't what it was */
        toast_hide();
    if (arranges_queue()) {
        queue_move(from, to);
        return;
    }
    if (!lists_move(lists_find(here.from.name), lib, from, to))
        toast(text(T_REPORT_FAILED));
    free(shown);
    shown = collect(&here.from, &shown_count);
    dirty = rows_old = true;
}

static void take_this(int i)
{
    if (page_old())
        return;
    if (!arranges_queue())
        take_out(here.from.name, i, lib->tracks[shown[i]].path);
    else if (i != queue_at())
        take_out("", i, "");
}

static void show_arrange(void)
{
    bool queued = arranges_queue();
    if (!queued)
        shown = collect(&here.from, &shown_count);
    int count = queued ? queue_count() : shown_count;
    if (!count) {
        go_back(0);
        return;
    }
    roll_spec spec = {.count = count, .head = list_top(1), .describe = describe_arranged, .move = put_there, .take = take_this};
    page_title(roll_create(page, &spec, here.scroll), text(T_ARRANGE), text(T_ARRANGE_HINT));
    if (queued && !here.seen)
        roll_show(queue_at());
    here.seen = true;
}

static void menu_out_of_queue(int unused)
{
    (void)unused;
    go_back(0);
    take_out("", menu_queued, "");
}

static void show_queue(void)
{
    bool more = carries && queue_repeat() == REPEAT_OFF;
    roll_spec spec = {.count = queue_count(), .head = list_top(more), .describe = describe_queued, .tap = tap_queued, .more = more_queued};
    page_title(roll_create(page, &spec, here.scroll), text(T_QUEUE), more ? text(T_THEN_ALIKE) : NULL);
    if (queue_count() > 1) /* always in sight, for the list begins at the song that plays */
        solid(icon_button(page, 154, 300, 52, IC_SWAP_VERT, I26, 0xFFFFFF, open_page, S_ARRANGE), raised_color);
    if (!here.scroll)
        roll_show(queue_at());
}

static void like_song(const char *path)
{
    bool was = likes_has(path), now = likes_toggle(path);
    toast(text(was == now ? T_REPORT_FAILED : now ? T_LIKED_NOW : T_UNLIKED_NOW));
}

static void menu_like(int unused)
{
    (void)unused;
    like_song(menu_path);
    go_back(0);
}

static void menu_next(int unused)
{
    (void)unused;
    int t = library_find(lib, menu_path);
    if (t >= 0 && current >= 0 && queue_insert(t))
        toast(text(T_NEXT_NOW));
    go_back(0);
}

static void menu_remove(int unused)
{
    (void)unused;
    go_back(0);
    if (screen != S_TRACKS)
        return;
    /* The collection may be a new one since the menu came, and this song stand at another place: the nearest one is meant. */
    int count = 0, place = -1, *in = lists_tracks(lists_find(here.from.name), lib, &count);
    for (int i = 0; in && i < count; ++i)
        if (!strcasecmp(lib->tracks[in[i]].path, menu_path) && (place < 0 || abs(i - menu_place) < abs(place - menu_place)))
            place = i;
    free(in);
    if (place >= 0)
        take_out(here.from.name, place, menu_path);
}

static void menu_add(int unused)
{
    (void)unused;
    adds_all = false;
    trail[depth] = (place){.id = S_ADD}; /* back leads to the songs, not to the menu */
    dirty = true;
}

static void menu_open(int kind)
{
    int t = library_find(lib, menu_path);
    source s = {.kind = (source_kind)kind};
    if (t < 0)
        return;
    go_back(0);
    while (depth && (screen == S_PLAYER || screen == S_QUEUE || screen == S_LYRICS))
        go_back(0);
    const track *k = &lib->tracks[t];
    if (kind == FROM_ALBUM)
        snprintf(s.name, sizeof(s.name), "%s", k->path);
    else if (kind == FROM_FOLDER)
        snprintf(s.name, sizeof(s.name), "%.*s", (int)(path_name(k->path) - k->path) - 1, k->path);
    else {
        const group *g = group_of(BY_ARTIST, t);
        snprintf(s.name, sizeof(s.name), "%s", g ? g->name : "");
    }
    open_source(s);
}

static void menu_files(int unused)
{
    (void)unused;
    go_back(0);
    go(S_FILES);
}

static struct {
    char *text, **rows;
    int count, at; /* at: the first line on the card */
    enum { CARD_ALBUM, CARD_FACTS, CARD_WORDS } card;
    bool follows; /* opened for the song that plays: the next one takes its place */
    bool told;    /* how to move the words */
} share;

static void share_forget(void);
static bool share_fill(void);
static void share_step(int by);
static void share_turn(int by);

/* From the lyrics the card with the lyrics comes first. */
static void menu_share(int unused)
{
    (void)unused;
    bool words = depth && trail[depth - 1].id == S_LYRICS && !strcmp(song.path, menu_path);
    share_forget();
    share.follows = current >= 0 && !strcmp(song.path, menu_path);
    go(S_SHARE);
    if (words) {
        share.card = CARD_FACTS;
        share_turn(1);
    }
    if (share.card != CARD_WORDS) {
        toast(text(T_SHARE_MORE));
        note_pill.hint = true;
    }
}

static const char *eq_name(void);
static const char *cross_name(int strength);
static const char *back_name(int i);
static uint32_t back_color(int choice, const cover *c);

/* May lines be sent to be translated? No lyrics from the internet means no translations from there either. */
static bool translates(void)
{
    return online_on && translate_on;
}

static void turn_translated(int unused)
{
    (void)unused;
    translated = !translated;
    save();
    dirty = true;
}

/* The sign below the words tells how it stands with their translation, and what a tap does. */
enum {
    SIGN_PALE, /* there is none to be had, and a tap tells why */
    SIGN_PLAIN, /* it is there, and left out */
    SIGN_LIT,  /* it is there, and shown */
    SIGN_GET,  /* it isn't there yet, or not all of it */
    SIGN_BUSY, /* it is being fetched, or waits for its turn */
};

static int translation_sign(void)
{
    translate_state s = translation.asked ? translate_get() : TRANSLATE_NONE;
    if (s == TRANSLATE_BUSY)
        return SIGN_BUSY;
    if (s == TRANSLATE_IDLE && translates())
        return SIGN_GET;
    /* What just came counts, though it isn't put beside the words while somebody reads somewhere else. */
    return !translation.there && s != TRANSLATE_DONE ? SIGN_PALE : translated ? SIGN_LIT : SIGN_PLAIN;
}

/* What `says` tells about the next share, with the time until then, which is never too short. False: nobody knows it. */
static bool renews_text(char *out, size_t size, int says)
{
    char when[40];
    int left = translate_renews(), unit = left > 3600 ? 3600 : 60;
    text_span(when, sizeof(when), (left + unit - 1) / unit * unit);
    snprintf(out, size, text(says), when);
    return left > 0;
}

/* There is no more today: that, and when there is. */
static const char *used_up_text(void)
{
    static char s[100];
    char again[60];
    snprintf(s, sizeof(s), renews_text(again, sizeof(again), T_TRANSLATE_AGAIN) ? "%s\n%s" : "%s", text(T_TRANSLATE_NO_MORE), again);
    return s;
}

/* The rest of it is fetched, whatever is played or shown until then. */
static void get_translation(void)
{
    bool unsure = translate_unsure();
    if (!translate_fetch()) {
        if (translate_get() == TRANSLATE_USED_UP)
            toast(used_up_text());
        return;
    }
    translated = true; /* who asks for it wants to see it */
    save();
    translation.heeds = now_ms() + TWICE_MS;
    dirty = true;
    toast(text(unsure ? T_TRANSLATE_CHECK : T_TRANSLATE_START));
}

static void turn_words(int unused)
{
    (void)unused;
    int sign = translation_sign();
    if (sign != view.sign || view.words != translation.serial || now_ms() < translation.heeds) { /* the song may end under the finger */
        dirty = true;
        return;
    }
    translate_state s = translation.asked ? translate_get() : TRANSLATE_NONE;
    if (sign == SIGN_BUSY) {
        translate_leave();
        translation.heeds = now_ms() + TWICE_MS;
        dirty = true;
        toast(text(T_TRANSLATE_STOPPED));
    } else if (sign == SIGN_GET || (sign == SIGN_PALE && s == TRANSLATE_USED_UP && translates()))
        get_translation();
    else if (sign != SIGN_PALE) {
        translated = !translated;
        save();
        dirty = true;
        toast(text(translated ? T_TRANSLATE_WITH : T_TRANSLATE_WITHOUT));
    } else if (s != TRANSLATE_OWN && s != TRANSLATE_NONE && online_on) { /* first who gets to know what, and how much there is of it */
        translation.meant = true;
        go(S_TRANSLATE);
    } else
        toast(text(s == TRANSLATE_OWN ? T_TRANSLATE_OWN : T_TRANSLATE_NONE));
}

static void open_tuning(int what);

static void menu_timing(int unused)
{
    (void)unused;
    go_back(0);
    open_tuning(TUNE_SONG);
}

static void show_menu(void)
{
    int t = library_find(lib, menu_path);
    if (t < 0) {
        go_back(0);
        return;
    }
    bool liked = likes_has(menu_path), from_player = depth && (trail[depth - 1].id == S_PLAYER || trail[depth - 1].id == S_LYRICS);
    option(liked ? IC_FAVORITE : IC_FAVORITE_BORDER, text(liked ? T_UNLIKE : T_LIKE), "", false, menu_like, 0);
    if (from_player) {
        char left[60];
        nap_text(left, sizeof(left));
        option(IC_BEDTIME, text(T_NAP), left, false, open_page, S_NAP);
    }
    option(IC_PLAYLIST_ADD, text(T_ADD_LIST), "", false, menu_add, 0);
    if (menu_place >= 0)
        option(IC_PLAYLIST_REMOVE, text(T_REMOVE_LIST), "", false, menu_remove, 0);
    if (menu_queued >= 0 && depth && trail[depth - 1].id == S_QUEUE && menu_queued != queue_at() && queue_track(menu_queued) == t)
        option(IC_PLAYLIST_REMOVE, text(T_REMOVE_QUEUE), "", false, menu_out_of_queue, 0);
    if (!from_player && current >= 0)
        option(IC_QUEUE_PLAY_NEXT, text(T_PLAY_NEXT), "", false, menu_next, 0);
    option(IC_ALBUM, text(T_GO_ALBUM), "", false, menu_open, FROM_ALBUM);
    option(IC_PERSON, text(T_GO_ARTIST), "", false, menu_open, FROM_ARTIST);
    if (from_player) {
        char level[12];
        snprintf(level, sizeof(level), "%d", volumes[way()]);
        option(IC_VOLUME_UP, text(T_KEY_VOLUME), level, false, open_volume, 0);
        option(IC_GRAPHIC_EQ, text(T_EQ), eq_name(), false, open_page, S_EQ);
        option(IC_LYRICS, text(T_LYRICS_FILE), "", false, menu_files, 0);
        if (trail[depth - 1].id == S_LYRICS) {
            option(IC_WALLPAPER, text(T_BACKGROUND), back_name(lyrics_back), false, open_page, S_BACK);
            option(IC_FORMAT_SIZE, text(T_LYRICS_SIZE), text(T_SIZES + lyrics_size), false, open_page, S_SIZE);
            if (timed())
                option(IC_TUNE, text(T_TUNE_LYRICS), "", false, menu_timing, 0);
        }
    }
    option(IC_FOLDER, text(T_GO_FOLDER), "", false, menu_open, FROM_FOLDER);
    option(IC_INFO, text(T_SONG_INFO), "", false, open_page, S_INFO);
    option(IC_SHARE, text(T_SHARE), "", false, menu_share, 0);
    show_options(title_of(lib->tracks[t].title), artist_of(lib->tracks[t].artist));
}

/* ---- what the song is made of ---- */

static void nothing(int unused)
{
    (void)unused;
}

static void comma(char *s)
{
    for (; *s && text_lang() == LANG_ID; ++s)
        if (*s == '.')
            *s = ',';
}

static struct {
    int name;
    char value[100];
} made[12];
static int made_count;

static void fact(int name, const char *format, ...)
{
    if (made_count == (int)ARRAY_LEN(made))
        return;
    char *s = made[made_count].value;
    va_list list;
    va_start(list, format);
    vsnprintf(s, sizeof(made[0].value), format, list);
    va_end(list);
    comma(s);
    made[made_count++].name = name;
}

/* 44100 is 44.1 kHz, 96000 is 96 kHz. */
static const char *khz(int rate)
{
    static char s[3][20];
    static int i;
    i = (i + 1) % 3;
    snprintf(s[i], sizeof(s[i]), "%g", rate / 1000.0);
    return s[i];
}

/* The short way it is written on every hi-fi: FLAC 24/96. A lossy file has no depth; there the bit rate says it. */
static const char *read_quality(const char *path, track_info *t, char *head, size_t size)
{
    char name[16];
    const char *dot = strrchr(path, '.');
    if (!tags_read(path, t)) /* what was found before it broke off can't be trusted */
        *t = (track_info){.bytes = t->bytes};
    snprintf(name, sizeof(name), "%s", t->codec[0] ? t->codec : dot ? dot + 1 : "");
    for (char *c = name; *c && !t->codec[0]; ++c)
        *c = (char)toupper((unsigned char)*c);
    if (t->bits == 1 && t->rate) /* DSD: its name says how many times the rate of a CD */
        snprintf(head, size, "%s %.1f MHz", name, t->rate / 1e6);
    else if (t->bits && t->rate)
        snprintf(head, size, "%s %d/%s", name, t->bits, khz(t->rate));
    else if (t->kbit)
        snprintf(head, size, "%s %d kbps", name, t->kbit);
    else
        snprintf(head, size, "%s", name);
    comma(head);
    return !t->codec[0] ? "" : !t->lossless ? text(T_QUALITY_LOSSY) : t->bits == 1 || (t->bits > 16 && t->rate >= 48000) ? text(T_QUALITY_HIRES)
           : t->bits == 16 && t->rate == 44100 ? text(T_QUALITY_CD) : text(T_QUALITY_LOSSLESS);
}

static const char *channels_text(int n)
{
    static char s[12];
    snprintf(s, sizeof(s), "%d", n);
    return n == 1 ? "Mono" : n == 2 ? "Stereo" : s;
}

/* Three cards made to be photographed, with nothing on them to press: the album, what the song is made of, and its words.
 * Cards of the song that plays go on with the next one; those of any other song stay. */
static uint32_t *photo;
static void share_forget(void)
{
    free(share.text);
    free(share.rows);
    memset(&share, 0, sizeof(share));
}

static int line_now(void);

/* A copy of the words, from the line that is sung now on. */
static bool share_fill(void)
{
    if (!lines || strcmp(song.path, menu_path))
        return false;
    size_t size = 1;
    int now = line_now();
    for (int i = 0; i < lines->count; ++i)
        size += strlen(lines->lines[i].text) + 1;
    share.text = malloc(size);
    share.rows = calloc((size_t)lines->count + 1, sizeof(char *));
    if (!share.text || !share.rows) {
        share_forget();
        return false;
    }
    char *p = share.text;
    for (int i = 0; i < lines->count; ++i) {
        const char *row = lines->lines[i].text;
        if (!*row)
            continue;
        if (i <= now)
            share.at = share.count;
        share.rows[share.count++] = p;
        p = stpcpy(p, row) + 1;
    }
    if (share.count)
        return true;
    free(share.text); /* not a word in it: this is tried again and again */
    free(share.rows);
    share.text = NULL;
    share.rows = NULL;
    return false;
}

static void share_step(int by)
{
    int to = share.at + by;
    if (share.card != CARD_WORDS || !share.count || to < 0 || to >= share.count)
        return;
    share.at = to;
    dirty = true;
}

static void share_hint(void)
{
    if (!share.told) /* once is enough, and later it would only be in the photo */
        toast(text(T_SHARE_ROWS));
    share.told = true;
}

/* There are words only for the song that plays. */
static void share_turn(int by)
{
    int to = (int)share.card + by;
    if (to < CARD_ALBUM || to > CARD_WORDS || (to == CARD_WORDS && !share.count && strcmp(song.path, menu_path)))
        return;
    share.card = to;
    dirty = true;
    hint_hide();
    if (to == CARD_WORDS && (share.count || share_fill()))
        share_hint();
}

/* The card for the words is open but there are none yet. */
static bool share_waits(void)
{
    return screen == S_SHARE && share.card == CARD_WORDS && !share.count;
}

static void share_watch(void)
{
    if (screen == S_SHARE && share.follows && current >= 0 && strcmp(song.path, menu_path)) {
        int card = share.card;
        bool told = share.told;
        share_forget();
        share.card = card;
        share.told = told;
        share.follows = true;
        snprintf(menu_path, sizeof(menu_path), "%s", song.path);
        menu_place = -1; /* that was the place of the other song */
        dirty = true;
    }
    if (!share_waits())
        return;
    if (strcmp(song.path, menu_path)) /* the next song began meanwhile */
        share_turn(-1);
    else if (lines && share_fill()) {
        dirty = true;
        share_hint();
    }
}

/* As many whole lines as fit, from the chosen one on. */
static void share_words(lv_obj_t *all, const palette *p)
{
    enum { WIDTH = 280, MOST = 5 };
    char folded[1300], block[2000] = "";
    int rows = 0;
    font_id f = fold_lines(share.rows[share.at], font(F25X), WIDTH) > MOST ? F18B : F25X;
    for (int i = share.at; i < share.count && i < share.at + 4; ++i) {
        int more = fold_lines(share.rows[i], font(f), WIDTH);
        if (i > share.at && rows + more > MOST)
            break;
        fold(folded, sizeof(folded), share.rows[i], font(f), WIDTH);
        snprintf(block + strlen(block), sizeof(block) - strlen(block), "%s%s", i > share.at ? "\n" : "", folded);
        rows += more;
    }
    lv_obj_t *o = words(all, 40, 0, WIDTH, f == F18B ? 7 : MOST, f, p->ink, block);
    lv_obj_align(o, LV_ALIGN_CENTER, 0, 28);
}

/* How fast the song of this page goes out; 0: it isn't the one that plays, or nobody knows before it plays there. */
static int goes_out(const player_status *p)
{
    bool now = current >= 0 && !strcmp(song.path, menu_path);
    return now && (p->state == PLAYER_PLAYING || p->state == PLAYER_PAUSED) ? p->out_rate : 0;
}

/* All there is to tell about the song, for its page and its card. */
static void find_facts(const track_info *t)
{
    bool now = current >= 0 && !strcmp(song.path, menu_path);
    player_status p = player_get();
    view.facts = true;
    view.rate = goes_out(&p);
    made_count = 0;
    if (t->kbit)
        fact(T_BITRATE, "%d kbps%s", t->kbit, t->varies ? " VBR" : !strcmp(t->codec, "MP3") ? " CBR" : "");
    if (t->rate >= 1000000)
        fact(T_RATE, "%g MHz", t->rate / 1e6);
    else if (t->rate)
        fact(T_RATE, "%s kHz", khz(t->rate));
    if (t->bits)
        fact(T_DEPTH, "%d-bit", t->bits);
    if (t->channels)
        fact(T_CHANNELS, "%s", channels_text(t->channels));
    double plain = (double)t->rate * t->channels * t->bits / 1000;
    if (t->lossless && t->kbit && plain > 0 && t->kbit < plain * 0.99)
        fact(T_COMPRESSION, "%.0f%%", t->kbit * 100 / plain);
    int32_t length = t->duration_ms ? t->duration_ms : now ? p.duration_ms : 0;
    if (length) {
        char s[16];
        clock_text(s, sizeof(s), length);
        fact(T_LENGTH, "%s", s);
    }
    if (t->bytes)
        fact(T_SIZE, "%.1f MB", (double)t->bytes / 1e6);
    if (view.rate) {
        /* What Rimakata itself does to the sound on its way out-> */
        char done_to[100] = "";
        if (p.fitted && t->bits != 1)
            snprintf(done_to, sizeof(done_to), "%s%s%s kHz", t->rate ? khz(t->rate) : "", t->rate ? " → " : "", khz(p.out_rate));
        else if (p.raised > 1)
            snprintf(done_to, sizeof(done_to), "%d×", p.raised);
        if (p.gain_db != 0)
            snprintf(done_to + strlen(done_to), sizeof(done_to) - strlen(done_to), "%sGain %+.1f dB", done_to[0] ? " + " : "", p.gain_db);
        if (disc.equalizing)
            snprintf(done_to + strlen(done_to), sizeof(done_to) - strlen(done_to), "%sEQ", done_to[0] ? " + " : "");
        if (cross)
            snprintf(done_to + strlen(done_to), sizeof(done_to) - strlen(done_to), "%sCrossfeed", done_to[0] ? " + " : "");
        if (disc.tuning.balance)
            snprintf(done_to + strlen(done_to), sizeof(done_to) - strlen(done_to), "%s%s", done_to[0] ? " + " : "", text(T_BALANCE));
        if (way() == 2 && volumes[2] < 100)
            snprintf(done_to + strlen(done_to), sizeof(done_to) - strlen(done_to), "%sVolume %d", done_to[0] ? " + " : "", volumes[2]);
        if (way() == 2 && ao_usb_bits())
            fact(T_OUTPUT, "USB %s kHz %d-bit", khz(p.out_rate), ao_usb_bits());
        else
            fact(T_OUTPUT, "%s%s kHz", ao_wireless() ? "Bluetooth " : "DAC ", khz(p.out_rate));
        if (t->bits == 1)
            fact(T_CONVERTED, "%s", text(T_FROM_DSD));
        if (t->bits != 1 || done_to[0])
            fact(T_CHANGED, "%s", done_to[0] ? done_to : text(T_UNCHANGED));
    }
}

/* What the song is made of, as a table. */
static void share_table(lv_obj_t *all, const track_info *t)
{
    enum { ROWS = 7, STEP = 24 };
    int row = 0;
    find_facts(t);
    int count = 0;
    for (int i = 0; i < made_count; ++i)
        count += made[i].name != T_CHANGED && made[i].name != T_CONVERTED;
    bool full = count > ROWS;
    for (int i = 0; i < made_count && row < ROWS; ++i) {
        if (made[i].name == T_CHANGED || made[i].name == T_CONVERTED || (made[i].name == T_LENGTH && full))
            continue;
        int y = 118 + STEP * row++;
        lv_obj_set_style_text_align(words(all, 48, y + 1, 130, 1, F16, 0xD5CCD0, text(made[i].name)), LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_align(words(all, 152, y, 160, 1, F18B, 0xFFFFFF, made[i].value), LV_TEXT_ALIGN_RIGHT, 0);
    }
}

static void lyrics_message(void);

static void show_share(void)
{
    static track_info t;
    int k = library_find(lib, menu_path);
    if (k < 0) {
        go_back(0);
        return;
    }
    const track *about = &lib->tracks[k];
    const cover *c = big_cover(k);
    const palette *p = c ? &c->colors : &plain_colors;
    char head[60], more[90] = "";
    const char *quality = read_quality(menu_path, &t, head, sizeof(head));
    lv_obj_t *all = button(page, 0, 0, 360, 360, go_back, 0);
    solid(all, share.card == CARD_WORDS ? p->wash : p->ground);
    if (share_waits()) {
        lyrics_message();
        return;
    }
    if (share.card == CARD_FACTS) {
        picture_create(&back_picture, all, 154, 12);
        picture_set(&back_picture, c ? c->thumb : NULL, COVER_THUMB, true);
        words(all, 60, 68, 240, 1, F18B, 0xFFFFFF, title_of(about->title));
        words(all, 50, 90, 260, 1, F16, 0xD5CCD0, artist_of(about->artist));
        share_table(all, &t);
        words(all, 70, 290, 220, 1, F21X, p->accent, head);
        words(all, 90, 317, 180, 1, F16, 0xFFFFFF, quality);
        return;
    }
    if (share.card == CARD_WORDS) {
        picture_create(&back_picture, all, 154, 20);
        picture_set(&back_picture, c ? c->thumb : NULL, COVER_THUMB, true);
        words(all, 60, 76, 240, 1, F18B, 0xFFFFFF, title_of(about->title));
        words(all, 50, 98, 260, 1, F16, p->ink, artist_of(about->artist));
        share_words(all, p);
        words(all, 90, 318, 180, 1, F16, p->ink, head);
        return;
    }
    photo = c ? cover_photo(job_for(k).id, p->ground) : NULL;
    picture_create(&back_picture, all, 0, 0);
    picture_set(&back_picture, photo ? photo : c ? c->full : NULL, COVER_FULL, false);
    words(all, 35, 204, 290, 1, F25X, 0xFFFFFF, title_of(about->title));
    words(all, 40, 235, 280, 1, F18, 0xD5CCD0, artist_of(about->artist));
    words(all, 45, 260, 270, 1, F25X, p->accent, head);
    if (t.bits && t.kbit) /* a lossy head says it already */
        snprintf(more, sizeof(more), "%d kbps, ", t.kbit);
    else if (!t.bits && t.rate) {
        snprintf(more, sizeof(more), "%s kHz", khz(t.rate));
        comma(more);
        strcat(more, ", ");
    }
    snprintf(more + strlen(more), sizeof(more) - strlen(more), "%s", quality);
    words(all, 55, 291, 250, 1, F16, 0xFFFFFF, more);
    words(all, 85, 313, 190, 1, F16, 0xD5CCD0, album_of(about->album));
}

/* ---- what was heard in a month: two more cards for a photo ---- */

static month_report month; /* the one the cards are about */
static bool month_table;   /* the second card, with names */

/* False when nothing is known about it. */
static bool read_month(int which)
{
    month_sum latest;
    if (months_report(which, lib, &month))
        return true;
    /* Heard while nobody knew the day, and that is known by now: it went along to the month that it is. */
    return !which && months_list(&latest, 1) && months_report(latest.month, lib, &month);
}

static void describe_month(int i, roll_row *r)
{
    char time[40], songs[60];
    text_month(r->title, sizeof(r->title), month_rows[i].month);
    text_span(time, sizeof(time), month_rows[i].seconds);
    count_text(songs, sizeof(songs), month_rows[i].plays);
    if (month_rows[i].plays)
        snprintf(r->sub, sizeof(r->sub), text(T_BOTH), time, songs);
    else
        snprintf(r->sub, sizeof(r->sub), "%s", time);
    r->symbol = IC_CALENDAR_MONTH;
}

static void open_month(int i)
{
    if (!read_month(month_rows[i].month))
        return;
    month_table = false;
    go(S_MONTH);
    if (month.song_count || month.artist_count) {
        toast(text(T_SHARE_MORE));
        note_pill.hint = true;
    }
}

/* With only one there is nothing to choose. */
static void open_months(void)
{
    if (month_count == 1)
        open_month(0);
    else
        go(S_MONTHS);
}

static void month_turn(bool to_table)
{
    if (month_table == to_table || !(month.song_count || month.artist_count))
        return;
    month_table = to_table;
    dirty = true;
    hint_hide();
}

/* The name on the left, how much of it on the right. */
static void month_row(lv_obj_t *all, int y, const char *name, const char *much)
{
    lv_obj_set_style_text_align(words(all, 48, y, 184, 1, F18, 0xFFFFFF, name), LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(words(all, 232, y + 1, 80, 1, F16, 0xD5CCD0, much), LV_TEXT_ALIGN_RIGHT, 0);
}

static void month_names(lv_obj_t *all, const palette *p)
{
    enum { HEAD = 23, STEP = 25, GAP = 8, TOP = 98 };
    char much[40];
    int y = TOP + (MONTH_TOP - month.song_count + MONTH_TOP - month.artist_count) * STEP / 2 + (month.song_count && month.artist_count ? 0 : (HEAD + GAP) / 2);
    if (month.artist_count) {
        words(all, 80, y, 200, 1, F18B, p->accent, text(T_ARTISTS));
        y += HEAD;
    }
    for (int i = 0; i < month.artist_count; ++i, y += STEP) {
        text_span(much, sizeof(much), month.artists[i].seconds);
        month_row(all, y, month.artists[i].name, much);
    }
    y += month.artist_count ? GAP : 0;
    if (month.song_count) {
        words(all, 80, y, 200, 1, F18B, p->accent, text(T_ALL_SONGS));
        y += HEAD;
    }
    for (int i = 0; i < month.song_count; ++i, y += STEP) {
        snprintf(much, sizeof(much), "%d×", month.songs[i].plays);
        month_row(all, y, title_of(lib->tracks[month.songs[i].track].title), much);
    }
}

static void show_month(void)
{
    if (!read_month(month.sum.month)) {
        go_back(0);
        return;
    }
    const month_best *best = month.song_count ? month.songs : month.artist_count ? month.artists : NULL;
    const cover *c = best ? big_cover(best->track) : NULL;
    const palette *p = c ? &c->colors : &plain_colors;
    char name[60], time[40], more[300];
    text_month(name, sizeof(name), month.sum.month);
    lv_obj_t *all = button(page, 0, 0, 360, 360, go_back, 0);
    solid(all, p->ground);
    if (month_table) {
        picture_create(&back_picture, all, 154, 12);
        picture_set(&back_picture, c ? c->thumb : NULL, COVER_THUMB, true);
        words(all, 80, 68, 200, 1, F18B, 0xFFFFFF, name);
        month_names(all, p);
        words(all, 110, 317, 140, 1, F16, 0xD5CCD0, "Rimakata");
        return;
    }
    photo = c ? cover_photo(job_for(best->track).id, p->ground) : NULL;
    picture_create(&back_picture, all, 0, 0);
    picture_set(&back_picture, photo ? photo : c ? c->full : NULL, COVER_FULL, false);
    if (!c && !waits_for)
        lv_obj_align(icon(all, IC_CALENDAR_MONTH, I44, p->accent), LV_ALIGN_TOP_MID, 0, 112);
    text_span(time, sizeof(time), month.sum.seconds);
    words(all, 35, 202, 290, 1, F18B, 0xFFFFFF, name);
    words(all, 40, 224, 280, 1, F40X, p->accent, time);
    snprintf(more, sizeof(more), text(month.sum.plays == 1 ? T_MONTH_PLAYED1 : T_MONTH_PLAYED), month.sum.plays);
    if (month.sum.plays)
        words(all, 45, 273, 270, 1, F18, 0xD5CCD0, more);
    if (!best)
        return;
    snprintf(more, sizeof(more), text(T_MONTH_FAVORITE), month.artist_count ? month.artists[0].name : title_of(lib->tracks[best->track].title));
    words(all, 65, month.sum.plays ? 299 : 275, 230, 1, F16, 0xFFFFFF, more);
}

static void show_info(void)
{
    static track_info t;
    if (library_find(lib, menu_path) < 0) {
        go_back(0);
        return;
    }
    char head[60];
    const char *quality = read_quality(menu_path, &t, head, sizeof(head));
    find_facts(&t);
    for (int i = 0; i < made_count; ++i) {
        bool under = text_width(made[i].value) > 150; /* too long to stand next to its name */
        option(NULL, text(made[i].name), under ? "" : made[i].value, false, nothing, 0);
        if (under)
            option_sub(made[i].value);
    }
    show_options(head, quality);
}

/* ---- battery ---- */

#define BATTERY_LOOK_MS 5000
#define CELL_LOOK_MS 5000
static atomic_bool charger_news; /* from the thread that looks after the charger */
static struct {
    int percent; /* -1: the system doesn't tell, and nothing is shown */
    charger_state charger;
    unsigned told; /* why nothing flows in, once for each time the charger is there */
    int most;      /* since it is charged */
    int warned;    /* the last step that was told, 100 for none */
    uint64_t looked;
} battery;

static void charger_changed(void)
{
    charger_news = true;
    wake();
}

static void battery_first(void)
{
    battery.percent = battery.most = port_battery();
    battery.charger = port_charger();
    battery.told = 0;
    battery.warned = 100;
    battery.looked = 0;
}

static void watch_battery(void)
{
    static uint64_t measured;
    uint64_t now = now_ms();
    long current = 0;
    if (now - measured >= CELL_LOOK_MS || now < measured) { /* also in the dark, or most of what flows would be missed */
        measured = now;
        int before = cell_mah();
        cell_feed(now, port_battery(), port_gauge("current_now", &current) ? current : 0);
        usage_feed(now, power_screen_off() && playing && !trouble && player_get().state == PLAYER_PLAYING ? way() : -1, current);
        if (abs(cell_mah() - before) >= 10)
            save();
    }
    static bool alone;
    bool back = alone && !power_unwatched(), seen = !power_unwatched() && !on_photo; /* back: what nobody could see is said now */
    alone = power_unwatched();
    if ((now - battery.looked < BATTERY_LOOK_MS && !charger_news && !back) || power_screen_off())
        return;
    battery.looked = now;
    charger_news = false;
    charger_state charger = port_charger();
    int percent = port_battery();
    dirty |= screen == S_BATTERY && !locked;
    bool in_words = screen == S_USB && usb.charges; /* that page says it itself */
    if ((percent != battery.percent || charger != battery.charger) && (locked || screen == S_HOME || screen == S_PLAYER || screen == S_QUICK || screen == S_FACE || in_words))
        dirty = true;
    bool charging = charger == CHARGER_FILLS;
    battery.most = charging && battery.charger == CHARGER_FILLS && battery.most > percent ? battery.most : percent;
    battery.percent = percent;
    battery.charger = charger;
    if (charger == CHARGER_NONE)
        battery.told = 0;
    else if (!charging && !(battery.told & 1u << charger) && seen) { /* or it would look as if the charger did nothing */
        battery.told |= 1u << charger;
        if (!in_words)
            toast(text(charger == CHARGER_HELD ? T_HELD : T_HEAT));
    }
    if (percent < 0)
        return;
    /* A charger is no reason to be quiet when the battery gets emptier all the same. */
    bool fills = charging && percent + 1 >= battery.most;
    if (fills || percent > 25)
        battery.warned = 100;
    int step = percent <= 10 ? 10 : percent <= 20 ? 20 : 100;
    if (!fills && step < battery.warned && seen) {
        char s[60];
        battery.warned = step;
        snprintf(s, sizeof(s), text(T_BATTERY_LOW), percent);
        toast(s);
    }
}

static void status_words(int x, int y, const char *s)
{
    lv_obj_set_style_text_align(words(page, x, y, 60, 1, F16, 0xFFFFFF, s), LV_TEXT_ALIGN_LEFT, 0);
}

static void status_icon(int x, int y, uint32_t color, const char *symbol)
{
    lv_obj_align(icon(page, symbol, I20, color), LV_ALIGN_TOP_LEFT, (lv_coord_t)x, (lv_coord_t)y);
}

/* The colour of what lies behind this part of the page. picture: the cover that fills it, or NULL. */
static uint32_t colour_behind(const uint32_t *picture, int x, int y, int w, int h)
{
    uint32_t sum[3] = {0}, n = (uint32_t)(w * h);
    if (!picture)
        return lv_color_to32(lv_obj_get_style_bg_color(page, 0)) & 0xFFFFFF;
    for (int i = 0; i < w * h; ++i)
        for (int c = 0; c < 3; ++c)
            sum[c] += picture[(y + i / w) * COVER_FULL + x + i % w] >> c * 8 & 255;
    return sum[2] / n << 16 | sum[1] / n << 8 | sum[0] / n;
}

/* With a charger on the cable a bolt lies on the battery, and a thin gap keeps the two apart. Green: it fills. */
static void battery_sign(int x, int y, const uint32_t *picture)
{
    static const int8_t around[][2] = {{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}, {0, 0}};
    lv_obj_t *o = box(page, x, y + 4, 22, 12);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, rgb(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(o, 150, 0);
    lv_obj_set_style_radius(o, 4, 0);
    int full = battery.percent * 18 / 100;
    filled(page, x + 2, y + 6, full < 2 ? 2 : full, 8, full < 4 ? 1 : 2, battery.charger == CHARGER_FILLS ? 0x57E0B0 : battery.percent <= 20 ? 0xFF6B6B : 0xFFFFFF);
    lv_obj_set_style_bg_opa(filled(page, x + 23, y + 8, 2, 4, 1, 0xFFFFFF), 150, 0);
    if (battery.charger == CHARGER_NONE)
        return;
    uint32_t gap = colour_behind(picture, x + 3, y + 2, 16, 16);
    for (int i = 0; i < 9; ++i)
        lv_obj_align(icon(page, IC_BOLT, I16, i < 8 ? gap : 0xFFFFFF), LV_ALIGN_TOP_LEFT, (lv_coord_t)(x + 3 + around[i][0]), (lv_coord_t)(y + 2 + around[i][1]));
}

/* One quiet line at the very top, the same on every page that has it: the battery, and the moon while the sleep timer
 * runs. Its letters stay as small as its signs. picture: the cover that fills the page, or NULL. Returns false when
 * there is nothing to tell. */
static bool status_line(int y, const uint32_t *picture)
{
    bool larger = draw_is_larger();
    draw_larger(false);
    char power[8] = "", left[60], *space;
    bool naps = nap_text(left, sizeof(left));
    if ((space = strchr(left, ' '))) /* the number is enough next to the moon */
        *space = '\0';
    if (battery.percent >= 0)
        snprintf(power, sizeof(power), "%d%%", battery.percent);
    int sign = *power ? 29 : 0, w1 = *power ? text_width(power) : 0, gap = *power && naps ? 12 : 0;
    int w2 = !naps ? 0 : nap.at_end ? 18 : text_width(left), x = 180 - (sign + w1 + gap + (naps ? 20 + w2 : 0)) / 2;
    if (*power)
        battery_sign(x, y, picture);
    x += sign;
    if (*power)
        status_words(x, y, power);
    x += w1 + gap;
    if (naps) {
        status_icon(x - 1, y, 0xFFFFFF, IC_BEDTIME);
        if (nap.at_end)
            status_icon(x + 19, y, 0xFFFFFF, IC_MUSIC_NOTE);
        else
            status_words(x + 21, y, left);
    }
    draw_larger(larger);
    return *power || naps;
}

/* The time until the music stops, as a thin ring that shrinks along the rim of the round screen. */
static int nap_angle(void)
{
    uint64_t now = now_ms();
    return !nap.until || nap.until <= now ? 0 : (int)((nap.until - now) * 360 / nap.length);
}

static lv_obj_t *thin_ring(int x, int y, int size, int width, uint32_t color, int angle);
static void nap_ring(void)
{
    if (!nap.until)
        return;
    view.angle = nap_angle();
    view.ring = thin_ring(3, 3, 354, 3, colors.accent, view.angle);
}

/* ---- home ---- */

static void open_likes(int unused)
{
    (void)unused;
    open_source((source){.kind = FROM_LIKES});
}

static void open_all(int unused)
{
    (void)unused;
    open_source((source){.kind = FROM_ALL});
}

/* Who taps his way back may tap once more than there are pages. */
static void list_page(int count, void (*describe)(int, roll_row *), action tap, const char *(*name)(int), int title);

static void open_recent(int unused)
{
    (void)unused;
    if (now_ms() - came_home <= 600 || page_old())
        return;
    go(S_RECENT);
}

static void tap_back(int unused)
{
    (void)unused;
    if (!tapped_twice(false, 400))
        go_back(0);
}

static int recent_shown[STORE_RECENT], recent_first[STORE_RECENT], recent_songs[STORE_RECENT]; /* of each row: its place, a song of it, how many it has */
static char recent_top[sizeof(((source *)0)->name)]; /* the folder with all others */

static void describe_recent(int i, roll_row *r)
{
    static const int kinds[] = {[FROM_ALL] = T_ALL_SONGS, [FROM_ARTIST] = T_ONE_ARTIST, [FROM_GENRE] = T_ONE_GENRE, [FROM_LIST] = T_ONE_LIST, [FROM_LIKES] = T_LIKED,
                                [FROM_SEARCH] = T_FIND, [FROM_NEW] = T_LATEST, [FROM_OFTEN] = T_OFTEN, [FROM_FOLDER] = T_ONE_FOLDER};
    static const char *const symbols[] = {[FROM_ALL] = IC_MUSIC_NOTE, [FROM_GENRE] = IC_SELL, [FROM_LIST] = IC_QUEUE_MUSIC, [FROM_LIKES] = IC_FAVORITE, [FROM_SEARCH] = IC_SEARCH,
                                          [FROM_NEW] = IC_SCHEDULE, [FROM_OFTEN] = IC_WHATSHOT, [FROM_FOLDER] = IC_FOLDER};
    source s = recent_at(recent_shown[i]);
    const track *t = &lib->tracks[recent_first[i]];
    bool top = s.kind == FROM_FOLDER && !strcmp(s.name, recent_top); /* called as on its own page */
    bool named = s.kind != FROM_ALL && s.kind != FROM_LIKES && s.kind != FROM_NEW && s.kind != FROM_OFTEN && !top;
    r->on = plays_this(&s);
    if (s.kind == FROM_ALBUM) {
        snprintf(r->title, sizeof(r->title), "%s", album_of(t->album));
        snprintf(r->sub, sizeof(r->sub), "%s", artist_of(*t->album_artist ? t->album_artist : t->artist));
    } else {
        snprintf(r->title, sizeof(r->title), "%s", !named ? text(top ? T_FOLDERS : kinds[s.kind]) : s.kind == FROM_FOLDER ? path_name(s.name) : *s.name ? s.name : text(s.kind == FROM_GENRE ? T_NO_GENRE : T_NO_ARTIST));
        char count[60];
        count_text(count, sizeof(count), recent_songs[i]);
        snprintf(r->sub, sizeof(r->sub), named ? "%s · %s" : "%s", named ? text(kinds[s.kind]) : count, count);
    }
    if (s.kind == FROM_ALBUM || s.kind == FROM_ARTIST) {
        r->art = art_of(recent_first[i]);
        r->art_path = art_path(recent_first[i]);
        r->round = s.kind == FROM_ARTIST;
    } else
        r->symbol = symbols[s.kind];
}

static void tap_recent(int i)
{
    if (!page_old())
        open_source(recent_at(recent_shown[i]));
}

static void show_recent(void)
{
    int rows = 0;
    folders_top(lib, opt.music, recent_top, sizeof(recent_top));
    for (int i = 0; i < recent_count; ++i) {
        source s = recent_at(i);
        int count = 0, *all = s.kind <= FROM_FOLDER ? songs_of(&s, &count) : NULL;
        if (all && count) { /* else it isn't on the card any more */
            recent_shown[rows] = i;
            recent_first[rows] = all[0];
            recent_songs[rows++] = count;
        }
        free(all);
    }
    search_forget();
    if (rows)
        list_page(rows, describe_recent, tap_recent, NULL, T_RECENT);
    else
        message(M_NO_RECENT, NULL, NULL, 0, NULL, 0, 56, 226);
}

/* ---- a newer version, for who wants to be told ---- */

#define DAY_S 86400
#define DAYS_AS_VISITS 10 /* The Disc loses the day when it is switched off, until a server says it. So many visits then stand for the three days. */
static bool notice_there(void)
{
    return notice.on && newer_version(notice.version, RK_VERSION);
}

/* Once a day at the most, and along with something else that needs the Wi-Fi. Only when there was nothing for days, or no way to
 * it, the Wi-Fi is switched on for this alone. */
static void watch_notice(void)
{
    char version[16];
    if (update_heard(version)) {
        notice.known = clock_now();
        notice.visits = 0;
        snprintf(notice.version, sizeof(notice.version), "%s", version);
        if (notice.on)
            save();
        dirty |= screen == S_HOME || screen == S_SETTINGS;
    }
    if (!notice.on || careful)
        return;
    uint64_t now = now_ms();
    if (!notice.counted && now - notice.opened >= 60000) {
        notice.counted = true;
        ++notice.visits;
        save();
    }
    int64_t day = clock_now(), ago = !day ? (notice.visits >= DAYS_AS_VISITS ? 3 * DAY_S : DAY_S) : day < notice.known ? 3 * DAY_S : day - notice.known;
    if (ago < DAY_S)
        return;
    if (ago >= 3 * DAY_S && !notice.alone && now - notice.opened >= 300000) {
        notice.alone = true;
        notice.asked = now;
        notice.visits = 0; /* without an answer as well: it isn't tried at every visit from now on */
        save();
        update_peek(PEEK_NOW, notice.known);
    } else if (!notice.asked || now - notice.asked >= 3600000) {
        notice.asked = now;
        update_peek(PEEK_ALONG, notice.known);
    }
}

/* Who was told about it goes on to it. */
static void open_about(int unused)
{
    (void)unused;
    go(S_ABOUT);
    if (notice_there())
        update_look();
}

static void show_home(void)
{
    static const struct { const char *symbol; int words; action run; int arg; } tiles[] = {
        {IC_FAVORITE, T_LIKED, open_likes, 0}, {IC_QUEUE_MUSIC, T_PLAYLISTS, open_page, S_LISTS},
        {IC_ALBUM, T_ALBUMS, open_page, S_ALBUMS}, {IC_PERSON, T_ARTISTS, open_page, S_ARTISTS},
        {IC_SELL, T_GENRES, open_page, S_GENRES}, {IC_MUSIC_NOTE, T_ALL_SONGS, open_all, 0}};
    int y = status_line(11, NULL) ? 18 : 8;
    icon_button(page, 97, y, 50, IC_SEARCH, I26, colors.ink, open_search, 0);
    icon_button(page, 155, y, 50, IC_HISTORY, I26, colors.ink, open_recent, 0);
    icon_button(page, 213, y, 50, IC_SETTINGS, I26, colors.dim, open_page, S_SETTINGS);
    if (notice_there())
        filled(page, 245, y + 8, 10, 10, 5, colors.accent);
    for (int i = 0; i < 6; ++i) {
        lv_obj_t *o = solid(button(page, 40 + i % 2 * 143, 68 + i / 2 * 70, 137, 64, tiles[i].run, tiles[i].arg), SURFACE);
        lv_obj_set_style_radius(o, 20, 0);
        lv_obj_align(icon(o, tiles[i].symbol, I26, colors.accent), LV_ALIGN_LEFT_MID, 13, 0);
        lv_obj_t *w = fitting(words(o, 46, (64 - tall(F18B)) / 2, 88, 1, F18B, colors.ink, text(tiles[i].words)), F18B, text(tiles[i].words), 88);
        lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_LEFT, 0);
    }
}

/* ---- player ---- */

static int bar_width(int32_t at)
{
    return song.duration_ms > 0 ? (int)((int64_t)at * 228 / song.duration_ms) : 0;
}

static void show_time(int32_t at)
{
    char s[24];
    if (!view.now)
        return;
    clock_text(s, sizeof(s), at);
    set_words(view.now, s);
    int w = bar_width(at);
    if (lv_obj_get_width(view.bar) != w) {
        lv_obj_set_width(view.bar, (lv_coord_t)w);
        lv_obj_set_x(view.knob, (lv_coord_t)(66 + w - 6));
    }
}

static void bar_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    if (!lv_indev_get_act() || song.duration_ms <= 0 || hand.on_dim)
        return;
    static int held; /* the finger stays on the bar while the next song begins: that one isn't thrown to somewhere */
    if (code == LV_EVENT_PRESSED)
        held = current;
    else if (held != current) {
        scrub = -1;
        return;
    }
    lv_indev_get_point(lv_indev_get_act(), &p);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        hand.seeking = true;
        int x = p.x < 66 ? 0 : p.x > 294 ? 228 : p.x - 66;
        /* Sliding far away from the bar takes it back. */
        scrub = abs(p.y - 203) > 70 ? -1 : (int32_t)((int64_t)x * song.duration_ms / 228);
        show_time(scrub >= 0 ? scrub : position());
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (code == LV_EVENT_RELEASED && scrub >= 0 && !flicked()) {
            if (!trouble) /* from there it is tried again */
                player_seek(scrub);
            stopped_at = scrub;
        }
        scrub = -1;
    }
}

static void like_now(int unused)
{
    (void)unused;
    like_song(song.path);
    dirty = true;
}

static void menu_now(int unused)
{
    (void)unused;
    snprintf(menu_path, sizeof(menu_path), "%s", song.path);
    menu_place = -1;
    go(S_MENU);
}

static void flip_shuffle(int unused)
{
    (void)unused;
    queue_set_shuffle(!queue_shuffle());
    toast(text(queue_shuffle() ? T_SHUFFLE_ON : T_SHUFFLE_OFF));
    dirty = true;
    save();
}

static void turn_repeat(int unused)
{
    (void)unused;
    queue_set_repeat((repeat_mode)((queue_repeat() + 1) % 3));
    if (queue_repeat() != REPEAT_OFF)
        queue_drop_added(); /* what was chosen is what comes again */
    toast(text(T_REPEAT_OFF + (int)queue_repeat()));
    dirty = true;
    save();
}

static void pick_star(int stars)
{
    stars_set(menu_path, stars);
    go_back(0);
    dirty = true;
}

static void show_stars(void)
{
    int now = stars_get(menu_path);
    char s[12];
    option(IC_REMOVE, text(T_RATING_NONE), "", now == 0, pick_star, 0);
    for (int i = 1; i <= STARS_MOST; ++i) {
        snprintf(s, sizeof(s), "%d/5", i);
        option(IC_AUTO_AWESOME, s, "", now == i, pick_star, i);
    }
    show_options(text(T_RATING), NULL);
}

#define DISC 182
#define RING_GAP 9
static const cover_scene *scene_of(const cover *c, int disc);
static void show_disc_of(const cover *c, const cover_scene *s, int x, int y, int size, int gap, int width);

static bool zen;

static void center_tapped(lv_event_t *e)
{
    (void)e;
    zen = true;
    go(S_ZEN);
}

static void show_zen(void)
{
    const cover *c = big_cover(current);
    const cover_scene *s = scene_of(c, DISC);
    if (s) {
        picture_create(&back_picture, page, 0, 0);
        picture_set(&back_picture, s->back, COVER_FULL, false);
    }
    show_disc_of(c, s, 180 - DISC / 2, 180 - DISC / 2, DISC, RING_GAP, 5);
    if (current >= 0) {
        words(page, 20, 300, 320, 1, F25X, 0xFFFFFF, title_of(song.title));
        words(page, 20, 332, 320, 1, F18, 0xD5CCD0, artist_of(song.artist));
    }
}

static void show_player(void)
{
    const cover *c = big_cover(current);
    picture_create(&back_picture, page, 0, 0);
    picture_set(&back_picture, c ? c->full : NULL, COVER_FULL, false);
    nap_ring();
    icon_button(page, 150, status_line(16, c ? c->full : NULL) ? 23 : 4, 60, IC_EXPAND_MORE, I34, 0xFFFFFF, go_back, 0);

    lv_obj_t *center = box(page, 36, 30, 288, 154);
    lv_obj_add_flag(center, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(center, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(center, center_tapped, LV_EVENT_SHORT_CLICKED, NULL);
    icon_button(page, 16, 131, 50, IC_MORE_HORIZ, I26, 0xFFFFFF, menu_now, 0);
    bool liked = likes_has(song.path);
    icon_button(page, 294, 131, 50, liked ? IC_FAVORITE : IC_FAVORITE_BORDER, I26, liked ? colors.accent : 0xFFFFFF, like_now, 0);
    /* A long title takes two smaller lines. */
    if (fold_lines(title_of(song.title), font(F25X), 224) > 1)
        lv_obj_align(words(page, 68, 0, 224, 2, F21X, 0xFFFFFF, title_of(song.title)), LV_ALIGN_BOTTOM_LEFT, 68, -199);
    else
        words(page, 68, 129, 224, 1, F25X, 0xFFFFFF, title_of(song.title));
    words(page, 68, 161, 224, 1, F18, bt_first ? colors.accent : 0xD5CCD0, bt_first ? text(T_BT_WAITS) : artist_of(song.artist));

    filled(page, 66, 200, 228, 5, 2, 0x6A6066);
    view.bar = filled(page, 66, 200, 0, 5, 2, 0xFFFFFF);
    view.knob = filled(page, 60, 196, 13, 13, 7, 0xFFFFFF);
    char s[24];
    view.now = words(page, 42, 210, 70, 1, F16, 0xD5CCD0, "0:00");
    clock_text(s, sizeof(s), song.duration_ms);
    words(page, 248, 210, 70, 1, F16, 0xD5CCD0, song.duration_ms > 0 ? s : "");
    show_time(position());
    lv_obj_t *touch = box(page, 52, 184, 256, 48);
    lv_obj_add_flag(touch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(touch, bar_event, LV_EVENT_ALL, NULL);

    icon_button(page, 31, 243, 46, IC_SHUFFLE, I26, queue_shuffle() ? colors.accent : 0xD5CCD0, flip_shuffle, 0);
    bool far = song.duration_ms >= LONG_MS; /* a stroke still leads to another song */
    icon_button(page, 84, 238, 56, far ? IC_REPLAY_15 : IC_SKIP_PREVIOUS, I44, 0xFFFFFF, far ? jump : previous_song, -JUMP_MS);
    view.play = lv_obj_get_child(solid(icon_button(page, 148, 234, 64, IC_PLAY_ARROW, I44, 0x000000, toggle, 0), 0xFFFFFF), 0);
    icon_button(page, 220, 238, 56, far ? IC_FORWARD_15 : IC_SKIP_NEXT, I44, 0xFFFFFF, far ? jump : next_song, JUMP_MS);
    icon_button(page, 283, 243, 46, queue_repeat() == REPEAT_ONE ? IC_REPEAT_ONE : IC_REPEAT, I26, queue_repeat() ? colors.accent : 0xD5CCD0, turn_repeat, 0);
    show_playing();

    icon_button(page, 116, 306, 48, IC_LYRICS, I26, 0xFFFFFF, open_page, S_LYRICS);
    icon_button(page, 196, 306, 48, IC_QUEUE_MUSIC, I26, 0xFFFFFF, open_page, S_QUEUE);
}

/* ---- the locked screen ---- */

/* The colours of the cover, far out of focus, and in front of them what time it is and which song plays. While nobody knows the time,
 * the cover has its place. Either way it is a disc, and the song a ring along its edge. */
#define SMALL_DISC 56
#define SMALL_GAP 5
static cover_scene scene; /* of scene_id, for the locked screen and behind the lyrics */
static int scene_disc;    /* how large the disc of it is */
static uint64_t scene_id;
static bool scene_whole;  /* with the disc, and from the finished cover */
static picture disc_picture;

/* disc: how large that is to be, or 0 when only the colours are wanted. */
static const cover_scene *scene_of(const cover *c, int disc)
{
    uint64_t id = job_for(current).id;
    if (!c)
        return NULL;
    if (id != scene_id || !scene_whole || (disc && disc != scene_disc)) {
        cover_scene_free(&scene);
        scene_id = id;
        scene_disc = disc ? disc : lock_face == FACE_RECORD ? FACE_LABEL : SMALL_DISC; /* the locked screen will mostly want that one */
        scene_whole = cover_scene_make(id, c, scene_disc, &scene);
    }
    return scene_whole ? &scene : NULL;
}

static int song_angle(void)
{
    int32_t length = song.duration_ms, at = position();
    return length <= 0 ? 0 : at >= length ? 360 : (int)((int64_t)at * 360 / length);
}

static lv_obj_t *thin_ring(int x, int y, int size, int width, uint32_t color, int angle)
{
    lv_obj_t *o = lv_arc_create(page);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_set_size(o, (lv_coord_t)size, (lv_coord_t)size);
    lv_arc_set_rotation(o, 270);
    lv_arc_set_bg_angles(o, 0, 360);
    lv_obj_set_style_arc_width(o, (lv_coord_t)width, LV_PART_MAIN);
    lv_obj_set_style_arc_color(o, rgb(0xFFFFFF), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(o, 36, LV_PART_MAIN);
    lv_obj_set_style_arc_width(o, (lv_coord_t)width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(o, rgb(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(o, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(o, true, LV_PART_INDICATOR);
    lv_arc_set_angles(o, 0, (uint16_t)angle);
    return o;
}

/* The plate under it is as wide as it needs. */
static void show_day(const char *s)
{
    set_words(view.day, s);
    if (view.plate) {
        int w = text_width(s) + 28;
        lv_obj_set_width(view.plate, (lv_coord_t)w);
        lv_obj_set_x(view.plate, (lv_coord_t)(180 - w / 2));
    }
}

/* Returns when it will look different. */
static int show_clock(int next)
{
    char s[80];
    struct tm now;
    bool known = clock_local(&now);
    if (known != ((view.clock || view.dial) && !view.sample)) { /* somebody has only just said it */
        dirty = true;
        return 1;
    }
    if (!known)
        return next;
    snprintf(s, sizeof(s), "%02d:%02d", now.tm_hour, now.tm_min);
    set_words(view.clock, s);
    if (view.dial)
        face_hands(view.dial, now.tm_hour, now.tm_min);
    text_date(s, sizeof(s), &now);
    show_day(s);
    int left = (60 - now.tm_sec) * 1000;
    return left < next ? left : next;
}

static void show_disc_of(const cover *c, const cover_scene *s, int x, int y, int size, int gap, int width)
{
    lv_obj_t *o = filled(page, x, y, size, size, size / 2, c ? colors.wash : raised_color);
    if (!c)
        lv_obj_center(icon(o, IC_MUSIC_NOTE, size > 100 ? I44 : I26, colors.dim));
    picture_create(&disc_picture, page, x, y);
    picture_set(&disc_picture, s ? s->disc : NULL, size, true);
    view.angle = current >= 0 ? song_angle() : 0;
    view.ring = thin_ring(x - gap, y - gap, size + 2 * gap, width, playing ? colors.accent : 0xD5CCD0, view.angle);
}

/* ---- what it looks like ---- */

static uint32_t *record;       /* only while that face is in use */
static uint32_t *behind_words; /* the cover of behind_id, for the face that shows all of it */
static uint64_t behind_id;

static const uint32_t *cover_behind(const cover *c)
{
    uint64_t id = job_for(current).id;
    if (c && (!behind_words || id != behind_id)) {
        free(behind_words);
        behind_words = cover_face(id, c);
        behind_id = id;
    }
    return c ? behind_words : NULL;
}

/* What the page before it has shown must be gone. */
static void faces_rest(int but)
{
    if (but != FACE_RECORD) {
        free(record);
        record = NULL;
    }
    if (but != FACE_COVER) {
        free(behind_words);
        behind_words = NULL;
    }
    if (but != FACE_PHOTO)
        photo_forget();
    if (but != FACE_GIF && gif_obj) {
        lv_obj_del(gif_obj);
        gif_obj = NULL;
    }
}

static const char *lock_title(void) { return current >= 0 ? title_of(song.title) : "Rimakata"; }
static const char *lock_artist(void) { return current >= 0 ? artist_of(song.artist) : ""; }

/* How far the song is, along the rim. */
static void song_ring(void)
{
    if (current < 0)
        return;
    view.angle = song_angle();
    view.ring = thin_ring(3, 3, 354, 4, playing ? colors.accent : 0xD5CCD0, view.angle);
}

/* The time in large digits. Without it the cover is the large one. */
static void face_digits(const cover *c, const cover_scene *s, bool known)
{
    enum { CARD = 178, CARD_HEIGHT = 80, WORDS = 172 };
    const char *title = lock_title(), *artist = lock_artist();
    if (!known) {
        int left = 180 - DISC / 2;
        show_disc_of(c, s, left, 50, DISC, RING_GAP, 4);
        words(page, 62, 249, 236, 1, F21X, 0xFFFFFF, title);
        words(page, 74, 275, 212, 1, F16, 0xE6DFE2, artist);
        return;
    }
    int down = current >= 0 ? 0 : 40; /* alone it stands in the middle */
    view.clock = words(page, 60, 34 + down, 240, 1, F72X, 0xFFFFFF, "");
    view.day = words(page, 50, 122 + down, 260, 1, F18, 0xE6DFE2, "");
    if (current >= 0) {
        int wide = width_in(F18B, title), wide2 = text_width(artist), w = wide > wide2 ? wide : wide2;
        w = w > WORDS ? WORDS : w + 2;
        int edge = (CARD_HEIGHT - SMALL_DISC) / 2, all = edge + SMALL_DISC + 14 + w + 28, x = 180 - all / 2;
        lv_obj_set_style_bg_opa(filled(page, x, CARD, all, CARD_HEIGHT, CARD_HEIGHT / 2, 0xFFFFFF), 28, 0);
        show_disc_of(c, s, x + edge, CARD + edge, SMALL_DISC, SMALL_GAP, 3);
        x += edge + SMALL_DISC + 14;
        lv_obj_set_style_text_align(words(page, x, CARD + 17, w, 1, F18B, 0xFFFFFF, title), LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_style_text_align(words(page, x, CARD + 42, w, 1, F16, 0xF6F2F4, artist), LV_TEXT_ALIGN_LEFT, 0);
    }
}

/* A dial. What is written there lies on plates above the hands, so it can be read at any time of the day. */
static void face_hands_of(const cover *c)
{
    enum { CARD = 232, HIGH = 58, WORDS = 150 };
    song_ring();
    view.dial = face_dial(page);
    view.plate = filled(page, 100, 56, 160, 27, 13, colors.ground);
    view.day = words(view.plate, 0, 0, 260, 1, F16, 0xFFFFFF, "");
    lv_obj_center(view.day);
    if (current < 0)
        return;
    const char *title = lock_title(), *artist = lock_artist();
    int wide = width_in(F18B, title), wide2 = text_width(artist), w = wide > wide2 ? wide : wide2;
    w = w > WORDS ? WORDS : w + 2;
    int edge = (HIGH - COVER_DOT) / 2, all = edge + COVER_DOT + 12 + w + 22, x = 180 - all / 2;
    filled(page, x, CARD, all, HIGH, HIGH / 2, colors.ground);
    picture_create(&disc_picture, page, x + edge, CARD + edge);
    picture_set(&disc_picture, c ? c->dot : NULL, COVER_DOT, true);
    x += edge + COVER_DOT + 12;
    lv_obj_set_style_text_align(words(page, x, CARD + 7, w, 1, F18B, 0xFFFFFF, title), LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(words(page, x, CARD + 30, w, 1, F16, 0xF6F2F4, artist), LV_TEXT_ALIGN_LEFT, 0);
}

/* The cover fills the screen, and the time stands in its lower part. */
static void face_cover_of(bool known)
{
    song_ring();
    if (current < 0)
        lv_obj_align(icon(page, IC_MUSIC_NOTE, I44, colors.dim), LV_ALIGN_TOP_MID, 0, 96);
    if (known) {
        view.clock = words(page, 60, 150, 240, 1, F72X, 0xFFFFFF, "");
        view.day = words(page, 50, 238, 260, 1, F18, 0xF6F2F4, "");
    }
    if (current < 0)
        return;
    words(page, 66, known ? 266 : 236, 228, 1, known ? F18B : F21X, 0xFFFFFF, lock_title());
    if (!known)
        words(page, 74, 264, 212, 1, F16, 0xF6F2F4, lock_artist());
}

#define SPIN_STEP_MS 33 /* each is a new picture of the label */
#define SPIN_STEPS 240  /* once round in eight seconds: a real one would be too quick to look at */
static struct {
    uint64_t since; /* it turns, and up to then that is counted; 0: it stands */
    int ms;
} spin;

/* In tenths of a degree. */
static int spin_angle(bool turns)
{
    uint64_t now = now_ms();
    if (spin.since && now - spin.since < 1000) /* else nobody saw it meanwhile */
        spin.ms = (int)((spin.ms + (now - spin.since)) % (SPIN_STEPS * SPIN_STEP_MS));
    spin.since = turns ? now : 0;
    return spin.ms / SPIN_STEP_MS * 3600 / SPIN_STEPS;
}

/* Nothing moves while the light is dim. */
static bool record_turns(void)
{
    return playing && !trouble && !power_screen_dim() && !power_screen_off();
}

static void face_record_of(const cover *c, const cover_scene *s, bool known)
{
    enum { LEFT = 180 - FACE_LABEL / 2 };
    song_ring();
    lv_obj_t *o = box(page, LEFT, LEFT, FACE_LABEL, FACE_LABEL); /* turned, the corners of the picture would reach further, and all that be drawn again */
    if (!s)
        lv_obj_center(icon(filled(o, 0, 0, FACE_LABEL, FACE_LABEL, FACE_LABEL / 2, c ? colors.wash : raised_color), IC_MUSIC_NOTE, I44, colors.dim));
    picture_create(&disc_picture, o, 0, 0);
    picture_set(&disc_picture, s ? s->disc : NULL, FACE_LABEL, true);
    lv_img_set_pivot(disc_picture.obj, FACE_LABEL / 2, FACE_LABEL / 2);
    lv_img_set_angle(disc_picture.obj, (int16_t)spin_angle(false));
    if (s)
        filled(o, FACE_LABEL / 2 - 5, FACE_LABEL / 2 - 5, 11, 11, 5, 0x0D0D0E);
    if (known) {
        view.clock = words(page, 100, 33, 160, 1, F40X, 0xFFFFFF, "");
        view.day = words(page, 60, 81, 240, 1, F16, 0xE6DFE2, "");
    }
    if (current < 0)
        return;
    words(page, 66, 256, 228, 1, F18B, 0xFFFFFF, lock_title());
    words(page, 80, 278, 200, 1, F16, 0xE6DFE2, lock_artist());
}

/* known: the time. Without it hands make no sense, and the large cover has its place. */
static void show_face(bool known)
{
    const cover *c = current >= 0 ? big_cover(current) : NULL;
    view.face = lock_face == FACE_HANDS && !known ? FACE_DIGITS : lock_face;
    faces_rest(view.face);
    const cover_scene *s = view.face == FACE_COVER ? NULL : scene_of(c, view.face == FACE_DIGITS ? known ? SMALL_DISC : DISC : view.face == FACE_RECORD ? FACE_LABEL : 0);
    if (view.face == FACE_RECORD && !record)
        record = face_record();
    const uint32_t *back = view.face == FACE_RECORD ? record : view.face == FACE_COVER ? cover_behind(c) : view.face == FACE_PHOTO ? photo_load() : s ? s->back : NULL;
    colors = c ? c->colors : plain_colors;
    lv_obj_set_style_bg_color(page, rgb(view.face == FACE_PHOTO && photo_data ? 0x000000 : c ? colors.ground : 0x000000), 0);
    lv_obj_invalidate(page);
    picture_create(&back_picture, page, 0, 0);
    picture_set(&back_picture, back, view.face == FACE_PHOTO ? photo_w : COVER_FULL, false);
    if (locked)
        status_line(!known ? 14 : view.face == FACE_RECORD ? 16 : view.face == FACE_HANDS ? 27 : 22, back);
    if (view.face == FACE_DIGITS)
        face_digits(c, s, known);
    else if (view.face == FACE_HANDS)
        face_hands_of(c);
    else if (view.face == FACE_COVER)
        face_cover_of(known);
    else if (view.face == FACE_PHOTO) {
        /* The time and the song, on a dark veil over the photo so the words are readable. */
        int down = current >= 0 ? 0 : 40;
        view.clock = words(page, 60, 34 + down, 240, 1, F72X, 0xFFFFFF, "");
        view.day = words(page, 50, 122 + down, 260, 1, F18, 0xE6DFE2, "");
        if (current >= 0) {
            words(page, 20, 280, 320, 1, F25X, 0xFFFFFF, title_of(song.title));
            words(page, 20, 312, 320, 1, F18, 0xD5CCD0, artist_of(song.artist));
        }
        view.ring = thin_ring(180 - 40, 180 - 40, 80, 3, playing ? colors.accent : 0xD5CCD0, song_angle());
    } else if (view.face == FACE_GIF) {
        /* A GIF that plays by itself, with the time and song on top of it. */
        if (gif_path[0] && !gif_obj) {
            gif_obj = lv_gif_create(page);
            lv_gif_set_src(gif_obj, gif_path);
            lv_obj_center(gif_obj);
        } else if (!gif_path[0] && gif_obj) {
            lv_obj_del(gif_obj);
            gif_obj = NULL;
        }
        int down = current >= 0 ? 0 : 40;
        view.clock = words(page, 60, 34 + down, 240, 1, F72X, 0xFFFFFF, "");
        view.day = words(page, 50, 122 + down, 260, 1, F18, 0xE6DFE2, "");
        if (current >= 0) {
            words(page, 20, 280, 320, 1, F25X, 0xFFFFFF, title_of(song.title));
            words(page, 20, 312, 320, 1, F18, 0xD5CCD0, artist_of(song.artist));
        }
        view.ring = thin_ring(180 - 40, 180 - 40, 80, 3, playing ? colors.accent : 0xD5CCD0, song_angle());
    } else
        face_record_of(c, s, known);
    if (known) {
        show_clock(0);
        note_move();
    }
}

/* What moves on it. */
static int face_refresh(int next)
{
    int angle = song_angle();
    if (view.ring && angle != view.angle)
        lv_arc_set_angles(view.ring, 0, (uint16_t)(view.angle = angle));
    next = show_clock(next);
    if (view.face == FACE_RECORD && disc_picture.obj) {
        bool turns = record_turns();
        angle = spin_angle(turns);
        if (angle != lv_img_get_angle(disc_picture.obj))
            lv_img_set_angle(disc_picture.obj, (int16_t)angle);
        if (turns)
            next = LV_MIN(next, SPIN_STEP_MS - spin.ms % SPIN_STEP_MS);
    }
    return playing && next > 1000 ? 1000 : next;
}

/* What a touch in the pocket gets to see: nothing on it can be pressed. */
static void show_lock(void)
{
    enum { HINT = 300 };
    struct tm now;
    show_face(clock_local(&now)); /* asked only once: somebody can say it while the cover is being made ready */
    /* Follows the finger a little way up, so it shows by itself what opens it. */
    view.hint = box(page, 80, HINT, 200, 44);
    view.hint_at = HINT;
    lv_obj_align(icon(view.hint, IC_KEYBOARD_ARROW_UP, I20, 0xFFFFFF), LV_ALIGN_TOP_MID, 0, 0);
    char hint[80];
    snprintf(hint, sizeof(hint), "%s", text(T_LOCK_OPEN));
    int w = text_width(hint), x = 100 - (w + 20) / 2;
    lv_obj_align(icon(view.hint, IC_LOCK, I16, 0xE6DFE2), LV_ALIGN_TOP_LEFT, (lv_coord_t)x, 20);
    lv_obj_set_style_text_align(words(view.hint, x + 20, 18, w + 6, 1, F16, 0xE6DFE2, hint), LV_TEXT_ALIGN_LEFT, 0);
}

/* ---- lyrics ---- */

#define SHEET_LABELS 16
#define SHEET_FOOT 262   /* below it the signs are aimed at, unless a line begins there */
#define SHEET_END 282
#define SHEET_TOP 72     /* what is above and below is covered by the title and the buttons */
static struct {
    lv_obj_t *box, *label[SHEET_LABELS], *also[SHEET_LABELS]; /* the second ones only when there is a translation */
    int shows[SHEET_LABELS], *top, count, now;
    uint64_t touched; /* the listener reads elsewhere: don't pull the page away */
} sheet;

static const char *line_text(int i)
{
    return *lines->lines[i].text || lines->plain ? lines->lines[i].text : "• • •";
}

/* The sizes to choose from: how many rows of one can be seen at once, the room after a line, and the letters of words without
 * times, which are always read a page at a time. */
static const struct {
    font_id sung;
    int rows, gap;
    font_id plain, also;
} lyrics_sizes[LYRICS_SIZES] = {{F25X, 6, 14, F18B, F18}, {F30X, 5, 17, F22X, F18}, {F40X, 4, 20, F25X, F22X}};

static int line_width(void)
{
    return lyrics_size ? 280 : 264;
}

/* The translation of a line, or NULL when there is none to be shown. Good until another line is asked for. */
static const char *also_text(int i)
{
    static char both[900];
    const lrc_line *l = &lines->lines[i];
    if (!translated || lines->plain)
        return NULL;
    if (!l->more)
        return l->also;
    snprintf(both, sizeof(both), "%s\n%s", l->also, l->more);
    return both;
}

static const lv_font_t *also_font(int i)
{
    const lv_font_t *f = font(lyrics_sizes[lyrics_size].also);
    return lyrics_size < 2 || fits(also_text(i), f, line_width(), 2) ? f : font(F18B);
}

#define ALSO_GAP 2
#define SHEET_VIEW 212 /* what can be seen of the page at once */

/* The room a translation takes below its line. */
static int also_height(int i)
{
    if (!also_text(i))
        return 0;
    const lv_font_t *f = also_font(i);
    return ALSO_GAP + fold_lines(also_text(i), f, line_width()) * lv_font_get_line_height(f);
}

/* A line that would fill more than the page, or would have to break a word, is set smaller. Its translation has to fit in too. */
static const lv_font_t *line_font(int i)
{
    int k = lyrics_size, below = also_height(i);
    if (lines->plain)
        return font(lyrics_sizes[k].plain);
    for (; k >= 0; --k) {
        const lv_font_t *f = font(lyrics_sizes[k].sung);
        int rows = below ? (SHEET_VIEW - below) / lv_font_get_line_height(f) : lyrics_sizes[k].rows;
        if (fits(line_text(i), f, line_width(), rows < lyrics_sizes[k].rows ? rows : lyrics_sizes[k].rows))
            return f;
    }
    return font(F18B);
}

static int line_height(int i)
{
    const lv_font_t *f = line_font(i);
    return fold_lines(line_text(i), f, line_width()) * lv_font_get_line_height(f);
}

static void sheet_close(void)
{
    free(sheet.top);
    memset(&sheet, 0, sizeof(sheet));
}

/* Who reads somewhere else finds the line in the middle where it was, when the same words are laid out anew. */
static struct {
    int line, y;
    uint64_t touched; /* 0: nobody does */
} held_line;

static void sheet_hold(bool same_page)
{
    held_line.touched = same_page && sheet.top && sheet.count && !lines->plain ? sheet.touched : 0;
    if (!held_line.touched)
        return;
    int y = lv_obj_get_scroll_y(sheet.box), i = 0;
    while (i + 1 < sheet.count && sheet.top[i + 1] <= y + 176)
        ++i;
    held_line.line = i;
    held_line.y = sheet.top[i] - y;
}

/* LVGL 8.4 counts how see-through a text is twice. */
static lv_opa_t see_through(int part)
{
    return (lv_opa_t)lround(sqrt(part * 255.0));
}

static void sheet_label(int k, int i)
{
    static char folded[1300];
    if (sheet.shows[k] != i) {
        const lv_font_t *f = line_font(i);
        fold(folded, sizeof(folded), line_text(i), f, line_width());
        lv_obj_set_style_text_font(sheet.label[k], f, 0);
        lv_label_set_text(sheet.label[k], folded);
        lv_obj_set_y(sheet.label[k], (lv_coord_t)sheet.top[i]);
        lv_obj_clear_flag(sheet.label[k], LV_OBJ_FLAG_HIDDEN);
        sheet.shows[k] = i;
        const char *also = also_text(i);
        if (sheet.also[k] && also) {
            f = also_font(i);
            fold(folded, sizeof(folded), also, f, line_width());
            lv_obj_set_style_text_font(sheet.also[k], f, 0);
            lv_label_set_text(sheet.also[k], folded);
            lv_obj_set_y(sheet.also[k], (lv_coord_t)(sheet.top[i] + line_height(i) + ALSO_GAP));
            lv_obj_clear_flag(sheet.also[k], LV_OBJ_FLAG_HIDDEN);
        } else if (sheet.also[k])
            lv_obj_add_flag(sheet.also[k], LV_OBJ_FLAG_HIDDEN);
    }
    /* Sung, being sung, to come. See-through, so they stand out from whatever part of a picture is behind them. */
    int more = back_picture.obj ? 15 : 0;
    lv_opa_t opa = i == sheet.now || lines->plain ? 255 : see_through((i < sheet.now ? 95 : 155) + more);
    lv_obj_set_style_text_opa(sheet.label[k], opa, 0);
    if (sheet.also[k])
        lv_obj_set_style_text_opa(sheet.also[k], opa == 255 ? see_through(205) : opa, 0);
}

static void sheet_settle(void)
{
    int y = lv_obj_get_scroll_y(sheet.box), low = 0, high = sheet.count - 1;
    while (low < high) { /* the first line that reaches into the picture */
        int mid = (low + high) / 2;
        if (sheet.top[mid + 1] <= y)
            low = mid + 1;
        else
            high = mid;
    }
    for (int k = 0; k < SHEET_LABELS; ++k)
        if (low + k < sheet.count)
            sheet_label((low + k) % SHEET_LABELS, low + k);
    if (lines->plain) {
        while (low < sheet.count - 1 && sheet.top[low] < y + SHEET_TOP)
            ++low;
        reading.y = y;
        reading.line = low;
        reading.top = low && sheet.top[low] > y + SHEET_TOP ? low - 1 : low;
        reading.part = (float)(y + SHEET_TOP - sheet.top[reading.top]) / (float)(sheet.top[reading.top + 1] - sheet.top[reading.top]);
    }
}

static void sheet_scrolled(lv_event_t *e)
{
    if (!sheet.top)
        return;
    if (lv_event_get_code(e) == LV_EVENT_SCROLL)
        sheet_settle();
    else if (hand.down)
        sheet.touched = now_ms();
}

static void sheet_tapped(lv_event_t *e)
{
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (!sheet.top || trouble || lines->plain || travel > TAP_TRAVEL || hand.on_dim)
        return;
    lv_area_t a;
    lv_obj_t *o = lv_event_get_current_target(e); /* the line or its translation */
    lv_obj_get_coords(o, &a);
    int foot = a.y1 + lv_font_get_line_height(lv_obj_get_style_text_font(o, 0)) * 3 / 4; /* most of its first row */
    foot = foot < SHEET_FOOT ? SHEET_FOOT : foot > SHEET_END ? SHEET_END : foot;
    if (hand.y > foot) /* that was for one of the signs below, and of the line there is hardly anything left to read */
        return;
    int64_t at = (int64_t)lines->lines[sheet.shows[k]].at_ms + timing();
    player_seek(at < 0 ? 0 : (int32_t)at);
    sheet.touched = 0;
}

static void sheet_follow(int i, bool smooth)
{
    int y = i < 0 ? 0 : (sheet.top[i] + sheet.top[i + 1]) / 2 - 176;
    if (i >= 0 && y > sheet.top[i] - SHEET_TOP - 6)
        y = sheet.top[i] - SHEET_TOP - 6;
    lv_obj_scroll_to_y(sheet.box, (lv_coord_t)(y < 0 ? 0 : y), smooth ? LV_ANIM_ON : LV_ANIM_OFF);
}

static int line_now(void)
{
    return lines->plain ? reading.line : lrc_index(lines, position() - timing() + LEAD_MS);
}

_Static_assert(LV_COORD_MAX > 5000 * 40 * 60, "long lyrics would not fit on their page");

static void sheet_open(void)
{
    bool plain = lines->plain, two = false;
    int y = plain ? 122 : 150;
    sheet.count = lines->count;
    sheet.now = line_now();
    sheet.top = malloc(sizeof(int) * (size_t)(sheet.count + 1));
    sheet.box = box(page, 0, 0, 360, 360);
    if (!sheet.top)
        return;
    for (int i = 0; i < sheet.count; ++i) {
        sheet.top[i] = y;
        y += plain && !*line_text(i) ? 16 : line_height(i) + (plain ? 6 : lyrics_sizes[lyrics_size].gap);
        y += also_height(i);
        two = two || also_text(i);
    }
    sheet.top[sheet.count] = y;
    lv_obj_add_flag(sheet.box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(sheet.box, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sheet.box, LV_SCROLLBAR_MODE_OFF);
    box(sheet.box, 0, y, 1, plain ? 120 : 200);
    if (plain)
        words(sheet.box, 60, 86, 240, 1, F16, 0xE6DFE2, text(T_PLAIN));
    for (int k = 0; k < SHEET_LABELS; ++k) {
        sheet.shows[k] = -1;
        sheet.label[k] = words(sheet.box, 180 - line_width() / 2 - 2, 0, line_width() + 4, 0, F25X, 0xFFFFFF, "");
        lv_obj_add_flag(sheet.label[k], LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(sheet.label[k], sheet_tapped, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)k);
        if (!two)
            continue;
        sheet.also[k] = words(sheet.box, 180 - line_width() / 2 - 2, 0, line_width() + 4, 0, F18, 0xFFFFFF, "");
        lv_obj_add_flag(sheet.also[k], LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(sheet.also[k], sheet_tapped, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)k);
    }
    lv_obj_update_layout(sheet.box);
    if (plain && reading.y < 0)
        reading.y = reading.top || reading.part > 0 ? sheet.top[reading.top] - SHEET_TOP + (int)lroundf(reading.part * (float)(sheet.top[reading.top + 1] - sheet.top[reading.top])) : 0;
    if (plain)
        lv_obj_scroll_to_y(sheet.box, (lv_coord_t)reading.y, LV_ANIM_OFF);
    else if (held_line.touched && held_line.line < sheet.count) {
        int at = sheet.top[held_line.line] - held_line.y;
        lv_obj_scroll_to_y(sheet.box, (lv_coord_t)(at < 0 ? 0 : at), LV_ANIM_OFF);
        sheet.touched = held_line.touched;
    } else
        sheet_follow(sheet.now, false);
    sheet_settle();
    lv_obj_add_event_cb(sheet.box, sheet_scrolled, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(sheet.box, sheet_scrolled, LV_EVENT_SCROLL_BEGIN, NULL);
    lv_obj_add_event_cb(sheet.box, sheet_scrolled, LV_EVENT_SCROLL_END, NULL);
}

static void pick_wifi(int unused)
{
    (void)unused;
    lyrics_scan();
    if (screen == S_WIFI)
        dirty = true;
    else
        go(S_WIFI);
}

static void search_again(int unused)
{
    (void)unused;
    fetch_lyrics(true, true);
    dirty = true;
}

/* The words that are there stay meanwhile. */
static void look_better(int unused)
{
    (void)unused;
    fetch_lyrics(true, true);
    reading.asked = true;
    toast(text(M_SEARCHING));
}

static void shift_text(char *out, size_t size)
{
    int ms = tuning == TUNE_FAR ? far_shift : shift, a = abs(ms);
    char s[20];
    snprintf(s, sizeof(s), "%s%d%c%d", ms > 0 ? "+" : ms < 0 ? "−" : "", a / 1000, text_lang() == LANG_ID ? ',' : '.', a % 1000 / 100);
    snprintf(out, size, text(T_SECOND), s);
}

/* Only the words move; the music isn't touched. Headphones are only a little late, so they get smaller steps. */
static void move_shift(int way_to)
{
    int *ms = tuning == TUNE_FAR ? &far_shift : &shift;
    *ms += way_to * (tuning == TUNE_FAR ? 100 : 500);
    *ms = *ms > 10000 ? 10000 : *ms < -10000 ? -10000 : *ms;
    char s[40];
    shift_text(s, sizeof(s));
    set_words(view.shift, s);
    sheet.touched = 0;
}

static void open_tuning(int what)
{
    keep_timing();
    tuning = what;
    dirty = true;
}

/* Why there are no words, and what can be done about it. */
static void allow_online(int unused)
{
    (void)unused;
    online_on = true;
    save();
    search_again(0);
}

static void lyrics_message(void)
{
    if (!online_on && lyric_state != LYR_SEARCHING) {
        message(M_ONLINE_OFF, NULL, allow_online, 0, open_page, S_FILES, 72, 232);
        return;
    }
    switch (lyric_state) {
    case LYR_CONNECTING: message(M_CONNECTING, NULL, NULL, 0, NULL, 0, 72, 232); break;
    case LYR_OFFLINE: message(M_OFFLINE, NULL, pick_wifi, 0, open_page, S_FILES, 72, 232); break;
    case LYR_WIFI_FAILED: message(M_WIFI_FAILED, NULL, search_again, 0, pick_wifi, 0, 72, 232); break;
    case LYR_NOT_FOUND: message(M_NOT_FOUND, NULL, open_page, S_FILES, search_again, 0, 72, 232); break;
    case LYR_INSTRUMENTAL: message(M_INSTRUMENTAL, NULL, open_page, S_FILES, search_again, 0, 72, 232); break;
    case LYR_SERVER: message(M_SERVER, NULL, search_again, 0, open_page, S_FILES, 72, 232); break;
    default: message(M_SEARCHING, NULL, NULL, 0, NULL, 0, 72, 232);
    }
}

/* A bar the words slide under. It shows the same part of the picture that lies behind it. */
static void lyrics_bar(int k, int y, int h)
{
    static picture part[2];
    lv_obj_t *o = solid(box(page, 0, y, 360, h), colors.wash);
    if (back_picture.obj) {
        picture_create(&part[k], o, 0, -y);
        picture_set(&part[k], scene.back, COVER_FULL, false);
    }
}

static void show_sign(void)
{
    enum { X = 96, Y = 301, SIZE = 44, BADGE = 20, STOP = 12 };
    view.sign = translation_sign();
    view.words = translation.serial;
    bool busy = view.sign == SIGN_BUSY;
    lv_obj_t *o = icon_button(page, X, Y, SIZE, busy ? "" : IC_TRANSLATE, I26, 0xFFFFFF, turn_words, 0);
    if (busy) {
        filled(o, (SIZE - STOP) / 2, (SIZE - STOP) / 2, STOP, STOP, 2, 0xFFFFFF);
        view.ring = thin_ring(X, Y, SIZE, 3, colors.accent, 100); /* refresh turns it */
    } else if (view.sign == SIGN_LIT)
        solid(o, raised_color);
    else if (view.sign == SIGN_PALE)
        lv_obj_set_style_text_opa(lv_obj_get_child(o, 0), 120, 0);
    else if (view.sign == SIGN_GET)
        lv_obj_center(icon(filled(o, SIZE - BADGE, SIZE - BADGE, BADGE, BADGE, BADGE / 2, colors.accent), IC_FILE_DOWNLOAD, I16, 0x000000));
}

static void show_lyrics(void)
{
    const cover_scene *s = lyrics_back == BACK_PICTURE ? scene_of(big_cover(current), 0) : NULL;
    if (s) {
        picture_create(&back_picture, page, 0, 0);
        picture_set(&back_picture, s->back, COVER_FULL, false);
    }
    if (!timed())
        tuning = TUNE_NOT;
    if (lines)
        sheet_open();
    else
        lyrics_message();
    /* The words slide under these two. */
    lyrics_bar(0, 0, SHEET_TOP);
    icon_button(page, 150, 0, 60, IC_EXPAND_MORE, I34, 0xFFFFFF, go_back, 0);
    if (tuning && way() == 1) /* a tap changes between the two */
        text_button(page, 80, 37, 200, 34, raised_color, 0xFFFFFF, text(tuning == TUNE_FAR ? T_SHIFT_FAR : T_SHIFT_SONG), open_tuning, tuning == TUNE_FAR ? TUNE_SONG : TUNE_FAR);
    else if (tuning)
        words(page, 70, 44, 220, 1, F16, 0xE6DFE2, text(T_SHIFT_HINT));
    else
        words(page, 88, 44, 184, 1, F16, 0xE6DFE2, title_of(song.title));
    if (!lines)
        return;
    int y = tuning ? 256 : 292;
    lyrics_bar(1, y, 360 - y);
    if (tuning) {
        char s[40];
        shift_text(s, sizeof(s));
        solid(icon_button(page, 62, 260, 54, IC_REMOVE, I34, 0x000000, move_shift, -1), 0xFFFFFF);
        solid(icon_button(page, 244, 260, 54, IC_ADD, I34, 0x000000, move_shift, 1), 0xFFFFFF);
        view.shift = words(page, 116, 272, 128, 1, F25X, 0xFFFFFF, s);
        icon_button(page, 155, 308, 50, IC_CHECK, I34, 0xFFFFFF, open_tuning, TUNE_NOT);
        return;
    }
    if (timed())
        show_sign();
    else if (online_on)
        icon_button(page, 96, 298, 50, IC_REFRESH, I26, 0xFFFFFF, look_better, 0);
    view.play = lv_obj_get_child(solid(icon_button(page, 153, 297, 54, IC_PLAY_ARROW, I34, 0x000000, toggle, 0), 0xFFFFFF), 0);
    icon_button(page, 214, 298, 50, IC_MORE_HORIZ, I26, 0xFFFFFF, menu_now, 0);
    show_playing();
}

/* ---- lyrics from a file ---- */

static struct {
    char *path;
    bool match;
} files[150];
static int file_count;

static void find_files(const char *dir, int depth, uint64_t end)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && file_count < (int)ARRAY_LEN(files) && now_ms() < end) {
        char path[1024];
        struct stat st;
        if (e->d_name[0] == '.' || (size_t)snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= sizeof(path) || lstat(path, &st))
            continue;
        if (S_ISDIR(st.st_mode) && depth > 0)
            find_files(path, depth - 1, end);
        if (!S_ISREG(st.st_mode) || !has_ext(path, "lrc"))
            continue;
        bool twice = false;
        for (int i = 0; i < file_count; ++i)
            twice |= !strcmp(files[i].path, path);
        if (twice)
            continue;
        char stem[1024], name[300];
        path_stem(stem, sizeof(stem), path);
        text_clean(name, sizeof(name), path_name(stem));
        char *title = strstr(name, " - ");
        bool match = lyrics_same(name, song.title) || (title && lyrics_same(title + 3, song.title));
        int at = file_count++;
        for (; match && at > 0 && !files[at - 1].match; --at)
            files[at] = files[at - 1];
        files[at].path = text_dup(path);
        files[at].match = match;
    }
    if (d)
        closedir(d);
}

static void list_files(void)
{
    char dir[1024];
    while (file_count)
        free(files[--file_count].path);
    path_dir(dir, sizeof(dir), song.path);
    uint64_t end = now_ms() + 1200; /* a huge card must not freeze the screen */
    find_files(dir, 0, end);
    find_files(opt.music, 4, end);
}

static void use_file(int i)
{
    lrc *l = lyrics_choose(song.path, files[i].path);
    if (!l) {
        go(S_BAD_LRC);
        return;
    }
    take_lines(l);
    reading.asked = false;
    fetch_lyrics(false, false); /* ends a search that is under way, or its result would take the place of these */
    go_back(0);
    if (screen != S_LYRICS && screen != S_SHARE)
        go(S_LYRICS);
}

static void show_files(void)
{
    list_files();
    if (!file_count) {
        message(M_NO_FILES, NULL, go_back, 0, NULL, 0, 64, 240);
        return;
    }
    for (int i = 0; i < file_count; ++i) {
        char name[300];
        text_clean(name, sizeof(name), path_name(files[i].path));
        option(IC_LYRICS, name, files[i].match ? text(T_MATCH) : "", false, use_file, i);
    }
    show_options(text(T_PICK_FILE), NULL);
}

/* ---- Wi-Fi ---- */

static wifi_net nets[32];
static int net_count;
static wifi_net joining;

/* Back to what the Wi-Fi was wanted for. */
static void joined(void)
{
    while (depth && (screen == S_KEYS || screen == S_WIFI))
        go_back(0);
    bool wanted = screen == S_LYRICS || screen == S_SHARE; /* those show what becomes of it; from elsewhere nothing is sent */
    if (current >= 0 && !timed())
        fetch_lyrics(wanted, wanted);
    if (screen == S_ABOUT)
        update_look();
    else if (screen == S_FETCH)
        lyrics_fetch_again();
    else if (!wanted)
        toast(text(T_WIFI_KEPT));
}

static void join_net(int i)
{
    joining = nets[i];
    bool refused = lyric_state == LYR_WIFI_FAILED || lyrics_fetched().state == FETCH_WIFI_FAILED || update_get().state == UPDATE_NO_WIFI; /* perhaps it was typed wrong */
    if (joining.open ? lyrics_join(joining.hex, "") : joining.saved && !refused && lyrics_join(joining.hex, NULL)) {
        joined();
        return;
    }
    typing = FOR_WIFI;
    type_anew("");
    go(S_KEYS);
}

static void show_wifi(void)
{
    scan_state s = lyrics_scan_result(nets, ARRAY_LEN(nets), &net_count);
    if (s == SCAN_NONE) /* the list was opened once more, over this page, and left again: that ended it for both */
        lyrics_scan();
    if (s == SCAN_BUSY || s == SCAN_NONE) {
        message(M_FINDING_WIFI, NULL, NULL, 0, NULL, 0, 64, 240);
        return;
    }
    if (s != SCAN_DONE || !net_count) {
        message(M_NO_WIFI_NEAR, NULL, pick_wifi, 0, NULL, 0, 64, 240);
        return;
    }
    for (int i = 0; i < net_count; ++i) {
        option(IC_WIFI, nets[i].name, "", false, nets[i].usable ? join_net : NULL, i);
        option_sub(nets[i].disc ? "Disc" : nets[i].saved ? text(T_SAVED) : !nets[i].usable ? text(T_UNSUPPORTED) : nets[i].signal < -75 ? text(T_WEAK) : nets[i].open ? text(T_OPEN) : "");
    }
    option(IC_REFRESH, text(T_RESCAN), "", false, pick_wifi, 0);
    show_options("Wi-Fi", NULL);
}

/* ---- the words of many songs ---- */

static bool fetch_shows; /* how the last one goes or went; without it the page asks whether to begin */
static fetch_state fetch_shown;
static int *fetch_list;
static char fetch_name[100]; /* which songs these are */

/* At most so many letters of it, so what follows is still in sight. */
static void brief(char *out, size_t size, const char *s, int most)
{
    size_t n = 0;
    for (; s[n] && n + 8 < size; ++n)
        if (((unsigned char)s[n] & 0xC0) != 0x80 && !most--)
            break;
    while (s[n] && n && ((unsigned char)s[n] & 0xC0) == 0x80)
        --n;
    snprintf(out, size, "%.*s%s", (int)n, s, s[n] ? "…" : "");
}

/* Which songs the page is about. Opened in the settings it means all of them, and another list may wait beneath it, under its own name. */
static const char *fetch_what(void)
{
    return here.from.kind == FROM_ALL ? text(T_ALL_SONGS) : all_name;
}

static void fetch_song(int i, lyrics_song *s)
{
    const track *t = &lib->tracks[fetch_list[i]];
    snprintf(s->path, sizeof(s->path), "%s", t->path);
    snprintf(s->title, sizeof(s->title), "%s", t->title);
    snprintf(s->artist, sizeof(s->artist), "%s", t->artist);
    snprintf(s->album, sizeof(s->album), "%s", t->album);
    s->duration_ms = t->duration_ms;
}

static void begin_fetch(int unused)
{
    (void)unused;
    source from = here.from;
    size_t n = strlen(from.name);
    int count;
    if (from.kind == FROM_FOLDER && n + 1 < sizeof(from.name)) /* with the folders in it */
        strcat(from.name, "/");
    fetch_list = collect(&from, &count);
    fetch_shows = lyrics_fetch(count, fetch_song);
    brief(fetch_name, sizeof(fetch_name), fetch_what(), 24);
    free(fetch_list);
    fetch_list = NULL;
    dirty = true;
}

static void fetch_again(int unused)
{
    (void)unused;
    if (!lyrics_fetch_again())
        begin_fetch(0);
    dirty = true;
}

static void allow_fetch(int unused)
{
    (void)unused;
    online_on = true;
    lyrics_use_spare(spare_on);
    save();
    dirty = true;
}

static void stop_fetch(int unused)
{
    (void)unused;
    lyrics_fetch_stop();
    go_back(0);
}

static void open_fetch(int unused)
{
    (void)unused;
    fetch_shows = lyrics_fetched().busy;
    open_about_all(S_FETCH);
}

static void fetch_all(int unused)
{
    (void)unused;
    fetch_shows = lyrics_fetched().busy;
    go(S_FETCH);
    here.from.kind = FROM_ALL;
}

static int fetch_text(char *out, size_t size)
{
    fetch_status s = lyrics_fetched();
    bool checks = s.state == FETCH_CHECKING;
    if (checks || s.state == FETCH_ASKING) {
        int n = snprintf(out, size, "%s\n", fetch_name);
        out += n;
        size -= (size_t)n;
    }
    if (s.state == FETCH_CONNECTING)
        snprintf(out, size, "%s", text(M_CONNECTING));
    else if (checks)
        snprintf(out, size, text(T_FETCH_CHECKS), s.checked, s.count);
    else if (s.state == FETCH_ASKING)
        snprintf(out, size, text(T_FETCH_COUNT), s.done, s.wanted, s.found);
    else
        snprintf(out, size, text(T_FETCH_RESULT), s.found, s.had, s.missing);
    int all = checks ? s.count : s.wanted, done = checks ? s.checked : s.done;
    return all ? (int)((int64_t)done * 360 / all) : 360;
}

static void show_fetch(void)
{
    char s[1400];
    fetch_state now = lyrics_fetched().state;
    fetch_shown = now;
    if (!online_on) {
        message(M_ONLINE_OFF, NULL, allow_fetch, 0, NULL, 0, 56, 250);
        view.text = NULL;
        return;
    }
    if (!fetch_shows || now == FETCH_OFF) {
        char what[100], count[60];
        brief(what, sizeof(what), fetch_what(), 24);
        snprintf(count, sizeof(count), "%s", all_count);
        if (here.from.kind == FROM_ALL)
            count_text(count, sizeof(count), lib ? lib->track_count : 0);
        int n = snprintf(s, sizeof(s), "%s\n%s\n", what, count);
        snprintf(s + n, sizeof(s) - (size_t)n, text(T_FETCH_NOTE), spare_on ? "LRCLIB & LRCMux" : "LRCLIB");
        message(M_FETCH, s, begin_fetch, 0, NULL, 0, 56, 250);
        view.text = NULL;
        return;
    }
    int angle = fetch_text(s, sizeof(s));
    int found = lyrics_fetched().found;
    const char *why = found ? s : NULL; /* what came already isn't lost */
    if (now > FETCH_OVER && found)
        snprintf(s, sizeof(s), text(T_FETCH_LATER), found);
    switch (now) {
    case FETCH_OVER: message(M_FETCHED, s, go_back, 0, NULL, 0, 56, 250); break;
    case FETCH_OFFLINE: message(M_OFFLINE, text(T_FETCH_WIFI), pick_wifi, 0, NULL, 0, 56, 250); break;
    case FETCH_WIFI_FAILED: message(M_WIFI_FAILED, why, fetch_again, 0, pick_wifi, 0, 56, 250); break;
    case FETCH_SERVER: message(M_SERVER, why, fetch_again, 0, NULL, 0, 56, 250); break;
    case FETCH_CARD: message(M_FETCH_CARD, NULL, fetch_again, 0, NULL, 0, 56, 250); break;
    default:
        draw_larger(false); /* the numbers in it grow, and the place for them doesn't */
        message(M_FETCHING, s, stop_fetch, 0, NULL, 0, 56, 250);
        draw_larger(menu_large);
        view.angle = angle;
        view.ring = thin_ring(3, 3, 354, 5, colors.accent, angle);
    }
}

/* It goes on when the page is left, and says so when it is over. */
static void watch_fetch(void)
{
    static bool busy;
    static uint64_t last;
    fetch_status s = lyrics_fetched();
    bool seen = screen == S_FETCH && fetch_shows && !locked && !power_screen_off();
    if (seen && s.state != fetch_shown)
        dirty = true;
    if (busy && !s.busy && s.state != FETCH_OFF && !seen) {
        char say[100];
        snprintf(say, sizeof(say), text(s.state != FETCH_OVER ? T_FETCH_STOPPED : s.found ? T_FETCH_NEW : T_FETCH_NONE), s.found);
        toast_kept(say);
    }
    busy = s.busy;
    if (s.last != last && s.last && current >= 0 && s.last == hash_text(song.path) && !timed())
        fetch_lyrics(false, false); /* the song that plays got its words */
    last = s.last;
}

/* ---- Bluetooth ---- */

/* Lets the sound go where it belongs now, without losing the place. */
static void move_sound(const char *address)
{
    if (!strcmp(address, routed))
        return;
    if (tuning == TUNE_FAR)
        keep_timing();
    snprintf(routed, sizeof(routed), "%s", address);
    far_shift = way() == 1 ? store_shift(far_name()) : 0;
    own_sound();
    int32_t at = position();
    ao_route(address);
    if (current >= 0 && !trouble)
        player_seek(at);
    dirty = true; /* the page may be about the sound of the ones before */
}

static uint64_t bt_switched_at;
static int bt_switched_to;

static void bt_switch(int on)
{
    bt_switched_at = now_ms();
    bt_switched_to = on;
    if (!on) {
        bt_left.until = 0; /* when they come back, nothing begins by itself */
        last_bt[0] = '\0';
        bt_let_go = true;
        save();
    }
    bt_turn(on);
}

static char bt_tried[18]; /* the last one that was tapped */
static uint64_t bt_tried_at;

static void bt_tap(int i)
{
    bool twice = now_ms() - bt_tried_at < 600 && !strcmp(bt_tried, bt.list[i].address);
    snprintf(bt_tried, sizeof(bt_tried), "%s", bt.list[i].address);
    if (twice) /* the row says already what the first tap did, and this one would undo it */
        return;
    bool this_one = (bt.state == BT_CONNECTED || bt.state == BT_CONNECTING || (bt.state == BT_SCANNING && way() == 1)) && !strcasecmp(bt.linked, bt.list[i].address);
    if (this_one && bt_came && now_ms() - bt_came < 1500)
        return; /* the finger was on its way to connect them, and they were faster */
    bt_tried_at = now_ms();
    bt_let_go = true;
    if (this_one) {
        bt_left.until = 0;
        last_bt[0] = '\0';
        bt_disconnect();
        save();
    } else {
        if (way() == 1 && playing && !trouble) { /* from one pair to another: the song waits for them, or it would come out of the sockets meanwhile */
            toggle(0);
            bt_first = true;
            save();
        }
        bt_asked = true;
        bt_connect(bt.list[i].address);
    }
}

static void bt_look(int unused)
{
    (void)unused;
    bt_scan();
}

/* Tapped twice: the row shows the new state at once, and the second tap was not meant to take it back. When it didn't start, it
 * may be tried again at once. */
static void bt_row(int on)
{
    if (on == bt_switched_to || now_ms() - bt_switched_at >= 600)
        bt_switch(on);
}

static void bt_patience(int unused)
{
    (void)unused;
    toast(text(T_STARTING));
}

static void show_bluetooth(void)
{
    bool on = bt.state != BT_OFF, starts = bt.state == BT_STARTING, busy = starts || bt.state == BT_SCANNING || bt.state == BT_CONNECTING;
    /* It takes so long to start that people tap again. Only the row below that takes it back. */
    option(IC_BLUETOOTH, text(T_BLUETOOTH), text(starts ? T_STARTING : on ? T_ON : T_OFF), false, starts ? bt_patience : bt_row, !on);
    if (starts)
        option(IC_CLOSE, text(T_CANCEL), "", false, bt_switch, 0);
    for (int i = 0; on && i < bt.count; ++i) {
        bool this_one = !strcasecmp(bt.linked, bt.list[i].address);
        option(IC_HEADPHONES, bt.list[i].name, "", this_one && bt.state == BT_CONNECTED, starts ? NULL : bt_tap, i);
        bool in_vain = bt.problem == BT_NO_LINK && !busy && !strcasecmp(bt_tried, bt.list[i].address);
        option_sub(this_one ? text(bt.state == BT_CONNECTING ? T_CONNECTING : T_CONNECTED) : bt.list[i].paired ? text(T_SAVED) : in_vain ? text(T_NO_LINK_HOW) : "");
    }
    if (on && !starts) {
        option(IC_REFRESH, text(bt.state == BT_SCANNING ? T_FINDING : T_FIND_DEVICES), "", false, busy ? NULL : bt_look, 0);
        option_sub(text(T_PAIRING));
    }
    show_options(text(T_BLUETOOTH), starts && last_bt[0] ? text(T_BT_SOON) : bt.problem == BT_NO_START ? text(T_BT_FAILED) : bt.problem == BT_NO_LINK ? text(T_BT_NO_LINK) : bt.problem == BT_LOST ? text(T_BT_LOST) : NULL);
}

static void watch_bluetooth(void)
{
    static bt_status fresh;
    bt_get(&fresh);
    if (!memcmp(&fresh, &bt, sizeof(bt)))
        return;
    bt_state was = bt.state;
    unsigned int joins = bt.joins;
    if (fresh.state == BT_CONNECTING && (was != BT_CONNECTING || strcasecmp(fresh.linked, bt.linked))) {
        bt_came = bt_asked ? 0 : now_ms();
        bt_asked = false;
    }
    bt = fresh;
    if (screen == S_BLUETOOTH || screen == S_SETTINGS || screen == S_QUICK)
        dirty = true;
    if (bt.state == BT_READY && (was == BT_STARTING || was == BT_OFF) && last_bt[0]) /* it may start between two looks */
        bt_connect(last_bt);
    if (bt.state == BT_CONNECTED && bt.joins != joins) {
        linked_at = now_ms();
        if (bt_came) /* a finger on its way to connect them may arrive only now */
            bt_came = linked_at;
        snprintf(last_bt, sizeof(last_bt), "%s", bt.linked);
        bt_let_go = false;
        move_sound(bt.linked);
        unseen[0] = '\0';
        toast(bt_name(bt.linked));
        bool soon = now_ms() < bt_left.until && bt_left.serial == serial && !strcasecmp(bt_left.address, bt.linked);
        bt_left.until = 0;
        if (soon && current >= 0 && !trouble && !playing) {
            guard_soon("bluetooth: back soon, the music goes on");
            toggle(0);
            bt_left.by_itself = true;
            bt_left.from = position();
            bt_left.turns = turns;
        }
        save();
    } else if (bt.state != BT_CONNECTED && bt.state != BT_SCANNING && way() == 1) {
        if (bt_let_go)
            move_sound("");
        else
            lost();
    }
    /* They are there, or they don't answer, or nobody wants them any more: the music that waited for them begins. */
    if (bt_first && (bt.state == BT_CONNECTED || bt.state == BT_OFF || bt.problem != BT_FINE || (bt.state == BT_READY && !last_bt[0]))) {
        bt_first = false;
        if (bt.problem != BT_FINE)
            toast(text(bt.state == BT_OFF ? T_BT_FAILED : T_BT_NO_LINK));
        if (current >= 0 && !trouble && !playing)
            toggle(0);
    }
}

/* ---- the buttons on Bluetooth headphones ---- */

static void play_there(bool by_itself)
{
    press_waits = 0;
    if (current < 0 || (playing && !trouble))
        return;
    playing = false; /* a song in trouble is tried again */
    toggle(0);
    bt_left.by_itself = by_itself;
    bt_left.from = position();
    bt_left.turns = turns;
}

/* They say what is wished for, to play or to pause, not "the other one": what they know may be late. The light stays as it is,
 * for whoever presses there doesn't look here. */
static void far_press(remote_press p)
{
    static const struct {
        const char *name;
        unsigned int code; /* as the system names such keys, for the page that shows what is pressed */
    } is[] = {{"", 0}, {"play", 200}, {"pause", 201}, {"play or pause", 164}, {"next", 163}, {"previous", 165}};
    guard_soon("headphone button: %s", is[p].name);
    report_key(is[p].code, 1);
    use();
    if (screen == S_CHECK && !locked && !power_screen_off())
        return;
    if (p == REMOTE_TOGGLE)
        p = press_waits || (playing && !trouble) ? REMOTE_PAUSE : REMOTE_PLAY;
    if (p == REMOTE_NEXT)
        step_song(1, false);
    else if (p == REMOTE_PREVIOUS)
        previous_song(0);
    else if (p == REMOTE_PLAY) {
        /* Many send it by themselves as soon as they are connected, when there is no way for the sound yet, or a moment later. */
        uint64_t now = now_ms();
        bool hello = now - linked_at < (uint64_t)HELLO_MS, in_vain = bt_left.in_vain && now - bt_left.since < BT_SOON_MS;
        if (way() == 1 && !(hello && in_vain))
            play_there(hello);
        else if (!playing && !in_vain)
            press_waits = now + PRESS_KEPT_MS;
    } else {
        press_waits = bt_left.until = 0;
        if (playing)
            toggle(0);
        else if (bt_first) {
            bt_first = false;
            save();
        }
    }
}

static void watch_remote(void)
{
    for (remote_press p; (p = remote_take()) != REMOTE_NOTHING;)
        far_press(p);
    if (press_waits && way() == 1)
        play_there(true);
    else if (press_waits && now_ms() >= press_waits)
        press_waits = 0;
    remote_tell(bt.state != BT_OFF && bt.state != BT_STARTING, bt.state == BT_CONNECTING ? "" : bt.linked, playing && !trouble);
}

/* ---- USB DAC ---- */

/* In the Disc's USB Audio mode the sound goes to the DAC on the cable as soon as the system knows it. Bluetooth headphones
 * that are connected keep it, and without a DAC it comes out of the sockets. */
#define USB_LOOK_MS 1000
static void usb_first(void)
{
    memset(&usb, 0, sizeof(usb));
    usb.since = now_ms();
    if (!port_feeds())
        return;
    usb.found = port_dac(usb.name, sizeof(usb.name)) >= 0;
    if (usb.found) {
        snprintf(routed, sizeof(routed), AO_USB);
        own_sound();
        ear_new();
        ao_route(AO_USB);
    }
    guard_step("usb: %s", usb.found ? usb.name : "no DAC yet");
}

static void watch_usb(void)
{
    uint64_t now = now_ms();
    if (!port_feeds() || now - usb.looked < USB_LOOK_MS)
        return;
    usb.looked = now;
    char name[sizeof(usb.name)] = "";
    bool found = port_dac(name, sizeof(name)) >= 0, news = found != usb.found;
    if (news) {
        usb.found = found;
        usb.told = true; /* one that was there and left is told about in another way */
        snprintf(usb.name, sizeof(usb.name), "%s", name);
        guard_soon("usb: %s", found ? name : "the DAC is gone");
        if (screen == S_CHARGE) /* nothing to ask any more */
            go_back(0);
        if (screen == S_USB || screen == S_SETTINGS || screen == S_QUICK)
            dirty = true;
    }
    if (found && !way()) {
        unseen[0] = '\0';
        ear_new();
        move_sound(AO_USB);
        if (!ear.ask) /* the question comes first */
            toast(name);
    } else if (!found && way() == 2)
        lost();
    if (!found && !usb.told && now - usb.since > 10000) {
        usb.told = true;
        guard_soon("usb: still no DAC after 10 s");
        if (port_ours() && screen != S_USB && screen != S_CHARGE) /* those say it themselves */
            toast(text(M_USB_NONE));
    }
}

static void ask_charge(int unused)
{
    (void)unused;
    toast_hide(); /* it would lie on the question */
    go(S_CHARGE);
}

/* The cable gives power to a DAC in this mode, so nothing charges the Disc. Without a DAC it can be turned round. */
static void charge_instead(int unused)
{
    (void)unused;
    go_back(0);
    toast_hide(); /* what it said about the DAC no longer matters */
    if (port_dac(NULL, 0) >= 0 || !port_take_power()) /* one that came at the last moment is found by watch_usb */
        return;
    usb.charges = true;
    if (screen != S_USB)
        go(S_USB);
}

static void show_usb(void)
{
    char s[300];
    if (usb.charges)
        message(battery.charger == CHARGER_NONE ? M_USB_CHARGE : battery.charger == CHARGER_HELD ? T_HELD : battery.charger == CHARGER_WAITS ? T_HEAT : M_USB_CHARGING,
                battery.charger == CHARGER_NONE ? NULL : text(M_USB_CHARGING + 1), NULL, 0, NULL, 0, 60, 250);
    else if (!port_feeds())
        message(M_USB_OFF, NULL, NULL, 0, NULL, 0, 60, 250);
    else if (usb.found) {
        snprintf(s, sizeof(s), text(M_USB_ON + 1), usb.name);
        message(M_USB_ON, s, NULL, 0, NULL, 0, 60, 250);
    } else
        message(port_ours() ? M_USB_NONE : M_USB_AGAIN, NULL, NULL, 0, ask_charge, 0, 56, 262);
    view.text = NULL;
}

/* ---- volume ---- */

static void show_volume(void)
{
    page_title(page, text(T_KEY_VOLUME), way() == 2 ? usb.name : way() == 1 ? bt_name(routed) : NULL);
    view.text = words(page, 110, 106, 140, 1, F40X, colors.ink, "");
    /* Anywhere around the track will do, so the finger doesn't hide it. */
    lv_obj_t *o = box(page, 24, 160, 312, 72);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, volume_event, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(o, volume_event, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(o, volume_event, LV_EVENT_RELEASED, NULL);
    filled(page, 60, 191, VOLUME_TRACK, 10, 5, raised_color);
    view.level = filled(page, 60, 191, 10, 10, 5, colors.accent);
    view.knob = filled(page, 60, 196 - VOLUME_KNOB / 2, VOLUME_KNOB, VOLUME_KNOB, VOLUME_KNOB / 2, 0xFFFFFF);
    nudge_button(92, IC_REMOVE, -1);
    nudge_button(204, IC_ADD, 1);
    volume_show();
}

/* ---- typing ---- */

#define TYPED_LEFT 66
#define TYPED_WIDTH 228
#define TYPED_AROUND 54 /* so much stays in sight beside the place where the letters come: also what "back" takes away next */
#define TYPED_STILL 12  /* no finger lies quite still, and a letter is only so wide */

static char coming; /* the letter under the finger, that comes when it is lifted */
/* In pixels: all of it, what comes before the place for the letters, where it begins on the line; and the sign that there is more. */
static int typed_wide, typed_place, typed_from, dots_wide;

static int wide(const char *s, size_t n)
{
    return lv_txt_get_width(s, (uint32_t)n, font(F21X), 0, LV_TEXT_FLAG_NONE);
}

static size_t next_letter(const char *s, size_t i)
{
    do
        ++i;
    while (((unsigned char)s[i] & 0xC0) == 0x80);
    return i;
}

/* The place between two letters that is nearest to x. */
static size_t letter_at(const char *s, int x)
{
    size_t i = 0;
    for (int w = 0; s[i];) {
        size_t next = next_letter(s, i);
        int letter = wide(s + i, next - i);
        if (x < w + (letter + 1) / 2)
            break;
        w += letter;
        i = next;
    }
    return i;
}

static void hide(lv_obj_t *o, bool yes)
{
    if (yes)
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/* Short words stand in the middle. Of long ones a part is seen, and dots lie over the ends where more of them follows. While a finger
 * moves them they are only moved. Where they come to rest no letter stays cut: the dots stand next to a whole one. */
static void lay_typed(bool moves)
{
    int most = typed_wide - TYPED_WIDTH;
    slid = most <= 0 || slid < 0 ? 0 : slid > most ? most : slid;
    typed_from = most <= 0 ? -most / 2 : -slid;
    int from = slid ? dots_wide : 0, to = TYPED_WIDTH - (slid < most ? dots_wide : 0);
    if (most > 0 && !moves) {
        const char *s = lv_label_get_text(view.password);
        int first = to, last = from, x = typed_from;
        for (size_t i = 0, next; s[i]; i = next) {
            next = next_letter(s, i);
            int end = x + wide(s + i, next - i);
            if (x >= from && end <= to) {
                first = x < first ? x : first;
                last = end;
            }
            x = end;
        }
        from = first;
        to = last;
    }
    lv_obj_set_x(view.password, (lv_coord_t)typed_from);
    lv_obj_set_width(view.more[0], (lv_coord_t)from);
    lv_obj_set_x(view.more[1], (lv_coord_t)to);
    hide(view.more[0], !slid);
    hide(view.more[1], slid >= most);
    int place = typed_from + typed_place;
    lv_obj_set_x(view.caret, (lv_coord_t)(TYPED_LEFT + place - 1));
    hide(view.caret, place < from || place > to);
}

/* Moves long words as little as needed for the place where the letters come to be in sight, with so much room beside it. */
static void see_place(int room)
{
    int least = typed_place - TYPED_WIDTH + room, most = typed_place - room;
    slid = slid < least ? least : slid > most ? most : slid;
}

static void show_typed(void)
{
    char s[sizeof(typed) + 1];
    size_t place = strlen(typed) - after;
    bool more = coming && strlen(typed) + 1 < sizeof(typed);
    snprintf(s, sizeof(s), "%.*s%.*s%s", (int)place, typed, more, &coming, typed + place);
    set_words(view.password, s);
    typed_wide = wide(s, strlen(s));
    typed_place = wide(s, place + more);
    if (!slid_by_hand)
        see_place(TYPED_AROUND);
    lay_typed(false);
}

/* On the line itself: a tap sets the place. Long words go along with the finger, and the place stays where it is in them; short ones
 * stay, and the place goes along. */
static void type_slide(lv_event_t *e)
{
    static int last_x, first_y, mark;
    static bool slides, slips;
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    if (!lv_indev_get_act())
        return;
    lv_indev_get_point(lv_indev_get_act(), &p);
    int by = p.x - last_x;
    if (code == LV_EVENT_PRESSED) {
        last_x = p.x;
        first_y = p.y;
        mark = typed_place;
        slides = slips = false;
    } else if (code == LV_EVENT_PRESSING && !slips && by && (slides || abs(by) >= TYPED_STILL)) {
        slips = !slides && abs(p.y - first_y) > abs(by);
        if (slips) /* down to the keys, and only aslant */
            return;
        last_x = p.x;
        if (typed_wide > TYPED_WIDTH) {
            slid -= slides ? by : by > 0 ? by - TYPED_STILL : by + TYPED_STILL; /* they set off from where they are, without a jump */
            slid_by_hand = true;
            lay_typed(true);
        } else {
            size_t was = after;
            mark = mark + by < 0 ? 0 : mark + by > typed_wide ? typed_wide : mark + by;
            after = strlen(typed) - letter_at(typed, mark);
            if (after != was)
                show_typed();
        }
        slides = true;
    } else if (code == LV_EVENT_RELEASED && slides)
        lay_typed(false);
    else if (code == LV_EVENT_RELEASED && travel <= TAP_TRAVEL && !tapped_twice(true, 600)) { /* the sign that led here lies above it */
        after = strlen(typed) - letter_at(typed, p.x - TYPED_LEFT - typed_from);
        slid_by_hand = true;
        show_typed();
        see_place(dots_wide); /* that is needed for a tap on the dots */
        lay_typed(false);
    }
}

static uint64_t closer_at; /* then what comes close is looked for, 0: not */
#define CLOSER_MS 300

static void say_found(int count, const char *name)
{
    char s[300];
    count_text(s, sizeof(s), count);
    if (name) /* so nobody has to type it to its end, and what was meant shows when a finger met the key beside it */
        snprintf(s + strlen(s), sizeof(s) - strlen(s), ": %s", name);
    set_words(view.text, !typed[strspn(typed, " ")] ? text(T_FIND_HINT) : count ? s : text(T_NO_MATCH));
}

/* The finger rests: now there is time for it. A little of it, for in a large collection it takes a second or two, and the next key
 * has to answer all the same. */
static void look_closer(void)
{
    int count;
    const char *name;
    if (!search_closer(lib, typed, &count, &name))
        return; /* the next step goes on with it */
    closer_at = 0;
    say_found(count, name);
}

static void typed_more(void)
{
    show_typed();
    if (typing == FOR_RENAME)
        set_words(view.text, text(T_LIST_NAME)); /* instead of what was wrong with the last one */
    if (typing != FOR_SEARCH)
        return;
    int count;
    const char *name;
    snprintf(here.from.name, sizeof(here.from.name), "%s", typed);
    free(search_exactly(lib, typed, &count, &name));
    closer_at = !count && typed[strspn(typed, " ")] ? now_ms() + CLOSER_MS : 0;
    if (!closer_at) /* else what stands there stays for that moment */
        say_found(count, name);
}

/* Held long: everything goes, not one letter at a time. Not a password or a new name, which took longer to type. */
static void type_held(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    const char *s = lv_btnmatrix_get_btn_text(m, lv_btnmatrix_get_selected_btn(m));
    if (s && (typing == FOR_SEARCH || typing == FOR_RENAME) && !strcmp(s, LV_SYMBOL_BACKSPACE)) {
        typed[0] = '\0';
        after = 0;
        slid_by_hand = false;
        typed_more();
    }
}

static void put_letter(char c)
{
    size_t n = strlen(typed), place = n - after;
    slid_by_hand = false;
    if (n + 1 >= sizeof(typed))
        return;
    memmove(typed + place + 1, typed + place, after + 1);
    typed[place] = c;
}

static void type_key(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    const char *s = lv_btnmatrix_get_btn_text(m, lv_btnmatrix_get_selected_btn(m));
    size_t place = strlen(typed) - after;
    coming = 0;
    if (!s)
        return;
    if (!strcmp(s, LV_SYMBOL_BACKSPACE)) {
        slid_by_hand = false;
        if (place)
            memmove(typed + whole_letters(typed, place - 1), typed + place, after + 1);
    } else if (!strcmp(s, LV_SYMBOL_UP)) {
        key_page = key_page == 0 ? 1 : key_page == 1 ? 0 : key_page == 2 ? 3 : 2;
        dirty = true;
    } else
        put_letter(*s);
    typed_more();
}

/* A finger hides the key it is on. So its letter stands above already, and the finger can still move on to another one. */
static void type_touch(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *m = lv_event_get_target(e);
    bool down = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
    if (!down && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) /* being drawn is an event as well */
        return;
    const char *s = down ? lv_btnmatrix_get_btn_text(m, lv_btnmatrix_get_selected_btn(m)) : NULL;
    char now = s && !s[1] ? *s : 0; /* the signs for "larger" and "back" are longer */
    if (now == coming)
        return;
    coming = now;
    slid_by_hand = false;
    show_typed();
}

static void key_symbols(int unused)
{
    (void)unused;
    key_page = key_page < 2 ? 2 : 0;
    dirty = true;
}

static void key_space(int unused)
{
    (void)unused;
    put_letter(' ');
    typed_more();
}

static void key_done(int unused)
{
    (void)unused;
    if (typing == FOR_WIFI) {
        if (strlen(typed) >= 8 && lyrics_join(joining.hex, typed)) {
            memset(typed, 0, sizeof(typed));
            after = 0;
            joined();
        } else
            set_words(view.text, text(T_SHORT_PASSWORD));
        return;
    }
    if (typing == FOR_SEARCH) {
        source from = here.from;
        int count;
        free(search_songs(lib, typed, &count, NULL));
        if (count) /* else the page says already that there is nothing */
            open_source(from);
        return;
    }
    if (typing == FOR_RENAME) {
        int k = lists_find(here.from.name), now = strcmp(typed, untouched) ? lists_rename(k, typed) : k; /* a long name isn't all here */
        if (now == LISTS_TAKEN) {
            set_words(view.text, text(T_NAME_TAKEN));
            return;
        }
        if (now >= 0 && strcmp(here.from.name, lists_name(now)))
            list_renamed(here.from.name, lists_name(now));
        go_back(0);
        if (now < 0)
            toast(text(T_REPORT_FAILED));
        return;
    }
    int k = lists_create(typed); /* without a name it gets a number */
    go_back(0);
    if (k < 0)
        toast(text(T_REPORT_FAILED));
    else if (typing == FOR_LIST) { /* it opens, and says how songs come into it */
        source made = {.kind = FROM_LIST};
        snprintf(made.name, sizeof(made.name), "%s", lists_name(k));
        open_source(made);
    } else if (typing == FOR_LIST_AND_SONG) {
        add_to_list(k);
        if (screen == S_ADD)
            go_back(0);
    }
}

static void show_keys(void)
{
    /* Three rows of ten, nine and nine: narrow keys, so they are tall. Some signs are on both pages, so that none of the keys is empty. */
    static const char *const pages[4][32] = {
        {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n", LV_SYMBOL_UP, "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, ""},
        {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n", "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n", LV_SYMBOL_UP, "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, ""},
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "@", "#", "$", "%", "&", "-", "_", ".", "!", "\n", LV_SYMBOL_UP, "*", "+", "=", "/", "?", ",", "'", LV_SYMBOL_BACKSPACE, ""},
        {"(", ")", "[", "]", "{", "}", "<", ">", "|", "\\", "\n", ".", ",", "?", "!", "/", "-", "_", "+", "=", "\n", LV_SYMBOL_UP, ":", ";", "\"", "'", "`", "~", "^", LV_SYMBOL_BACKSPACE, ""},
    };
    if (here.from.kind == FROM_SEARCH) { /* maybe back from the songs, and another name was typed there */
        typing = FOR_SEARCH;
        if (strcmp(typed, here.from.name))
            type_anew(here.from.name);
    }
    char head[100];
    snprintf(head, sizeof(head), "%s: %s", text(T_PASSWORD), joining.name);
    view.text = words(page, 80, 26, 200, 1, F16, colors.dim, typing == FOR_WIFI ? head : typing == FOR_SEARCH ? "" : text(T_LIST_NAME));
    int high = lv_font_get_line_height(font(F21X));
    lv_obj_t *window = box(page, TYPED_LEFT, 48, TYPED_WIDTH, high);
    view.password = words(window, 0, 0, LV_SIZE_CONTENT, 0, F21X, colors.ink, "");
    lv_label_set_long_mode(view.password, LV_LABEL_LONG_CLIP);
    dots_wide = wide("…", strlen("…"));
    for (int i = 0; i < 2; ++i) {
        view.more[i] = solid(words(window, 0, 0, dots_wide, 0, F21X, colors.ink, "…"), 0x000000);
        lv_label_set_long_mode(view.more[i], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_align(view.more[i], i ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT, 0);
    }
    lv_obj_set_width(view.more[1], TYPED_WIDTH); /* more than there is room for */
    view.caret = solid(box(page, TYPED_LEFT, 49, 2, high - 2), colors.accent);
    lv_obj_t *line = box(page, 48, 28, 264, 46); /* higher than the letters, and with some room before the keys */
    lv_obj_add_flag(line, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(line, type_slide, LV_EVENT_ALL, NULL);
    lv_obj_t *m = lv_btnmatrix_create(page);
    lv_obj_remove_style_all(m);
    lv_btnmatrix_set_map(m, (const char **)pages[key_page]);
    lv_obj_set_pos(m, 24, 82); /* as wide as the round edge lets the upper corners be */
    lv_obj_set_size(m, 312, 182);
    lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CLICK_TRIG);
    lv_obj_set_style_pad_gap(m, 2, 0);
    lv_obj_set_style_text_font(m, font(F22X), LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, rgb(colors.ink), LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 12, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, rgb(colors.ink), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(m, 26, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, rgb(colors.accent), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_text_color(m, lv_color_black(), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(m, type_key, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(m, type_held, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(m, type_touch, LV_EVENT_ALL, NULL);
    coming = 0;
    text_button(page, 68, 268, 60, 46, NO_COLOR, colors.ink, key_page < 2 ? "123" : "abc", key_symbols, 0);
    icon_button(page, 130, 268, 46, IC_SPACE_BAR, I26, colors.ink, key_space, 0);
    text_button(page, 182, 268, 112, 46, colors.accent, 0x000000, text(typing == FOR_WIFI ? T_JOIN : typing == FOR_SEARCH ? T_FIND : T_SAVE), key_done, 0);
    icon_button(page, 157, 314, 46, IC_CLOSE, I26, colors.dim, go_back, 0);
    typed_more();
    if (closer_at) { /* nothing stands there yet */
        closer_at = now_ms();
        look_closer();
    }
}

/* ---- settings ---- */

static void turn_carry(int unused)
{
    (void)unused;
    carries = !carries;
    if (!carries)
        queue_drop_added(); /* the song that is heard may end, and then it is quiet */
    toast(text(carries ? T_CARRY_YES : T_CARRY_NO));
    save();
    dirty = true;
}

enum { PRIVATE_ONLINE, PRIVATE_SPARE, PRIVATE_WIFI, PRIVATE_NOTICE, PRIVATE_TRANSLATE };

static void turn_private(int which)
{
    if ((which == PRIVATE_SPARE && !spare_on) || (which == PRIVATE_TRANSLATE && !translate_on)) { /* first who gets to know what */
        go(which == PRIVATE_SPARE ? S_SPARE : S_TRANSLATE);
        return;
    }
    if (which == PRIVATE_NOTICE) {
        notice.on = !notice.on;
        notice.asked = now_ms();
        update_peek(notice.on ? PEEK_NOW : PEEK_NOT, notice.known);
        save();
        dirty = true;
        return;
    }
    if (which == PRIVATE_WIFI) {
        disc_wifi = !disc_wifi;
        wifi_use_disc(disc_wifi);
        if (!disc_wifi)
            lyrics_reconnect();
    } else if (which == PRIVATE_ONLINE)
        online_on = !online_on;
    else if (which == PRIVATE_TRANSLATE)
        translate_on = false;
    else
        spare_on = false;
    if (!translates())
        translate_drop();
    lyrics_use_spare(online_on && spare_on);
    if (!online_on)
        lyrics_fetch_stop();
    /* A no holds at once: whatever is under way ends here, for the songs ahead too. The page of the lyrics looks again if it may. */
    if (!timed() && current >= 0)
        fetch_lyrics(false, false);
    else
        lyrics_rest();
    save();
    dirty = true;
}

static void allow_spare(int unused)
{
    (void)unused;
    go_back(0);
    spare_on = true;
    lyrics_use_spare(true);
    if (!timed() && current >= 0) /* perhaps this one has it */
        fetch_lyrics(false, false);
    save();
}

static void allow_translate(int unused)
{
    (void)unused;
    go_back(0);
    translate_on = translated = true;
    if (screen == S_LYRICS && translation.meant) /* and not for a song that began meanwhile */
        get_translation();
    save();
}

static void show_privacy(void)
{
    option(IC_WIFI, "Wi-Fi", "", false, pick_wifi, 0);
    option(IC_WIFI, text(T_DISC_WIFI), text(disc_wifi ? T_ALLOWED : T_REFUSED), disc_wifi, turn_private, PRIVATE_WIFI);
    option_sub(text(disc_wifi ? T_DISC_WIFI_NOTE : T_DISC_WIFI_OFF));
    option(IC_LYRICS, text(T_ONLINE), text(online_on ? T_ALLOWED : T_REFUSED), online_on, turn_private, PRIVATE_ONLINE);
    option_sub(text(online_on ? T_ONLINE_SENDS : T_ONLINE_OFF));
    if (online_on) {
        option(IC_TRAVEL_EXPLORE, text(T_SPARE), text(spare_on ? T_ALLOWED : T_REFUSED), spare_on, turn_private, PRIVATE_SPARE);
        option_sub(text(spare_on ? T_SPARE_ON : T_SPARE_OFF));
        option(IC_LANGUAGE, text(T_TRANSLATE), text(translate_on ? T_ALLOWED : T_REFUSED), translate_on, turn_private, PRIVATE_TRANSLATE);
        char left[80];
        int share = translate_left();
        if (!translate_on || share < 0)
            snprintf(left, sizeof(left), "%s", text(T_TRANSLATE_OFF));
        else if (share || !renews_text(left, sizeof(left), T_TRANSLATE_USED))
            snprintf(left, sizeof(left), text(T_TRANSLATE_LEFT), share);
        option_sub(left);
    }
    if (online_on && lib && lib->track_count) {
        option(IC_FILE_DOWNLOAD, text(T_FETCH_ALL), "", false, fetch_all, 0);
        fetch_status s = lyrics_fetched();
        char how[80];
        snprintf(how, sizeof(how), text(T_FETCH_CHECKS), s.checked, s.count);
        if (s.state == FETCH_ASKING || s.state == FETCH_CONNECTING)
            snprintf(how, sizeof(how), "%d / %d", s.done, s.wanted);
        if (s.busy)
            option_sub(how);
    }
    option(IC_NOTIFICATIONS, text(T_NOTICE), text(notice.on ? T_ON : T_OFF), notice.on, turn_private, PRIVATE_NOTICE);
    option_sub(text(T_NOTICE_SUB));
    show_options(text(T_PRIVACY), text(T_PRIVACY_SUB));
}

static void turn_lock(int unused)
{
    (void)unused;
    lock_on = !lock_on;
    save();
    dirty = true;
}

/* ---- screen: how long it stays lit, and how it locks ---- */

static const struct {
    int *value, title, choice[7], count;
} times[] = {
    {&dark_after, T_DARK_AFTER, {15, 30, 60, 120, 300}, 5},
    {&lyrics_dark, T_LYRICS_DARK, {30, 60, 120, 300, 600, 0}, 6},
    {&lock_shows, T_LOCK_SHOWS, {5, 8, 15, 30, 60}, 5},
    {&lock_after, T_LOCK_AFTER, {0, 5, 15, 30, 60}, 5},
};
enum { TIME_DARK, TIME_LYRICS, TIME_SHOWS, TIME_AFTER };

static const char *time_name(int which, int seconds)
{
    static char s[60];
    if (!seconds)
        return text(which == TIME_AFTER ? T_AT_ONCE : T_NEVER);
    snprintf(s, sizeof(s), text(seconds < 60 ? T_SECONDS : T_MINUTES), seconds < 60 ? seconds : seconds / 60);
    return s;
}

static void open_times(int which)
{
    go(S_PICK);
    here.which = which;
}

static void pick_time(int seconds)
{
    *times[here.which].value = seconds;
    power_times(dark_after, lyrics_dark, lock_shows);
    save();
    go_back(0);
}

static void show_pick(void)
{
    int which = here.which;
    for (int i = 0; i < times[which].count; ++i) {
        int seconds = times[which].choice[i];
        option(IC_TIMER, time_name(which, seconds), "", *times[which].value == seconds, pick_time, seconds);
    }
    show_options(text(times[which].title), NULL);
}

static const char *back_name(int i)
{
    if (i == BACK_PHOTO)
        return text(T_BACK_PHOTO);
    return text(i >= BACK_COLOR && i < BACK_PHOTO ? T_COLORS + i - BACK_COLOR : T_BACK_ALBUM + i);
}

static void time_option(const char *symbol, int which)
{
    option(symbol, text(times[which].title), "", false, open_times, which);
    option_sub(time_name(which, *times[which].value));
}

/* ---- night: the screen gets no brighter than this, between two hours or always ---- */

static const int night_lights[] = {2, 3, 5, 8, 12, 18, 25, 35, 50}; /* percent: each looks as much brighter than the one before */
#define NIGHT_LIGHTS (int)ARRAY_LEN(night_lights)

static bool is_night(void)
{
    static bool knew;
    struct tm now = {0};
    if (night != NIGHT_HOURS)
        return night == NIGHT_ALWAYS;
    bool knows = clock_local(&now);
    dirty |= knows != knew && screen == S_NIGHT; /* it says so there */
    knew = knows;
    int hour = now.tm_hour;
    return knows && (night_from < night_to ? hour >= night_from && hour < night_to : hour >= night_from || hour < night_to);
}

/* Where it is chosen it is as dark as it will be then, whatever the time is, so everybody sees what can still be read. */
static void watch_night(void)
{
    bool now = is_night();
    power_light(now || (screen == S_LIGHT && !locked) ? night_light : 0);
}

static const char *night_span(void)
{
    static char s[40];
    snprintf(s, sizeof(s), "%02d:00 – %02d:00", night_from, night_to);
    return s;
}

static void pick_night(int kind)
{
    bool first = kind != NIGHT_OFF && !night_light;
    if (first)
        night_light = 8;
    night = kind == NIGHT_HOURS ? NIGHT_HOURS : kind == NIGHT_ALWAYS ? NIGHT_ALWAYS : NIGHT_OFF;
    save();
    dirty = true;
    if (first) /* how dark that is, is best seen at once */
        go(S_LIGHT);
}

static void show_night(void)
{
    struct tm now;
    bool lost = night == NIGHT_HOURS && !clock_local(&now);
    option(IC_REMOVE, text(T_OFF), "", night == NIGHT_OFF, pick_night, NIGHT_OFF);
    option(IC_SCHEDULE, text(T_NIGHT_HOURS), "", night == NIGHT_HOURS, pick_night, NIGHT_HOURS);
    option(IC_DARK_MODE, text(T_NIGHT_ALWAYS), "", night == NIGHT_ALWAYS, pick_night, NIGHT_ALWAYS);
    if (night == NIGHT_HOURS) {
        option(IC_TIMER, text(T_NIGHT_SPAN), "", false, open_page, S_HOURS);
        option_sub(night_span());
    }
    if (night != NIGHT_OFF)
        option(IC_BRIGHTNESS_6, text(T_NIGHT_LIGHT), "", false, open_page, S_LIGHT);
    roll_spec spec = {.count = option_count, .head = lost ? list_top(2) + 1 : list_top(0), .describe = describe_option, .tap = tap_option};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    page_title(in, text(T_NIGHT), NULL);
    if (lost) /* until then it stays as bright as by day, and nobody would know why */
        words(in, 60, under_title(0), 240, 2, F16, colors.accent, text(clock_now() ? T_ZONE_PICK : T_NIGHT_CLOCK));
}

/* by: 1 or -1 for the beginning, 2 or -2 for the end. They never meet, or it would be night all day long. */
static void turn_hour(int by)
{
    int *hour = abs(by) == 1 ? &night_from : &night_to, step = by > 0 ? 1 : 23;
    do
        *hour = (*hour + step) % 24;
    while (night_from == night_to);
    save();
    dirty = true;
}

static void show_hours(void)
{
    words(page, 60, 50, 240, 1, F22X, colors.ink, text(T_NIGHT));
    for (int i = 0; i < 2; ++i) {
        int x = i ? 246 : 114;
        char s[16];
        snprintf(s, sizeof(s), "%02d:00", i ? night_to : night_from);
        words(page, x - 62, 92, 124, 1, F16, colors.dim, text(i ? T_NIGHT_TO : T_NIGHT_FROM));
        solid(icon_button(page, x - 32, 120, 64, IC_ADD, I34, colors.ink, turn_hour, i + 1), SURFACE);
        words(page, x - 62, 194, 124, 1, F30X, colors.ink, s);
        solid(icon_button(page, x - 32, 240, 64, IC_REMOVE, I34, colors.ink, turn_hour, -i - 1), SURFACE);
    }
}

static int light_step(void)
{
    int i = 0;
    while (i + 1 < NIGHT_LIGHTS && night_lights[i] < night_light)
        ++i;
    return i;
}

static void turn_light(int by)
{
    int i = light_step() + by;
    night_light = night_lights[i < 0 ? 0 : i >= NIGHT_LIGHTS ? NIGHT_LIGHTS - 1 : i];
    save();
    dirty = true;
}

/* With a row of a list, which has the smallest letters there are. */
static void show_light(void)
{
    enum { GAP = 17 };
    words(page, 60, 50, 240, 1, F22X, colors.ink, text(T_NIGHT_LIGHT));
    words(page, 50, 80, 260, 1, F16, colors.dim, text(T_NIGHT_LOOK));
    lv_obj_t *o = filled(page, 42, 116, 276, 62, 14, SURFACE);
    lv_obj_align(icon(o, IC_MUSIC_NOTE, I34, colors.accent), LV_ALIGN_LEFT_MID, 13, 0);
    lv_obj_set_style_text_align(words(o, 62, 8, 206, 1, F18B, colors.ink, current >= 0 ? title_of(song.title) : "Rimakata"), LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(words(o, 62, 33, 206, 1, F16, colors.dim, current >= 0 ? artist_of(song.artist) : text(T_NIGHT)), LV_TEXT_ALIGN_LEFT, 0);
    solid(icon_button(page, 56, 212, 72, IC_REMOVE, I34, colors.ink, turn_light, -1), SURFACE);
    solid(icon_button(page, 232, 212, 72, IC_ADD, I34, colors.ink, turn_light, 1), SURFACE);
    for (int i = 0; i < NIGHT_LIGHTS; ++i) {
        int size = 6 + i / 2;
        filled(page, 180 + (2 * i - NIGHT_LIGHTS + 1) * GAP / 4 - size / 2, 248 - size / 2, size, size, size / 2, i <= light_step() ? colors.accent : raised_color);
    }
}

/* Each face as it will look, one beside the other. The one that is seen is the one in use. */
static void turn_face(int by)
{
    int to = lock_face + by;
    if (to < 0 || to >= FACE_COUNT)
        return;
    lock_face = to;
    save();
    dirty = true;
    hint_hide();
}

static void open_faces(int unused)
{
    (void)unused;
    go(S_FACE);
    toast(text(T_FACE_MORE));
    note_pill.hint = true;
}

static void show_faces(void)
{
    struct tm now;
    bool known = clock_local(&now);
    view.sample = !known;
    show_face(true);
    if (!known) {
        set_words(view.clock, "10:09");
        if (view.dial)
            face_hands(view.dial, 10, 9);
        show_day(text(T_CLOCK_UNKNOWN));
    }
    enum { WIDE = 132 };
    lv_obj_t *o = filled(page, 180 - WIDE / 2, 300, WIDE, 46, 23, 0x000000); /* the name belongs to this page, not to the face */
    lv_obj_set_style_bg_opa(o, LV_OPA_60, 0);
    words(o, 0, 4, WIDE, 1, F18B, 0xFFFFFF, text(T_FACES + lock_face));
    for (int i = 0; i < FACE_COUNT; ++i)
        lv_obj_set_style_bg_opa(filled(o, WIDE / 2 + (2 * i - FACE_COUNT + 1) * 8 - 3, 31, 7, 7, 3, 0xFFFFFF), i == lock_face ? LV_OPA_COVER : 90, 0);
}

static void turn_stays(int unused)
{
    (void)unused;
    lock_stays = !lock_stays;
    save();
    dirty = true;
}

/* ---- the time zone: the Disc's own, or one that is chosen by region ---- */

static int64_t zone_minute; /* the one that is shown on both pages */

/* Which offset counts there just now. While nobody knows what day it is: the one in winter. */
static int zone_ahead(const zone *z)
{
    int64_t now = clock_now();
    return now ? zone_minutes(z, now) : z->ahead;
}

/* "WITA, GMT+8" */
static void zone_title(char *out, size_t size, const zone *z)
{
    char ahead[24];
    zone_text(ahead, sizeof(ahead), zone_ahead(z));
    if (z->tag)
        snprintf(out, size, text(T_ZONE_IS), z->tag, ahead);
    else
        snprintf(out, size, "%s", ahead);
}

/* "GMT+7 sampai GMT+9" */
static void zone_span(char *out, size_t size, int region)
{
    int from = 24 * 60, to = -24 * 60;
    char first[24], last[24];
    for (int i = 0; i < zone_count(); ++i)
        if (zone_at(i)->region == region) {
            int ahead = zone_ahead(zone_at(i));
            from = LV_MIN(from, ahead);
            to = LV_MAX(to, ahead);
        }
    zone_text(first, sizeof(first), from);
    zone_text(last, sizeof(last), to);
    snprintf(out, size, text(T_ZONE_SPAN), first, last);
}

/* What the clock goes by, for the page that leads here. */
static void zone_says(char *out, size_t size)
{
    int ahead = 0;
    char s[24];
    if (!own_zone && !clock_disc(&ahead)) {
        snprintf(out, size, "%s", text(T_ZONE_NONE));
        return;
    }
    zone_text(s, sizeof(s), own_zone ? zone_ahead(own_zone) : ahead);
    snprintf(out, size, text(T_ZONE_IS), !own_zone ? text(T_LIKE_DISC) : own_zone->tag ? own_zone->tag : text(T_ZONES + own_zone->region), s);
}

/* i: -1 for what the Disc says. */
static void use_zone(int i)
{
    clock_zone(own_zone = zone_at(i));
    save();
    dirty = true;
    if (screen == S_ZONES) /* the page before this one says what time it is now */
        go_back(0);
}

static void open_region(int region)
{
    go(S_ZONES);
    here.which = region;
}

/* Both pages say what time it is: that has to be right, also when somebody has only just said it. */
static int zone_refresh(int next)
{
    dirty |= zone_minute != clock_now() / 60;
    return next < 1000 ? next : 1000;
}

static void show_zone(void)
{
    struct tm now;
    bool known = clock_local(&now), lost = !clock_now();
    char s[100], hour[16];
    int ahead;
    zone_minute = clock_now() / 60;
    option(IC_SCHEDULE, text(T_LIKE_DISC), "", !own_zone, use_zone, -1);
    if (clock_disc(&ahead))
        zone_text(s, sizeof(s), ahead);
    else
        snprintf(s, sizeof(s), "%s", text(T_ZONE_NONE));
    option_sub(s);
    for (int r = 0; r < ZONES_REGIONS; ++r) {
        bool chosen = own_zone && own_zone->region == r;
        option(IC_LANGUAGE, text(T_ZONES + r), "", chosen, open_region, r);
        if (chosen)
            zone_title(s, sizeof(s), own_zone);
        else
            zone_span(s, sizeof(s), r);
        option_sub(s);
    }
    roll_spec spec = {.count = option_count, .head = lost ? list_top(2) + 1 : list_top(known), .describe = describe_option, .tap = tap_option};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    if (known) {
        snprintf(hour, sizeof(hour), "%02d:%02d", now.tm_hour, now.tm_min);
        snprintf(s, sizeof(s), text(T_ZONE_NOW), hour);
    }
    page_title(in, text(T_ZONE), known ? s : NULL);
    if (lost)
        words(in, 60, under_title(0), 240, 2, F16, colors.accent, text(T_NIGHT_CLOCK));
}

/* Those of one region, each with the time it is there: who doesn't know the name of the zone knows what the clock should say. */
static void show_zones(void)
{
    struct tm there;
    char s[100], hour[16] = "";
    int chosen = -1;
    bool summer = false;
    zone_minute = clock_now() / 60;
    for (int i = 0; i < zone_count(); ++i) {
        const zone *z = zone_at(i);
        if (z->region != here.which)
            continue;
        if (z == own_zone)
            chosen = option_count;
        else if (clock_there(z, &there))
            snprintf(hour, sizeof(hour), "%02d:%02d", there.tm_hour, there.tm_min);
        zone_title(s, sizeof(s), z);
        option(NULL, s, z == own_zone ? "" : hour, z == own_zone, use_zone, i);
        option_sub(z->places[text_lang()]);
        summer |= z->summer != 0;
    }
    roll_spec spec = {.count = option_count, .head = list_top(summer), .describe = describe_option, .tap = tap_option};
    page_title(roll_create(page, &spec, here.scroll), text(T_ZONES + here.which), summer ? text(T_ZONE_SUMMER) : NULL);
    if (!here.seen && chosen > 2)
        roll_show(chosen);
    here.seen = true;
}

static void show_screen(void)
{
    time_option(IC_TIMER, TIME_DARK);
    time_option(IC_LYRICS, TIME_LYRICS);
    option(IC_LOCK, text(T_LOCK), text(lock_on ? T_ON : T_OFF), false, turn_lock, 0);
    if (lock_on) {
        option(IC_WALLPAPER, text(T_FACE), "", false, open_faces, 0);
        option_sub(text(T_FACES + lock_face));
        time_option(IC_TIMER, TIME_SHOWS);
        time_option(IC_LOCK, TIME_AFTER);
        option(IC_BOLT, text(T_LOCK_STAYS), text(lock_stays ? T_ON : T_OFF), lock_stays, turn_stays, 0);
        option_sub(text(T_LOCK_STAYS_SUB));
    }
    char s[100];
    zone_says(s, sizeof(s));
    option(IC_SCHEDULE, text(T_ZONE), "", false, open_page, S_ZONE);
    option_sub(s);
    show_options(text(T_SCREEN), NULL);
}

static void show_looks(void)
{
    option(IC_DARK_MODE, text(T_NIGHT), "", false, open_page, S_NIGHT);
    option_sub(night == NIGHT_HOURS ? night_span() : text(night == NIGHT_ALWAYS ? T_NIGHT_ALWAYS : T_OFF));
    option(IC_PALETTE, text(T_COLOR), "", false, open_page, S_COLOR);
    option_sub(theme_get(color_choice)->name);
    option(IC_FILE_DOWNLOAD, text(T_FONT), "", false, open_page, S_FONT);
    option_sub(draw_custom_font()[0] ? text(T_FROM_CARD) : text(T_BUILTIN));
    option(IC_FORMAT_SIZE, text(T_MENU_SIZE), "", false, open_page, S_LETTERS);
    option_sub(text(T_SIZES + menu_large));
    option(IC_FORMAT_SIZE, text(T_LYRICS_SIZE), "", false, open_page, S_SIZE);
    option_sub(text(T_SIZES + lyrics_size));
    option(IC_LYRICS, text(T_TRANSLATED), text(translated ? T_ON : T_OFF), translated, turn_translated, 0);
    option_sub(text(translates() ? T_TRANSLATED_BOTH : T_TRANSLATED_SUB));
    option(IC_WALLPAPER, text(T_LYRICS_BACK), "", false, open_page, S_BACK);
    option_sub(back_name(lyrics_back));
    option(IC_LANGUAGE, text(T_LANGUAGE), "", false, open_page, S_LANGUAGE);
    option_sub(chosen_lang < 0 ? text(T_FOLLOW) : lang_names[chosen_lang]);
    show_options(text(T_LOOKS), NULL);
}

/* ---- battery ---- */

/* How long a full one lasts with music, for each way that was measured, and how much of it an hour takes. */
static void usage_options(void)
{
    static const char *const signs[USAGE_WAYS] = {IC_HEADPHONES, IC_BLUETOOTH, IC_USB};
    static const char *const point[] = {",", ".", ".", "."};
    const char *const names[USAGE_WAYS] = {text(T_WIRED), text(T_BLUETOOTH), "USB"};
    char s[80], right[40];
    bool any = false;
    for (int i = 0; i < USAGE_WAYS; ++i) {
        int tenths = usage_tenths(i);
        if (!tenths)
            continue;
        any = true;
        snprintf(right, sizeof(right), "%d%s%d", tenths / 10, point[text_lang()], tenths % 10);
        snprintf(s, sizeof(s), text(T_PLAYS_TAKES), names[i], right);
        text_span(right, sizeof(right), usage_hours(i) * 3600);
        option(signs[i], text(T_PLAYS_DARK), right, false, nothing, 0);
        option_sub(s);
    }
    if (any)
        return;
    option(signs[way()], text(T_PLAYS_DARK), "", false, nothing, 0);
    int minutes = usage_of(way()).minutes;
    snprintf(s, sizeof(s), text(T_PLAYS_COUNTS), minutes, USAGE_LEAST);
    option_sub(minutes ? s : text(T_PLAYS_UNKNOWN));
}

static void show_battery(void)
{
    char s[80], right[40], word[30];
    long value = 0;
    int mah = cell_mah(), health = mah ? cell_health(mah) : 0, seen = cell_span();
    static const char *const point[] = {",", ".", ".", "."};
    snprintf(right, sizeof(right), "%d%%", health);
    option(IC_FAVORITE, text(T_CAPACITY), mah ? right : "", false, nothing, 0);
    if (mah)
        snprintf(s, sizeof(s), text(T_CAPACITY_OF), (mah + 5) / 10 * 10, CELL_NEW_MAH);
    else if (seen)
        snprintf(s, sizeof(s), text(T_CAPACITY_COUNTS), seen, CELL_SPAN);
    else
        snprintf(s, sizeof(s), "%s", text(T_CAPACITY_UNKNOWN));
    option_sub(s);
    if (port_gauge("current_now", &value))
        usage_options();
    if (port_gauge("temp", &value)) {
        snprintf(right, sizeof(right), "%s%ld%s%ld °C", value < 0 ? "−" : "", labs(value) / 10, point[text_lang()], labs(value) % 10);
        option(IC_THERMOSTAT, text(T_HEAT_IS), right, false, nothing, 0);
        option_sub(text(value >= 450 ? T_HEAT_HIGH : value < 50 ? T_HEAT_LOW : T_HEAT_FINE));
    }
    if (port_gauge("current_now", &value)) {
        snprintf(right, sizeof(right), "%ld mA", (labs(value) + 500) / 1000);
        option(IC_BOLT, text(value > 0 ? T_FLOWS_IN : T_FLOWS_OUT), right, false, nothing, 0);
    }
    if (port_gauge("voltage_now", &value) && value > 0) {
        snprintf(right, sizeof(right), "%ld%s%02ld V", value / 1000000, point[text_lang()], value % 1000000 / 10000);
        option(IC_BATTERY_STD, text(T_VOLTS), right, false, nothing, 0);
    }
    if (port_gauge("cycle_count", &value) && value > 0) { /* 0 is what a gauge says that doesn't count */
        snprintf(right, sizeof(right), "%ld", value);
        option(IC_REFRESH, text(T_CYCLES), right, false, nothing, 0);
    }
    port_gauge_word("health", word, sizeof(word));
    if (word[0])
        option(IC_MEMORY, text(T_STATE), strcmp(word, "Good") ? word : text(T_STATE_GOOD), false, nothing, 0);
    option(IC_BATTERY_SAVER, text(T_LIMIT), stock_number("CHARGE_PROTECT", 1) ? "80%" : "100%", false, nothing, 0);
    option_sub(text(T_LIMIT_WHERE));
    snprintf(s, sizeof(s), "%s %d%%", text(T_BATTERY), battery.percent);
    show_options(s, mah ? text(health >= 80 ? T_CELL_GOOD : health >= 60 ? T_CELL_WORN : T_CELL_OLD) : NULL);
}

/* ---- how full the card is ---- */

#define SPACE_MS 5000

/* One of the things on it: how much, and which colour on the ring it has. */
static void show_share_of(int x, int name, uint64_t bytes, uint32_t color)
{
    char size[20];
    text_bytes(size, sizeof(size), bytes);
    words(page, x - 60, 206, 120, 1, F18B, colors.ink, size);
    int w = text_width(text(name));
    filled(page, x - (w + 16) / 2, 237, 10, 10, 5, color);
    lv_obj_set_style_text_align(words(page, x - (w + 16) / 2 + 16, 231, w + 6, 1, F16, colors.dim, text(name)), LV_TEXT_ALIGN_LEFT, 0);
}

static void show_storage(void)
{
    storage_space card = storage_get(STORAGE_CARD), inner = storage_get(STORAGE_INNER);
    char s[80], left[20], size[20];
    page_title(page, text(T_STORAGE), text(T_TF_CARD));
    if (inner.total) {
        text_bytes(left, sizeof(left), inner.left);
        text_bytes(size, sizeof(size), inner.total);
        snprintf(s, sizeof(s), text(T_LEFT_OF), left, size);
        words(page, 80, 270, 200, 1, F16, colors.dim, text(T_DISC_MEMORY));
        words(page, 80, 291, 200, 1, F16, colors.ink, s);
    }
    if (!card.total) {
        words(page, 50, 150, 260, 2, F18, colors.dim, text(card.asked ? T_CARD_UNREAD : T_COUNTING));
        return;
    }
    uint64_t used = card.total - card.left, music = 0;
    for (int i = 0; lib && i < lib->track_count; ++i)
        music += (uint64_t)lib->tracks[i].size;
    if (music > used) /* something was taken off the card since it was looked through */
        music = used;
    int full = (int)(used * 360 / card.total), songs = (int)(music * 360 / card.total);
    thin_ring(4, 4, 352, 9, colors.dim, full);
    if (songs)
        lv_obj_set_style_arc_opa(thin_ring(4, 4, 352, 9, colors.accent, songs), 0, LV_PART_MAIN);
    text_bytes(left, sizeof(left), card.left);
    words(page, 60, 100, 240, 1, F40X, colors.ink, left);
    words(page, 60, 146, 240, 1, F16, colors.dim, text(T_LEFT));
    text_bytes(left, sizeof(left), used);
    text_bytes(size, sizeof(size), card.total);
    snprintf(s, sizeof(s), text(T_USED_OF), left, size);
    words(page, 40, 172, 280, 1, F16, colors.ink, s);
    if (music) {
        show_share_of(122, T_MUSIC, music, colors.accent);
        show_share_of(238, T_NOT_MUSIC, used - music, colors.dim);
    }
}

/* ---- what is new ---- */

static news_item features[60];
static struct {
    int item;
    bool version; /* the row above its features */
} feature_rows[ARRAY_LEN(features) * 2];

static void open_news(int unused)
{
    (void)unused;
    go(S_NEWS);
}

static void describe_news(int i, roll_row *r)
{
    const news_item *n = &features[feature_rows[i].item];
    r->own = true;
    if (feature_rows[i].version) {
        snprintf(r->title, sizeof(r->title), text(T_VERSION), n->version);
        snprintf(r->right, sizeof(r->right), " ");
        r->on = true;
        return;
    }
    snprintf(r->title, sizeof(r->title), "%s", n->title);
    snprintf(r->sub, sizeof(r->sub), "%s", n->more);
    r->symbol = n->symbol;
}

/* What came with each version. Before an update it is about what one would get, as the list of the release tells it. */
static void show_news(void)
{
    static char told[4097];
    update_status u = update_get();
    char line[80];
    update_news(told, sizeof(told));
    int count = news_read(told, RK_VERSION, features, ARRAY_LEN(features)), rows = 0;
    bool ahead = count > 0;
    if (!ahead)
        count = news_read(rk_news, NULL, features, ARRAY_LEN(features));
    for (int i = 0; i < count; ++i) {
        if (!i || strcmp(features[i].version, features[i - 1].version)) {
            feature_rows[rows].item = i;
            feature_rows[rows++].version = true;
        }
        feature_rows[rows].item = i;
        feature_rows[rows++].version = false;
    }
    snprintf(line, sizeof(line), text(ahead ? T_NEWER : T_INSTALLED), ahead ? u.version : RK_VERSION);
    const char *sub = ahead || welcome ? line : NULL;
    roll_spec spec = {.count = rows, .head = list_top(sub != NULL), .describe = describe_news};
    page_title(roll_create(page, &spec, here.scroll), text(T_NEWS), sub);
}

/* ---- how to move around ---- */

/* Four things nobody can see on the pages themselves. A finger shows each of them, a few times. */
enum { GUIDE_SONG, GUIDE_BACK, GUIDE_OPEN, GUIDE_PULL, GUIDES };
#define GUIDE_MS 1900
#define GUIDE_TIMES 6
static int guide_at;
static uint64_t guide_since;
typedef struct { int x0, y0, x1, y1; } guide_way;
static const guide_way guide_ways[GUIDES] = {{108, 90, 28, 90}, {15, 92, 100, 92}, {68, 112, 68, 66}, {68, 20, 68, 66}}; /* on the small Disc */

static void open_guide(int unused)
{
    (void)unused;
    guide_at = 0;
    go(S_GUIDE);
}

static void guide_turn(int by)
{
    if (guide_at + by < 0 || guide_at + by >= GUIDES)
        go_back(0);
    else
        guide_at += by;
    dirty = true;
}

static void show_guide(void)
{
    enum { X = 112, Y = 52, SIZE = 136 };
    static const struct { const char *sign; int y; } on[GUIDES] = {[GUIDE_SONG] = {IC_MUSIC_NOTE, 22}, [GUIDE_OPEN] = {IC_LOCK, 8}, [GUIDE_PULL] = {IC_TUNE, 90}};
    bool last = guide_at == GUIDES - 1;
    if (!last)
        text_button(page, 120, 6, 120, 40, NO_COLOR, colors.dim, text(T_SKIP), go_back, 0);
    /* A Disc, what is on it, and the way the finger takes. */
    const guide_way *w = &guide_ways[guide_at];
    int left = w->x0 < w->x1 ? w->x0 : w->x1, top = w->y0 < w->y1 ? w->y0 : w->y1;
    lv_obj_t *o = filled(page, X, Y, SIZE, SIZE, SIZE / 2, SURFACE);
    lv_obj_set_style_clip_corner(o, true, 0);
    if (guide_at == GUIDE_BACK)
        for (int i = 0; i < 2; ++i)
            filled(o, SIZE / 2 - (i ? 38 : 28), 30 + i * 20, i ? 76 : 56, 10, 5, raised_color);
    else
        lv_obj_align(icon(o, on[guide_at].sign, I34, colors.dim), LV_ALIGN_TOP_MID, 0, (lv_coord_t)on[guide_at].y);
    filled(o, left - 17, top - 17, abs(w->x1 - w->x0) + 34, abs(w->y1 - w->y0) + 34, 17, raised_color);
    view.knob = filled(o, 0, 0, 30, 30, 15, colors.accent);
    guide_since = now_ms();
    words(page, 50, 196, 260, 1, F22X, colors.ink, text(T_GUIDE_SONG + guide_at * 2));
    words(page, 46, 226, 268, 3, F16, colors.dim, text(T_GUIDE_SONG_HOW + guide_at * 2));
    text_button(page, 114, 292, 132, 46, colors.accent, 0x000000, text(last ? T_FINISH : T_FURTHER), guide_turn, 1);
}

/* The finger comes down, moves and is lifted again. Returns when it is to be drawn the next time. */
static int guide_move(int next)
{
    const guide_way *w = &guide_ways[guide_at];
    uint64_t gone = now_ms() - guide_since;
    bool rests = gone >= (uint64_t)GUIDE_MS * GUIDE_TIMES;
    int at = rests ? 0 : (int)(gone % GUIDE_MS), way_at = at < 300 ? 0 : at > 1100 ? 1000 : (at - 300) * 1000 / 800;
    way_at = way_at < 500 ? way_at * way_at / 500 : 1000 - (1000 - way_at) * (1000 - way_at) / 500; /* it starts and ends slowly */
    int seen = rests ? 255 : at < 200 ? at * 255 / 200 : at > 1600 ? 0 : at > 1300 ? (1600 - at) * 255 / 300 : 255;
    lv_obj_set_pos(view.knob, (lv_coord_t)(w->x0 + (w->x1 - w->x0) * way_at / 1000 - 15), (lv_coord_t)(w->y0 + (w->y1 - w->y0) * way_at / 1000 - 15));
    lv_obj_set_style_bg_opa(view.knob, (lv_opa_t)seen, 0);
    return rests || next < 33 ? next : 33;
}

static void leave_app(int unused)
{
    (void)unused;
    done = true;
}

/* The music ends with the app, and the row stands right below another one: it takes a second tap. */
#define LEAVE_MS 4000
static uint64_t leaving; /* since when it waits for that */

static void ask_leave(int unused)
{
    uint64_t now = now_ms();
    if (!leaving) {
        leaving = now;
        dirty = true;
    } else if (now - leaving > 400) /* not a finger that bounces */
        leave_app(unused);
}

/* Returns when it is to be looked at again. */
static int watch_leaving(int next)
{
    if (!leaving)
        return next;
    int left = LEAVE_MS - (int)(now_ms() - leaving);
    if (left > 0 && screen == S_SETTINGS && !locked)
        return left < next ? left : next;
    leaving = 0;
    dirty = true;
    return next;
}

/* A row that opens others, and what they are about. */
static void row_of_group(const char *symbol, int name, int holds, screen_id s)
{
    option(symbol, text(name), "", false, open_page, s);
    option_sub(text(holds));
}

/* What is changed most, with what it is set to. */
static void tile(lv_obj_t *in, int x, int y, int w, int h, action run, screen_id s, const char *symbol, bool on, const char *name, const char *state)
{
    int below = h - 2 * tall(F16) - 10;
    lv_obj_t *o = solid(button(in, x, y, w, h, run, s), SURFACE);
    lv_obj_set_style_radius(o, 20, 0);
    lv_obj_align(icon(o, symbol, I26, on ? colors.accent : colors.dim), LV_ALIGN_TOP_MID, 0, (lv_coord_t)(below / 2 - 10));
    fitting(words(o, 4, below, w - 8, 1, F16, colors.ink, name), F16, name, w - 8);
    fitting(words(o, 4, below + tall(F16), w - 8, 1, F16, colors.dim, state), F16, state, w - 8);
}

static const char *bt_says(void)
{
    return bt.state == BT_CONNECTED ? bt_name(bt.linked) : text(bt.state == BT_OFF ? T_OFF : T_ON);
}

static const char *usb_says(void)
{
    return !port_feeds() ? text(T_OFF) : usb.found ? usb.name : text(T_USB_NONE);
}

static void show_settings(void)
{
    if (port_feeds() && port_ours() && !usb.found) /* the cable gives power in this mode; this turns it round */
        option(IC_BOLT, text(T_CHARGE), "", false, ask_charge, 0);
    row_of_group(IC_VOLUME_UP, T_SOUND, T_SOUND_HOLDS, S_SOUND);
    row_of_group(IC_PALETTE, T_LOOKS, T_LOOKS_HOLDS, S_LOOKS);
    row_of_group(IC_LOCK, T_SCREEN, T_SCREEN_HOLDS, S_SCREEN);
    row_of_group(IC_LYRICS, T_PRIVACY, T_PRIVACY_HOLDS, S_PRIVACY);
    row_of_group(IC_MEMORY, T_DEVICE, T_DEVICE_HOLDS, S_DEVICE);
    char newer[60];
    snprintf(newer, sizeof(newer), text(T_NEWER), notice.version);
    option(IC_INFO, text(T_ABOUT), notice_there() ? "" : RK_VERSION, false, open_about, 0);
    if (notice_there())
        option_sub(newer);
    option(IC_LOGOUT, text(T_EXIT), "", false, ask_leave, 0);
    if (leaving)
        option_sub(text(T_LEAVE_AGAIN));
    int top = list_top(0) - 2, high = 50 + 2 * tall(F16);
    roll_spec spec = {.count = option_count, .head = top + high + 8, .describe = describe_option, .tap = tap_option};
    lv_obj_t *in = roll_create(page, &spec, here.scroll);
    page_title(in, text(T_SETTINGS), NULL);
    tile(in, 26, top, 98, high, open_page, S_BLUETOOTH, IC_BLUETOOTH, true, text(T_BLUETOOTH), bt_says());
    tile(in, 131, top, 98, high, open_page, S_USB, IC_USB, true, "USB Audio", usb_says());
    tile(in, 236, top, 98, high, open_page, S_EQ, IC_GRAPHIC_EQ, true, text(T_EQ), eq_name());
}

static void turn_gain(int unused)
{
    (void)unused;
    replay_gain = !replay_gain;
    player_gain(replay_gain, preamp_db);
    save();
    dirty = true;
}

static void pick_preamp(int db)
{
    preamp_db = db;
    player_gain(replay_gain, preamp_db);
    save();
    dirty = true;
}

static void show_preamp(void)
{
    char s[16];
    for (int db = -12; db <= 12; db += 3) {
        snprintf(s, sizeof(s), "%+d dB", db);
        option(db ? IC_VOLUME_UP : IC_REMOVE, s, "", preamp_db == db, pick_preamp, db);
    }
    show_options(text(T_PREAMP), NULL);
}

static void show_sound(void)
{
    option(IC_COMPARE_ARROWS, "Crossfeed", cross_name(cross), false, open_page, S_CROSS);
    option(IC_AUTO_AWESOME, text(T_REPLAYGAIN), text(replay_gain ? T_RG_TAGS : T_OFF), replay_gain, turn_gain, 0);
    char level[20];
    snprintf(level, sizeof(level), "%+d dB", preamp_db);
    option(IC_VOLUME_UP, text(T_PREAMP), preamp_db ? level : text(T_OFF), false, open_page, S_PREAMP);
    option(IC_HEARING, text(T_EARS), "", false, open_page, S_EARS);
    option(IC_ALL_INCLUSIVE, text(T_CARRY_ON), text(carries ? T_ON : T_OFF), false, turn_carry, 0);
    show_options(text(T_SOUND), NULL);
}

static void show_font(void)
{
    const char *path = draw_custom_font();
    if (path[0]) {
        char s[300];
        snprintf(s, sizeof(s), "%s", path);
        option(IC_FILE_DOWNLOAD, text(T_CUSTOM_FONT), s, true, nothing, 0);
    } else {
        option(IC_FILE_DOWNLOAD, text(T_BUILTIN), text(T_RED_HAT), false, nothing, 0);
        option_sub(text(T_FONT_HINT));
    }
    show_options(text(T_FONT), text(T_FONT_HINT));
}

static void make_backup(int unused)
{
    (void)unused;
    char to[1100];
    snprintf(to, sizeof(to), "%s/rimakata-cadangan.rkb", opt.music);
    toast(text(backup_make(opt.data, to) ? T_BACKUP_DONE : T_REPORT_FAILED));
}

static void restore_backup(int unused)
{
    (void)unused;
    char from[1100], s[160];
    int count = 0;
    snprintf(from, sizeof(from), "%s/rimakata-cadangan.rkb", opt.music);
    bool okay = backup_restore(opt.data, from, &count);
    snprintf(s, sizeof(s), text(T_RESTORE_DONE), count);
    toast(okay ? s : text(T_REPORT_FAILED));
}

static void import_lists(int unused)
{
    (void)unused;
    char s[80];
    int made = lists_import(lib);
    if (made > 0) {
        lists_refresh(lib);
        forget_groups();
    }
    snprintf(s, sizeof(s), text(T_IMPORTED), made > 0 ? made : 0);
    toast(made > 0 ? s : text(T_REPORT_FAILED));
    dirty = true;
}

/* The Disc itself, and what helps with it. */
static void show_device(void)
{
    if (battery.percent >= 0) {
        char power[8];
        snprintf(power, sizeof(power), "%d%%", battery.percent);
        option(IC_BATTERY_STD, text(T_BATTERY), power, false, open_page, S_BATTERY);
    }
    storage_space card = storage_get(STORAGE_CARD);
    char left[40] = "", size[20];
    if (card.total) {
        text_bytes(size, sizeof(size), card.left);
        snprintf(left, sizeof(left), text(T_LEFT_IS), size);
    }
    option(IC_SD_CARD, text(T_STORAGE), left, false, open_page, S_STORAGE);
    option(IC_TUNE, text(T_FROM_DISC), "", false, open_page, S_DISC);
    option(IC_MEMORY, text(T_CHECK), "", false, open_page, S_CHECK);
    option(IC_LIGHTBULB, text(T_GUIDE), "", false, open_guide, 0);
    option(IC_FILE_DOWNLOAD, text(T_IMPORT), "", false, import_lists, 0);
    option(IC_MEMORY, text(T_BACKUP), "", false, make_backup, 0);
    option(IC_HISTORY, text(T_RESTORE), "", false, restore_backup, 0);
    show_options(text(T_DEVICE), NULL);
}

static void use_lang(int i)
{
    chosen_lang = i;
    text_set(i >= 0 ? (language)i : system_lang >= 0 ? (language)system_lang : LANG_EN);
    save();
    go_back(0);
}

static void show_language(void)
{
    option(IC_LANGUAGE, text(T_FOLLOW), "", chosen_lang < 0, use_lang, -1);
    for (int i = 0; i < LANG_COUNT; ++i)
        option(IC_LANGUAGE, lang_names[i], "", chosen_lang == i, use_lang, i);
    show_options(text(T_LANGUAGE), NULL);
}

static void use_ears(int which)
{
    ears ^= which;
    if (volumes[2] > EAR_LINE) /* it plays like that already; the next DAC is asked about */
        ear.sure = true;
    ear.told = ear.heard;
    save();
    dirty = true;
}

static void show_ears(void)
{
    char s[60];
    snprintf(s, sizeof(s), text(T_EARS_TIME), (int)(ear.heard / 60000));
    option(IC_VOLUME_UP, text(T_EARS_USB), text(ears & EARS_USB ? T_ON : T_OFF), ears & EARS_USB, use_ears, EARS_USB);
    option(IC_HEARING, text(T_EARS_REST), text(ears & EARS_REST ? T_ON : T_OFF), ears & EARS_REST, use_ears, EARS_REST);
    show_options(text(T_EARS), s);
}

/* ---- the page of the sleep timer ---- */

static void pick_nap(int minutes)
{
    char s[80];
    nap_off();
    if (nap.quiet) /* awake after all */
        loud_again();
    if (minutes > 0)
        nap.until = now_ms() + (nap.length = (uint64_t)minutes * 60000);
    nap.at_end = minutes < 0;
    go_back(0);
    snprintf(s, sizeof(s), text(T_NAP_SET), minutes);
    toast(minutes > 0 ? s : text(minutes < 0 ? T_NAP_AFTER : T_NAP_OFF));
}

static void show_nap(void)
{
    static const int minutes[] = {15, 30, 45, 60, 90};
    char s[60];
    option(IC_REMOVE, text(T_OFF), "", !nap.until && !nap.at_end, pick_nap, 0);
    option(IC_MUSIC_NOTE, text(T_NAP_END), "", nap.at_end, pick_nap, -1);
    for (int i = 0; i < (int)ARRAY_LEN(minutes); ++i) {
        snprintf(s, sizeof(s), text(T_NAP_MINUTES), minutes[i]);
        option(IC_BEDTIME, s, "", false, pick_nap, minutes[i]);
    }
    show_options(text(T_NAP), nap.until && nap_text(s, sizeof(s)) ? s : opt.can_switch_off ? text(T_NAP_THEN) : NULL);
}

/* ---- the panel: what is changed on the way, pulled down over any page from the top rim ---- */

enum { LIGHT_X = 56, LIGHT_Y = 58, LIGHT_WIDE = 248, LIGHT_HIGH = 44, LIGHT_ROOM = LIGHT_WIDE - LIGHT_HIGH, LIGHT_LEAST = 5, NUMBER_X = 176, NUMBER_WIDE = 56 };
static struct {
    bool held, changed;
    int from; /* how much it was when the finger came down */
} slider;

/* By day in percent, at night one of night_lights. */
static int light_now(void)
{
    return view.night ? light_step() : own_light ? own_light : power_of_disc();
}

/* The number is there twice, dark on the bright part and bright on the rest, and of each only that is seen which lies on its own. */
static void light_show(void)
{
    char s[8];
    int now = light_now(), wide = LIGHT_HIGH + (view.night ? now * LIGHT_ROOM / (NIGHT_LIGHTS - 1) : (now - LIGHT_LEAST) * LIGHT_ROOM / (100 - LIGHT_LEAST));
    wide = wide < LIGHT_HIGH ? LIGHT_HIGH : wide;
    snprintf(s, sizeof(s), "%d%%", view.night ? night_light : now);
    lv_obj_set_width(view.lit, (lv_coord_t)wide);
    lv_obj_set_x(view.unlit, (lv_coord_t)wide);
    lv_obj_set_width(view.unlit, (lv_coord_t)(LIGHT_WIDE - wide));
    lv_obj_set_x(view.number[1], (lv_coord_t)(NUMBER_X - wide));
    set_words(view.number[0], s);
    set_words(view.number[1], s);
}

static void light_set(int to)
{
    int least = view.night ? 0 : LIGHT_LEAST, most = view.night ? NIGHT_LIGHTS - 1 : 100;
    to = to < least ? least : to > most ? most : to;
    if (to == light_now())
        return;
    if (view.night) {
        night_light = night_lights[to];
        watch_night();
    } else {
        own_light = to == power_of_disc() ? 0 : to; /* as there, and as it will be there */
        power_own(own_light);
    }
    slider.changed = true;
    light_show();
}

static void light_keep(void)
{
    if (slider.changed)
        save();
    slider.changed = slider.held = false;
}

/* It follows the way the finger went, as the volume does. Up or down is a stroke for the panel, and that is seen first. */
static void light_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        slider.held = !from_left_rim(); /* from there it leads back, as everywhere */
        slider.from = light_now();
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
        light_keep();
    if (code != LV_EVENT_PRESSING || !slider.held || travel < 8)
        return;
    int by = hand.x - hand.from_x;
    if (!hand.on_volume) {
        slider.held = hand.on_volume = abs(by) > abs(hand.y - hand.from_y);
        if (!slider.held)
            return;
    }
    if (view.night == is_night()) /* the other one is there as soon as the finger has gone */
        light_set(slider.from + (int)lround((double)by * (view.night ? NIGHT_LIGHTS - 1 : 100 - LIGHT_LEAST) / LIGHT_ROOM));
}

/* It leads on in the place of the panel: from there one comes back to the page it was pulled over. */
static void open_from_panel(int s)
{
    go_back(0);
    if (screen != (screen_id)s)
        go((screen_id)s);
}

static void show_quick(void)
{
    char s[60];
    struct tm now;
    if (clock_local(&now)) {
        view.clock = words(page, 84, 28, 62, 1, F16, colors.ink, "");
        lv_obj_set_style_text_align(view.clock, LV_TEXT_ALIGN_RIGHT, 0);
        show_clock(0);
    }
    if (battery.percent >= 0) {
        snprintf(s, sizeof(s), "%d%%", battery.percent);
        battery_sign(212, 28, NULL);
        status_words(241, 28, s);
    }
    view.night = is_night();
    lv_obj_t *o = filled(page, LIGHT_X, LIGHT_Y, LIGHT_WIDE, LIGHT_HIGH, LIGHT_HIGH / 2, SURFACE);
    view.unlit = box(o, 0, 0, 0, LIGHT_HIGH);
    view.lit = filled(o, 0, 0, LIGHT_HIGH, LIGHT_HIGH, LIGHT_HIGH / 2, colors.accent);
    lv_obj_align(icon(view.lit, view.night ? IC_DARK_MODE : IC_BRIGHTNESS_6, I26, 0x000000), LV_ALIGN_LEFT_MID, 9, 0);
    for (int i = 0; i < 2; ++i) {
        view.number[i] = words(i ? view.unlit : view.lit, NUMBER_X, (LIGHT_HIGH - tall(F18B)) / 2, NUMBER_WIDE, 1, F18B, i ? colors.ink : 0x000000, "");
        lv_obj_set_style_text_align(view.number[i], LV_TEXT_ALIGN_RIGHT, 0);
    }
    light_show();
    o = box(page, LIGHT_X, LIGHT_Y - 6, LIGHT_WIDE, LIGHT_HIGH + 12); /* a finger is wider than it */
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(o, light_event, LV_EVENT_ALL, NULL);
    bool naps = nap_text(s, sizeof(s));
    enum { TOP = 112, HIGH = 88, BELOW = TOP + HIGH + 7 };
    tile(page, 26, TOP, 98, HIGH, open_from_panel, S_BLUETOOTH, IC_BLUETOOTH, bt.state != BT_OFF, text(T_BLUETOOTH), bt_says());
    tile(page, 131, TOP, 98, HIGH, open_from_panel, S_USB, IC_USB, port_feeds(), "USB Audio", usb_says());
    tile(page, 236, TOP, 98, HIGH, open_from_panel, S_EQ, IC_GRAPHIC_EQ, disc.equalizing, text(T_EQ), eq_name());
    tile(page, 51, BELOW, 126, HIGH, open_from_panel, S_NAP, IC_TIMER, naps, text(T_NAP), naps ? s : text(T_OFF));
    tile(page, 183, BELOW, 126, HIGH, open_from_panel, S_NIGHT, IC_DARK_MODE, night != NIGHT_OFF, text(T_NIGHT), night == NIGHT_HOURS ? night_span() : text(night == NIGHT_ALWAYS ? T_NIGHT_ALWAYS : T_OFF));
    icon_button(page, 156, 301, 48, IC_SETTINGS, I26, colors.ink, open_from_panel, S_SETTINGS);
    filled(page, 160, 353, 40, 4, 2, raised_color); /* here it is pushed back up */
}

/* So near to the rim a finger often lands beside the sign, where a row would play another song. In a list it belongs to the part that
 * scrolls, so the list can be pulled down from here too. */
static void back_sign(lv_obj_t *in, screen_id of)
{
    lv_obj_t *all = button(in, 112, 0, 136, of == S_BACK ? 48 : 58, tap_back, 0); /* there two of the grounds begin below it */
    lv_obj_add_flag(all, LV_OBJ_FLAG_FLOATING);
    lv_obj_t *o = box(all, 45, 2, 46, 46);
    lv_obj_set_style_radius(o, 23, 0);
    icon(o, IC_CHEVRON_LEFT, I34, 0xFFFFFF);
    if (of != S_ABOUT && of != S_STORAGE) /* rows pass under it */
        lv_obj_set_style_bg_opa(solid(o, 0x000000), of == S_TRACKS || of == S_FACE ? LV_OPA_60 : LV_OPA_COVER, 0);
}

/* On its way down and up a copy of it lies over the page, as it will look and as it did. */
#define PANEL_MS 160
static struct {
    lv_obj_t *obj;
    int y, lowest;
    bool there;  /* it has stopped */
    bool covers; /* until its page is there */
    bool leaves; /* up, as soon as the page beneath is there */
} panel;

static void panel_gone(void)
{
    if (panel.obj)
        lv_obj_del(panel.obj); /* and with it what moves it */
    memset(&panel, 0, sizeof(panel));
}

static bool panel_moves(void)
{
    return panel.obj && hand.pull != PULL_ON;
}

static void panel_at(void *obj, int32_t y)
{
    panel.y = y;
    lv_obj_set_y(obj, (lv_coord_t)y);
}

static void panel_make(int y)
{
    panel_gone();
    panel.obj = solid(box(lv_layer_top(), 0, y, 360, 360), 0x000000);
    panel.y = y;
    lv_obj_t *beneath = page;
    struct parts of_page = view;
    palette its = colors;
    bool larger = draw_is_larger();
    memset(&view, 0, sizeof(view));
    page = panel.obj;
    colors = plain_colors;
    draw_larger(false);
    show_quick();
    back_sign(page, S_QUICK);
    filled(page, 0, 358, 360, 2, 0, raised_color); /* or nobody would see on a black page how far it has come */
    page = beneath;
    view = of_page;
    colors = its;
    draw_larger(larger);
}

static void panel_ready(lv_anim_t *a)
{
    (void)a;
    panel.there = true;
}

static void panel_goes(int to)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, panel.obj);
    lv_anim_set_exec_cb(&a, panel_at);
    lv_anim_set_values(&a, panel.y, to);
    lv_anim_set_time(&a, PANEL_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&a, panel_ready);
    lv_anim_start(&a);
}

/* Not where it would be in the way: of the lock, the letters, a card for a photo, a question, and a new version that is coming. */
static bool panel_allowed(void)
{
    return !locked && !on_photo && screen != S_KEYS && screen != S_GUIDE && screen != S_LOUD && screen != S_QUICK && !update_busy();
}

/* What can be pulled down itself stays where it is while the stroke may still become one for the panel. */
static bool beneath_rests;

static void rest_beneath(bool on)
{
    lv_obj_t *const parts[] = {roll_part(), sheet.box};
    for (size_t i = 0; i < ARRAY_LEN(parts); ++i)
        if (parts[i] && on != beneath_rests)
            (on ? lv_obj_clear_flag : lv_obj_add_flag)(parts[i], LV_OBJ_FLAG_SCROLLABLE);
    beneath_rests = on;
}

/* Did it come down at the top rim? That is round, so it lies further in at the sides. */
static void panel_press(void)
{
    enum { RIM = 40, SIDE = 88 };
    int side = abs(hand.from_x - 180);
    hand.pull = !hand.swallowed && side <= SIDE && hand.from_y < 180 - sqrt(180 * 180 - side * side) + RIM && panel_allowed() ? PULL_MAYBE : PULL_NOT;
    if (hand.pull)
        rest_beneath(true);
}

static void panel_follow(void)
{
    int dx = abs(hand.x - hand.from_x), dy = hand.y - hand.from_y;
    if (hand.pull == PULL_MAYBE && (dx > TAP_TRAVEL || abs(dy) > TAP_TRAVEL)) {
        hand.pull = dy > dx && !hand.on_volume && !page_old() && panel_allowed() ? PULL_ON : PULL_NOT;
        if (hand.pull == PULL_ON) {
            guard_soon("the panel, pulled from %d,%d", hand.from_x, hand.from_y);
            lv_indev_t *finger = lv_indev_get_act();
            lv_obj_t *pressed = finger ? finger->proc.types.pointer.act_obj : NULL;
            if (pressed)
                lv_event_send(pressed, LV_EVENT_PRESS_LOST, finger);
            lv_indev_reset(NULL, NULL);
            panel_make(hand.y - 359);
        } else
            rest_beneath(false);
    }
    if (hand.pull != PULL_ON)
        return;
    panel.lowest = hand.y > panel.lowest ? hand.y : panel.lowest;
    panel_at(panel.obj, hand.y - 359);
}

/* Far enough, or quickly: it goes on by itself. Who pushes it back up has thought better of it. */
static void panel_release(void)
{
    rest_beneath(false);
    bool quick = hand.last - hand.since < 300 && hand.dy >= 50;
    if (hand.pull == PULL_ON)
        panel_goes((hand.dy >= 90 || quick) && hand.y > panel.lowest - 30 ? 0 : -360);
    hand.pull = PULL_NOT;
}

static void panel_push(void)
{
    panel_make(0);
    panel.leaves = true;
    go_back(0);
}

/* It goes dark, or the app ends. */
static void panel_drop(void)
{
    rest_beneath(false);
    hand.pull = PULL_NOT;
    panel_gone();
    light_keep();
}

/* It has arrived: its page comes. */
static void panel_step(void)
{
    if (!panel.there)
        return;
    panel.there = false;
    if (panel.y < 0 || !panel_allowed())
        panel_gone();
    else {
        panel.covers = true;
        go(S_QUICK);
    }
}

/* The page beneath is as it should be. */
static void panel_built(void)
{
    if (panel.covers)
        panel_gone();
    if (panel.leaves) {
        panel.leaves = false;
        panel_goes(-360);
    }
}

/* ---- colour ---- */

/* In the order of the rainbow, as they stand around the rim. All of them carry black writing. */
static void use_color(int i)
{
    color_choice = i;
    theme_apply(i);
    save();
    dirty = true;
}

static void describe_theme(int i, roll_row *r)
{
    const theme_preset *t = theme_get(i);
    snprintf(r->title, sizeof(r->title), "%s", t->name);
    snprintf(r->sub, sizeof(r->sub), "#%06X", (unsigned)(t->colors.accent & 0xFFFFFF));
    r->symbol = IC_PALETTE;
    r->on = i == color_choice;
    r->more = i == theme_count() - 1;
}

static void tap_theme(int i)
{
    if (i == theme_count() - 1)
        open_page(S_CUSTOM_COLOR);
    else
        use_color(i);
}

static void show_color(void)
{
    list_page(theme_count(), describe_theme, tap_theme, NULL, T_COLOR);
}

/* ---- custom colours ---- */

static int custom_which;

static void pick_swatch(int color)
{
    uint32_t c = (uint32_t)color & 0xFFFFFF;
    switch (custom_which) {
    case 0: custom_palette.ground = c; break;
    case 1: custom_palette.ink = c; break;
    case 2: custom_palette.accent = c; break;
    case 3: custom_palette.dim = c; break;
    }
    custom_set = true;
    theme_apply_custom();
    color_choice = theme_count() - 1;
    save();
    go_back(0);
    dirty = true;
}

static void pick_custom_part(int which)
{
    custom_which = which;
    dirty = true;
}

static const uint32_t swatches[] = {
    0x000000, 0x1E1E2E, 0x282828, 0x2E3440, 0x1A1B26, 0x191724, 0x002B36, 0x24273A,
    0xFFFFFF, 0xCDD6F4, 0xEBDBB2, 0xECEFF4, 0xC0CAF5, 0xE0DEF4, 0x93A1A1, 0xCAD3F5,
    0xFF86A5, 0xFF9466, 0xFFCB52, 0xC4F04A, 0x57E0B0, 0x66C4FF, 0xB09CFF, 0xE6E6EC,
    0xCBA6F7, 0xF5A3C7, 0x87D4BE, 0xB8A0E8, 0xF5B894, 0x94D2E8, 0xBD93F9, 0xA7C080,
    0x8839EF, 0xD20F39, 0x40A02B, 0x04A5E5, 0xEA76CB, 0xFE640B, 0x179299, 0xDF8E1D,
};

static void show_custom_color(void)
{
    static const int labels[] = {T_CUSTOM_GROUND, T_CUSTOM_INK, T_CUSTOM_ACCENT, T_CUSTOM_DIM};
    for (int i = 0; i < 4; ++i)
        option(IC_PALETTE, text(labels[i]), "", custom_which == i, pick_custom_part, i);
    for (size_t i = 0; i < ARRAY_LEN(swatches); ++i) {
        char hex[12];
        snprintf(hex, sizeof(hex), "#%06X", (unsigned)(swatches[i] & 0xFFFFFF));
        option(IC_PALETTE, hex, "", false, pick_swatch, (int)swatches[i]);
    }
    show_options(text(T_CUSTOM_COLOR), NULL);
}

/* ---- behind the lyrics ---- */

static uint32_t back_tone(int theme)
{
    return theme_get(theme)->colors.wash;
}

/* What the words are mixed with. For the picture that is its average. */
static uint32_t back_color(int choice, const cover *c)
{
    const cover_scene *s = choice == BACK_PICTURE ? scene_of(c, 0) : NULL;
    if (s)
        return s->mean;
    if (choice == BACK_PHOTO)
        return 0x000000;
    return choice == BACK_BLACK ? 0x000000 : choice >= BACK_COLOR && choice < BACK_PHOTO ? back_tone(choice - BACK_COLOR) : c ? c->colors.wash : plain_colors.wash;
}

static void use_back(int i)
{
    lyrics_back = i;
    save();
    dirty = true;
}

/* A ring to choose from, and in its middle how the words will look. */
static void show_back(void)
{
    enum { DOT = 50, RADIUS = 127, MIDDLE = 184, W = 148, H = 112 };
    const cover *c = current >= 0 ? big_cover(current) : NULL;
    for (int i = 0; i < BACK_COUNT; ++i) {
        double turn = (30 + 300.0 * i / (BACK_COUNT - 1)) * 3.14159265 / 180;
        int x = 180 + (int)lround(RADIUS * sin(turn)), y = MIDDLE - (int)lround(RADIUS * cos(turn));
        lv_obj_t *o = solid(button(page, x - DOT / 2, y - DOT / 2, DOT, DOT, use_back, i), back_color(i, c));
        lv_obj_set_style_radius(o, DOT / 2, 0);
        lv_obj_set_style_border_width(o, i == lyrics_back ? 3 : 1, 0);
        lv_obj_set_style_border_color(o, rgb(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(o, i == lyrics_back ? LV_OPA_COVER : 60, 0);
        if (i <= BACK_PICTURE)
            lv_obj_center(icon(o, i == BACK_ALBUM ? IC_ALBUM : IC_WALLPAPER, I26, 0xFFFFFF));
        else if (i == lyrics_back)
            lv_obj_center(icon(o, IC_CHECK, I26, 0xFFFFFF));
    }
    uint32_t back = back_color(lyrics_back, c);
    lv_obj_t *o = filled(page, 180 - W / 2, MIDDLE - H / 2, W, H, 24, back);
    const cover_scene *s = lyrics_back == BACK_PICTURE ? scene_of(c, 0) : NULL;
    if (s) {
        lv_obj_set_style_clip_corner(o, true, 0);
        picture_create(&back_picture, o, -(180 - W / 2), -(MIDDLE - H / 2));
        picture_set(&back_picture, s->back, COVER_FULL, false);
    }
    words(o, 6, 18, W - 12, 1, F16, lv_color_to32(lv_color_mix(rgb(0xFFFFFF), rgb(back), 130)) & 0xFFFFFF, text(T_LYRICS_BACK));
    words(o, 6, 43, W - 12, 1, F21X, 0xFFFFFF, back_name(lyrics_back));
    words(o, 6, 74, W - 12, 1, F16, lv_color_to32(lv_color_mix(rgb(0xFFFFFF), rgb(back), 130)) & 0xFFFFFF, "• • •");
}

/* ---- size of the lyrics ---- */

static void use_size(int i)
{
    lyrics_size = i;
    reading.y = -1; /* the line that was read is at another height now */
    save();
    dirty = true;
}

/* Three to choose from, and below them how words look in the chosen one. */
static void show_size(void)
{
    enum { DOT = 84, STEP = 100, TOP = 88, LOOK = 262 };
    font_id f = lyrics_sizes[lyrics_size].sung;
    words(page, 70, 50, 220, 1, F22X, colors.ink, text(T_LYRICS_SIZE));
    for (int i = 0; i < LYRICS_SIZES; ++i) {
        bool on = i == lyrics_size;
        lv_obj_t *o = solid(button(page, 180 - DOT / 2 + (i - 1) * STEP, TOP, DOT, DOT, use_size, i), on ? colors.accent : SURFACE);
        lv_obj_center(words(o, 0, 0, DOT, 1, lyrics_sizes[i].sung, on ? 0x000000 : colors.ink, "Aa"));
    }
    words(page, 90, TOP + DOT + 8, 180, 1, F16, colors.dim, text(T_SIZES + lyrics_size));
    lv_obj_align(words(page, 0, 0, 280, 2, f, 0xFFFFFF, text(T_LYRICS_LOOK)), LV_ALIGN_CENTER, 0, LOOK - 180);
}

/* ---- size of the letters in the menus ---- */

static void use_letters(int large)
{
    menu_large = large;
    save();
    dirty = true;
}

/* Two to choose from, and below them a row as it will look. */
static void show_letters(void)
{
    enum { DOT = 84, STEP = 108, TOP = 92, LOOK = 214, PAGE_X = 42, WIDTH = 206 };
    words(page, 60, 50, 240, 1, F22X, colors.ink, text(T_MENU_SIZE));
    for (int i = 0; i < 2; ++i) {
        bool on = i == menu_large;
        lv_obj_t *o = solid(button(page, 180 - DOT / 2 + (2 * i - 1) * STEP / 2, TOP, DOT, DOT, use_letters, i), on ? colors.accent : SURFACE);
        draw_larger(i);
        lv_obj_center(words(o, 0, 0, DOT, 1, F22X, on ? 0x000000 : colors.ink, "Aa"));
        draw_larger(menu_large);
    }
    lv_obj_t *o = filled(page, PAGE_X, LOOK, 360 - 2 * PAGE_X, tall(F18B) + tall(F16) + 17, 14, SURFACE);
    lv_obj_align(icon(o, IC_FORMAT_SIZE, I34, colors.accent), LV_ALIGN_LEFT_MID, 13, 0);
    lv_obj_set_style_text_align(words(o, 62, 8, WIDTH, 1, F18B, colors.ink, text(T_SIZES + menu_large)), LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(words(o, 62, 9 + tall(F18B), WIDTH, 1, F16, colors.dim, text(T_MENU_LOOK)), LV_TEXT_ALIGN_LEFT, 0);
}

/* ---- equalizer ---- */

/* The Disc's own curve where it can be read, else one of Rimakata's that is like it. */
static bool eq_find(int preset, eq_curve *out)
{
    if (preset > 0 && preset <= 20 && disc.curves[preset].count) {
        *out = disc.curves[preset];
        return true;
    }
    return eq_preset(preset, out);
}

static bool eq_alike(int preset)
{
    return preset > 0 && preset <= 10 && !disc.curves[preset].count;
}

static void use_eq(void)
{
    eq_curve c;
    int preset = eq_choice < 0 ? disc.preset : eq_choice;
    disc.equalizing = eq_find(preset, &c);
    eq_set(disc.equalizing ? &c : NULL);
}

static const char *eq_name(void)
{
    return eq_choice < 0 ? text(T_LIKE_DISC) : eq_choice ? stock_eq_names[eq_choice] : text(T_OFF);
}

static void pick_eq(int preset)
{
    here.scroll = roll_scroll();
    eq_choice = preset;
    use_eq();
    keep_sound();
    guard_soon("equalizer %d", preset);
    save();
    dirty = true;
}

/* Only for Rimakata: what is set on the Disc stays as it is. */
static void show_eq(void)
{
    option(IC_GRAPHIC_EQ, text(T_LIKE_DISC), !disc.preset ? text(T_OFF) : disc.preset > 10 && !disc.curves[disc.preset].count ? text(T_UNKNOWN_CURVE) : stock_eq_names[disc.preset], eq_choice < 0, pick_eq, -1);
    option(IC_REMOVE, text(T_OFF), "", eq_choice == 0, pick_eq, 0);
    bool alike = false;
    for (int i = 1; i <= 20; ++i) {
        if (i > 10 && !disc.curves[i].count) /* never made */
            continue;
        alike |= eq_alike(i);
        option(IC_GRAPHIC_EQ, stock_eq_names[i], eq_alike(i) ? text(T_ALIKE) : "", eq_choice == i, pick_eq, i);
    }
    show_sounds(text(T_EQ), alike ? text(T_ALIKE_NOTE) : NULL);
}

static const char *cross_name(int strength)
{
    return text(strength ? T_CROSS_LIGHT + strength - CROSS_LIGHT : T_OFF);
}

static void pick_cross(int strength)
{
    cross = strength;
    eq_cross(cross);
    keep_sound();
    guard_soon("crossfeed %d", cross);
    save();
    dirty = true;
}

static void show_cross(void)
{
    for (int i = 0; i < CROSS_COUNT; ++i)
        option(i ? IC_COMPARE_ARROWS : IC_REMOVE, cross_name(i), "", cross == i, pick_cross, i);
    show_sounds("Crossfeed", text(T_CROSS_NOTE));
}

/* What the Disc's own Settings say, so nobody has to set it twice. Only to look at: it is changed in one place. */
static void show_disc(void)
{
    static const char *const filters[] = {"Fast LL", "Slow LL", "Slow PC", "Fast PC", "NOS", "Wideband"};
    char s[60];
    int preset = disc.preset;
    if (preset && !disc.curves[preset].count)
        snprintf(s, sizeof(s), "%s: %s", stock_eq_names[preset], text(preset <= 10 ? T_ALIKE : T_UNKNOWN_CURVE));
    else
        snprintf(s, sizeof(s), "%s", preset ? stock_eq_names[preset] : text(T_OFF));
    option(IC_GRAPHIC_EQ, text(T_EQ), s, false, nothing, 0);
    snprintf(s, sizeof(s), "%c%d", disc.tuning.balance < 0 ? 'L' : 'R', abs(disc.tuning.balance));
    option(IC_TUNE, text(T_BALANCE), disc.tuning.balance ? s : text(T_CENTER), false, nothing, 0);
    if (disc.tuning.filter >= 0 && disc.tuning.filter < 6)
        option(IC_MEMORY, text(T_FILTER), filters[disc.tuning.filter], false, nothing, 0);
    snprintf(s, sizeof(s), "%d%%", loudest(way() == 1));
    option(IC_VOLUME_UP, text(T_MAX_VOLUME), s, false, nothing, 0);
    snprintf(s, sizeof(s), text(T_MINUTES), disc.off_after / 60);
    option(IC_TIMER, text(T_OFF_AFTER), disc.off_after ? s : text(T_OFF), false, nothing, 0);
    static const int kinds[] = {T_KEY_ONCE, T_KEY_TWICE, T_KEY_HOLD};
    for (int i = 0; i < 3; ++i)
        option(IC_ADD, text(kinds[i]), text(disc.keys[i] ? T_KEY_VOLUME : T_KEY_SONG), false, nothing, 0);
    snprintf(s, sizeof(s), "%d", wifi_from_disc());
    option(IC_WIFI, "Wi-Fi", s, false, nothing, 0);
    show_options(text(T_FROM_DISC), text(T_CHANGE_ON_DISC));
}

static bool report_asked; /* somebody waits for it on the page */

static void write_report(int unused)
{
    (void)unused;
    report_facts f = facts();
    report_begin(&f); /* or the one that is being made now is just as good */
    report_asked = true;
    set_words(view.shift, text(T_REPORT_SAVING));
}

/* Returns when it is to be looked at again. */
static int watch_report(int next)
{
    report_state now = report_poll();
    if (now == REPORT_BUSY)
        return next < 200 ? next : 200;
    if (report_asked) {
        report_asked = false;
        if (screen == S_CHECK && view.shift)
            set_words(view.shift, text(now == REPORT_SAVED ? T_REPORT_SAVED : T_REPORT_FAILED));
    }
    return next;
}

static void show_check(void)
{
    char s[300];
    report_facts f = facts();
    report_text(s, sizeof(s), &f);
    view.shift = words(page, 60, 66, 240, 2, F18, colors.dim, text(T_PRESS_KEYS));
    view.text = words(page, 40, 116, 280, 0, F18B, colors.ink, s);
    text_button(page, 80, 264, 200, 50, colors.accent, 0x000000, text(T_SAVE_REPORT), write_report, 0);
}

/* ---- putting a page together ---- */

static void clear_page(void)
{
    roll_close();
    sheet_hold(built == S_LYRICS && screen == S_LYRICS && !locked);
    sheet_close();
    lv_obj_clean(page);
    free(photo);
    photo = NULL;
    memset(&view, 0, sizeof(view));
    back_picture = mini_picture = disc_picture = (picture){0};
    lv_img_cache_invalidate_src(NULL);
    forget_shown();
    free(held);
    held = NULL;
    waits_for = 0;
    option_count = 0;
}

static void list_page(int count, void (*describe)(int, roll_row *), action tap, const char *(*name)(int), int title)
{
    roll_spec spec = {.count = count, .head = list_top(0), .describe = describe, .tap = tap, .name = name};
    page_title(roll_create(page, &spec, here.scroll), text(title), NULL);
}

static void show_lists(void)
{
    for (int i = 0; i < AUTO_LISTS; ++i)
        free(collect(&(source){.kind = auto_lists[i].kind}, &auto_count[i]));
    month_count = months_list(month_rows, (int)ARRAY_LEN(month_rows));
    list_page(FIRST_LIST + lists_count(), describe_list, tap_list, NULL, T_PLAYLISTS);
}

static void show_months(void)
{
    month_count = months_list(month_rows, (int)ARRAY_LEN(month_rows));
    if (month_count)
        list_page(month_count, describe_month, open_month, NULL, T_MONTHS);
    else
        message(M_NO_OFTEN, NULL, NULL, 0, NULL, 0, 56, 226);
}

/* Pages that are full, or for looking at rather than for choosing from: their letters stay as they are. */
static bool own_letters(screen_id s)
{
    static const screen_id these[] = {S_PLAYER, S_LYRICS, S_ZEN, S_SHARE, S_MONTH, S_ABOUT, S_KEYS, S_STORAGE, S_GUIDE, S_COLOR, S_BACK, S_CHECK, S_HOURS, S_LIGHT, S_QUICK, S_FACE};
    for (size_t i = 0; i < ARRAY_LEN(these); ++i)
        if (s == these[i])
            return true;
    return false;
}

static void build(void)
{
    keep_scroll();
    dirty = false;
    splash_end();
    clear_page();
    if (!(here.from.kind == FROM_SEARCH && (screen == S_KEYS || screen == S_TRACKS)))
        search_forget();

    if (!led.at)
        led.at = now_ms();
    nap_text(view.minutes, sizeof(view.minutes)); /* also where the page has no sign for it, or refresh would find it old again and again */

    bool music = lib && lib->track_count > 0, setup = screen >= S_SETTINGS;
    draw_larger(false);
    if (locked) {
        built_depth = -1;
        led.back = false;
        show_lock();
        return;
    }
    if (current < 0 && (screen == S_PLAYER || screen == S_LYRICS || screen == S_ZEN || screen == S_QUEUE || screen == S_FILES || screen == S_BAD_LRC))
        depth = 0;
    draw_larger(menu_large && !own_letters(screen));
    page_new |= page_old();
    built_depth = depth;
    built = screen;
    rows_old = false;
    bool sings = screen == S_PLAYER || screen == S_LYRICS || screen == S_ZEN;
    if (sings) {
        const cover *c = big_cover(current);
        colors = c ? c->colors : plain_colors;
        if (screen == S_LYRICS)
            colors.wash = back_color(lyrics_back, c);
    } else
        colors = plain_colors;
    lv_obj_set_style_bg_color(page, rgb(screen == S_LYRICS ? colors.wash : sings ? colors.ground : screen == S_ABOUT ? LOGO_GROUND : 0x000000), 0);
    lv_obj_invalidate(page);

    if (!music && !setup) {
        if (scanning) {
            char s[80];
            snprintf(s, sizeof(s), text(M_READING + 1), (int)scan_found);
            message(M_READING, s, NULL, 0, NULL, 0, 60, 240);
        } else
            message(M_EMPTY, NULL, leave_app, 0, NULL, 0, 60, 240);
        return;
    }
    if (trouble && sings) {
        char time[20], s[160];
        clock_text(time, sizeof(time), stopped_at);
        snprintf(s, sizeof(s), text(M_CARD + 1), time);
        if (trouble == BAD_SONG)
            message(M_BAD_SONG, NULL, next_song, 0, NULL, 0, 60, 240);
        else if (trouble == NO_CARD)
            message(M_CARD, s, NULL, 0, NULL, 0, 60, 240);
        else /* the way out depends on the mode the Disc is in */
            message(M_SOUND, disc.mode > 0 && !port_feeds() ? text(T_PURE_MODE) : NULL, retry_sound, 0, NULL, 0, 60, 240);
        view.text = NULL;
        icon_button(page, 150, 4, 60, IC_EXPAND_MORE, I34, 0xFFFFFF, go_back, 0);
        return;
    }
    switch (screen) {
    case S_HOME: show_home(); break;
    case S_ALBUMS: show_albums(); break;
    case S_ORDER: show_order(); break;
    case S_NIGHT: show_night(); break;
    case S_HOURS: show_hours(); break;
    case S_LIGHT: show_light(); break;
    case S_LETTERS: show_letters(); break;
    case S_SOUND: show_sound(); break;
    case S_LOOKS: show_looks(); break;
    case S_DEVICE: show_device(); break;
    case S_ARTISTS: list_page(groups_of(BY_ARTIST)->count, describe_artist, tap_artist, artist_name, T_ARTISTS); break;
    case S_GENRES: list_page(groups_of(BY_GENRE)->count, describe_genre, tap_genre, NULL, T_GENRES); break;
    case S_LISTS: show_lists(); break;
    case S_ADD:
        writable_count = 0;
        for (int i = 0; i < lists_count() && writable_count < (int)ARRAY_LEN(writable); ++i)
            if (lists_ours(i) && !(adds_all && adds_from.kind == FROM_LIST && lists_find(adds_from.name) == i))
                writable[writable_count++] = i;
        list_page(writable_count + 1, describe_list, tap_list, NULL, T_ADD_LIST);
        break;
    case S_RECENT: show_recent(); break;
    case S_TRACKS: show_tracks(); break;
    case S_PLAYER: show_player(); break;
    case S_LYRICS: show_lyrics(); break;
    case S_QUEUE: show_queue(); break;
    case S_MENU: show_menu(); break;
    case S_INFO: show_info(); break;
    case S_SHARE: show_share(); break;
    case S_MONTHS: show_months(); break;
    case S_MONTH: show_month(); break;
    case S_FILES: show_files(); break;
    case S_BAD_LRC: message(M_BAD_LRC, NULL, go_back, 0, NULL, 0, 64, 240); break;
    case S_DELETE: {
        char s[1200];
        snprintf(s, sizeof(s), "%s\n%s", here.from.name, text(M_DELETE + 1));
        message(M_DELETE, s, delete_list, 0, go_back, 0, 60, 252);
        view.text = NULL;
        break;
    }
    case S_ACTIONS: show_actions(); break;
    case S_ARRANGE: show_arrange(); break;
    case S_FILL: show_fill(); break;
    case S_FETCH: show_fetch(); break;
    case S_GUIDE: show_guide(); break;
    case S_STORAGE: show_storage(); break;
    case S_SETTINGS: show_settings(); break;
    case S_BLUETOOTH: show_bluetooth(); break;
    case S_USB: show_usb(); break;
    case S_DISC: show_disc(); break;
    case S_EQ: show_eq(); break;
    case S_CROSS: show_cross(); break;
    case S_LANGUAGE: show_language(); break;
    case S_COLOR: show_color(); break;
    case S_CUSTOM_COLOR: show_custom_color(); break;
    case S_FONT: show_font(); break;
    case S_STARS: show_stars(); break;
    case S_PREAMP: show_preamp(); break;
    case S_ZEN: show_zen(); break;
    case S_NAP: show_nap(); break;
    case S_WIFI: show_wifi(); break;
    case S_KEYS: show_keys(); break;
    case S_CHECK: show_check(); break;
    case S_EARS: show_ears(); break;
    case S_PRIVACY: show_privacy(); break;
    case S_ABOUT: about_show(page, pick_wifi, open_news); break;
    case S_NEWS: show_news(); break;
    case S_SPARE: message(M_SPARE, NULL, allow_spare, 0, go_back, 0, 40, 280); break;
    case S_TRANSLATE: message(M_TRANSLATE, NULL, allow_translate, 0, go_back, 0, 40, 280); break;
    case S_SCREEN: show_screen(); break;
    case S_PICK: show_pick(); break;
    case S_BACK: show_back(); break;
    case S_SIZE: show_size(); break;
    case S_BATTERY: show_battery(); break;
    case S_QUICK: show_quick(); break;
    case S_FACE: show_faces(); break;
    case S_ZONE: show_zone(); break;
    case S_ZONES: show_zones(); break;
    case S_VOLUME: show_volume(); break;
    case S_LOUD: message(M_LOUD, NULL, ear_yes, 0, ear_no, 0, 56, 262); break;
    case S_CHARGE: message(M_CHARGE_ASK, NULL, charge_instead, 0, go_back, 0, 60, 252); break;
    }
    if (screen <= S_TRACKS)
        mini_player();
    if (depth && !sings && screen != S_KEYS && !on_photo && screen != S_GUIDE)
        back_sign(roll_open() ? roll_part() : page, screen);
}

/* ---- finger ---- */

/* Left and right change the song wherever its cover or words are shown; elsewhere they lead back and to the player.
 * From the left rim to the right leads back everywhere, as in the Disc's own player. */
static void swipe(int dx, int dy)
{
    if (locked) {
        if (dy <= -80 && -dy > abs(dx) * 2) {
            locked = nap.over = false;
            dirty = true;
            note_move();
            power_touch();
        }
        return;
    }
    /* A swipe up or down may well begin on the time line; it is far from it by then, so nothing was sought. */
    bool off_line = abs(dy) >= 90 && abs(dy) * 4 > abs(dx) * 5;
    if (hand.on_volume || (hand.seeking && !off_line && !flicked()) || roll_letters() || screen == S_KEYS)
        return;
    if (abs(dx) >= 50 && abs(dx) * 4 > abs(dy) * 5) {
        if (dx > 0 && from_left_rim() && !(screen == S_GUIDE && guide_at == GUIDE_BACK)) {
            go_back(0);
            return;
        }
        if (screen == S_GUIDE) { /* who tries what it shows gets on with it */
            guide_turn(dx < 0 || guide_at == GUIDE_SONG || from_left_rim() ? 1 : -1);
            return;
        }
        if (screen == S_FACE && (dx < 0 || lock_face)) {
            turn_face(dx < 0 ? 1 : -1);
            return;
        }
        if (screen == S_SHARE && (dx < 0 || share.card)) {
            share_turn(dx < 0 ? 1 : -1);
            return;
        }
        if (screen == S_MONTH && (dx < 0 || month_table)) {
            month_turn(dx < 0);
            return;
        }
        if (screen == S_ZEN) {
            if (abs(dy) >= 50 && abs(dy) * 4 > abs(dx) * 5) {
                if (dy > 0) { zen = false; go_back(0); }
                else go(S_LYRICS);
            } else if (abs(dx) >= 50)
                step_song(dx < 0 ? 1 : -1, false);
            else if (travel < REST_PIXELS) { zen = false; go_back(0); }
            return;
        }
        if (screen == S_PLAYER || screen == S_LYRICS)
            step_song(dx < 0 ? 1 : -1, false);
        else if (dx > 0)
            go_back(0);
        else if (current >= 0 && (screen < S_SETTINGS || screen == S_MONTHS))
            open_player(0);
    } else if (abs(dy) >= 50 && abs(dy) * 4 > abs(dx) * 5) {
        if (screen == S_SHARE)
            share_step(dy < 0 ? 1 : -1);
        else if (screen == S_GUIDE && (guide_at == GUIDE_PULL ? dy > 0 : dy < 0 && guide_at != GUIDE_BACK))
            guide_turn(1);
        else if (screen == S_QUICK && dy < 0)
            panel_push();
        else if (screen == S_PLAYER && dy < 0 && !trouble)
            go(S_LYRICS);
        else if (dy > 0 && (screen == S_PLAYER || (screen == S_LYRICS && (!lines || trouble)))) {
            guard_soon("down from %d,%d: back", hand.from_x, hand.from_y); /* was the panel meant? */
            go_back(0);
        }
    }
}

static void take_stroke(void)
{
    if (!hand.swiped)
        return;
    hand.swiped = false;
    if (!power_screen_off())
        swipe(hand.dx, hand.dy);
}

/* ---- keys ---- */

/* It goes dark: a finger that still lies on the glass was no tap, and looks for no place in the song any more. */
static void let_go(void)
{
    hand.swallowed = hand.down;
    scrub = -1;
    lv_indev_reset(NULL, NULL);
    panel_drop();
}

/* The driver tells the gestures apart itself: 251 and 252 pressed, 266 and 267 pressed twice, 263 and 262 held.
 * What each does is chosen in the Disc's Settings; plus means louder or the previous song, as there. */
void ui_key(unsigned int code, int value)
{
    static uint64_t last_skip;
    disc_hw_key key = disc_hw_key_from_code(code);
    report_key(code, value);
    if (value == 0 || (unsigned int)key > DISC_HW_KEY_VOLUME_UP)
        return;
    use();
    if (key != DISC_HW_KEY_POWER)
        power_touch();
    if (screen == S_CHECK && !locked && key != DISC_HW_KEY_POWER && !power_screen_off())
        return;
    if (key == DISC_HW_KEY_POWER) {
        if (value != 1 || code == 264) /* 264 is held: the system's business */
            return;
        if (power_screen_off())
            light_up("the power key");
        else {
            let_go();
            power_dark();
        }
        return;
    }
    if (key == DISC_HW_KEY_PLAY) {
        if (value == 1 && code == 250)
            toggle(0);
        return;
    }
    if (key != DISC_HW_KEY_VOLUME_UP && key != DISC_HW_KEY_VOLUME_DOWN)
        return;
    bool plus = key == DISC_HW_KEY_VOLUME_UP;
    int kind = code >= 266 ? 1 : code >= 262 ? 2 : 0;
    if (disc.keys[kind]) {
        /* Two quick presses arrive as one of the second kind: neither may be lost. While a key is held they come by
         * themselves, and after a while two by two. */
        static uint64_t last_held;
        static int held;
        held = kind == 2 && now_ms() - last_held < 700 ? held + 1 : 0;
        last_held = now_ms();
        int by = kind == 1 || held >= 10 ? 2 : 1;
        set_volume(volumes[way()] + (plus ? by : -by));
    } else if (value == 1 && now_ms() - last_skip > 400) {
        last_skip = now_ms();
        step_song(plus ? -1 : 1, false);
    }
}

/* ---- the clockwork ---- */

static void open_lists(void)
{
    char folder[700], theirs[700], memory[700];
    snprintf(folder, sizeof(folder), "%s/playlist", opt.app);
    lists_init(folder, opt.music, store_path("dari-disc", theirs, sizeof(theirs)), store_path("dari-disc/sudah", memory, sizeof(memory)));
}

static void take_scan(void)
{
    pthread_join(scan_thread, NULL);
    scan_started = scanning = scan_ready = false;
    library *fresh = scan_result;
    scan_result = NULL;
    dirty = true;
    if (!fresh)
        return;
    /* An empty result while songs were known means the card is not there: keep what we have. */
    if (!fresh->track_count && lib && lib->track_count) {
        library_free(fresh);
        return;
    }
    char path[700];
    library_save(fresh, store_path("koleksi", path, sizeof(path)));
    keep_scroll();
    clear_page(); /* it still points into the old library */
    if (note_pill.undo)
        toast_hide();
    forget_groups();
    int *numbers = lib ? library_renumber(lib, fresh) : NULL;
    int kept = numbers ? queue_renumber(numbers, lib->track_count) : -1;
    rows_old |= !numbers || lib->track_count != fresh->track_count;
    for (int i = 0; !rows_old && i < lib->track_count; ++i)
        rows_old = numbers[i] != i;
    free(numbers);
    library_free(lib);
    lib = fresh;
    open_lists();
    lists_refresh(lib);
    if (current >= 0) {
        current = library_find(lib, song.path);
        if (current < 0) {
            player_pause(true);
            playing = false;
            trouble = FINE;
            song = (lyrics_song){0};
            queue_clear();
        } else if (kept != current && queue_set(&current, 1, 0))
            playing_from = (source){.kind = FROM_ALL};
    }
}

static void watch_lyrics(void)
{
    lrc *l = NULL;
    lyrics_state s = lyrics_get(&l);
    /* Read again, as when the headphones went: the page stays where it was read, and a translation goes on. */
    if (l && lrc_equal(l, lines) && (translation.in_file || !has_second(l)))
        lrc_free(l);
    else if (l)
        take_lines(l);
    if (s != lyric_state) {
        lyric_state = s;
        if (!lines && (screen == S_LYRICS || share_waits()))
            dirty = true;
    }
    if (reading.asked && s != LYR_SEARCHING && s != LYR_CONNECTING) {
        reading.asked = false;
        if (!timed())
            toast(text(s == LYR_OFFLINE ? M_OFFLINE : s == LYR_WIFI_FAILED ? M_WIFI_FAILED : s == LYR_SERVER ? M_SERVER : T_PLAIN_ONLY));
    }
    share_watch();
    if ((screen == S_LYRICS || share_waits()) && !timed() && online_on && s == LYR_WAITING && !power_unwatched() && !trouble && current >= 0)
        fetch_lyrics(true, false);
    static scan_state seen;
    int n;
    scan_state now = lyrics_scan_result(nets, 0, &n);
    if (now != seen && screen == S_WIFI)
        dirty = true;
    seen = now;
}

/* What was kept is put beside the words by itself. The rest is only fetched when somebody taps for it, because there are only so many
 * letters in a day. Then it goes on in the dark, on other pages and while other songs play, and how it ended is said while its song plays. */
static void watch_translation(void)
{
    bool pairs = timed() && !translation.in_file;
    if (pairs != translation.asked || translation.into != text_lang()) {
        if (translation.into != text_lang()) /* the others that wait were wanted in the other language too */
            translate_drop();
        translation.asked = pairs;
        translation.into = text_lang();
        translate_song(pairs ? lines : NULL, translation.into);
    }
    if (pairs && !hand.down && !sheet.touched && translate_give(lines)) { /* who reads somewhere else isn't pulled away from there */
        translation.there = has_second(lines);
        if (translated) {
            sheet_close();
            dirty |= screen == S_LYRICS;
        }
    }
    translate_state how = translate_ended();
    if (how != TRANSLATE_IDLE) {
        static const int says[] = {[TRANSLATE_OWN] = T_TRANSLATE_OWN, [TRANSLATE_DONE] = T_TRANSLATE_READY, [TRANSLATE_NONE] = T_TRANSLATE_NONE, [TRANSLATE_OFFLINE] = T_TRANSLATE_OFFLINE, [TRANSLATE_SERVER] = T_TRANSLATE_LATER};
        translation.heeds = LV_MAX(translation.heeds, now_ms() + SEEN_MS);
        if (how != TRANSLATE_DONE || (translated && screen != S_LYRICS)) { /* there it can be seen */
            toast_kept(how == TRANSLATE_USED_UP ? used_up_text() : text(says[how]));
            of_song = true;
        }
    }
    if (built == S_LYRICS && sheet.top && timed() && !tuning && !hand.down && !sheet.touched)
        dirty |= view.sign != translation_sign();
}

/* Wakes up again when the next line is due, so the words are never late. */
static int follow_lines(int next)
{
    int i = line_now();
    if (i != sheet.now) {
        sheet.now = i;
        sheet_settle();
        if (!sheet.touched && !hand.down)
            sheet_follow(i, true);
    }
    if (sheet.touched && !hand.down) {
        int left = 3000 - (int)(now_ms() - sheet.touched);
        if (left <= 0) {
            sheet.touched = 0;
            sheet_follow(sheet.now, true);
        } else if (left < next)
            next = left;
    }
    if (playing && i + 1 < lines->count) {
        int wait = lines->lines[i + 1].at_ms + timing() - LEAD_MS - position() + 1;
        next = wait < 1 ? 1 : wait < next ? wait : next;
    }
    return next;
}

/* What is said about the sleep timer isn't true any more. */
static bool minutes_went(void)
{
    char s[60];
    nap_text(s, sizeof(s));
    return strcmp(s, view.minutes) != 0;
}

static int refresh(int next)
{
    char s[300];
    if (locked) {
        if (view.hint) {
            int up_by = hand.down && !hand.swallowed && hand.y < hand.from_y ? (hand.from_y - hand.y) / 2 : 0;
            lv_obj_set_y(view.hint, (lv_coord_t)(view.hint_at - (up_by > 26 ? 26 : up_by)));
        }
        dirty |= minutes_went();
        return face_refresh(next);
    }
    if (screen == S_FACE && !dirty) {
        dirty = minutes_went();
        next = face_refresh(next);
    }
    if (screen == S_ZONE || screen == S_ZONES)
        next = zone_refresh(next);
    if (view.now && scrub < 0)
        show_time(position());
    if (screen == S_QUICK && !dirty) {
        next = show_clock(next);
        dirty |= view.night != is_night();
    }
    if (screen == S_HOME || screen == S_PLAYER || screen == S_QUICK) {
        dirty |= minutes_went();
        int angle = nap_angle();
        if (view.ring && abs(angle - view.angle) >= 2) /* a step that can be seen, no more often */
            lv_arc_set_angles(view.ring, 0, (uint16_t)(view.angle = angle));
    }
    if (screen == S_ZEN && view.ring) {
        int angle = song_angle();
        if (angle != view.angle)
            lv_arc_set_angles(view.ring, 0, (uint16_t)(view.angle = angle));
    }
    if (view.facts) { /* it may be sent another way while the page is open */
        player_status p = player_get();
        dirty |= view.rate != goes_out(&p);
    }
    if (view.now && playing) {
        int second = 1001 - position() % 1000;
        next = second < next ? second : next;
    }
    if (sheet.top && timed())
        next = follow_lines(next);
    if (view.sign == SIGN_BUSY && !power_screen_dim()) { /* once round in one and a half seconds. Nothing moves while the light is dim */
        enum { STEP = 60 }; /* each one is a new picture, so there are no more than that takes */
        int since = (int)(now_ms() % (24 * STEP)), from = since / STEP * 15;
        if (from != view.angle)
            lv_arc_set_angles(view.ring, (uint16_t)(view.angle = from), (uint16_t)((from + 100) % 360));
        next = LV_MIN(next, STEP - since % STEP);
    }
    next = watch_leaving(next);
    next = watch_report(next);
    if (screen == S_ABOUT && !dirty)
        dirty = !about_refresh(&next);
    if (screen == S_GUIDE && view.knob && !dirty)
        next = guide_move(next);
    if (screen == S_FETCH && view.ring && !dirty) {
        int angle = fetch_text(s, sizeof(s));
        if (view.text)
            set_words(view.text, s);
        if (angle != view.angle)
            lv_arc_set_angles(view.ring, 0, (uint16_t)(view.angle = angle));
    }
    if (screen == S_CHECK && view.text) {
        report_facts f = facts();
        report_text(s, sizeof(s), &f);
        set_words(view.text, s);
        next = next < 300 ? next : 300;
    }
    if (scanning && !(lib && lib->track_count) && view.text && screen < S_SETTINGS) {
        snprintf(s, sizeof(s), text(M_READING + 1), (int)scan_found);
        set_words(view.text, s);
        next = next < 300 ? next : 300;
    }
    cover_job now_playing = job_for(current);
    roll_pictures(view.mini_play && now_playing.id ? &now_playing : NULL);
    if (view.mini_play) {
        const cover *c = covers_get(false, now_playing.id);
        if (c && (const uint8_t *)c->dot != mini_picture.image.data)
            picture_set(&mini_picture, c->dot, COVER_DOT, true);
    }
    return next;
}

/* It has its light for the clock, not for the page that was open. That is still there for whoever opens the screen. */
static void lie_down(void)
{
    guard_soon("locked: it is charged and stays lit");
    locked = dirty = true;
    hint_hide();
    let_go();
    if (screen == S_QUICK)
        go_back(0);
}

int ui_step(void)
{
    uint64_t news;
    if (read(wake_fd, &news, sizeof(news)) > 0 && waits_for && covers_get(true, waits_for))
        dirty = true;
    if (scan_started && scan_ready && !hand.down)
        take_scan();
    watch_player();
    look_ahead();
    watch_lyrics();
    watch_translation();
    watch_fetch();
    watch_bluetooth();
    watch_remote();
    watch_usb();
    watch_battery();
    watch_notice();
    watch_ears();
    static int way_before;
    if (way() != way_before) { /* the page of the volume shows another one now */
        way_before = way();
        dirty |= screen == S_VOLUME;
    }
    static bool waited; /* for the headphones: the song says so, and stops saying it */
    if (bt_first != waited) {
        waited = bt_first;
        dirty |= screen == S_PLAYER;
        if (!waited && note_pill.obj && !is_said())
            toast_hide();
    }
    static uint64_t space_asked;
    if (screen == S_STORAGE && !locked && !power_screen_off() && now_ms() - space_asked >= SPACE_MS) { /* the card may be pulled out meanwhile */
        space_asked = now_ms();
        storage_look();
    }
    if (storage_news())
        dirty |= screen == S_DEVICE || screen == S_STORAGE;
    take_stroke();
    panel_step();
    if (!hand.down) /* a long stroke along the letters was no swipe, but the next one may be */
        roll_letters();
    int next = 5000;
    uint64_t now = now_ms();
    if (trouble == NO_CARD) {
        if (now - card_checked > 1500) {
            card_checked = now;
            if (file_exists(song.path))
                play_track(current, stopped_at, playing);
        }
        next = 1500;
    }
    if (playing && !trouble && now - saved_at > SAVE_MS)
        save();
    if (port_feeds() && (playing || !power_screen_off()))
        next = USB_LOOK_MS < next ? USB_LOOK_MS : next;
    if (closer_at && (screen != S_KEYS || typing != FOR_SEARCH))
        closer_at = 0;
    if (closer_at && now >= closer_at && !hand.down)
        look_closer();
    if (closer_at && !hand.down)
        next = closer_at <= now ? 0 : closer_at - now < (uint64_t)next ? (int)(closer_at - now) : next;
    next = watch_nap(next);
    next = watch_use(next);
    if (report_due && now >= report_due && !hand.down)
        report_now();
    else if (report_due)
        next = next < 100 ? next : 100;
    static bool dark;
    watch_night();
    if (hand.down && !locked && !hand_rests())
        power_touch();
    bool slow = screen == S_KEYS || screen == S_USB || screen == S_CHARGE || screen == S_LOUD || screen == S_CHECK || screen == S_GUIDE || screen == S_LIGHT;
    static bool reads; /* words were followed on this page, so it stays in view while the next song still looks for its own */
    reads = screen == S_LYRICS && (reads || lines);
    if (update_busy() && !locked) /* somebody waits for it */
        power_touch();
    power_stays(on_table());
    int light = power_update(locked ? USE_LOCKED : on_photo ? USE_PHOTO : reads && playing ? USE_READING : slow ? USE_SLOW : playing ? USE_PLAYING : USE_PAUSED);
    next = light < next ? light : next;
    if (power_stayed() && !locked) { /* instead of going dark */
        lie_down();
        next = 1; /* the page beneath may have shown the light of the night */
    }
    if (note_pill.obj && now >= note_pill.until)
        toast_hide();
    if (note_pill.obj && (int)(note_pill.until - now) < next)
        next = (int)(note_pill.until - now);
    if (power_screen_off() != dark) {
        dark = !dark;
        guard_soon("screen: %s", dark ? "dark" : "lit");
        if (dark) {
            if (hand.down && !hand.swallowed)
                let_go();
            panel_drop();
            if (screen == S_QUICK) /* who comes back wants to go on */
                go_back(0);
            _lv_inv_area(NULL, NULL); /* forget what was about to be drawn, also where the panel was half way down */
        } else {
            dirty = true;
            nap.told = now + SOON_MS;
        }
        lv_disp_enable_invalidation(NULL, !dark);
    }
    if (unseen[0] && !power_unwatched() && !is_said()) { /* one after the other */
        toast(unseen);
        unseen[0] = '\0';
    }
    next = tell_soon(next);
    if (dark)
        return next < 1 ? 1 : next;
    if (dirty && (!hand.down || hand.swallowed || locked)) { /* nothing on the locked screen is held by the finger, and what lies under it isn't to be seen */
        build();
        lv_obj_update_layout(page); /* the finger may land before the next picture is drawn */
        if (!dirty)
            panel_built();
    }
    if (dirty) /* the page turned out to be of no use any more */
        next = 1;
    next = refresh(next);
    bool waits = power_waits(), first = page_new && !(dirty && page_old()); /* unless it only led on to another one */
    if (waits || first)
        lv_refr_now(NULL);
    if (waits)
        power_show();
    if (first) { /* now it is seen: what was touched up to here is read before that counts */
        for (lv_indev_t *i = lv_indev_get_next(NULL); i; i = lv_indev_get_next(i))
            lv_indev_read_timer_cb(i->driver->read_timer);
        page_new = false;
    }
    if (screen == S_ABOUT && !locked && !dirty && about_opens()) { /* the page says so, and that stays until the new one draws */
        toast_hide();
        lv_refr_now(NULL);
        guard_step("update: opening the new version");
        done = opens_again = true;
    }
    return next < 1 ? 1 : next;
}

bool ui_busy(void)
{
    if (power_screen_off()) /* nothing is drawn, however much there is to draw */
        return false;
    return (hand.down ? !hand_rests() : now_ms() - hand.last < 700) || lv_anim_count_running() > 0 || dirty;
}

bool ui_done(void)
{
    return done;
}

bool ui_switch_off(void)
{
    return goes_off;
}

bool ui_opens_again(void)
{
    return opens_again;
}

ui_nap ui_nap_left(void)
{
    int64_t left = (int64_t)(nap.until - now_ms());
    if (nap.at_end || nap.over)
        return (ui_nap){-nap.at_end, 1};
    return nap.until ? (ui_nap){left > 1 ? (int)left : 1, (int)nap.length} : (ui_nap){0};
}

int ui_wake_fd(void)
{
    return wake_fd;
}

/* What the listener chose on the Disc counts here as well. */
static void follow_disc(void)
{
    stock_load(opt.stock_settings);
    int packed = stock_number("BALANCE_VOL", 0), most = stock_number("MAX_VOL", 120);
    disc.tuning = (ao_tuning){.balance = (packed >> 8 & 1 ? 1 : -1) * (packed & 0xFF), .filter = stock_number("FILTER_TYPE", -1), .dre = stock_number("DRE_STATUS", -1)};
    if (packed < 0 || (packed & 0xFF) > 20)
        disc.tuning.balance = 0;
    ao_tune(&disc.tuning);
    disc.loudest = most >= 10 && most < 120 ? (most * 100 + 60) / 120 : 100;
    disc.mode = stock_number("WORK_MODE", -1);
    disc.off_after = stock_number("POWER_SAVE", 0);
    if (disc.off_after < 60 || disc.off_after > 86400)
        disc.off_after = 0;
    disc.keys[0] = stock_number("KEY_SINGLE_CLICK_SLE", 1) != 0;
    disc.keys[1] = stock_number("KEY_DOUBLE_CLICK_SLE", 0) != 0;
    disc.keys[2] = stock_number("KEY_LONG_PRESS_SLE", 1) != 0;
    disc.preset = stock_number("EQ_TYPE", 0);
    if (disc.preset < 0 || disc.preset > 20)
        disc.preset = 0;
    stock_curves(opt.stock_songs, disc.curves);
    system_lang = text_system(stock_number("LANGUAGE", -1));
    stock_describe(settings_seen, sizeof(settings_seen));
}

void ui_welcome(const ui_options *options)
{
    opt = *options;
    char light[600];
    snprintf(light, sizeof(light), "%s/terang", opt.data);
    power_init(light); /* the panel must be awake before anything is drawn */
    draw_init();
    splash_show();
    store_init(opt.data);
    careful = guard_start(opt.data, opt.app);
    draw_more_letters(opt.cjk_font);
    { /* a photo on the card: for the locked screen and the lyrics background */
        snprintf(photo_path, sizeof(photo_path), "%s/photos/background.jpg", opt.music);
        if (!file_exists(photo_path))
            photo_path[0] = '\0';
        snprintf(gif_path, sizeof(gif_path), "%s/photos/background.gif", opt.music);
        if (!file_exists(gif_path))
            gif_path[0] = '\0';
    }
}

/* Is this a newer version than the last time? The first time is no news. */
static bool never_opened;

static bool just_updated(void)
{
    char path[700], was[16] = "";
    never_opened = !file_exists(store_path("versi", path, sizeof(path))) && !file_exists(store_path("terakhir", path, sizeof(path)));
    char *row = read_file(store_path("versi", path, sizeof(path)), 100, NULL);
    if (row)
        sscanf(row, "%15[0-9.]", was);
    free(row);
    if (strcmp(was, RK_VERSION))
        write_file(path, RK_VERSION "\n", strlen(RK_VERSION "\n"));
    return newer_version(RK_VERSION, was);
}

/* Whoever has set the timer in the version before may be asleep already. A last minute is always left: the new one has to open. */
static void take_nap(ui_nap n)
{
    memset(&nap, 0, sizeof(nap));
    if (!n.whole)
        return;
    if (n.left > 0) {
        nap.until = now_ms() + (uint64_t)(n.left > NAP_LAST_MS ? n.left : NAP_LAST_MS);
        nap.length = (uint64_t)(n.whole > NAP_LAST_MS ? n.whole : NAP_LAST_MS);
    }
    nap.at_end = n.left < 0;
    nap.over = !n.left;
    nap.told = now_ms() + NAP_LAST_MS;
}

void ui_start(void)
{
    splash_step(8);
    wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    done = false;
    current = -1;
    depth = 0;
    trail[0] = (place){.id = S_HOME};
    song = (lyrics_song){0};
    playing_from = (source){0};
    playing = false;
    memset(&listened, 0, sizeof(listened));
    tuning = TUNE_NOT;
    bt_first = bt_let_go = bt_asked = false;
    memset(&bt_left, 0, sizeof(bt_left));
    press_waits = 0;
    came_home = 0;
    recent_count = 0;
    bt_came = 0;
    turns = 0;
    told[0] = '\0';
    trouble = FINE;
    chosen_lang = -1;
    lyric_state = LYR_WAITING;
    bad_in_a_row = 0;
    report_due = 0;
    scrub = -1;
    routed[0] = '\0';
    memset(&hand, 0, sizeof(hand));
    unseen[0] = '\0';
    memset(&bt, 0, sizeof(bt));
    take_nap(opt.nap);
    goes_off = charged = opens_again = false;
    off_at = 0;
    used = now_ms();
    memset(&ear, 0, sizeof(ear));
    srand((unsigned int)now_ms());

    char path[700], slow[700];
    clock_start(store_path("jam", path, sizeof(path)));
    saved_state s = store_load();
    clock_zone(own_zone = zone_named(s.zone)); /* which month it is depends on that */
    plays_start(store_path("putaran", path, sizeof(path)));
    months_start(store_path("bulan", path, sizeof(path)));
    stars_start(store_path("bintang", path, sizeof(path)));
    autoeq_scan(opt.music);
    scrobble_start(opt.app);
    { /* a font on the card takes the place of the built-in one */
        char font_path[700];
        snprintf(font_path, sizeof(font_path), "%s/fonts/custom.ttf", opt.music);
        if (file_exists(font_path))
            draw_set_custom_font(font_path);
    }
    splash_step(16);
    follow_disc();
    splash_step(28);
    if (careful) {
        disc.tuning.filter = disc.tuning.dre = -1;
        ao_tune(&disc.tuning);
    }
    guard_step("settings read: mode %d, filter %d, dre %d, eq %d, off after %d s", disc.mode, disc.tuning.filter, disc.tuning.dre, disc.preset, disc.off_after);
    for (int i = 0; i < LANG_COUNT; ++i)
        if (!strcmp(s.lang, lang_tags[i]))
            chosen_lang = i;
    text_set(chosen_lang >= 0 ? (language)chosen_lang : system_lang >= 0 ? (language)system_lang : LANG_EN);
    if (s.volume_before_14 >= 0) /* an update must not change how loud it is */
        s.volume = ao_volume_before_14(s.volume_before_14);
    volumes[0] = s.volume < loudest(0) ? s.volume : loudest(0);
    volumes[1] = s.far_volume < loudest(1) ? s.far_volume : loudest(1);
    volumes[2] = s.usb_volume;
    eq_choice = cable_eq = s.eq;
    cross = cable_cross = s.cross;
    eq_cross(cross);
    color_choice = s.color;
    if (s.custom_ground || s.custom_ink || s.custom_accent || s.custom_dim) {
        custom_palette.ground = s.custom_ground;
        custom_palette.ink = s.custom_ink;
        custom_palette.accent = s.custom_accent;
        custom_palette.dim = s.custom_dim;
    }
    replay_gain = s.replay_gain;
    preamp_db = s.preamp;
    player_gain(replay_gain, preamp_db);
    ears = s.ears;
    carries = s.carry_on;
    online_on = s.online;
    spare_on = s.spare;
    translate_on = s.translate;
    memset(&translation, 0, sizeof(translation));
    memset(&notice, 0, sizeof(notice));
    notice.on = s.notice;
    notice.known = s.notice_known;
    notice.opened = now_ms();
    notice.visits = s.notice_visits;
    notice.counted = false;
    snprintf(notice.version, sizeof(notice.version), "%s", s.notice_version);
    lock_on = s.lock;
    lock_shows = s.lock_shows;
    lock_after = s.lock_after;
    lock_face = s.lock_face;
    lock_stays = s.lock_stays;
    dark_after = s.dark_after;
    lyrics_dark = s.lyrics_dark;
    lyrics_back = s.lyrics_back;
    lyrics_size = s.lyrics_size;
    translated = s.translated;
    menu_large = s.menu_large;
    album_sort = (sort_by)s.album_sort;
    song_sort = (sort_by)s.song_sort;
    night = s.night == 1 ? NIGHT_HOURS : s.night == 2 ? NIGHT_ALWAYS : NIGHT_OFF;
    night_from = s.night_from;
    night_to = s.night_to;
    night_light = s.night_light;
    watch_night(); /* not a bright logo in the dark first */
    own_light = s.light_then == power_of_disc() && s.light != s.light_then ? s.light : 0; /* what was chosen on the Disc since counts */
    power_own(own_light);
    power_times(dark_after, lyrics_dark, lock_shows);
    cell_start(s.battery_mah);
    usage_start(s.used);
    locked = false;
    disc_wifi = s.disc_wifi;
    theme_apply(color_choice);
    use_eq();
    ao_route("");
    ao_set_volume(volumes[0]);
    ao_set_far_volume(volumes[1]);
    ao_set_usb_volume(volumes[2]);
    port_start(stock_number("CHARGE_PROTECT", 1) != 0, charger_changed);
    usb_first();
    battery_first();
    snprintf(last_bt, sizeof(last_bt), "%s", bt_is_address(s.bluetooth) ? s.bluetooth : "");
    splash_step(34);

    page = lv_scr_act();
    lv_obj_remove_style_all(page);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);

    snprintf(path, sizeof(path), "%s/wifi.sh", opt.app);
    wifi_init(path, opt.stock_wifi);
    snprintf(path, sizeof(path), "%s/wifi.txt", opt.app);
    wifi_use_disc(disc_wifi);
    /* The password is stored as a key now and must not stay readable on the card, whether it could be used or not. */
    bool bad_wifi = file_exists(path) && !wifi_import(path);
    unlink(path);
    snprintf(path, sizeof(path), "%s/sampul", opt.app);
    covers_start(path, careful, wake);
    player_start(wake);
    lyrics_use_spare(online_on && spare_on);
    lyrics_start(wake, opt.server, opt.spare);
    translate_start(opt.translate, wake);
    storage_start(opt.music, opt.data, wake);
    update_start(opt.app, opt.update, opt.update_again, wake);
    snprintf(path, sizeof(path), "%s/bt.sh", opt.app);
    bt_start(path, store_path("bt-pelan", slow, sizeof(slow)), wake);
    remote_start(wake);
    if (last_bt[0] && !careful)
        bt_turn(true);
    guard_step("wifi, covers, player, lyrics and bluetooth%s started", last_bt[0] && !careful ? " with radio" : "");
    splash_step(42);

    lib = library_load(store_path("koleksi", path, sizeof(path)));
    splash_step(48);
    open_lists();
    lists_refresh(lib);
    splash_step(54);
    recent_count = store_recent(recent, STORE_RECENT);
    queue_clear();
    queue_set_shuffle(s.shuffle);
    queue_set_repeat((repeat_mode)s.repeat);
    int last = library_find(lib, s.path);
    guard_step("%d songs known, last one %d%s", lib ? lib->track_count : 0, last, s.playing ? ", was playing" : "");
    if (last >= 0 && !careful) {
        playing_from.kind = s.source >= FROM_ALL && s.source <= FROM_FOLDER ? (source_kind)s.source : FROM_ALL;
        snprintf(playing_from.name, sizeof(playing_from.name), "%s", s.source_name);
        playing_from.since = (unsigned int)s.source_since;
        bool arranged = queue_read(store_path("antrean", path, sizeof(path)), lib, s.list_at) && queue_current() == last;
        if (!arranged)
            queue_clear();
        queue_kept = queue_changes();
        int count = 0, at = -1, *tracks = arranged ? NULL : collect(&playing_from, &count);
        if (s.list_at >= 0 && s.list_at < count && tracks[s.list_at] == last) /* it may be in it twice */
            at = s.list_at;
        for (int i = 0; i < count && at < 0; ++i)
            if (tracks[i] == last)
                at = i;
        if (!arranged && (at < 0 || !queue_set_again(tracks, count, at, (queue_order){s.order_seed, s.order_first, s.order_count}))) { /* the list changed meanwhile: go on with the album */
            free(tracks);
            playing_from.kind = FROM_ALBUM;
            snprintf(playing_from.name, sizeof(playing_from.name), "%s", s.path);
            tracks = collect(&playing_from, &count);
            queue_set(tracks, count, last - lib->albums[lib->tracks[last].group].first);
        }
        free(tracks);
        if (!recent_count) /* the version before didn't remember any */
            remember(&playing_from);
        bt_first = s.playing && last_bt[0] && !usb.found;
        play_track(last, s.position_ms, s.playing && !bt_first);
        listened.counted = s.position_ms >= heard_enough(); /* before the app was closed */
        began_alone = true; /* or not: nobody knows any more, so nothing is forgotten */
        go(S_PLAYER);
        if (s.on_lyrics)
            go(S_LYRICS);
    } else if (last >= 0)
        keep_place(s.path, lib->tracks[last].duration_ms, s.position_ms);
    scan_stop = scan_ready = false;
    scan_found = 0;
    scanning = scan_started = pthread_create(&scan_thread, NULL, scan_run, lib) == 0;
    splash_step(SPLASH_MARKS);
    power_touch(); /* the time until the screen goes dark begins with the first page */
    dirty = true;
    welcome = just_updated() && !careful;
    if (never_opened && !careful)
        open_guide(0);
    if (welcome)
        open_news(0);
    if (careful) {
        toast(text(T_CAREFUL));
        note_pill.until += 2500;
    } else if (port_feeds() && !port_ours()) {
        toast(text(M_USB_AGAIN));
        note_pill.until += 2500;
    } else if (bad_wifi) {
        toast(text(T_WIFI_BAD));
        note_pill.until += 2500;
    } else if (usb.found)
        toast(usb.name);
    else if (bt_first && screen != S_PLAYER && !welcome) { /* there is something to read, and the player's page says it as well */
        toast(text(T_BT_WAITS));
        note_pill.until += WAIT_MS;
    }
    if (s.light != own_light && !careful) /* that is over, also when the Disc is set to what it was */
        save();
    guard_step("started");
}

void ui_stop(void)
{
    if (current >= 0) {
        keep_timing();
        save();
    }
    player_stop();
    scan_stop = true;
    if (scan_started)
        pthread_join(scan_thread, NULL);
    scan_started = scanning = false;
    library_free(scan_result);
    scan_result = NULL;
    lyrics_stop();
    translate_stop();
    report_stop();
    storage_stop();
    remote_stop();
    bt_stop();
    port_stop();
    toast_hide();
    splash_end();
    panel_drop();
    if (page)
        clear_page();
    cover_scene_free(&scene);
    scene_whole = false;
    faces_rest(-1);
    covers_stop();
    draw_free();
    if (!goes_off) /* nobody is to be woken by the light */
        power_restore();
    while (file_count)
        free(files[--file_count].path);
    lrc_free(lines);
    lines = NULL;
    share_forget();
    forget_groups();
    tell_month(false);
    plays_stop();
    months_stop();
    lists_free();
    queue_clear();
    library_free(lib);
    lib = NULL;
    close(wake_fd);
    guard_stop();
}
