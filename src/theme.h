#ifndef RK_THEME_H
#define RK_THEME_H

#include <stdint.h>

#include "cover.h"

/* A theme is more than an accent colour: it knows the ground behind the menus, the colour of the letters, the colour that says
 * "this is the one", and the two tones of the tiles. They are named, so that one may be chosen at a glance. */
typedef struct {
    const char *name;
    palette colors;      /* ground, ink, dim, accent, wash */
    uint32_t surface, raised; /* the tiles, and what lies on or above them */
} theme_preset;

/* The themes that came with Rimakata first, then the ones that were added: Catppuccin, Nord, Dracula, and the pastel ones. */
#define THEME_ORIGINAL 8  /* the first eight, accent only, on black */

int theme_count(void);
const theme_preset *theme_get(int i);
/* Sets the palette and the tile colours to what the theme says. */
void theme_apply(int i);
/* A custom one, made by hand: every colour is set separately. It is the last in the list, and what it is is kept here. */
extern palette custom_palette;
extern uint32_t custom_surface, custom_raised;
extern bool custom_set; /* it was chosen here, not only followed */
void theme_apply_custom(void);

#endif
