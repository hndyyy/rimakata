#include "power.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "disc_hw.h"
#include "util.h"

#define TOUCH_REST_MS 60000

static enum { LIGHT_ON, LIGHT_DIM, LIGHT_OFF } light;
static unsigned int full = 60, set = 60; /* now, and what the Disc is set to */
static char memo[600];
static uint64_t touched, off_since;
static bool touch_asleep, waits, rests, finger; /* rests: no touch is to wake the screen; finger: one lies on the glass */
static int most_s = 30, lyrics_s = 300, lock_s = 8;

void power_init(const char *file)
{
    unsigned int now = 0;
    int before = 0; /* there is one only when the program ended without power_restore */
    char *left = read_file(file, 80, NULL), id[40], whose[40];
    boot_name(id);
    if (!left || !*id || sscanf(left, "%39s %d", whose, &before) != 2 || strcmp(whose, id))
        before = 0;
    free(left);
    unlink(file);
    snprintf(memo, sizeof(memo), "%s", file);
    light = LIGHT_ON;
    touched = now_ms();
    touch_asleep = finger = false;
    bool known = disc_hw_backlight_get(&now) == 0 && now > 0;
    if (before > 0 && before <= 100 && (!known || now < (unsigned int)before)) /* brighter than that it was made on the Disc since */
        disc_hw_screen_set(full = (unsigned int)before);
    else if (known)
        full = now;
    else
        disc_hw_screen_set(full);
    set = full;
}

static unsigned int dimmed(void)
{
    unsigned int low = full / 4 < 4 ? 4 : full / 4;
    return low < full ? low : full;
}

void power_light(int percent)
{
    unsigned int want = percent > 0 && (unsigned int)percent < set ? (unsigned int)percent : set;
    if (want == full)
        return;
    if (full == set) {
        char text[80], id[40];
        boot_name(id);
        int n = snprintf(text, sizeof(text), "%s %u\n", id, set);
        write_file(memo, text, (size_t)n);
    }
    full = want;
    if (light != LIGHT_OFF && !waits)
        disc_hw_backlight_set(light == LIGHT_DIM ? dimmed() : full);
    if (full == set)
        unlink(memo);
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
    waits = false;
}

int power_update(screen_use use)
{
    uint64_t now = now_ms(), idle = now - touched, dim, dark;
    limits(use, &dim, &dark);
    if (light == LIGHT_OFF) {
        /* For a minute a touch still wakes the screen; after that the touch chip rests and the power key does. */
        if (now - off_since < TOUCH_REST_MS)
            return (int)(TOUCH_REST_MS - (now - off_since));
        finger = false; /* whatever has lain on it for so long */
        sleep_touch();
        return 60000;
    }
    if (idle >= dark) {
        screen_off(use == USE_LOCKED);
        return 1000;
    }
    if (idle >= dim) {
        if (light == LIGHT_ON) {
            if (dimmed() < full)
                disc_hw_backlight_set(dimmed());
            light = LIGHT_DIM;
        }
        return dark - idle > 60000 ? 60000 : (int)(dark - idle);
    }
    return (int)(dim - idle);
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
    power_light(0);
    power_wake(false);
    power_show();
}
