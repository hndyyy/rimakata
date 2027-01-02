#include "power.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "disc_hw.h"
#include "util.h"

#define TOUCH_REST_MS 60000
#define MEMO_REST_MS 1000 /* so long a light that is being chosen has to rest before it is noted */

static enum { LIGHT_ON, LIGHT_DIM, LIGHT_OFF } light;
static unsigned int full = 60, set = 60; /* now, and what the Disc is set to */
static unsigned int own, night; /* the light of this app by day, and the most there is at night; 0: there is none */
static char memo[600];
static uint64_t unnoted; /* since then the memo names a light that isn't there any more; 0: it is right */
static uint64_t touched, off_since;
static bool touch_asleep, waits, rests, finger; /* rests: no touch is to wake the screen; finger: one lies on the glass */
static bool stays, stayed; /* dim is as dark as it gets while it is locked; it would be dark by now */
static bool alone;         /* since then nobody has come back */
static int most_s = 30, lyrics_s = 300, lock_s = 8;

const char *power_scale = "/sys/class/backlight/backlight/max_brightness";

static unsigned int dimmed(unsigned int of)
{
    unsigned int low = of / 4 < 4 ? 4 : of / 4;
    return low < of ? low : of;
}

/* What a light reads as once it is set: the driver may know only a few steps, and the library rounds to them and back. */
static unsigned int as_read(unsigned int percent)
{
    char *s = read_file(power_scale, 65536, NULL); /* the kernel says of each such file that it is a whole page long */
    long most = s ? strtol(s, NULL, 10) : 0;
    free(s);
    if (most <= 0 || most > 65535 || !percent)
        return percent;
    unsigned int all = (unsigned int)most, step = (percent * all + 50) / 100;
    return ((step ? step : 1) * 100 + all / 2) / all;
}

void power_init(const char *file)
{
    unsigned int now = 0;
    int before = 0, ours = 0; /* there is one only when the program ended without power_restore */
    char *left = read_file(file, 80, NULL), id[40], whose[40];
    boot_name(id);
    if (!left || !*id || sscanf(left, "%39s %d %d", whose, &before, &ours) < 2 || strcmp(whose, id) || before < 0 || before > 100)
        before = 0;
    if (ours < 0 || ours > 100)
        ours = 0;
    free(left);
    unlink(file);
    snprintf(memo, sizeof(memo), "%s", file);
    light = LIGHT_ON;
    touched = now_ms();
    touch_asleep = finger = false;
    own = night = 0;
    stays = stayed = alone = waits = false;
    unnoted = 0;
    bool known = disc_hw_backlight_get(&now) == 0 && now > 0;
    /* Is it still as it was left, also dim, dark, or just about to come back? Anything else was chosen on the Disc since.
     * The versions before only ever made it darker, and didn't say how dark. */
    bool as_left = !known || (ours ? now == as_read((unsigned int)ours) || now == as_read(dimmed((unsigned int)ours)) || now == as_read(1) : now < (unsigned int)before);
    if (before > 0 && as_left)
        disc_hw_screen_set(full = (unsigned int)before);
    else if (known)
        full = now;
    else
        disc_hw_screen_set(full);
    set = full;
}

/* What the Disc is set to, for the next start, and what is there instead: that can be the brighter one. */
static void note_light(unsigned int instead)
{
    char text[80], id[40];
    boot_name(id);
    int n = snprintf(text, sizeof(text), "%s %u %u\n", id, set, instead);
    write_file(memo, text, (size_t)n);
    unnoted = 0;
}

static void adjust(void)
{
    unsigned int day = own ? own : set, want = night && night < day ? night : day;
    if (want == full)
        return;
    if (full == set) /* before there is another one */
        note_light(want);
    else if (want != set)
        unnoted = now_ms();
    full = want;
    if (light != LIGHT_OFF && !waits)
        disc_hw_backlight_set(light == LIGHT_DIM ? dimmed(full) : full);
    if (full == set) {
        unlink(memo);
        unnoted = 0;
    }
}

void power_light(int percent)
{
    night = percent > 0 ? (unsigned int)percent : 0;
    adjust();
}

void power_own(int percent)
{
    own = percent <= 0 ? 0 : percent > 100 ? 100 : (unsigned int)percent;
    adjust();
}

void power_stays(bool on)
{
    if (stays && !on && stayed) { /* as after a touch, but without more light: that may be in the middle of the night */
        touched = now_ms();
        stayed = false;
    }
    stays = on;
}

bool power_stayed(void)
{
    return stayed;
}

bool power_unwatched(void)
{
    return light == LIGHT_OFF || alone;
}

int power_of_disc(void)
{
    return (int)set;
}

void power_times(int most, int lyrics, int lock)
{
    most_s = most;
    lyrics_s = lyrics;
    lock_s = lock;
}

/* Dim first, dark later. */
static void limits(screen_use use, uint64_t *dim, uint64_t *dark)
{
    int s = use == USE_LOCKED ? lock_s : use == USE_READING ? lyrics_s : use == USE_PHOTO && most_s < 300 ? 300 : use == USE_SLOW && most_s < 60 ? 60 : most_s;
    *dark = s ? (uint64_t)s * 1000 : UINT64_MAX;
    *dim = s ? (uint64_t)s * 2000 / 3 : 20000;
    if (use == USE_READING && *dim > 20000)
        *dim = 20000;
}

/* Not under a finger: it wouldn't tell when that goes, and the kernel would keep the next touch to itself. */
static void sleep_touch(void)
{
    if (!finger && !touch_asleep)
        touch_asleep = disc_hw_touch_set_awake(0) == 0;
}

/* Nobody gets past the lock without it, so it is told more than once. */
static void wake_touch(void)
{
    for (int i = 0; touch_asleep && i < 3; ++i)
        touch_asleep = disc_hw_touch_set_awake(1) != 0;
}

void power_finger(bool down)
{
    finger = down;
    if (light == LIGHT_OFF && rests)
        sleep_touch();
}

void power_wake(bool wait)
{
    if (light == LIGHT_DIM)
        disc_hw_backlight_set(full);
    if (light == LIGHT_OFF) {
        int result = disc_hw_screen_set(wait ? 1 : full);
        if (result) {
            note("Screen on: %s", strerror(-result));
            return;
        }
        wake_touch();
        waits = wait;
    }
    light = LIGHT_ON;
    touched = now_ms();
    stayed = alone = false;
}

bool power_waits(void)
{
    return waits;
}

void power_show(void)
{
    if (waits && disc_hw_backlight_set(full))
        disc_hw_screen_set(full);
    waits = false;
}

/* rest: no touch is to wake it. The touch panel then sleeps first, as the SDK asks. */
static void screen_off(bool rest)
{
    rests = rest;
    if (rest)
        sleep_touch();
    if (disc_hw_screen_set(0)) {
        wake_touch();
        return;
    }
    light = LIGHT_OFF;
    off_since = now_ms();
    waits = stayed = false;
}

static int update(screen_use use, uint64_t now)
{
    if (waits) /* there is nothing to be seen yet, so no time has passed */
        touched = now;
    uint64_t idle = now - touched, dim, dark;
    limits(use, &dim, &dark);
    if (light == LIGHT_OFF) {
        /* For a minute a touch still wakes the screen; after that the touch chip rests and the power key does. */
        if (now - off_since < TOUCH_REST_MS)
            return (int)(TOUCH_REST_MS - (now - off_since));
        finger = false; /* whatever has lain on it for so long */
        sleep_touch();
        return 60000;
    }
    if (idle >= dark && !stays) {
        screen_off(use == USE_LOCKED);
        return 1000;
    }
    stayed = idle >= dark;
    alone |= stayed;
    if (idle >= dim) {
        if (light == LIGHT_ON) {
            if (dimmed(full) < full)
                disc_hw_backlight_set(dimmed(full));
            light = LIGHT_DIM;
        }
        return stayed || dark - idle > 60000 ? 60000 : (int)(dark - idle);
    }
    return (int)(dim - idle);
}

int power_update(screen_use use)
{
    uint64_t now = now_ms();
    int next = update(use, now);
    if (unnoted && now - unnoted >= MEMO_REST_MS)
        note_light(full);
    if (!unnoted)
        return next;
    int left = (int)(MEMO_REST_MS - (now - unnoted));
    return left < next ? left : next;
}

void power_touch(void)
{
    if (light == LIGHT_OFF)
        return;
    power_wake(false);
}

void power_dark(void)
{
    screen_off(true);
}

bool power_touch_sleeps(void)
{
    return light == LIGHT_OFF && touch_asleep;
}

bool power_screen_off(void)
{
    return light == LIGHT_OFF;
}

uint64_t power_dark_since(void)
{
    return off_since;
}

bool power_screen_dim(void)
{
    return light == LIGHT_DIM;
}

void power_restore(void)
{
    own = night = 0;
    adjust();
    power_wake(false);
    power_show();
}
