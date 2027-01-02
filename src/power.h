#ifndef RK_POWER_H
#define RK_POWER_H

#include <stdbool.h>
#include <stdint.h>

/* USE_SLOW: a page that takes a while to read or to fill in.
 * USE_LOCKED: a touch woke it, but nobody opened it. It soon goes dark again, and then only the power key wakes it. */
typedef enum { USE_PAUSED, USE_PLAYING, USE_SLOW, USE_READING, USE_PHOTO, USE_LOCKED } screen_use;

/* memo: a file that keeps the light the Disc is set to while there is another one. It counts until the Disc is switched off. */
void power_init(const char *memo);
extern const char *power_scale; /* where the driver says how many steps its light has */
/* No more light than this, in percent as the Disc is set; 0: as by day. A dark screen stays dark. */
void power_light(int percent);
/* The light by day is that of this app, in percent, also a brighter one than the Disc is set to; 0: as the Disc is set. */
void power_own(int percent);
/* What the Disc is set to. */
int power_of_disc(void);
/* Seconds until the screen goes dark: on most pages, on lyrics that move (0: never), and while it is locked. */
void power_times(int most, int lyrics, int lock);
/* On a charger it may stay: then it gets dim, but not dark. */
void power_stays(bool on);
/* It would be dark by now. */
bool power_stayed(void);
/* Nobody looks: it is dark, or has stayed lit only for that, and since then nobody has touched it or pressed a key. */
bool power_unwatched(void);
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
