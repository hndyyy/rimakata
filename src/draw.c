#include "draw.h"
#include "theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "util.h"

extern const char rk_font_medium[], rk_font_medium_end[], rk_font_bold[], rk_font_bold_end[], rk_font_black[], rk_font_black_end[], rk_font_icons[], rk_font_icons_end[];

palette plain_colors = {0x000000, 0xFFFFFF, 0xBBADB3, 0xFF86A5, 0x3B0D22};
uint32_t surface_color = 0x241B20, raised_color = 0x3A2D34;
palette colors = {0x000000, 0xFFFFFF, 0xBBADB3, 0xFF86A5, 0x3B0D22};
static lv_font_t *fonts[F_COUNT], *others[F_COUNT];
static lv_font_t *larger[I16], *larger_others[I16];
static bool larger_now, larger_known;
static char more_letters[300];

/* A grey with a little of the accent in it. */
static uint32_t tint(uint32_t accent, double grey, double share)
{
    uint32_t v = 0;
    for (int shift = 16; shift >= 0; shift -= 8)
        v = v << 8 | (uint32_t)(grey + (accent >> shift & 255) * share);
    return v;
}

void draw_theme(uint32_t accent)
{
    plain_colors.accent = accent;
    plain_colors.dim = tint(accent, 157, 0.12);
    plain_colors.wash = tint(accent, 0, 0.22);
    surface_color = tint(accent, 17, 0.08);
    raised_color = tint(accent, 30, 0.115);
}

static const struct {
    const char *name, *from, *to;
    int size;
} kinds[F_COUNT] = {
    [F16] = {"rk-m", rk_font_medium, rk_font_medium_end, 16}, [F18] = {"rk-m", rk_font_medium, rk_font_medium_end, 18},
    [F18B] = {"rk-b", rk_font_bold, rk_font_bold_end, 18},    [F21X] = {"rk-x", rk_font_black, rk_font_black_end, 21},
    [F22X] = {"rk-x", rk_font_black, rk_font_black_end, 22},  [F25X] = {"rk-x", rk_font_black, rk_font_black_end, 25},
    [F30X] = {"rk-x", rk_font_black, rk_font_black_end, 30},  [F40X] = {"rk-x", rk_font_black, rk_font_black_end, 40},
    [I16] = {"rk-i", rk_font_icons, rk_font_icons_end, 16},
    [I20] = {"rk-i", rk_font_icons, rk_font_icons_end, 20},   [I26] = {"rk-i", rk_font_icons, rk_font_icons_end, 26},
    [I34] = {"rk-i", rk_font_icons, rk_font_icons_end, 34},   [I44] = {"rk-i", rk_font_icons, rk_font_icons_end, 44},
    [F72X] = {"rk-x", rk_font_black, rk_font_black_end, 72},
};

/* The built-in font comes last: it holds the icons. */
/* A font on the card, if there is one, takes the place of Red Hat Display. It is looked for as fonts/custom.ttf under the music
 * folder, and once for each size. When it is not there, or it can't be read, the one that is built in is used as it was. */
static char custom_font_path[600]; /* empty: none */
static bool custom_font_tried;

const char *draw_custom_font(void)
{
    return custom_font_path;
}

void draw_set_custom_font(const char *path)
{
    snprintf(custom_font_path, sizeof(custom_font_path), "%s", path ? path : "");
    custom_font_tried = false;
    /* The larger ones are loaded on demand, and they have to be made anew too. */
    larger_known = false;
}

static const char *font_source(font_id id)
{
    if (custom_font_path[0] && id < I16)
        return custom_font_path;
    return kinds[id].name;
}

void draw_init(void)
{
    for (int i = 0; i < F_COUNT; ++i) {
        lv_ft_info_t f = {.name = font_source(i), .mem = kinds[i].from, .mem_size = (size_t)(kinds[i].to - kinds[i].from), .weight = (uint16_t)kinds[i].size};
        /* When a custom font is set, it is read from the file, not from memory. */
        if (custom_font_path[0] && i < I16)
            f.mem = NULL, f.mem_size = 0;
        fonts[i] = lv_ft_font_init(&f) ? f.font : NULL;
        if (!fonts[i] && custom_font_path[0]) { /* the custom font didn't work: fall back to what is built in */
            f = (lv_ft_info_t){.name = kinds[i].name, .mem = kinds[i].from, .mem_size = (size_t)(kinds[i].to - kinds[i].from), .weight = (uint16_t)kinds[i].size};
            fonts[i] = lv_ft_font_init(&f) ? f.font : NULL;
        }
        if (fonts[i])
            fonts[i]->fallback = &lv_font_montserrat_20;
    }
}

/* Only for who wants them: opening them takes a moment. */
static void load_larger(void)
{
    static const int sizes[I16] = {[F16] = 19, [F18] = 21, [F18B] = 21, [F21X] = 24, [F22X] = 25};
    bool there = more_letters[0] && file_exists(more_letters);
    larger_known = true;
    for (int i = 0; i < I16; ++i) {
        if (!sizes[i])
            continue;
        lv_ft_info_t f = {.name = kinds[i].name, .mem = kinds[i].from, .mem_size = (size_t)(kinds[i].to - kinds[i].from), .weight = (uint16_t)sizes[i]};
        larger[i] = lv_ft_font_init(&f) ? f.font : NULL;
        if (!larger[i])
            continue;
        larger[i]->fallback = &lv_font_montserrat_20;
        lv_ft_info_t c = {.name = more_letters, .weight = (uint16_t)sizes[i]};
        if (there && lv_ft_font_init(&c)) {
            larger_others[i] = c.font;
            larger_others[i]->fallback = &lv_font_montserrat_20;
            larger[i]->fallback = larger_others[i];
        }
    }
}

void draw_larger(bool on)
{
    if (on && !larger_known)
        load_larger();
    larger_now = on;
}

bool draw_is_larger(void)
{
    return larger_now;
}

void draw_more_letters(const char *cjk)
{
    snprintf(more_letters, sizeof(more_letters), "%s", cjk);
    bool there = file_exists(cjk);
    for (int i = 0; there && i < I16; ++i) {
        lv_ft_info_t f = {.name = cjk, .weight = (uint16_t)kinds[i].size};
        if (!lv_ft_font_init(&f))
            continue;
        others[i] = f.font;
        others[i]->fallback = &lv_font_montserrat_20;
        if (fonts[i])
            fonts[i]->fallback = others[i];
    }
}

void draw_free(void)
{
    for (int i = 0; i < F_COUNT; ++i) {
        if (fonts[i])
            lv_ft_font_destroy(fonts[i]);
        if (others[i])
            lv_ft_font_destroy(others[i]);
        fonts[i] = others[i] = NULL;
    }
    for (int i = 0; i < I16; ++i) {
        if (larger[i])
            lv_ft_font_destroy(larger[i]);
        if (larger_others[i])
            lv_ft_font_destroy(larger_others[i]);
        larger[i] = larger_others[i] = NULL;
    }
    larger_now = larger_known = false;
}

const lv_font_t *font(font_id id)
{
    if (larger_now && id < I16 && larger[id])
        return larger[id];
    return fonts[id] ? fonts[id] : others[id] ? others[id] : id >= F25X ? &lv_font_montserrat_24 : &lv_font_montserrat_14;
}

int tall(font_id id)
{
    return lv_font_get_line_height(font(id));
}

const lv_font_t *font_that_fits(font_id id, const char *s, int w)
{
    const lv_font_t *f = font(id);
    lv_point_t size;
    if (!larger_now)
        return f;
    lv_txt_get_size(&size, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > w) {
        larger_now = false;
        f = font(id);
        larger_now = true;
    }
    return f;
}

lv_color_t rgb(uint32_t c)
{
    return lv_color_hex(c);
}

lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_set_size(o, (lv_coord_t)w, (lv_coord_t)h);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *filled(lv_obj_t *parent, int x, int y, int w, int h, int radius, uint32_t color)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_radius(o, (lv_coord_t)radius, 0);
    lv_obj_set_style_bg_color(o, rgb(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

/* How much of a word fits into one row, in whole letters and at least one of them. */
static size_t fitting(const char *word, size_t length, const lv_font_t *f, int width, int *wide)
{
    uint32_t at = 0, next = 0, letter = _lv_txt_encoded_next(word, &next);
    *wide = 0;
    while (at < length) {
        uint32_t after = next, follower = next < length ? _lv_txt_encoded_next(word, &after) : 0;
        int w = lv_font_get_glyph_width(f, letter, follower);
        if (at && *wide + w > width)
            break;
        *wide += w;
        at = next;
        next = after;
        letter = follower;
    }
    return at < length ? at : length;
}

/* A mark that closes what stands before it, so no row begins with it. Each of them is three bytes long. */
static bool closing(const char *s)
{
    static const char marks[][4] = {"\xE3\x80\x81", "\xE3\x80\x82", "\xE3\x80\x89", "\xE3\x80\x8B", "\xE3\x80\x8D", "\xE3\x80\x8F",
                                    "\xE3\x80\x91", "\xEF\xBC\x81", "\xEF\xBC\x89", "\xEF\xBC\x8C", "\xEF\xBC\x9A", "\xEF\xBC\x9B",
                                    "\xEF\xBC\x9F", "\xE2\x80\xA6", "\xE2\x80\x9D"}; /* 、。〉》」』】！），：；？…” */
    for (size_t i = 0; i < ARRAY_LEN(marks); ++i)
        if (!strncmp(s, marks[i], 3))
            return true;
    return false;
}

static int broken; /* words that the last fill_lines had to break, because no row was wide enough */

/* Greedy lines no wider than width, but a word may stand out of it as long as it fits on the page. Only what is wider than that
 * is broken. Returns how many. */
static int fill_lines(char *out, size_t size, const char *in, const lv_font_t *f, int width, int page)
{
    size_t used = 0;
    int lines = 1, row = 0;
    broken = 0;
    while (*in && used + 2 < size) {
        /* One piece: a word, or a single letter of a script written without spaces. */
        size_t n = 0;
        while (in[n] && in[n] != ' ' && in[n] != '\n') {
            bool wide = (unsigned char)in[n] >= 0xE3 && (unsigned char)in[n] <= 0xE9;
            if (wide && n)
                break;
            ++n;
            while ((in[n] & 0xC0) == 0x80)
                ++n;
            if (wide)
                break;
        }
        while (n && closing(in + n))
            n += 3;
        int wide;
        size_t part = fitting(in, n, f, page, &wide);
        bool goes_on = part < n, space = used && out[used - 1] == ' ';
        n = part;
        broken += goes_on;
        if (row && row + wide > width) {
            if (space)
                --used;
            out[used++] = '\n';
            ++lines;
            row = 0;
        }
        if (used + n + 2 >= size)
            break;
        memcpy(out + used, in, n);
        used += n;
        row += wide;
        in += n;
        if (goes_on) {
            out[used++] = '\n';
            ++lines;
            row = 0;
            continue;
        }
        if (*in == '\n') {
            out[used++] = *in++;
            ++lines;
            row = 0;
        }
        while (*in == ' ' && in[1] == ' ')
            ++in;
        if (*in == ' ') {
            out[used++] = *in++;
            row += lv_font_get_glyph_width(f, ' ', 0);
        }
    }
    out[used] = '\0';
    return lines;
}

int fold_lines(const char *in, const lv_font_t *f, int width)
{
    static char out[1300];
    return fill_lines(out, sizeof(out), in, f, width, width);
}

bool fits(const char *in, const lv_font_t *f, int width, int rows)
{
    return fold_lines(in, f, width) <= rows && !broken;
}

void fold(char *out, size_t size, const char *in, const lv_font_t *f, int width)
{
    int lines = fill_lines(out, size, in, f, width, width), low = width / 2, high = width;
    if (lines == 1)
        return;
    while (high - low > 4) {
        int mid = (low + high) / 2;
        if (fill_lines(out, size, in, f, mid, width) > lines)
            low = mid;
        else
            high = mid;
    }
    fill_lines(out, size, in, f, high, width);
}

lv_obj_t *words(lv_obj_t *parent, int x, int y, int w, int rows, font_id f, uint32_t color, const char *s)
{
    char folded[1300];
    if (rows > 1) {
        fold(folded, sizeof(folded), s, font(f), w);
        s = folded;
    }
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_pos(l, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_set_width(l, (lv_coord_t)w);
    lv_obj_set_style_text_font(l, font(f), 0);
    lv_obj_set_style_text_color(l, rgb(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, rows ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
    lv_label_set_text(l, s);
    if (rows) {
        /* As tall as the text needs, up to the allowed number of lines. */
        lv_point_t size;
        int line = lv_font_get_line_height(font(f));
        lv_txt_get_size(&size, s, font(f), 0, 0, (lv_coord_t)w, LV_TEXT_FLAG_NONE);
        lv_obj_set_height(l, (lv_coord_t)(size.y < line ? line : size.y > rows * line ? rows * line : size.y));
    }
    return l;
}

lv_obj_t *icon(lv_obj_t *parent, const char *symbol, font_id size, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font(size), 0);
    lv_obj_set_style_text_color(l, rgb(color), 0);
    lv_label_set_text(l, symbol);
    lv_obj_center(l);
    return l;
}

void set_words(lv_obj_t *label, const char *s)
{
    if (label && strcmp(lv_label_get_text(label), s))
        lv_label_set_text(label, s);
}

/* ---- things to press ---- */

int travel;

static void button_event(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED)
        lv_obj_set_style_opa(o, LV_OPA_60, 0);
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
        lv_obj_set_style_opa(o, LV_OPA_COVER, 0);
    else if (code == LV_EVENT_CLICKED && travel <= TAP_TRAVEL)
        ((action)(uintptr_t)lv_event_get_user_data(e))((int)(intptr_t)lv_obj_get_user_data(o));
}

lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, action run, int arg)
{
    lv_obj_t *o = box(parent, x, y, w, h);
    lv_obj_set_style_radius(o, (lv_coord_t)(h / 2), 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void *)(intptr_t)arg);
    lv_obj_add_event_cb(o, button_event, LV_EVENT_ALL, (void *)(uintptr_t)run);
    return o;
}

/* A finger covers about 7 mm of the glass, and that is so many pixels. */
#define FINGER 56

/* Beside a small button it is still meant, but not where another one is drawn. */
static void feel(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target(e), *parent = lv_obj_get_parent(o);
    lv_hit_test_info_t *hit = lv_event_get_param(e);
    if (_lv_area_is_point_on(&o->coords, hit->point, 0))
        return;
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(parent); ++i) {
        lv_obj_t *other = lv_obj_get_child(parent, (int32_t)i);
        bool to_press = lv_obj_has_flag(other, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_has_flag(other, LV_OBJ_FLAG_HIDDEN);
        if (other != o && to_press && (lv_obj_get_height(other) < 100 || lv_obj_check_type(other, &lv_btnmatrix_class)) &&
            _lv_area_is_point_on(&other->coords, hit->point, 0))
            hit->res = false;
    }
}

static void feel_further(lv_obj_t *o, int size)
{
    if (size >= FINGER)
        return;
    lv_obj_set_ext_click_area(o, (lv_coord_t)((FINGER - size + 1) / 2));
    lv_obj_add_flag(o, LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_add_event_cb(o, feel, LV_EVENT_HIT_TEST, NULL);
}

lv_obj_t *icon_button(lv_obj_t *parent, int x, int y, int size, const char *symbol, font_id f, uint32_t color, action run, int arg)
{
    lv_obj_t *o = button(parent, x, y, size, size, run, arg);
    feel_further(o, size);
    icon(o, symbol, f, color);
    return o;
}

lv_obj_t *solid(lv_obj_t *o, uint32_t color)
{
    lv_obj_set_style_bg_color(o, rgb(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t *text_button(lv_obj_t *parent, int x, int y, int w, int h, uint32_t back, uint32_t ink, const char *s, action run, int arg)
{
    lv_obj_t *o = button(parent, x, y, w, h, run, arg);
    feel_further(o, h);
    if (back != NO_COLOR)
        solid(o, back);
    lv_obj_center(words(o, 0, 0, w - 16, 1, F18B, ink, s));
    return o;
}

/* ---- pictures ---- */

void picture_set(picture *p, const uint32_t *data, int size, bool clear)
{
    lv_img_cache_invalidate_src(&p->image);
    p->image = (lv_img_dsc_t){.header = {.cf = clear ? LV_IMG_CF_TRUE_COLOR_ALPHA : LV_IMG_CF_TRUE_COLOR, .w = (uint32_t)size & 0x7FF, .h = (uint32_t)size & 0x7FF},
                              .data_size = (uint32_t)(size * size * 4), .data = (const uint8_t *)data};
    if (data) {
        lv_img_set_src(p->obj, &p->image);
        lv_obj_clear_flag(p->obj, LV_OBJ_FLAG_HIDDEN);
    } else
        lv_obj_add_flag(p->obj, LV_OBJ_FLAG_HIDDEN);
}

void picture_create(picture *p, lv_obj_t *parent, int x, int y)
{
    p->obj = lv_img_create(parent);
    lv_obj_set_pos(p->obj, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_add_flag(p->obj, LV_OBJ_FLAG_HIDDEN);
}
