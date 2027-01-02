#include "cover.h"

#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "guard.h"
#include "jpeg.h"
#include "tags.h"
#include "util.h"

/* stb_image declares a GIF loader that is not built; that is only noticed at the end of the file. */
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
/* A small file can say that it is a small picture and still unpack to hundreds of megabytes. One that
 * may be read as a whole (see ENOUGH) never needs so much at once: eight bytes a pixel. */
#define PICTURE_MOST (20u << 20)
static void *picture_room(void *old, size_t size)
{
    return size > PICTURE_MOST ? NULL : realloc(old, size);
}
#define STBI_MALLOC(size) picture_room(NULL, size)
#define STBI_REALLOC(old, size) picture_room(old, size)
#define STBI_FREE(old) free(old)
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 5000
#include "stb_image.h"
#pragma GCC diagnostic pop

#define MAX_FILE (64 << 20) /* read piece by piece, so this only limits the time */

/* ---- colours ---- */

static double channel(int v)
{
    double c = v / 255.0;
    return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double light(uint32_t c)
{
    return 0.2126 * channel(c >> 16 & 255) + 0.7152 * channel(c >> 8 & 255) + 0.0722 * channel(c & 255);
}

double contrast(uint32_t a, uint32_t b)
{
    double x = light(a), y = light(b);
    return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05);
}

static uint32_t hsl(double h, double s, double l)
{
    uint32_t out = 0;
    static const int shift[] = {0, 8, 4};
    for (int i = 0; i < 3; ++i) {
        double k = fmod(shift[i] + h / 30, 12), a = s * (l < 1 - l ? l : 1 - l);
        double m = fmin(fmin(k - 3, 9 - k), 1);
        int v = (int)lround(255 * (l - a * (m > -1 ? m : -1)));
        out = out << 8 | (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    return out;
}

/* Moves the lightness until the text can be read on this ground. */
static uint32_t readable(double h, double s, double l, double step, uint32_t ground, double least)
{
    uint32_t c = hsl(h, s, l);
    while (contrast(c, ground) < least && l > 0 && l < 1) {
        l += step;
        c = hsl(h, s, l < 0 ? 0 : l > 1 ? 1 : l);
    }
    return c;
}

palette palette_from(const uint8_t *rgb, int pixels, uint64_t seed)
{
    double weight[24] = {0}, total = 0;
    for (int i = 0; i < pixels; ++i) {
        double r = rgb[i * 3] / 255.0, g = rgb[i * 3 + 1] / 255.0, b = rgb[i * 3 + 2] / 255.0;
        double hi = fmax(r, fmax(g, b)), lo = fmin(r, fmin(g, b)), d = hi - lo, l = (hi + lo) / 2;
        if (d < 0.08)
            continue;
        double s = d / (1 - fabs(2 * l - 1) + 1e-9);
        double h = hi == r ? fmod((g - b) / d + 6, 6) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
        int k = (int)(h * 4) % 24;
        double w = s * (1 - fabs(2 * l - 1));
        weight[k] += w;
        total += w;
    }
    int best = 0;
    for (int k = 1; k < 24; ++k)
        if (weight[k] > weight[best])
            best = k;
    bool grey = pixels == 0 ? false : total < pixels * 0.02;
    double h = pixels == 0 ? (double)(seed % 24) * 15 : best * 15 + 7.5, s = grey ? 0.06 : 1;
    palette p;
    p.ground = hsl(h, 0.55 * s, 0.09);
    p.ink = readable(h, s, 0.95, 0.01, p.ground, 12);
    p.dim = readable(h, 0.42 * s, 0.74, 0.01, p.ground, 5);
    p.accent = readable(h, s, 0.75, 0.01, p.ground, 5);
    p.wash = readable(h, 0.55 * s, 0.34, -0.01, 0xFFFFFF, 6);
    return p;
}

/* ---- pictures ---- */

static atomic_bool halt; /* closing the app doesn't wait for a picture */
static bool simple;      /* careful mode: no pictures from the card */

enum { SMALL = 56 }; /* what lists need, kept apart so a long list opens fast */

/* The middle square of a picture as size x size: averaged when it gets smaller, smoothed when it gets larger. */
static void square(const uint8_t *in, int w, int h, uint8_t *out, int size)
{
    int side = w < h ? w : h, left = (w - side) / 2, top = (h - side) / 2;
    if (side == size) { /* already right: the covers that are kept are */
        for (int y = 0; y < size; ++y)
            memcpy(out + y * size * 3, in + ((top + y) * w + left) * 3, (size_t)size * 3);
        return;
    }
    int at[COVER_FULL + 1]; /* where each column begins, or its place times 256 */
    in += (top * w + left) * 3;
    if (side > size) {
        for (int x = 0; x <= size; ++x)
            at[x] = x * side / size;
        for (int y = 0; y < size; ++y) {
            const uint8_t *from = in + at[y] * w * 3;
            int rows = at[y + 1] - at[y];
            for (int x = 0; x < size; ++x, out += 3) {
                int wide = at[x + 1] - at[x];
                uint32_t r = 0, g = 0, b = 0, area = (uint32_t)(wide * rows);
                for (int v = 0; v < rows; ++v)
                    for (const uint8_t *p = from + (v * w + at[x]) * 3, *end = p + wide * 3; p < end; p += 3) {
                        r += p[0];
                        g += p[1];
                        b += p[2];
                    }
                out[0] = (uint8_t)(r / area);
                out[1] = (uint8_t)(g / area);
                out[2] = (uint8_t)(b / area);
            }
        }
        return;
    }
    for (int x = 0; x < size; ++x) {
        int u = (2 * x + 1) * side * 128 / size - 128;
        at[x] = u < 0 ? 0 : u;
    }
    for (int y = 0; y < size; ++y) {
        int y0 = at[y] >> 8, fy = at[y] & 255;
        const uint8_t *over = in + y0 * w * 3, *under = y0 + 1 < side ? over + w * 3 : over;
        for (int x = 0; x < size; ++x, out += 3) {
            int x0 = (at[x] >> 8) * 3, fx = at[x] & 255, x1 = x0 + 3 < side * 3 ? x0 + 3 : x0;
            for (int c = 0; c < 3; ++c) {
                int a = over[x0 + c] * (256 - fx) + over[x1 + c] * fx, b = under[x0 + c] * (256 - fx) + under[x1 + c] * fx;
                out[c] = (uint8_t)((a * (256 - fy) + b * fy) >> 16);
            }
        }
    }
}

/* When memory runs out, the whole Disc stands still, and its watchdog starts it again. So nothing here may come near that:
 * a picture either needs little, or it needs at most ENOUGH and leaves SPARE for the system. */
#define ENOUGH (28.0 * (1 << 20))
#define SPARE (30.0 * (1 << 20))

typedef struct {
    FILE *f;
    size_t left;
} source;

static int source_read(void *user, char *data, int size)
{
    source *s = user;
    size_t n = fread(data, 1, (size_t)size < s->left ? (size_t)size : s->left, s->f);
    s->left -= n;
    return halt ? 0 : (int)n;
}

static void source_skip(void *user, int n)
{
    source *s = user;
    size_t step = n > 0 && (size_t)n < s->left ? (size_t)n : n > 0 ? s->left : 0;
    if (fseeko(s->f, n > 0 ? (off_t)step : n, SEEK_CUR) == 0)
        s->left -= n > 0 ? step : (size_t)n; /* a negative step gives back */
}

static int source_over(void *user)
{
    return ((source *)user)->left == 0 || halt;
}

/* Any kind of picture, but at full size and all in memory. */
static uint8_t *read_whole(FILE *f, off_t at, size_t length, int *w, int *h)
{
    static const stbi_io_callbacks calls = {source_read, source_skip, source_over};
    source s = {f, length};
    int n;
    if (fseeko(f, at, SEEK_SET) || !stbi_info_from_callbacks(&calls, &s, w, h, &n) || *w < 8 || *h < 8)
        return NULL;
    /* Twelve bytes a pixel is what a progressive JPEG takes; a PNG takes up to eight and its file twice. */
    double bytes = (double)*w * *h * 12 + (double)length * 2;
    if (bytes > ENOUGH || memory_free() < bytes + SPARE)
        return NULL;
    guard_step("cover %d x %d as a whole, %u KB", *w, *h, (unsigned int)(length >> 10));
    s.left = length;
    return fseeko(f, at, SEEK_SET) ? NULL : stbi_load_from_callbacks(&calls, &s, w, h, &n, 3);
}

static bool decode(FILE *f, off_t at, size_t length, uint8_t *out)
{
    int w = 0, h = 0, full_w = 0, full_h = 0;
    uint8_t *image = NULL;
    if (length < 20 || memory_free() < SPARE / 2)
        return false;
    guard_soon("cover of %u KB", (unsigned int)(length >> 10));
    if (fseeko(f, at, SEEK_SET) == 0)
        image = jpeg_read(f, length, COVER_FULL, false, &halt, &w, &h, &full_w, &full_h);
    if (!image && !halt)
        image = read_whole(f, at, length, &w, &h);
    if (!image && full_w && !halt && fseeko(f, at, SEEK_SET) == 0) /* a bit soft beats nothing */
        image = jpeg_read(f, length, COVER_FULL, true, &halt, &w, &h, &full_w, &full_h);
    if (image)
        square(image, w, h, out, COVER_FULL);
    else if (!halt)
        note("cover left out: %d x %d, %u KB, %.0f MB free", full_w, full_h, (unsigned int)(length >> 10), memory_free() / 1048576);
    free(image);
    return image != NULL;
}

static bool from_song(const char *path, uint8_t *out)
{
    tags_place p;
    if (!tags_picture(path, MAX_FILE, &p))
        return false;
    FILE *f = p.data ? fmemopen(p.data, p.length, "rb") : fopen(path, "rbe");
    bool ok = f && decode(f, (off_t)p.at, p.length, out);
    if (f)
        fclose(f);
    free(p.data);
    return ok;
}

static bool from_folder(const char *path, uint8_t *out)
{
    static const char *const names[] = {"cover.jpg", "folder.jpg", "Cover.jpg", "Folder.jpg", "front.jpg", "cover.png", "folder.png", "Cover.png", "cover.jpeg"};
    char dir[1024], file[1100];
    path_dir(dir, sizeof(dir), path);
    for (size_t i = 0; i < ARRAY_LEN(names) && !halt; ++i) {
        snprintf(file, sizeof(file), "%s/%s", dir, names[i]);
        FILE *f = fopen(file, "rbe");
        off_t length = f && fseeko(f, 0, SEEK_END) == 0 ? ftello(f) : 0;
        bool ok = length > 0 && length <= MAX_FILE && decode(f, 0, (size_t)length, out);
        if (f)
            fclose(f);
        if (ok)
            return true;
    }
    return false;
}

static int blend(int from, int to, double t)
{
    return (int)(from + (to - from) * t + 0.5);
}

/* Rings around a lamp, in the album's own colours, for albums without a picture. */
static void draw_plain(uint8_t *out, int size, const palette *p, uint64_t seed)
{
    double cx = 0.24 + (double)(seed >> 8 & 63) * 0.008, cy = 0.73 + (double)(seed >> 16 & 31) * 0.006;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            double d = hypot((x + 0.5) / size - cx, (y + 0.5) / size - cy) * 164, band = fmod(d, 22);
            double soft = 164.0 / size, a = d < 26 ? 1 : fmin(1, fmin(band, 6 - band) / soft);
            uint32_t front = d < 26 ? p->ink : p->accent;
            for (int c = 0; c < 3; ++c) {
                int b = (int)((p->accent >> (16 - c * 8) & 255) * 0.36);
                out[(y * size + x) * 3 + c] = (uint8_t)blend(b, (int)(front >> (16 - c * 8) & 255), a < 0 ? 0 : a);
            }
        }
}

static uint32_t *shape(const uint8_t *rgb, int from, int size, double radius)
{
    uint8_t *small = malloc((size_t)(size * size) * 3);
    uint32_t *out = small ? malloc((size_t)(size * size) * 4) : NULL;
    if (out)
        square(rgb, from, from, small, size);
    for (int y = 0; out && y < size; ++y)
        for (int x = 0; x < size; ++x) {
            double half = size / 2.0, dx = fabs(x + 0.5 - half) - (half - radius), dy = fabs(y + 0.5 - half) - (half - radius);
            double edge = radius - hypot(dx > 0 ? dx : 0, dy > 0 ? dy : 0) + 0.5;
            const uint8_t *p = small + (y * size + x) * 3;
            out[y * size + x] = (uint32_t)(255 * (edge < 0 ? 0 : edge > 1 ? 1 : edge)) << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
        }
    free(small);
    return out;
}

static double smooth(double from, double to, double v)
{
    double t = (v - from) / (to - from);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

/* The whole screen: dark at the very top for the arrow, and from the middle down it becomes the ground for the controls. A photo
 * only fades at the bottom. Behind the words of the locked screen the picture can still be made out, and white ones can be read
 * on it, also when it is white itself. */
typedef enum { FADE_SCREEN, FADE_PHOTO, FADE_LOCK } fade_kind;
static uint32_t *fade(const uint8_t *rgb, uint32_t ground, fade_kind kind)
{
    uint32_t *out = malloc(COVER_FULL * COVER_FULL * 4);
    for (int y = 0; out && y < COVER_FULL; ++y) {
        double t = kind == FADE_PHOTO  ? smooth(125, 208, y)
                   : kind == FADE_LOCK ? fmax(0.64 * (1 - smooth(36, 96, y)), 0.68 * smooth(98, 178, y) + 0.2 * smooth(200, 310, y))
                                       : fmax(0.6 * (1 - smooth(10, 105, y)), smooth(50, 190, y) * 0.97);
        uint32_t k = (uint32_t)(t * 256), r = (ground >> 16 & 255) * k, g = (ground >> 8 & 255) * k, b = (ground & 255) * k;
        const uint8_t *p = rgb + y * COVER_FULL * 3;
        uint32_t *o = out + y * COVER_FULL;
        for (int x = 0; x < COVER_FULL; ++x, p += 3)
            o[x] = 0xFF000000 | (p[0] * (256 - k) + r) >> 8 << 16 | (p[1] * (256 - k) + g) >> 8 << 8 | (p[2] * (256 - k) + b) >> 8;
    }
    return out;
}

static bool cached(const char *dir, uint64_t id, const char *kind, uint8_t *data, size_t length, bool store)
{
    char path[700];
    snprintf(path, sizeof(path), "%s/%016llx.%s", dir, (unsigned long long)id, kind);
    if (store)
        return write_file(path, data, length);
    size_t n = 0;
    char *old = read_file(path, length, &n);
    bool ok = old && n == length;
    if (ok)
        memcpy(data, old, length);
    free(old);
    return ok;
}

cover *cover_make(const char *path, uint64_t id, const char *cache_dir, bool big)
{
    enum { FULL_BYTES = COVER_FULL * COVER_FULL * 3, SMALL_BYTES = SMALL * SMALL * 3 };
    uint8_t *full = NULL, small[SMALL_BYTES];
    cover *c = calloc(1, sizeof(*c));
    bool have = cached(cache_dir, id, "kecil", small, SMALL_BYTES, false);
    if (c && (big || !have) && (full = malloc(FULL_BYTES))) {
        bool ready = cached(cache_dir, id, "besar", full, FULL_BYTES, false);
        if (!ready) {
            ready = !simple && (from_song(path, full) || from_folder(path, full));
            if (ready)
                cached(cache_dir, id, "besar", full, FULL_BYTES, true);
        }
        if (ready && !have) {
            square(full, COVER_FULL, COVER_FULL, small, SMALL);
            cached(cache_dir, id, "kecil", small, SMALL_BYTES, true);
        }
        have = ready;
    }
    if (!c || ((big || !have) && !full)) {
        free(full);
        free(c);
        return NULL;
    }
    c->colors = palette_from(small, have ? SMALL * SMALL : 0, id);
    if (!have) {
        draw_plain(small, SMALL, &c->colors, id);
        if (big)
            draw_plain(full, COVER_FULL, &c->colors, id);
    }
    c->thumb = shape(small, SMALL, COVER_THUMB, 8);
    c->dot = shape(small, SMALL, COVER_DOT, COVER_DOT / 2.0);
    if (big) {
        c->full = fade(full, c->colors.ground, FADE_SCREEN);
        c->mid = shape(full, COVER_FULL, COVER_MID, 12);
    }
    free(full);
    if (!c->thumb || !c->dot || (big && (!c->full || !c->mid))) {
        cover_free(c);
        return NULL;
    }
    return c;
}

void cover_free(cover *c)
{
    if (!c)
        return;
    free(c->full);
    free(c->mid);
    free(c->thumb);
    free(c->dot);
    free(c);
}

/* ---- loading in the background ---- */

typedef struct {
    struct {
        uint64_t id, used;
        cover *c;
    } slots[SMALL_COVERS + 2];
    int room;
    cover_job wanted[SMALL_COVERS];
    int count;
} pool;
static pool pools[2]; /* small, big */
static uint64_t turn;
static char cache[600];
static bool quit, running;
static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static void (*notify)(void);

static int slot_of(const pool *p, uint64_t id)
{
    for (int i = 0; i < p->room; ++i)
        if (p->slots[i].c && p->slots[i].id == id)
            return i;
    return -1;
}

static int next_job(const pool *p)
{
    for (int i = 0; i < p->count; ++i)
        if (p->wanted[i].id && slot_of(p, p->wanted[i].id) < 0)
            return i;
    return -1;
}

/* Pictures of older versions had other sizes. */
static void clear_old(void)
{
    DIR *d = opendir(cache);
    struct dirent *e;
    while (d && (e = readdir(d)))
        if (strlen(e->d_name) == 20 && has_ext(e->d_name, "rgb")) {
            char path[900];
            snprintf(path, sizeof(path), "%s/%s", cache, e->d_name);
            unlink(path);
        }
    if (d)
        closedir(d);
}

static void *run(void *unused)
{
    (void)unused;
    if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10)) /* pictures wait, the finger doesn't */
        note("covers run at normal priority");
    clear_old();
    pthread_mutex_lock(&lock);
    while (!quit) {
        pool *p = &pools[1];
        /* The first big one is on the screen now; the other big ones can wait for the list. */
        int next = next_job(p);
        if (next != 0 && next_job(&pools[0]) >= 0)
            next = next_job(p = &pools[0]);
        if (next < 0) {
            pthread_cond_wait(&wake, &lock);
            continue;
        }
        cover_job job = p->wanted[next];
        pthread_mutex_unlock(&lock);
        cover *c = cover_make(job.path, job.id, cache, p == &pools[1]);
        pthread_mutex_lock(&lock);
        int empty = -1;
        for (int i = 0; i < p->room; ++i)
            if (!p->slots[i].c)
                empty = i;
        bool still = false;
        for (int i = 0; i < p->count; ++i)
            if (p->wanted[i].id == job.id) {
                still = true;
                if (!c)
                    p->wanted[i].id = 0; /* out of memory: don't try for ever */
            }
        if (c && still && empty >= 0) {
            p->slots[empty].id = job.id;
            p->slots[empty].used = ++turn;
            p->slots[empty].c = c;
            pthread_mutex_unlock(&lock);
            if (notify)
                notify();
            pthread_mutex_lock(&lock);
        } else
            cover_free(c);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

bool covers_start(const char *cache_dir, bool careful, void (*changed)(void))
{
    simple = careful;
    snprintf(cache, sizeof(cache), "%s", cache_dir);
    make_dirs(cache_dir);
    notify = changed;
    quit = halt = false;
    pools[0].room = SMALL_COVERS + 2;
    pools[1].room = BIG_COVERS;
    pools[0].count = pools[1].count = 0;
    running = pthread_create(&thread, NULL, run, NULL) == 0;
    return running;
}

void covers_stop(void)
{
    if (!running)
        return;
    halt = true;
    pthread_mutex_lock(&lock);
    quit = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    pthread_join(thread, NULL);
    running = halt = false;
    for (int k = 0; k < 2; ++k)
        for (int i = 0; i < pools[k].room; ++i) {
            cover_free(pools[k].slots[i].c);
            pools[k].slots[i].c = NULL;
        }
}

void covers_want(bool big, const cover_job *jobs, int count)
{
    pool *p = &pools[big];
    int most = big ? BIG_COVERS : SMALL_COVERS;
    pthread_mutex_lock(&lock);
    p->count = 0;
    for (int i = 0; i < count && p->count < most; ++i) {
        bool twice = false;
        for (int k = 0; k < p->count; ++k)
            twice |= p->wanted[k].id == jobs[i].id;
        if (jobs[i].id && !twice)
            p->wanted[p->count++] = jobs[i];
    }
    int missing = 0, empty = 0;
    for (int i = 0; i < p->count; ++i) {
        int s = slot_of(p, p->wanted[i].id);
        if (s >= 0)
            p->slots[s].used = ++turn;
        else
            ++missing;
    }
    for (int i = 0; i < p->room; ++i)
        empty += !p->slots[i].c;
    for (; empty < missing; ++empty) {
        int oldest = -1;
        for (int i = 0; i < p->room; ++i) {
            bool keep = false;
            for (int k = 0; k < p->count; ++k)
                keep |= p->wanted[k].id == p->slots[i].id;
            if (p->slots[i].c && !keep && (oldest < 0 || p->slots[i].used < p->slots[oldest].used))
                oldest = i;
        }
        if (oldest < 0)
            break;
        cover_free(p->slots[oldest].c);
        p->slots[oldest].c = NULL;
    }
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

uint32_t *cover_photo(uint64_t id, uint32_t ground)
{
    enum { BYTES = COVER_FULL * COVER_FULL * 3 };
    uint8_t *full = malloc(BYTES);
    uint32_t *out = full && cached(cache, id, "besar", full, BYTES, false) ? fade(full, ground, FADE_PHOTO) : NULL;
    free(full);
    return out;
}

/* The picture as it is; the one on the screen, faded, where none is kept. */
static uint8_t *whole(uint64_t id, const cover *c)
{
    enum { BYTES = COVER_FULL * COVER_FULL * 3 };
    uint8_t *raw = malloc(BYTES);
    if (raw && !cached(cache, id, "besar", raw, BYTES, false))
        for (int i = 0; i < COVER_FULL * COVER_FULL; ++i)
            for (int k = 0; k < 3; ++k)
                raw[i * 3 + k] = (uint8_t)(c->full[i] >> (16 - k * 8));
    return raw;
}

uint32_t *cover_face(uint64_t id, const cover *c)
{
    uint8_t *raw = whole(id, c);
    uint32_t *out = raw ? fade(raw, c->colors.ground, FADE_LOCK) : NULL;
    free(raw);
    return out;
}

enum { SPOTS = 9 }; /* what is left of the picture, before it is drawn large again */

/* No brighter to the eye than a grey of 84, so white words can be read anywhere on it. A full red or pink is brighter than its
 * numbers look, therefore the squares. */
static void subdue(int *rgb)
{
    double bright = sqrt((rgb[0] * rgb[0] * 54 + rgb[1] * rgb[1] * 183 + rgb[2] * rgb[2] * 19) / 256.0), most = 84;
    for (int c = 0; bright > most && c < 3; ++c)
        rgb[c] = (int)(rgb[c] * most / bright);
}

/* Drawn large again in soft curves (cubic B-splines), so nothing of the spots can be made out, and darker towards the rim, which
 * gives depth even to a white cover. Noise finer than one step of colour keeps wide dark areas free of bands. */
static uint32_t *out_of_focus(const uint8_t *few)
{
    static const int half = COVER_FULL / 2;
    int from[COVER_FULL], share[COVER_FULL][4];
    uint16_t (*wide)[COVER_FULL * 3] = malloc(SPOTS * sizeof(*wide)); /* one row of pixels for each row of spots, times 256 */
    uint32_t *out = wide ? malloc(COVER_FULL * COVER_FULL * 4) : NULL, noise = 1;
    for (int i = 0; i < COVER_FULL; ++i) {
        double v = (i + 0.5) * SPOTS / COVER_FULL - 0.5, t = v - floor(v);
        from[i] = (int)floor(v) - 1;
        share[i][0] = (int)lround((1 - t) * (1 - t) * (1 - t) * 256 / 6);
        share[i][2] = (int)lround((-3 * t * t * t + 3 * t * t + 3 * t + 1) * 256 / 6);
        share[i][3] = (int)lround(t * t * t * 256 / 6);
        share[i][1] = 256 - share[i][0] - share[i][2] - share[i][3]; /* never small, so what rounding leaves over can't take it below 0 */
    }
    for (int y = 0; out && y < SPOTS; ++y)
        for (int x = 0; x < COVER_FULL; ++x)
            for (int k = 0; k < 3; ++k) {
                int sum = 0;
                for (int j = 0; j < 4; ++j) {
                    int spot = from[x] + j;
                    sum += share[x][j] * few[(y * SPOTS + (spot < 0 ? 0 : spot >= SPOTS ? SPOTS - 1 : spot)) * 3 + k];
                }
                wide[y][x * 3 + k] = (uint16_t)sum;
            }
    for (int y = 0; out && y < COVER_FULL; ++y) {
        const uint16_t *row[4];
        for (int j = 0; j < 4; ++j) {
            int spot = from[y] + j;
            row[j] = wide[spot < 0 ? 0 : spot >= SPOTS ? SPOTS - 1 : spot];
        }
        const uint16_t *a = row[0], *b = row[1], *c = row[2], *d = row[3];
        uint32_t s0 = (uint32_t)share[y][0], s1 = (uint32_t)share[y][1], s2 = (uint32_t)share[y][2], s3 = (uint32_t)share[y][3], *o = out + y * COVER_FULL;
        int high = (y - half) * (y - half);
        for (int x = 0; x < COVER_FULL; ++x) {
            int away = ((x - half) * (x - half) + high) * 256 / (half * half);
            away = away > 256 ? 256 : away;
            uint32_t light = 256 - (uint32_t)(away * away * 120 >> 16);
            noise = noise * 1664525u + 1013904223u;
            uint32_t grain = noise >> 8, r = s0 * a[0] + s1 * b[0] + s2 * c[0] + s3 * d[0], g = s0 * a[1] + s1 * b[1] + s2 * c[1] + s3 * d[1];
            uint32_t bl = s0 * a[2] + s1 * b[2] + s2 * c[2] + s3 * d[2];
            a += 3, b += 3, c += 3, d += 3;
            *o++ = 0xFF000000 | (r * light + grain) >> 24 << 16 | (g * light + grain) >> 24 << 8 | (bl * light + grain) >> 24;
        }
    }
    free(wide);
    return out;
}

bool cover_scene_make(uint64_t id, const cover *c, int disc, cover_scene *out)
{
    uint8_t *raw = whole(id, c), few[SPOTS * SPOTS * 3];
    memset(out, 0, sizeof(*out));
    if (!raw)
        return false;
    square(raw, COVER_FULL, COVER_FULL, few, SPOTS);
    long sum[3] = {0};
    for (int i = 0; i < SPOTS * SPOTS; ++i) {
        int spot[3] = {few[i * 3], few[i * 3 + 1], few[i * 3 + 2]};
        subdue(spot);
        for (int k = 0; k < 3; ++k) {
            few[i * 3 + k] = (uint8_t)spot[k];
            sum[k] += spot[k];
        }
    }
    out->mean = (uint32_t)(sum[0] / (SPOTS * SPOTS)) << 16 | (uint32_t)(sum[1] / (SPOTS * SPOTS)) << 8 | (uint32_t)(sum[2] / (SPOTS * SPOTS));
    out->back = out_of_focus(few);
    if (disc)
        out->disc = shape(raw, COVER_FULL, disc, disc / 2.0);
    free(raw);
    if (out->back && (!disc || out->disc))
        return true;
    cover_scene_free(out);
    return false;
}

void cover_scene_free(cover_scene *s)
{
    free(s->back);
    free(s->disc);
    memset(s, 0, sizeof(*s));
}

const cover *covers_get(bool big, uint64_t id)
{
    pthread_mutex_lock(&lock);
    int s = id ? slot_of(&pools[big], id) : -1;
    const cover *c = s < 0 ? NULL : pools[big].slots[s].c;
    pthread_mutex_unlock(&lock);
    return c;
}
