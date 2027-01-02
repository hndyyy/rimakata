#ifndef RK_COVER_H
#define RK_COVER_H

#include <stdbool.h>
#include <stdint.h>

#define COVER_FULL 360
#define COVER_MID 116
#define COVER_THUMB 52
#define COVER_DOT 44

typedef struct {
    uint32_t ground, ink, dim, accent; /* 0xRRGGBB */
    uint32_t wash;                     /* behind the lyrics: more colour than ground, still readable */
} palette;

/* ARGB, already cut to shape. `full` fades into the ground at the bottom and has no transparent parts. */
typedef struct {
    uint32_t *full, *mid; /* only in big ones */
    uint32_t *thumb, *dot;
    palette colors;
} cover;

typedef struct {
    uint64_t id;     /* 0: empty */
    char path[1024]; /* a song of the album */
} cover_job;

#define BIG_COVERS 3
#define SMALL_COVERS 14

/* careful: draws covers instead of reading pictures, except those kept from before. */
bool covers_start(const char *cache_dir, bool careful, void (*changed)(void));
void covers_stop(void);
/* Loads these, most wanted first, and forgets the least recent others. Pointers to those are gone then. */
void covers_want(bool big, const cover_job *jobs, int count);
/* NULL while loading. Stays as long as it is wanted. */
const cover *covers_get(bool big, uint64_t id);

/* The picture with only its lowest part fading into the ground, to be photographed. Caller frees; NULL when none is kept. */
uint32_t *cover_photo(uint64_t id, uint32_t ground);

/* The whole picture for the locked screen, dark where the words stand: at the very top and below the middle. Caller frees. */
uint32_t *cover_face(uint64_t id, const cover *c);

/* For the locked screen and behind the lyrics: the whole picture far out of focus and dark enough for white words, its
 * average colour, and the picture as a round disc of this size (0: none). False without memory. Free both. */
typedef struct {
    uint32_t *back, *disc;
    uint32_t mean;
} cover_scene;
bool cover_scene_make(uint64_t id, const cover *c, int disc, cover_scene *out);
void cover_scene_free(cover_scene *s);

/* Parts, open for testing. */
cover *cover_make(const char *path, uint64_t id, const char *cache_dir, bool big);
void cover_free(cover *c);
palette palette_from(const uint8_t *rgb, int pixels, uint64_t seed);
double contrast(uint32_t a, uint32_t b);

#endif
