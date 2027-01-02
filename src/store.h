#ifndef RK_STORE_H
#define RK_STORE_H

#include <stdbool.h>
#include <stdint.h>

#include "usage.h"

#include "theme.h"
#define THEME_COUNT THEME_ORIGINAL
/* Behind the lyrics: a colour of the album, its picture out of focus, black, or a dark tone of one of the themes. */
enum { BACK_ALBUM, BACK_PICTURE, BACK_BLACK, BACK_COLOR, BACK_PHOTO, BACK_COUNT = BACK_PHOTO + 1 };
#define LYRICS_SIZES 3
/* What the locked screen shows: the time in digits, or with hands; the whole cover; or a record with the cover as its label. */
enum { FACE_DIGITS, FACE_HANDS, FACE_COVER, FACE_RECORD, FACE_PHOTO, FACE_GIF, FACE_COUNT };
#define EARS_REST 1 /* remind of a break */
#define EARS_USB 2  /* ask before a DAC gets loud */

typedef struct {
    char path[1024];
    int32_t position_ms;
    bool playing, on_lyrics;
    int volume, far_volume, usb_volume; /* sockets, Bluetooth, USB */
    int volume_before_14;   /* of the sockets, as versions up to 1.3.0 counted it; -1: none was saved */
    int eq;                 /* -1 as on the Disc, 0 off, or a preset */
    int cross;              /* CROSS_OFF at first, or how strong */
    int color;              /* of the menus: 0 to theme_count() - 1 */
    bool replay_gain;       /* what the tags say about loudness is used; on at first */
    bool replay_gain_set;   /* it was chosen here, not only followed from the Disc */
    int preamp;             /* dB added to everything, -12 to 12 */
    uint32_t custom_ground, custom_ink, custom_accent, custom_dim;
    int ears;               /* EARS_REST and EARS_USB, both on at first */
    char bluetooth[18]; /* the headphones in use, or empty */
    char lang[12]; /* empty: follow the system */
    bool shuffle;
    bool online;      /* look for lyrics on the internet; on at first */
    bool spare;       /* and also ask the second source; off at first */
    bool disc_wifi;   /* use the networks the Disc knows; on at first */
    bool notice;      /* tell about a newer version; off at first */
    long long notice_known; /* when that was asked last, in seconds since 1970 */
    char notice_version[16]; /* the newer one that was there then, or empty */
    int notice_visits; /* since then, or since it was tried */
    bool lock;        /* a touch that woke the screen opens nothing; on at first */
    int lock_shows, lock_after;  /* seconds: how long the locked screen stays lit, and how long after it went dark it locks */
    int dark_after, lyrics_dark; /* seconds until the screen goes dark; on lyrics 0 is never */
    int lyrics_back;  /* what is behind the lyrics, one of BACK_ or BACK_COLOR + a theme */
    bool translated;  /* lyrics in two languages show both; on at first */
    bool translate;   /* what isn't in the listener's language may be sent to be translated; off at first */
    int lyrics_size;  /* of their letters, 0 to LYRICS_SIZES - 1 */
    bool menu_large;  /* larger letters in the menus */
    int album_sort, song_sort; /* a sort_by */
    int night, night_from, night_to, night_light; /* 0 off, 1 by the clock, 2 always; two hours that differ; percent, 0 when none was chosen yet */
    int lock_face;    /* one of FACE_ */
    bool lock_stays;  /* on a charger it gets dim, but not dark; off at first */
    char zone[40];    /* the name of the one that was chosen; empty: the Disc's own */
    int light, light_then; /* of this app, in percent, and what the Disc was set to when it was chosen; 0: as the Disc */
    int battery_mah;  /* as measured, or 0 */
    usage used[USAGE_WAYS]; /* what music took from it */
    bool carry_on;    /* songs like the last one follow when the queue is over; on at first */
    int repeat;       /* 0 off, 1 all, 2 one */
    int source;       /* what the queue was made from, its name, and when: a plays_now() */
    char source_name[1024];
    int source_since;
    unsigned int order_seed; /* how it was shuffled, a queue_order */
    int order_first, order_count;
    int list_at; /* the place of the song in the source: it may be there twice */
} saved_state;

/* Folder for settings. Falls back to memory only when it can't be written. */
void store_init(const char *dir);
/* Is there still room for more than the settings? Some of the Disc's own memory is always left free. */
bool store_roomy(void);
const char *store_path(const char *name, char *out, unsigned long size);
saved_state store_load(void);
void store_save(const saved_state *state);

/* Lyric timing per song, in ms, kept within 10 s. Headphones have one too, under a name that no song has. */
int store_shift(const char *song);
void store_set_shift(const char *song, int ms);
/* Where a song was left, in ms from its beginning, for the last ones it was set for; 0: nothing is known, or no longer. */
int store_place(const char *song);
void store_set_place(const char *song, int ms);
/* The equalizer and the crossfeed, as in saved_state, that were chosen for one pair of headphones or one DAC. false: none yet. */
bool store_sound(const char *device, int *eq, int *cross);
void store_set_sound(const char *device, int eq, int cross);

/* Where music came from lately, the last one first. Unlike the numbers above these are names, or nobody could go back to them. */
#define STORE_RECENT 20
typedef struct {
    int kind;
    char name[1024];
} recent_source;
int store_recent(recent_source *list, int max);
void store_set_recent(const recent_source *list, int count);

#endif
