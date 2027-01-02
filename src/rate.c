#include "rate.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* What is between two frames of the song is worked out from the frames around it: each one counts as much as a filter says that lets
 * through what both rates can hold. The new frames fall on only a few different places between the old ones, so the filter is worked
 * out once for each of these. */
static struct {
    unsigned int from, to;
    int up, down;  /* from * up == to * down, and no smaller numbers do */
    int half;      /* so many frames count on each side */
    float *filter; /* 2 * half factors for each of the `up` places */
    float *kept;   /* the frames that still count, two sides each */
    int have, at;  /* how many there are, and where the ones for the next new frame begin */
    int place;     /* it lies place / up of a frame behind the last one on its left */
} now;

#ifdef RK_TEST
atomic_bool test_no_filter; /* as if there were no memory for it */
atomic_int test_filter_ms;  /* as if it took so long to make, for the Disc is slow */
#else
#define test_no_filter false
#endif

/* A Kaiser window as in dsd.c, with 100 dB between what stays and what goes. */
#define SHAPE 10.06
#define DEPTH 100

/* It is made while the end of the song before is heard, so it stops as soon as more makes no difference. */
static double bessel(double x)
{
    double sum = 1, part = 1;
    for (int k = 1; part > sum * 1e-10; ++k) {
        part *= x * x / (4 * k * k);
        sum += part;
    }
    return sum;
}

static bool make_filter(void)
{
    double low = now.from < now.to ? now.from : now.to, keep = fmin(20000, low * 0.4535); /* that much of 44.1 kHz is 20 kHz */
    double fade = (low - 2 * keep) / now.from; /* what lies closer to the middle between the two rates comes back above `keep` at worst */
    now.half = (int)ceil((DEPTH - 8) / (2.285 * 2 * M_PI * fade) / 2);
    int count = 2 * now.half;
#ifdef RK_TEST
    for (uint64_t end = now_ms() + (uint64_t)test_filter_ms; now_ms() < end;) {}
#endif
    now.filter = test_no_filter ? NULL : malloc((size_t)now.up * (size_t)count * sizeof(*now.filter));
    now.kept = malloc((size_t)(count + RATE_MOST) * 2 * sizeof(*now.kept));
    double *h = malloc((size_t)count * sizeof(*h)), whole = bessel(SHAPE);
    for (int p = 0; now.filter && h && p < now.up; ++p) {
        double all = 0;
        for (int i = 0; i < count; ++i) {
            double x = i - now.half + 1 - (double)p / now.up, off = x / now.half, turn = M_PI * low / now.from * x;
            all += h[i] = fabs(off) < 1 ? (x == 0 ? 1 : sin(turn) / turn) * bessel(SHAPE * sqrt(1 - off * off)) / whole : 0;
        }
        for (int i = 0; i < count; ++i)
            now.filter[p * count + i] = (float)(h[i] / all);
    }
    bool ok = now.filter && now.kept && h;
    free(h);
    return ok;
}

bool rate_set(unsigned int from, unsigned int to)
{
    if (!now.filter || now.from != from || now.to != to) {
        rate_free();
        unsigned int a = from, b = to;
        while (b) {
            unsigned int rest = a % b;
            a = b;
            b = rest;
        }
        now.from = from;
        now.to = to;
        now.up = (int)(to / a);
        now.down = (int)(from / a);
        if (!make_filter()) {
            rate_free();
            return false;
        }
    }
    rate_reset();
    return true;
}

void rate_reset(void)
{
    if (!now.kept)
        return;
    now.have = now.half - 1; /* silence before the first one */
    memset(now.kept, 0, (size_t)now.have * 2 * sizeof(*now.kept));
    now.at = now.place = 0;
}

int rate_room(int out)
{
    int64_t n = (int64_t)out * now.down / now.up;
    return n > RATE_MOST ? RATE_MOST : (int)n;
}

static int32_t whole(float v)
{
    return v >= 2147483648.0f ? INT32_MAX : v < -2147483648.0f ? INT32_MIN : (int32_t)lrintf(v);
}

/* All that can be worked out from the frames that are there. */
static int make(int32_t *out)
{
    int n = 0, count = 2 * now.half;
    for (; now.at + count <= now.have; ++n) {
        const float *x = now.kept + now.at * 2, *h = now.filter + now.place * count;
        float l = 0, r = 0, also_l = 0, also_r = 0; /* two at a time, which the processor does faster */
        for (int i = 0; i < count; i += 2, x += 4) {
            l += x[0] * h[i];
            r += x[1] * h[i];
            also_l += x[2] * h[i + 1];
            also_r += x[3] * h[i + 1];
        }
        *out++ = whole(l + also_l);
        *out++ = whole(r + also_r);
        now.place += now.down;
        now.at += now.place / now.up;
        now.place %= now.up;
    }
    int gone = now.at < now.have ? now.at : now.have; /* it may lie ahead of all that is there */
    memmove(now.kept, now.kept + gone * 2, (size_t)(now.have - gone) * 2 * sizeof(*now.kept));
    now.have -= gone;
    now.at -= gone;
    return n;
}

int rate_run(const int32_t *in, int count, int32_t *out)
{
    float *to = now.kept + now.have * 2;
    for (int i = 0; i < count * 2; ++i)
        to[i] = (float)in[i];
    now.have += count;
    return make(out);
}

int rate_end(int32_t *out)
{
    memset(now.kept + now.have * 2, 0, (size_t)now.half * 2 * sizeof(*now.kept));
    now.have += now.half;
    int n = make(out);
    rate_reset();
    return n;
}

void rate_free(void)
{
    free(now.filter);
    free(now.kept);
    memset(&now, 0, sizeof(now));
}
