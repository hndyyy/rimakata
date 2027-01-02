#ifndef RK_DRAW_H
#define RK_DRAW_H

#include <lvgl/lvgl.h>

#include "cover.h"
#include "icons.h"

typedef enum { F16, F18, F18B, F21X, F22X, F25X, F30X, F40X, I16, I20, I26, I34, I44, F72X, F_COUNT } font_id; /* the last one only has to know digits */

/* The app's own letters and signs. They come with the program, so this is quick. */
void draw_init(void);
/* A font on the card, if there is one, takes the place of the built-in one. Empty: none. */
const char *draw_custom_font(void);
void draw_set_custom_font(const char *path);
/* The firmware's font, for letters that Red Hat Display lacks. */
void draw_more_letters(const char *cjk);
void draw_free(void);
const lv_font_t *font(font_id id);
int tall(font_id id); /* one line of it */
/* The letters of the menus, F16 to F22X, can be larger. What was drawn before keeps its own. */
void draw_larger(bool on);
bool draw_is_larger(void);
/* The larger ones where the words fit into this width, else the usual ones: nothing is cut off that would be whole with those. */
const lv_font_t *font_that_fits(font_id id, const char *s, int w);

extern palette colors;
extern palette plain_colors; /* the library; players take the colours of the album */
extern uint32_t surface_color, raised_color; /* tiles, and what lies on or above them */
#define SURFACE surface_color
/* Everything in the library's colours, worked out from one. */
void draw_theme(uint32_t accent);
#define NO_COLOR UINT32_MAX
lv_color_t rgb(uint32_t c);

lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h);
lv_obj_t *filled(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color);
/* Breaks text into lines of about the same length. LVGL alone would also break inside "a.lrc" and "1:01". */
void fold(char *out, size_t size, const char *in, const lv_font_t *f, int width);
/* How many lines that would be. */
int fold_lines(const char *in, const lv_font_t *f, int width);
/* In at most so many lines, and without breaking a word? */
bool fits(const char *in, const lv_font_t *f, int width, int rows);
/* Centred text. rows > 0: at most that many lines, then "...". */
lv_obj_t *words(lv_obj_t *parent, int x, int y, int w, int rows, font_id f, uint32_t color, const char *s);
/* I16 to I44 with the signs of icons.h */
lv_obj_t *icon(lv_obj_t *parent, const char *symbol, font_id size, uint32_t color);
/* Only touches the label when the text is new, so nothing is redrawn for free. */
void set_words(lv_obj_t *label, const char *s);

typedef void (*action)(int);
/* The furthest the finger went since it came down. More than this is a swipe and presses nothing. */
extern int travel;
#define TAP_TRAVEL 18
lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, action run, int arg);
lv_obj_t *icon_button(lv_obj_t *parent, int x, int y, int size, const char *symbol, font_id f, uint32_t color, action run, int arg);
/* back may be NO_COLOR. */
lv_obj_t *text_button(lv_obj_t *parent, int x, int y, int w, int h, uint32_t back, uint32_t ink, const char *s, action run, int arg);
lv_obj_t *solid(lv_obj_t *o, uint32_t color);

typedef struct {
    lv_obj_t *obj;
    lv_img_dsc_t image;
} picture;
void picture_create(picture *p, lv_obj_t *parent, int x, int y);
/* data stays with the caller; NULL hides it. clear: has see-through parts. */
void picture_set(picture *p, const uint32_t *data, int size, bool clear);

#endif
