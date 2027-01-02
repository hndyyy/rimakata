#include "face.h"

#include <math.h>
#include <stdlib.h>

#include "draw.h"

enum { SIZE = 360, MIDDLE = SIZE / 2 };

/* ---- the record ---- */

#define GROOVES_FROM 84 /* between the label and these it is smooth, */
#define GROOVES_TO 171  /* and so it is at the rim */

/* How bright each ring is, before any light falls on it. Neighbours differ only a little, or the rings would make patterns of their own. */
static void rings(double *level)
{
    static const int pauses[] = {106, 121, 139, 155}; /* between the songs */
    double rough[MIDDLE + 2];
    unsigned int seed = 33;
    for (int r = 0; r < MIDDLE + 2; ++r) {
        seed = seed * 1103515245 + 12345;
        rough[r] = r < GROOVES_FROM || r > GROOVES_TO ? 0 : 1 + (seed >> 16 & 7);
    }
    for (int r = 0; r < MIDDLE + 2; ++r)
        level[r] = r && r < MIDDLE + 1 ? (rough[r - 1] + 2 * rough[r] + rough[r + 1]) / 4 : 0;
    for (size_t i = 0; i < sizeof(pauses) / sizeof(*pauses); ++i)
        level[pauses[i]] = level[pauses[i] + 1] = 0;
}

/* Two lamps, each seen on both sides of the middle. */
static double shine(double x, double y)
{
    double a = x * 0.79 - y * 0.613, b = x * 0.469 + y * 0.883;
    a *= a, b *= b;
    for (int i = 0; i < 3; ++i) /* to the 16th: a narrow fan */
        a *= a, b *= b;
    return a + b * b * 0.4;
}

uint32_t *face_record(void)
{
    uint32_t *out = malloc(SIZE * SIZE * sizeof(*out)), noise = 1;
    double level[MIDDLE + 2];
    rings(level);
    for (int i = 0; out && i < SIZE * SIZE; ++i) {
        double x = i % SIZE - MIDDLE, y = i / SIZE - MIDDLE, r = hypot(x, y), v = 0;
        if (r < MIDDLE + 1) {
            int in = (int)r;
            double groove = level[in] + (level[in + 1] - level[in]) * (r - in);
            v = 13 + groove * 1.5 + (r > FACE_LABEL / 2.0 ? shine(x / r, y / r) * (16 + groove * 5) : 0);
        }
        noise = noise * 1664525 + 1013904223;
        int grey = (int)(v + (noise >> 24) / 256.0); /* without it, wide bands would show where the light fades */
        out[i] = 0xFF000000 | (uint32_t)grey << 16 | (uint32_t)grey << 8 | (uint32_t)(grey + 1);
    }
    return out;
}

/* ---- the hands ---- */

static int shown_hour, shown_minute; /* there is only one dial at a time */

static lv_point_t at(const lv_obj_t *dial, double turn, int from_middle)
{
    return (lv_point_t){(lv_coord_t)(dial->coords.x1 + MIDDLE + lround(sin(turn * 2 * M_PI) * from_middle)),
                        (lv_coord_t)(dial->coords.y1 + MIDDLE - lround(cos(turn * 2 * M_PI) * from_middle))};
}

static void stroke(lv_event_t *e, double turn, int from, int to, int width, uint32_t color, lv_opa_t opa)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = rgb(color);
    d.width = (lv_coord_t)width;
    d.opa = opa;
    d.round_start = d.round_end = 1;
    lv_point_t a = at(lv_event_get_target(e), turn, from), b = at(lv_event_get_target(e), turn, to);
    lv_draw_line(lv_event_get_draw_ctx(e), &d, &a, &b);
}

/* What opens the screen stands at six, so there is no mark. */
static void draw_dial(lv_event_t *e)
{
    for (int i = 0; i < 12; ++i)
        if (i != 6)
            stroke(e, i / 12.0, i % 3 ? 161 : 155, 166, i % 3 ? 2 : 4, 0xFFFFFF, i % 3 ? 130 : 230);
    double hour = (shown_hour % 12 + shown_minute / 60.0) / 12, minute = shown_minute / 60.0;
    /* A dark edge keeps them apart where they cross. */
    stroke(e, hour, 0, 74, 13, 0x000000, 70);
    stroke(e, hour, 0, 74, 9, 0xFFFFFF, LV_OPA_COVER);
    stroke(e, minute, 0, 120, 10, 0x000000, 70);
    stroke(e, minute, 0, 120, 6, 0xFFFFFF, LV_OPA_COVER);
}

lv_obj_t *face_dial(lv_obj_t *parent)
{
    lv_obj_t *o = box(parent, 0, 0, SIZE, SIZE);
    lv_obj_add_event_cb(o, draw_dial, LV_EVENT_DRAW_MAIN, NULL);
    filled(o, MIDDLE - 8, MIDDLE - 8, 17, 17, 8, 0xFFFFFF);
    filled(o, MIDDLE - 3, MIDDLE - 3, 7, 7, 3, 0x000000);
    return o;
}

void face_hands(lv_obj_t *dial, int hour, int minute)
{
    if (hour == shown_hour && minute == shown_minute)
        return;
    shown_hour = hour;
    shown_minute = minute;
    lv_obj_invalidate(dial);
}
