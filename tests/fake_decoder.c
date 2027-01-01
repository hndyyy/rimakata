/* Stand-in for /usr/lib/libfiio_decoder.so, as strict as the real one turned out to be: one song at a time, started
 * and shut down for each song, from one thread, and a "Simple" call that tells nothing. A "song" holds the text
 *   FAKE rate=48000 ms=200000 broken=1 cut=5000 channels=1 norate=1 flaky=1 start=1 pairs=1 wait=900
 * one field per line, usually behind a real FLAC header (see fake_song.h).
 * Each sample holds its own frame number, so tests can prove nothing is lost or repeated. */
#define MAKE_NEW_FIIO_DECODER
#include "fiio_decoder.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RULE(x) do { if (!(x)) { fprintf(stderr, "decoder rule broken: %s (%s)\n", #x, __func__); abort(); } } while (0)
typedef struct { long rate, ms, broken, cut, gain, channels, norate, flaky, start, pairs, wait; } song;

static int load(const char *path, song *s)
{
    *s = (song){.rate = 48000, .channels = 2};
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    static char data[2 << 20];
    size_t n = fread(data, 1, sizeof(data) - 1, f);
    fclose(f);
    data[n] = 0;
    char *row = memmem(data, n, "FAKE\n", 5);
    if (!row) return -1;
    struct { const char *name; long *value; } fields[] = {{"rate", &s->rate}, {"ms", &s->ms}, {"broken", &s->broken}, {"cut", &s->cut}, {"gain", &s->gain},
        {"channels", &s->channels}, {"norate", &s->norate}, {"flaky", &s->flaky}, {"start", &s->start}, {"pairs", &s->pairs}, {"wait", &s->wait}};
    while ((row = strchr(row, '\n')) && *++row)
        for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i) {
            size_t k = strlen(fields[i].name);
            if (!strncmp(row, fields[i].name, k) && row[k] == '=') *fields[i].value = atol(row + k + 1);
        }
    return s->broken ? -1 : 0;
}

int fake_decoder_asked; /* how many songs it was started for */
static int started, playing, sought, opens;
static char open_now[1024]; /* when the card is taken out, reading on fails, as on the Disc */
static pthread_t owner;
static song s;
static long long at, end;
#define MINE RULE(started && pthread_equal(owner, pthread_self()))

void wzInitAllFileHandle(void) { ++fake_decoder_asked; RULE(!started); started = 1; owner = pthread_self(); }
void WzCloseAllFileHandle(void) { MINE; RULE(!playing); started = 0; }

int GetAudioMediaInfoSimple(char *p, struct MediaInfo **m) { (void)p; *m = calloc(1, sizeof(**m)); return 1; }
int GetAudioMediaInfo(char *path, struct MediaInfo **out)
{
    MINE; RULE(!playing);
    song t;
    if (load(path, &t)) return -1;
    struct MediaInfo *m = calloc(1, sizeof(*m));
    m->sampleRate = t.norate ? 0 : (int)t.rate;
    m->channels = t.norate ? 0 : (int)t.channels;
    m->bit_per_sample = 16;
    m->duration = (int)t.ms;
    m->title = strdup("x");
    m->replaygain_track_gain = (float)t.gain;
    *out = m;
    return 1;
}
int AudioCodecOpen(char *path, char *mode, char *suffix, int target)
{
    MINE; RULE(!playing && !mode && !suffix && !target);
    if (load(path, &s)) return -1;
    snprintf(open_now, sizeof(open_now), "%s", path);
    playing = 1; at = 0; sought = 0; ++opens; if (s.wait) usleep((useconds_t)s.wait * 1000);
    end = (long long)(s.cut ? s.cut : s.ms) * s.rate / 1000;
    return 0;
}
int AudioCodecClose(int h) { MINE; RULE(h == 0 && playing); playing = 0; return 0; }
int AudioCodecSeek(int h, double p)
{
    MINE; RULE(h == 0 && playing);
    at = (long long)(p / 1000 * (double)s.rate + 0.5);
    if (at > end) at = end;
    sought = 1;
    return 0;
}
int AudioCodecRead(int h, char *buffer, int size)
{
    MINE; RULE(h == 0 && playing && size <= 4096);
    static int hiccup;
    if (++hiccup % 37 == 0) return 0;
    if (hiccup % 8 == 0 && access(open_now, R_OK)) return -1;
    if ((s.flaky && opens % 2) || (s.start && sought && at == 0) || at >= end) return -1;
    int one = s.channels == 1 && !s.pairs, n = size / (one ? 4 : 8), *o = (int *)buffer;
    if (n > end - at) n = (int)(end - at);
    for (int i = 0; i < n; ++i, ++at) { if (one) o[i] = (int)at; else o[i * 2] = o[i * 2 + 1] = (int)at; }
    return n * (one ? 4 : 8);
}
