#include "autoeq.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "util.h"

#define FILE_MOST (64 << 10) /* AutoEQ files are a few hundred bytes; this is plenty and still small */
#define THE_BANDS 10         /* as many as the equalizer has */
#define GAIN_MOST 24.0

typedef struct {
    char name[80];
    eq_curve curve;
    bool okay;
} imported;

static imported list[AUTOEQ_MOST];
static int count;

void autoeq_stop(void)
{
    memset(list, 0, sizeof(list));
    count = 0;
}

/* The ten places the equalizer knows, 31.25 Hz to 16 kHz. */
static double band_hz(int i)
{
    return 31.25 * (double)(1 << i);
}

static double limit_gain(double g)
{
    return g > GAIN_MOST ? GAIN_MOST : g < -GAIN_MOST ? -GAIN_MOST : g;
}

/* "Filter 1: ON PK Fc 105 Hz Gain 5.5 dB Q 0.70", and the same with a shelf, which has no Q of its own. */
static bool read_filter(const char *row, double *hz, double *gain, double *q)
{
    int number;
    char on[8] = "", kind[8] = "";
    double f, g, sharp = 0.7;
    if (sscanf(row, "Filter %d: %7s %7s Fc %lf Hz Gain %lf dB Q %lf", &number, on, kind, &f, &g, &sharp) < 6) {
        sharp = 0.7; /* a shelf says how steep it is in another way, and it is taken as a wide peak */
        if (sscanf(row, "Filter %d: %7s %7s Fc %lf Hz Gain %lf dB", &number, on, kind, &f, &g) < 5)
            return false;
    }
    if (number < 0 || strncasecmp(on, "ON", 2))
        return false;
    if (strncasecmp(kind, "PK", 2) && strncasecmp(kind, "LS", 2) && strncasecmp(kind, "HS", 2) && strncasecmp(kind, "LP", 2) &&
        strncasecmp(kind, "HP", 2))
        return false;
    if (!isfinite(f) || !isfinite(g) || f < 20 || f > 20000 || g <= -GAIN_MOST || g >= GAIN_MOST)
        return false;
    if (!isfinite(sharp) || sharp < 0.1 || sharp > 10)
        sharp = 0.7;
    *hz = f;
    *gain = g;
    *q = sharp;
    return true;
}

/* "GraphicEQ: 20 -3.2; 21 -3.1; ...": read where the curve stands at the equalizer's places. */
static bool read_graphic(const char *row, eq_curve *out)
{
    double hz[512], gain[512];
    int n = 0;
    const char *p = strchr(row, ':');
    if (!p)
        return false;
    ++p;
    while (n < (int)ARRAY_LEN(hz) && *p) {
        while (*p == ' ' || *p == ';')
            ++p;
        char *end = NULL;
        double f = strtod(p, &end);
        if (end == p)
            break;
        p = end;
        while (*p == ' ')
            ++p;
        double g = strtod(p, &end);
        if (end == p)
            break;
        p = end;
        if (isfinite(f) && isfinite(g) && f > 0 && g > -GAIN_MOST && g < GAIN_MOST) {
            hz[n] = f;
            gain[n++] = g;
        }
    }
    if (n < 2)
        return false;
    /* Between two of its points the curve is taken to be straight in the way it is drawn: by the octave. */
    out->count = THE_BANDS;
    for (int i = 0; i < THE_BANDS; ++i) {
        double f = band_hz(i), g = gain[0];
        if (f <= hz[0])
            g = gain[0];
        else if (f >= hz[n - 1])
            g = gain[n - 1];
        else
            for (int k = 1; k < n; ++k)
                if (hz[k] >= f) {
                    double span = log(hz[k]) - log(hz[k - 1]);
                    double part = span > 0 ? (log(f) - log(hz[k - 1])) / span : 0;
                    g = gain[k - 1] + part * (gain[k] - gain[k - 1]);
                    break;
                }
        out->bands[i].hz = f;
        out->bands[i].gain = limit_gain(g);
        out->bands[i].q = 1.41;
    }
    return true;
}

/* One file, as far as the equalizer can follow it. */
static bool read_curve(const char *data, eq_curve *out)
{
    memset(out, 0, sizeof(*out));
    if (strstr(data, "GraphicEQ")) {
        const char *row = strstr(data, "GraphicEQ");
        if (!row || !read_graphic(row, out))
            return false;
        const char *pre = strstr(data, "Preamp:");
        if (pre)
            sscanf(pre, "Preamp: %lf", &out->preamp);
        out->preamp = limit_gain(out->preamp);
        return true;
    }
    const char *pre = strstr(data, "Preamp:");
    if (pre) {
        double p = 0;
        if (sscanf(pre, "Preamp: %lf", &p) == 1 && isfinite(p))
            out->preamp = limit_gain(p);
    }
    int bands = 0;
    const char *row = data;
    while (*row && bands < THE_BANDS) {
        const char *end = strchr(row, '\n');
        char line[200];
        size_t n = end ? (size_t)(end - row) : strlen(row);
        if (n >= sizeof(line))
            n = sizeof(line) - 1;
        memcpy(line, row, n);
        line[n] = '\0';
        double hz, gain, q;
        if (read_filter(line, &hz, &gain, &q)) {
            out->bands[bands].hz = hz;
            out->bands[bands].gain = gain;
            out->bands[bands++].q = q;
        }
        if (!end)
            break;
        row = end + 1;
    }
    out->count = bands;
    return bands > 0;
}

static int compare_name(const void *pa, const void *pb)
{
    return strcasecmp(((const imported *)pa)->name, ((const imported *)pb)->name);
}

void autoeq_scan(const char *root)
{
    autoeq_stop();
    if (!root || !*root)
        return;
    char folder[700];
    snprintf(folder, sizeof(folder), "%s/eq", root);
    DIR *dir = opendir(folder);
    if (!dir)
        return;
    struct dirent *e;
    while ((e = readdir(dir)) && count < AUTOEQ_MOST) {
        if (e->d_name[0] == '.' || !has_ext(e->d_name, "txt"))
            continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
        char *data = read_file(path, FILE_MOST, NULL);
        if (!data)
            continue;
        imported one = {0};
        path_stem(one.name, sizeof(one.name), e->d_name);
        one.okay = read_curve(data, &one.curve);
        free(data);
        if (one.okay)
            list[count++] = one;
    }
    closedir(dir);
    qsort(list, (size_t)count, sizeof(list[0]), compare_name);
    if (count)
        note("eq: %d curves from the card", count);
}

int autoeq_count(void)
{
    return count;
}

const char *autoeq_name(int i)
{
    return i >= 0 && i < count ? list[i].name : "";
}

bool autoeq_curve(int i, eq_curve *out)
{
    if (i < 0 || i >= count || !list[i].okay)
        return false;
    *out = list[i].curve;
    return true;
}
