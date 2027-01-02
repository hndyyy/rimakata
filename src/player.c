#include "player.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "audio_out.h"
#include "decoder.h"
#include "eq.h"
#include "guard.h"
#include "rate.h"
#include "util.h"

#define BLOCK 2048
#ifndef SLEEP_AFTER_MS
#define SLEEP_AFTER_MS 20000
#endif

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake;
static bool running;
static void (*notify)(void);

/* Requests from the UI, newest wins. */
static struct {
    bool quit, play, seek, pause_set, paused;
    char path[1024];
    int32_t position_ms;
    unsigned int serial;
} ask;
static char next_path[1024];
static bool next_told; /* since the decoder left the last song */

/* What the UI sees. The position is stamped so it can be carried forward between updates. */
static player_status seen;
static uint64_t seen_at;
static int32_t seen_limit_ms;

/* Owned by the player thread. */
static struct {
    bool open;
    bool remade, narrow;  /* a DSD song: whether it was opened with the lower rate */
    ao_kind way;          /* and for which way out */
    char follows[1024];   /* the song it was told comes next */
    unsigned int rate, out_rate, step; /* step: whole-number upsampling for unusual rates */
    bool fitted;                       /* or it is changed to the only rate the headphones take */
    int64_t base, written;             /* frames at out_rate */
    float gain;
    int32_t last[2];
    int32_t *recent; /* what is still in the output buffer, to play again after a pause */
    unsigned int recent_size, recent_at, replay;
    bool done;
    /* The next song is being sent while the end of the one before is still waiting to be heard. */
    bool crossing;
    int32_t old_ms; /* where the one before ends */
    char old_path[1024];
    player_status fresh; /* what to say about the new one from its first sound on */
} song;

static bool learned; /* only now is it known how fast it goes out, and a page may be about that */
static double replay_gain = 1; /* 1: apply what the tags say; 0: ignore it */
static double preamp = 1;       /* a fixed multiplier from the preamp setting */

static void publish(player_state state, bool with_position)
{
    pthread_mutex_lock(&lock);
    if (ask.play || (ask.seek && state == PLAYER_BAD_AUDIO)) { /* a newer song was asked for, or the sound was sent another way: news about the old one is void */
        pthread_mutex_unlock(&lock);
        return;
    }
    bool changed = seen.state != state || learned;
    learned = false;
    seen.state = state;
    if (with_position && song.out_rate && !ask.seek) {
        int64_t end = song.base + song.written, heard = end - ao_delay() - song.replay;
        if (song.crossing && heard < 0) {
            int32_t at = song.old_ms + (int32_t)(heard * 1000 / song.out_rate);
            seen.position_ms = at > 0 ? at : 0;
            seen_limit_ms = song.old_ms;
        } else {
            if (song.crossing) {
                song.crossing = false;
                seen.duration_ms = song.fresh.duration_ms;
                seen.raised = song.fresh.raised;
                seen.fitted = song.fresh.fitted;
                seen.gain_db = song.fresh.gain_db;
                seen.song = song.fresh.song;
                ++seen.turns;
                changed = true;
            }
            seen.position_ms = heard < 0 ? 0 : (int32_t)(heard * 1000 / song.out_rate);
            /* Until the first sound the place waits as well: ahead of it, it would only have to go back. */
            seen_limit_ms = heard < 0 || !ao_begun() ? seen.position_ms : (int32_t)(end * 1000 / song.out_rate);
        }
        seen_at = now_ms();
    }
    pthread_mutex_unlock(&lock);
    if (changed && notify)
        notify();
}

static void close_song(void)
{
    decoder_close();
    song.open = false;
    song.crossing = false;
    song.replay = 0;
}

static unsigned int output_rate(unsigned int rate)
{
    static const unsigned int good[] = {44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000};
    for (size_t i = 0; i < ARRAY_LEN(good); ++i)
        if (rate && good[i] % rate == 0)
            return good[i];
    return 0;
}

static int32_t with_gain(int64_t v)
{
    if (song.gain == 1.0f)
        return (int32_t)v;
    double g = (double)v * song.gain;
    return g > INT32_MAX ? INT32_MAX : g < INT32_MIN ? INT32_MIN : (int32_t)g;
}

/* Reads and prepares one block at the output rate. >0 frames, 0 nothing yet, -1 end. */
static int next_block(int32_t *out)
{
    static int32_t in[BLOCK * 2];
    int n = 0, made = 0;
    while (song.fitted && !made) { /* the first frames only show what is around those that come out later */
        n = decoder_read(in, rate_room(BLOCK));
        if (n <= 0)
            return n;
        for (int i = 0; i < n * 2; ++i)
            in[i] = with_gain(in[i]);
        made = rate_run(in, n, out);
    }
    if (!song.fitted) {
        n = decoder_read(in, BLOCK / (int)song.step);
        if (n <= 0)
            return n;
        int32_t *o = out;
        for (int i = 0; i < n; ++i) {
            for (unsigned int k = 1; k <= song.step; ++k)
                for (int c = 0; c < 2; ++c)
                    *o++ = with_gain(song.last[c] + ((int64_t)in[i * 2 + c] - song.last[c]) * k / song.step);
            song.last[0] = in[i * 2];
            song.last[1] = in[i * 2 + 1];
        }
        made = n * (int)song.step;
    }
    eq_run(out, (unsigned int)made);
    return made;
}

/* fresh: just opened, so already at the start. Not every format takes a jump well, so none is made then. */
static void go_to(int32_t position_ms, bool fresh)
{
    song.replay = 0;
    song.recent_at = 0;
    song.done = false;
    song.written = 0;
    song.last[0] = song.last[1] = 0;
    rate_reset();
    eq_reset();
    song.base = position_ms > 0 ? (int64_t)position_ms * song.out_rate / 1000 : 0;
    if (position_ms > 0 || !fresh)
        decoder_seek(position_ms > 0 ? position_ms : 0);
}

static bool remember(unsigned int frames)
{
    if (song.recent_size >= frames)
        return true;
    int32_t *more = realloc(song.recent, (size_t)frames * 8);
    if (!more)
        return false;
    song.recent = more;
    song.recent_size = frames;
    song.recent_at = 0;
    song.replay = 0;
    return true;
}

/* The way out takes so many frames in a second: how the song comes to have as many. */
static bool suit(unsigned int out, bool fitted)
{
    bool ok = !fitted || rate_set(song.rate, out);
    song.out_rate = out;
    song.fitted = fitted && ok; /* without a filter nothing may go through it */
    song.step = fitted ? 1 : out / song.rate;
    song.fresh.raised = (int)song.step;
    song.fresh.fitted = song.fitted;
    return ok;
}

typedef enum { NO_WAY, SAME_RATE, OTHER_RATE } way_out;

/* The way out for this song. Only headphones may turn out to have another rate than the one asked for. Then the place in the song, which
 * is counted in frames of the way out, is counted anew; what was made for the old rate and not heard yet is read from the song again. */
static way_out open_out(void)
{
    if (!ao_open(output_rate(song.rate)) || !remember(ao_buffer()))
        return NO_WAY;
    unsigned int is = ao_rate(), was = song.out_rate;
    bool fitted = ao_fixed() && is != song.rate, same = is == was && fitted == song.fitted;
    if (!same) {
        int64_t sent = song.base + song.written;
        int32_t heard = (int32_t)((sent - song.replay) * 1000 / was);
        if (!suit(is, fitted)) {
            ao_close(); /* so that nothing is sent there as it is */
            return NO_WAY;
        }
        eq_rate(is);
        song.base = sent * is / was;
        song.written = 0;
        if (song.replay)
            go_to(heard, false);
    }
    pthread_mutex_lock(&lock); /* nobody may see the way it goes now with the rate of the one before */
    learned = learned || !ao_arrived() || seen.out_rate != (int)is;
    seen.out_rate = (int)is;
    if (!song.crossing) {
        seen.raised = song.fresh.raised;
        seen.fitted = fitted;
    }
    ao_arrive();
    pthread_mutex_unlock(&lock);
    return same ? SAME_RATE : OTHER_RATE;
}

static void use_info(const decoder_info *info)
{
    song.rate = (unsigned int)info->rate;
    double tag = info->gain_db != 0 ? powf(10, info->gain_db / 20) : 1;
    song.gain = (1 + (tag - 1) * replay_gain) * preamp;
    /* Never push a loud song into clipping. */
    if (song.gain > 1 && song.gain * (info->peak > 0 ? info->peak : 1) > 1)
        song.gain = info->peak > 0 && info->peak < 1 ? 1 / info->peak : 1;
    song.follows[0] = '\0';
    song.fresh.duration_ms = info->duration_ms;
    song.fresh.gain_db = song.gain == 1 ? 0 : 20 * log10f(song.gain);
}

static bool send(const int32_t *frames, unsigned int count)
{
    if (!ao_write(frames, count))
        return false;
    for (unsigned int i = 0; i < count && song.recent_size; ++i) {
        memcpy(song.recent + song.recent_at * 2, frames + i * 2, 8);
        song.recent_at = (song.recent_at + 1) % song.recent_size;
    }
    return true;
}

/* Nothing of the same kind follows: the last thousandth of a second, which was still waiting for what is behind it. */
static void send_rest(void)
{
    static int32_t rest[RATE_MOST * 2];
    int n = song.fitted ? rate_end(rest) : 0;
    if (n <= 0)
        return;
    eq_run(rest, (unsigned int)n);
    if (send(rest, (unsigned int)n))
        song.written += n;
}

/* The song is read to its end, but about half a second of it is still to be heard: time enough to open the next one and
 * keep the sound flowing. The decoder takes only one song at a time, so there is no way back from here. */
static bool go_on(char *path, size_t size)
{
    char next[1024];
    decoder_info info;
    pthread_mutex_lock(&lock);
    bool any = next_path[0] && !ask.play && !ask.seek && !song.crossing && song.base + song.written > 0;
    snprintf(next, sizeof(next), "%s", any ? next_path : "");
    if (any) {
        next_path[0] = '\0';
        next_told = false;
    }
    pthread_mutex_unlock(&lock);
    if (!any)
        return false;
    uint64_t from = now_ms();
    decoder_close();
    song.open = false;
    ao_kind way = song.remade ? song.way : ao_way();
    bool narrow = song.remade ? song.narrow : way == AO_WIRELESS;
    if (!decoder_open(next, narrow, &info))
        return false;
    unsigned int out = output_rate((unsigned int)info.rate);
    if (!out || (out != song.out_rate && !ao_fixed())) {
        decoder_close();
        return false;
    }
    bool alike = song.rate == (unsigned int)info.rate; /* then even their frames are worked out as those of one song */
    if (!alike)
        send_rest();
    song.open = true;
    song.remade = info.remade;
    song.narrow = narrow;
    song.way = way;
    use_info(&info);
    if (!alike && !suit(song.out_rate, ao_fixed() && song.rate != song.out_rate)) {
        decoder_close();
        song.open = false;
        return false;
    }
    song.fresh.song = hash_text(next);
    song.old_ms = (int32_t)((song.base + song.written) * 1000 / song.out_rate);
    song.base = song.written = 0;
    snprintf(song.old_path, sizeof(song.old_path), "%s", path);
    snprintf(path, size, "%s", next);
    song.crossing = true;
    guard_soon("player: on to the next song without a break, opened in %d ms", (int)(now_ms() - from));
    if (!ao_delay()) { /* it took so long that the sound ran dry: a fresh start, like any first song. If that fails, so does the next write */
        guard_soon("player: that was too long, the sound starts again");
        ao_stop();
        open_out();
    }
    return true;
}

static player_state open_as(const char *path, int32_t position_ms, ao_kind way, bool narrow)
{
    close_song();
    decoder_info info;
    if (!decoder_open(path, narrow, &info))
        return PLAYER_BAD_FILE;
    song.open = true;
    song.remade = info.remade;
    song.narrow = narrow;
    song.way = way;
    unsigned int out = output_rate((unsigned int)info.rate);
    if (!out) {
        note("song failed: %s | no output for %d Hz", path_name(path), info.rate);
        return PLAYER_BAD_FILE;
    }
    use_info(&info);
    suit(out, false);
    eq_rate(out);
    if (info.duration_ms > 0 && position_ms >= info.duration_ms)
        position_ms = 0;
    pthread_mutex_lock(&lock);
    if (!ask.play)
        seen.duration_ms = info.duration_ms;
    seen.out_rate = way == AO_WIRELESS ? 0 : (int)out; /* headphones may have a rate of their own */
    seen.raised = song.fresh.raised;
    seen.fitted = false;
    seen.gain_db = song.fresh.gain_db;
    seen.song = hash_text(path);
    pthread_mutex_unlock(&lock);
    if (open_out() == NO_WAY)
        return PLAYER_BAD_AUDIO;
    go_to(position_ms, true);
    return PLAYER_PLAYING;
}

static player_state open_song(const char *path, int32_t position_ms)
{
    ao_kind way = ao_way();
    player_state state = open_as(path, position_ms, way, way == AO_WIRELESS);
    if (state == PLAYER_BAD_AUDIO && song.remade && !song.narrow) /* a small DAC may not take 176.4 kHz, but all take 44.1 */
        state = open_as(path, position_ms, way, true);
    return state;
}

/* Keeps the frames that were cut off, so nothing is lost when the song goes on. */
static void hold(void)
{
    if (ao_wireless()) { /* what is on its way there is still heard, so nothing has to come again; silence follows at once */
        for (int i = 0; i < 40 && ao_delay() && ao_rest(); ++i)
            usleep(10000);
        ao_stop();
        return;
    }
    unsigned int cut = ao_delay();
    ao_stop();
    song.replay = song.replay ? song.replay : cut > song.recent_size ? song.recent_size : cut;
}

static bool replay(void)
{
    if (!song.replay)
        return true;
    unsigned int count = song.replay, size = song.recent_size, from = (song.recent_at + size - count) % size;
    int32_t *copy = malloc((size_t)count * 8);
    if (!copy)
        return false;
    for (unsigned int i = 0; i < count; ++i)
        memcpy(copy + i * 2, song.recent + (from + i) % size * 2, 8);
    song.replay = 0;
    bool ok = send(copy, count);
    free(copy);
    return ok;
}

/* For the trace: why the music starts, stops, or falters. Times are those of the song. */
static int32_t place(void)
{
    return song.out_rate ? (int32_t)((song.base + song.written) * 1000 / song.out_rate) : 0;
}

/* The end of a DSD song and the beginning of the next are made of each other's bits, where one runs on into the other. */
static void tell_next(void)
{
    if (!song.remade || song.done || song.fresh.duration_ms - place() > 1000)
        return;
    char next[sizeof(next_path)];
    pthread_mutex_lock(&lock);
    snprintf(next, sizeof(next), "%s", next_path);
    pthread_mutex_unlock(&lock);
    if (strcmp(next, song.follows)) {
        snprintf(song.follows, sizeof(song.follows), "%s", next);
        decoder_follow(next);
    }
}

/* A block takes a moment to read. When it takes long, what is still waiting to be played runs out. */
#define SLOW_MS 250
static void *run(void *unused)
{
    (void)unused;
    /* Sound goes before drawing and scanning, but not before everything: a real-time thread could hold up the system. */
    if (setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -12))
        note("the player runs at normal priority");
    static int32_t block[BLOCK * 2];
    static char path[1024];
    player_state state = PLAYER_IDLE;
    bool paused = false, sleeping = true;
    int empty = 0;
    uint64_t quiet_since = now_ms();

    for (;;) {
        pthread_mutex_lock(&lock);
        while (!ask.quit && !ask.play && !ask.seek && !ask.pause_set && state != PLAYER_PLAYING) {
            if (sleeping) {
                pthread_cond_wait(&wake, &lock);
                continue;
            }
            struct timespec until;
            pthread_mutex_unlock(&lock);
            int more = ao_rest();
            clock_gettime(CLOCK_MONOTONIC, &until);
            until.tv_nsec += more * 1000000L;
            until.tv_sec += more ? until.tv_nsec / 1000000000 : 1;
            until.tv_nsec %= 1000000000;
            pthread_mutex_lock(&lock);
            if (ask.quit || ask.play || ask.seek || ask.pause_set)
                break;
            pthread_cond_timedwait(&wake, &lock, &until);
            if (now_ms() - quiet_since > SLEEP_AFTER_MS)
                break;
        }
        bool quit = ask.quit, play = ask.play, seek = ask.seek, set = ask.pause_set;
        int32_t position = ask.position_ms;
        if (play)
            snprintf(path, sizeof(path), "%s", ask.path);
        if (set || play)
            paused = ask.paused;
        bool other_way = song.remade && song.way != ao_way(); /* it may need another rate there */
        bool broke = state == PLAYER_BAD_AUDIO; /* and a jump, which also comes with every new way for the sound, is a new beginning */
        if (seek && !play && (broke || ((song.crossing || !song.open || other_way) && (state == PLAYER_PLAYING || state == PLAYER_PAUSED || state == PLAYER_ENDED)))) {
            /* The jump is meant for the song that is heard, and the decoder has left that already. */
            if (song.crossing) {
                if (!next_told)
                    snprintf(next_path, sizeof(next_path), "%s", path);
                snprintf(path, sizeof(path), "%s", song.old_path);
            }
            if (seen.duration_ms > 0 && position >= seen.duration_ms) /* its end, not its beginning */
                position = seen.duration_ms - 1;
            play = true;
        }
        ask.play = ask.seek = ask.pause_set = false;
        pthread_mutex_unlock(&lock);
        if (quit)
            break;

        if (play) {
            ao_stop();
            uint64_t from = now_ms();
            state = open_song(path, position);
            guard_soon("player: a song from %d ms%s, opened in %d ms", position, paused ? ", paused" : "", (int)(now_ms() - from));
            sleeping = false;
            empty = 0;
            if (state == PLAYER_PLAYING && paused)
                state = PLAYER_PAUSED;
            quiet_since = now_ms();
            publish(state, state == PLAYER_PLAYING || state == PLAYER_PAUSED);
        } else if (seek && (state == PLAYER_PLAYING || state == PLAYER_PAUSED || state == PLAYER_ENDED) && song.open) {
            ao_stop();
            decoder_info again;
            bool ended = state == PLAYER_ENDED;
            if (ended && !decoder_open(path, song.narrow, &again)) /* what is left after the end can't be trusted to jump */
                state = PLAYER_BAD_FILE;
            else {
                guard_soon("player: jumps from %d to %d ms", place(), position);
                go_to(position, ended);
                empty = 0;
                state = paused ? PLAYER_PAUSED : PLAYER_PLAYING;
                if (!paused) {
                    if (open_out() == NO_WAY)
                        state = PLAYER_BAD_AUDIO;
                    sleeping = false;
                }
            }
            quiet_since = now_ms();
            publish(state, state == PLAYER_PLAYING || state == PLAYER_PAUSED);
        } else if (set && paused && state == PLAYER_PLAYING) {
            hold();
            state = PLAYER_PAUSED;
            guard_soon("player: paused at %d ms", place());
            quiet_since = now_ms();
            publish(state, true);
        } else if (set && !paused && state == PLAYER_PAUSED) {
            guard_soon("player: goes on at %d ms", place());
            state = open_out() != NO_WAY && replay() ? PLAYER_PLAYING : PLAYER_BAD_AUDIO;
            sleeping = false;
            publish(state, state == PLAYER_PLAYING);
        }

        if (state != PLAYER_PLAYING) {
            if (!sleeping && now_ms() - quiet_since > SLEEP_AFTER_MS) {
                ao_sleep();
                sleeping = true;
            }
            continue;
        }

        uint64_t asked = now_ms();
        tell_next();
        int n = song.done ? -1 : next_block(block), took = (int)(now_ms() - asked);
        if (took >= SLOW_MS || (n > 0 && empty * 5 >= SLOW_MS))
            guard_soon("player: waited %d ms for the song at %d ms", took + empty * 5, place());
        if (n > 0) {
            empty = 0;
            if (!send(block, (unsigned int)n)) {
                /* One fresh start covers a hiccup; a second failure is shown. */
                ao_close();
                way_out way = open_out();
                if (way == OTHER_RATE) { /* the block is of no use there */
                    go_to(place(), false);
                    continue;
                }
                if (way == NO_WAY || !send(block, (unsigned int)n)) {
                    state = PLAYER_BAD_AUDIO;
                    quiet_since = now_ms();
                    publish(state, false);
                    continue;
                }
            }
            song.written += n;
            publish(state, true);
        } else if (n == 0 && ++empty <= 200) {
            struct timespec nap = {.tv_nsec = 5000000};
            nanosleep(&nap, NULL);
        } else {
            /* Let the last bit be heard, still listening for requests. */
            if (!song.done)
                guard_soon("player: over at %d of %d ms", place(), (int)seen.duration_ms);
            if (!song.done && go_on(path, sizeof(path))) {
                empty = 0;
                continue;
            }
            if (!song.done)
                send_rest();
            song.done = true;
            unsigned int left = ao_delay();
            publish(state, true);
            if (left > song.out_rate / 100 && ++empty < 400) {
                ao_rest(); /* wireless headphones go on, or they would need a moment for the next song */
                struct timespec nap = {.tv_nsec = 10000000};
                nanosleep(&nap, NULL);
            } else {
                ao_stop();
                state = song.base + song.written == 0 ? PLAYER_BAD_FILE : PLAYER_ENDED;
                quiet_since = now_ms();
                publish(state, false);
            }
        }
    }
    close_song();
    ao_close();
    rate_free();
    free(song.recent);
    memset(&song, 0, sizeof(song));
    return NULL;
}

bool player_start(void (*changed)(void))
{
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&wake, &attr);
    pthread_condattr_destroy(&attr);
    notify = changed;
    memset(&ask, 0, sizeof(ask));
    memset(&seen, 0, sizeof(seen));
    next_path[0] = '\0';
    running = pthread_create(&thread, NULL, run, NULL) == 0;
    return running;
}

void player_stop(void)
{
    if (!running)
        return;
    pthread_mutex_lock(&lock);
    ask.quit = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    pthread_join(thread, NULL);
    running = false;
}

unsigned int player_play(const char *path, int32_t position_ms, bool paused)
{
    pthread_mutex_lock(&lock);
    snprintf(ask.path, sizeof(ask.path), "%s", path);
    ask.position_ms = position_ms > 0 ? position_ms : 0;
    ask.play = true;
    ask.seek = false;
    ask.pause_set = false;
    next_path[0] = '\0';
    ask.paused = paused;
    seen.state = PLAYER_OPENING;
    seen.position_ms = ask.position_ms;
    seen.duration_ms = 0;
    seen_limit_ms = ask.position_ms;
    unsigned int serial = ++seen.serial;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    return serial;
}

void player_next(const char *path)
{
    pthread_mutex_lock(&lock);
    snprintf(next_path, sizeof(next_path), "%s", path);
    next_told = true;
    pthread_mutex_unlock(&lock);
}

void player_pause(bool paused)
{
    pthread_mutex_lock(&lock);
    ask.paused = paused;
    ask.pause_set = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void player_seek(int32_t position_ms)
{
    pthread_mutex_lock(&lock);
    ask.position_ms = position_ms > 0 ? position_ms : 0;
    if (!ask.play) {
        ask.seek = true;
        if (seen.state == PLAYER_BAD_AUDIO) /* it is tried again: until that is over nothing has failed */
            seen.state = PLAYER_OPENING;
    }
    seen.position_ms = ask.position_ms;
    seen_limit_ms = ask.position_ms;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

player_status player_get(void)
{
    pthread_mutex_lock(&lock);
    player_status s = seen;
    if (!ao_arrived())
        s.out_rate = 0;
    if (s.state == PLAYER_PLAYING) {
        int64_t at = s.position_ms + (int64_t)(now_ms() - seen_at);
        s.position_ms = (int32_t)(at < seen_limit_ms ? at : seen_limit_ms > s.position_ms ? seen_limit_ms : s.position_ms);
    }
    if (s.duration_ms > 0 && s.position_ms > s.duration_ms)
        s.position_ms = s.duration_ms;
    pthread_mutex_unlock(&lock);
    return s;
}

void player_gain(bool from_tags, double preamp_db)
{
    replay_gain = from_tags ? 1 : 0;
    preamp = pow(10, preamp_db / 20);
}
