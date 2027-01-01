#ifndef RK_POWER_H
#define RK_POWER_H

#include <stdbool.h>
#include <stdint.h>

/* USE_SLOW: a page that takes a while to read or to fill in.
 * USE_LOCKED: a touch woke it, but nobody opened it. It soon goes dark again, and then only the power key wakes it. */
typedef enum { USE_PAUSED, USE_PLAYING, USE_SLOW, USE_READING, USE_PHOTO, USE_LOCKED } screen_use;

/* memo: a file that keeps the light the Disc is set to while there is less. It counts until the Disc is switched off. */
void power_init(const char *memo);
/* Less light than the Disc is set to, in percent like that; 0: as it is set. A dark screen stays dark. */
void power_light(int percent);
/* Seconds until the screen goes dark: on most pages, on lyrics that move (0: never), and while it is locked. */
void power_times(int most, int lyrics, int lock);
/* Dims and switches off when nothing was touched for a while. Returns ms until it wants to be asked again. */
int power_update(screen_use use);
/* A finger or a key on a screen that is lit: back to full light. */
void power_touch(void);
/* The dark screen comes back. wait: what is still on it isn't to be seen, so the light only comes with power_show. */
void power_wake(bool wait);
bool power_waits(void);
void power_show(void);
/* The power key: dark at once, and the touch panel sleeps as well, as soon as no finger lies on it. */
void power_dark(void);
void power_finger(bool down);
bool power_touch_sleeps(void);
bool power_screen_off(void);
/* When it last went dark. */
uint64_t power_dark_since(void);
bool power_screen_dim(void);
/* The light the Disc is set to again, for leaving the app. */
void power_restore(void);

#endif
