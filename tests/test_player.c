/* The player on the pretend DAC. Every heard sample is checked. argv[1] picks a part, so parts run side by side. */
#include <dlfcn.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audio_out.h"
#include "check.h"
#include "decoder.h"
#include "eq.h"
#include "fake_dsd.h"
#include "fake_song.h"
#include "fake_hw.h"
#include "player.h"
#include "port.h"
#include "util.h"

static char dir[] = "/tmp/rimakata-putar-XXXXXX";
static const char *song(const char *name, const char *fields)
{
    static char p[12][200];
    static int i;
    i = (i + 1) % 12;
    char text[600];
    snprintf(p[i], sizeof(p[i]), "%s/%s", dir, name);
    snprintf(text, sizeof(text), "FAKE\n%s\n", fields);
    if (!fake_song(p[i], text)) exit(2);
    return p[i];
}
static bool wait_state(player_state s, int ms)
{
    for (uint64_t end = now_ms() + (uint64_t)ms; now_ms() < end; usleep(2000))
        if (player_get().state == s) return true;
    printf("  keadaan %d, menunggu %d\n", player_get().state, s);
    return false;
}
static void rest(int ms) { for (uint64_t end = now_ms() + (uint64_t)ms, now; (now = now_ms()) < end;) usleep((useconds_t)(end - now) * 1000); }
static bool near(int a, int b, int by) { return abs(a - b) <= by; }

static void part_basic(void)
{
    const char *a = song("a.flac", "ms=200000"), *b = song("b.flac", "ms=1200\nrate=44100");
    unsigned int serial = player_play(a, 0, false);
    CHECK(player_get().state == PLAYER_OPENING);
    CHECK(wait_state(PLAYER_PLAYING, 1500));
    uint64_t t0 = now_ms(); int32_t p0 = player_get().position_ms;
    int32_t last = p0; bool back = false;
    while (now_ms() < t0 + 2000) { int32_t p = player_get().position_ms; back |= p < last; last = p; usleep(3000); }
    CHECK(near(last - p0, 2000, 60), "maju %d", last - p0);
    CHECK(!back);
    CHECK(near(last, (int)(hw.frames * 1000 / 48000), 40), "terdengar %lld", hw.frames * 1000 / 48000);
    CHECK(player_get().serial == serial && player_get().duration_ms == 200000 && hw.underruns == 0);
    /* Pause ten times: nothing lost, nothing repeated. */
    for (int i = 0; i < 10; ++i) {
        player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700));
        int32_t at = player_get().position_ms; rest(60); CHECK(player_get().position_ms == at);
        player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 700)); rest(130);
    }
    /* The DAC plays on between "where are you" and "stop", so each pause may repeat a few samples: more when the computer is
     * busy just then, but never so many that it could be heard (240 is 5 ms). */
    int lost = 0, again = 0, most = 0;
    for (long long i = 1; i < hw.frames && i < hw.heard_room; ++i) {
        int jump = hw.heard[i] - hw.heard[i - 1] - 1;
        lost += jump > 0;
        again += jump < 0;
        most = -jump > most ? -jump : most;
    }
    printf("  jeda: hilang %d, terulang %d kali, paling banyak %d sampel\n", lost, again, most);
    CHECK(lost == 0 && again <= 10 && most <= 240, "hilang %d, terulang %d, paling banyak %d", lost, again, most);
    /* Seek, also while paused and past the end. */
    player_seek(100000); rest(250);
    CHECK(near(player_get().position_ms, 100250, 120), "%d", player_get().position_ms);
    player_pause(true); wait_state(PLAYER_PAUSED, 700);
    player_seek(50000); CHECK(player_get().position_ms == 50000); rest(150);
    CHECK(player_get().state == PLAYER_PAUSED && player_get().position_ms == 50000);
    player_pause(false); rest(250); CHECK(near(player_get().position_ms, 50250, 130), "%d", player_get().position_ms);
    player_seek(999999); CHECK(wait_state(PLAYER_ENDED, 1500));
    player_seek(-5); CHECK(wait_state(PLAYER_PLAYING, 700));
    /* A short song at another rate ends by itself after its real length. */
    long long before = hw.frames; t0 = now_ms();
    player_play(b, 0, false); CHECK(wait_state(PLAYER_ENDED, 3000));
    CHECK(near((int)(now_ms() - t0), 1200, 200), "%d ms", (int)(now_ms() - t0));
    CHECK(near((int)(hw.frames - before), 52920, 2 * 2048), "%lld", hw.frames - before);
}
static void part_bad(void)
{
    const char *a = song("a.flac", "ms=200000"), *cut = song("cut.flac", "ms=200000\ncut=700"), *zero = song("nol.flac", "ms=0");
    player_play("/tidak/ada.flac", 0, false); CHECK(wait_state(PLAYER_BAD_FILE, 700));
    player_pause(true); player_pause(false); player_seek(5000); rest(50); CHECK(player_get().state == PLAYER_BAD_FILE);
    player_play(song("rusak.flac", "broken=1"), 0, false); CHECK(wait_state(PLAYER_BAD_FILE, 700));
    player_play(song("laju.flac", "rate=12345\nms=9000"), 0, false); CHECK(wait_state(PLAYER_BAD_FILE, 700));
    player_play(zero, 0, false); CHECK(wait_state(PLAYER_BAD_FILE, 1500));
    player_play(cut, 0, false); CHECK(wait_state(PLAYER_ENDED, 2500)); /* cut-off file moves on instead of hanging */
    player_play(a, 500000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); CHECK(player_get().position_ms < 1000);
    /* DAC trouble: one failure is hidden, lasting trouble is shown, then it recovers. */
    hw.write_fails = 1; rest(300); CHECK(player_get().state == PLAYER_PLAYING);
    hw.write_fails = 1000; CHECK(wait_state(PLAYER_BAD_AUDIO, 1500)); hw.write_fails = 0;
    player_play(a, 3000, false); CHECK(wait_state(PLAYER_PLAYING, 1500));
    hw.pcm_open_fails = 1000; player_play(song("c.flac", "ms=90000\nrate=96000"), 0, false); CHECK(wait_state(PLAYER_BAD_AUDIO, 1500));
    hw.pcm_open_fails = 0; hw.dac_open_fails = 1; player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500));
    hw.max_period = 1000; player_play(song("d.flac", "ms=90000\nrate=44100"), 0, false);
    CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300); CHECK(player_get().position_ms > 200 && hw.underruns < 3, "%d", hw.underruns);
}
static void part_storm(void)
{
    const char *s[] = {song("a.flac", "ms=200000"), song("b.flac", "ms=100000\nrate=44100"), song("r.flac", "broken=1")};
    srand(11); unsigned int serial = 0;
    for (int i = 0; i < 1500; ++i) {
        switch (rand() % 6) {
        case 3: player_next(s[rand() % 3]); break;
        case 0: serial = player_play(s[rand() % 3], rand() % 90000, rand() % 2); break;
        case 1: player_pause(rand() % 2); break;
        case 2: player_seek(rand() % 300000 - 1000); break;
        default: usleep((useconds_t)(rand() % 8000));
        }
    }
    player_next(""); serial = player_play(s[0], 7000, false); CHECK(wait_state(PLAYER_PLAYING, 2000)); rest(300);
    CHECK(player_get().serial == serial && near(player_get().position_ms, 7300, 200), "%d", player_get().position_ms);
    /* News about an old song must never show up under a newer request. */
    const char *tiny = song("t.flac", "ms=30"); int wrong = 0;
    for (int i = 0; i < 40; ++i) {
        player_play(tiny, 0, false); usleep((useconds_t)(20000 + rand() % 60000));
        unsigned int now = player_play(s[0], 0, true); rest(4);
        player_status p = player_get(); wrong += p.serial != now || p.state == PLAYER_ENDED || p.duration_ms == 30;
    }
    CHECK(wrong == 0, "%d", wrong);
}
static void part_units(void)
{
    const char *a = song("a.flac", "ms=200000"), *up = song("u.flac", "ms=60000\nrate=22050"), *loud = song("k.flac", "ms=60000\ngain=6");
    player_play(a, 90000, false); CHECK(wait_state(PLAYER_PLAYING, 4000));
    rest(200); CHECK(near(hw.heard[1000], 90 * 48000 + 1000, 10), "%d", hw.heard[1000]);
    long long from = hw.frames; player_seek(30000); rest(400); CHECK(near(player_get().position_ms, 30300, 200), "%d", player_get().position_ms);
    CHECK(hw.frames > from);
    player_play(up, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(500);
    CHECK(near(player_get().position_ms, 500, 120), "%d", player_get().position_ms);
    /* The ways a healthy song was refused, or could be, on a real Disc. */
    const char *odd[] = {song("tanpa-laju.flac", "ms=60000\nnorate=1"), song("mogok.flac", "ms=60000\nflaky=1"), song("awal.flac", "ms=60000\nstart=1"),
                         song("mono.flac", "ms=60000\nchannels=1"), song("mono2.flac", "ms=60000\nchannels=1\npairs=1"), song("hires.flac", "ms=60000\nrate=192000")};
    for (int i = 0; i < 6; ++i) {
        player_pause(true); wait_state(PLAYER_PAUSED, 700); rest(30);
        long long start = hw.frames;
        player_play(odd[i], 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500), "%d", i); rest(400);
        CHECK(near(player_get().position_ms, 400, 120) && player_get().duration_ms == 60000, "%d: %d", i, player_get().position_ms);
        if (hw.heard && start + 5000 < hw.heard_room) CHECK(near(hw.heard[start + 5000], 5000, 0) || i == 5, "%d: %d", i, hw.heard[start + 5000]);
    }
    player_play(loud, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(100); /* no peak known: never louder than the file */
    CHECK(player_get().state == PLAYER_PLAYING);
}
static void part_sleep(void)
{
    const char *a = song("a.flac", "ms=200000");
    /* The position must follow the sound also when the driver can't tell what is waiting. */
    hw.no_delay = 1; player_play(a, 0, false); wait_state(PLAYER_PLAYING, 1500); rest(1500);
    for (int i = 0; i < 5; ++i) { int p = player_get().position_ms, h = (int)(hw.frames / 48); CHECK(near(p, h, 60), "%d, terdengar %d", p, h); rest(97); }
    player_seek(40000); rest(900); { long long h0 = hw.frames; int p0 = player_get().position_ms; rest(500); CHECK(hw.frames > h0 + 20000 && near(player_get().position_ms - p0, 500, 60)); CHECK(near(p0, 40900, 150), "%d", p0); }
    hw.no_delay = 0;
    /* A PCM that swallows everything at once is noticed and opened again. */
    int opens = hw.pcm_opens; hw.runaway = 1; rest(500); hw.runaway = 0; rest(400); CHECK(hw.pcm_opens > opens && player_get().state == PLAYER_PLAYING);
    player_play(a, 5000, false); wait_state(PLAYER_PLAYING, 1500); rest(300);
    CHECK(hw.dac_powered == 1);
    player_pause(true); wait_state(PLAYER_PAUSED, 700); int32_t at = player_get().position_ms;
    rest(3500); CHECK(hw.dac_powered == 0);
    player_seek(8000); rest(100); CHECK(hw.dac_powered == 0 && player_get().state == PLAYER_PAUSED);
    player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(200); CHECK(hw.dac_powered == 1 && near(player_get().position_ms, 8200, 150));
    CHECK(at > 5200);
    player_pause(true); wait_state(PLAYER_PAUSED, 700); rest(3500); CHECK(hw.dac_powered == 0); /* and again */
}

/* What was set on the Disc, and the equalizer. */
static void part_tune(void)
{
    const char *a = song("a.flac", "ms=200000");
    ao_tune(&(ao_tuning){.balance = 6, .filter = 4, .dre = 1}); ao_set_volume(100);
    player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(150);
    CHECK(hw.percent_left == 6 && hw.percent_right == 0 && hw.filter == 4 && hw.dre == 1, "%d %d", hw.percent_left, hw.percent_right);
    ao_set_volume(0); rest(50); CHECK(hw.percent_left == 255 && hw.percent_right == 255);
    /* Every point does something, and never much at once. What an older version saved is no louder now. */
    int last = 0; for (int i = 1; i <= 100; ++i) { ao_set_volume(i); rest(1); int now = hw.percent_right; CHECK(i == 1 ? now == 131 : now < last && last - now <= 2, "%d: %d sesudah %d", i, now, last); last = now; }
    static const unsigned char steps[] = {255, 92, 88, 84, 80, 76, 72, 54, 36, 18, 0}; for (int i = 0; i <= 100; ++i) { int then = i == 0 ? 255 : i == 100 ? 0 : i < 10 ? 92 + (10 - i) * 3 : steps[i / 10] - (steps[i / 10] - steps[i / 10 + 1]) * (i % 10) / 10, now = ao_volume_before_14(i); ao_set_volume(now); rest(1); CHECK(hw.percent_right >= then && hw.percent_right <= then + 1, "%d dulu %d, kini %d: %d", i, then, now, hw.percent_right); }
    player_pause(true); wait_state(PLAYER_PAUSED, 700);
    ao_tune(&(ao_tuning){.balance = -99, .filter = 77, .dre = -1}); hw.filter = hw.dre = -5; ao_set_volume(100);
    player_play(a, 0, false); wait_state(PLAYER_PLAYING, 1500); rest(150); CHECK(hw.percent_left == 0 && hw.percent_right == 20 && hw.filter == -5 && hw.dre == -5, "%d %d", hw.percent_right, hw.filter);
    player_pause(true); wait_state(PLAYER_PAUSED, 700); eq_set(&(eq_curve){.preamp = -20 * log10(2), .count = 1, .bands = {{1000, 0, 1}}});
    long long from = hw.frames; player_play(a, 10000, false); wait_state(PLAYER_PLAYING, 1500); rest(300); int want = 10 * 48000 + 5000; CHECK(near(hw.heard[from + 5000], want / 2, 3), "%d, seharusnya %d", hw.heard[from + 5000], want / 2);
    eq_set(NULL);
}
/* Bluetooth headphones instead of the sockets. */
static bool wait_turn(unsigned int turns, int ms);
static void part_bluetooth(void)
{
    if (!getenv("RIMAKATA_ALSA")) { printf("tanpa RIMAKATA_ALSA\n"); exit(2); }
    ao_alsa_library = getenv("RIMAKATA_ALSA");
    void *lib = dlopen(ao_alsa_library, RTLD_NOW); if (!lib) exit(2);
    int *gone = dlsym(lib, "fake_alsa_gone"), *late = dlsym(lib, "fake_alsa_late"), *open = dlsym(lib, "fake_alsa_open"), *peak = dlsym(lib, "fake_alsa_peak"); long long *far = dlsym(lib, "fake_alsa_frames");
    const char *a = song("a.flac", "ms=200000"), *hires = song("h.flac", "ms=60000\nrate=96000");
    ao_set_volume(100); ao_set_far_volume(100); player_play(a, 0, false); wait_state(PLAYER_PLAYING, 1500); rest(300); CHECK(hw.dac_powered);
    ao_route("AA:BB:CC:00:00:01"); *late = 2; player_play(a, 20000, false); CHECK(wait_state(PLAYER_PLAYING, 4000)); rest(400);
    long long local = hw.frames, f0 = *far; int32_t p0 = player_get().position_ms; rest(1000);
    CHECK(hw.frames == local && !hw.dac_powered && near((int)(*far - f0), 48000, 4000) && near(player_get().position_ms - p0, 1000, 80), "%lld %d", *far - f0, player_get().position_ms - p0);
    player_seek(90000); rest(700); CHECK(near(player_get().position_ms, 90600, 300), "%d", player_get().position_ms);
    ao_set_far_volume(0); rest(500); *peak = 0; rest(300); CHECK(*peak == 0, "%d", *peak); ao_set_far_volume(100); rest(500); *peak = 0; rest(1200); int full = *peak; CHECK(full > 0);
    ao_set_far_volume(50); rest(500); *peak = 0; rest(1200); CHECK(*peak > full * 0.2 && *peak < full * 0.5, "%d dari %d", *peak, full); /* half as loud, not gone */
    ao_set_volume(0); rest(500); *peak = 0; rest(700); CHECK(*peak > full * 0.2); ao_set_volume(100); ao_set_far_volume(100); /* the sockets have their own */
    player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); p0 = player_get().position_ms; rest(200); *peak = 0; f0 = *far; rest(300); CHECK(*peak == 0 && *far - f0 > 9000 && player_get().position_ms == p0, "%d %lld", *peak, *far - f0); player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 2000)); rest(400); CHECK(*peak > 0 && near(player_get().position_ms, p0 + 200, 260), "%d %d", player_get().position_ms, p0);
    /* Starting the headphones takes two seconds. Jumps, other songs and short pauses don't start them again. */
    int *again = dlsym(lib, "fake_alsa_opens"), once = *again; const char *other = song("o.flac", "ms=90000");
    for (int i = 1; i < 6; ++i) { player_seek(i * 11000); rest(260); CHECK(near(player_get().position_ms, i * 11000 + 60, 280), "%d", player_get().position_ms); }
    player_play(other, 5000, false); CHECK(wait_state(PLAYER_PLAYING, 2000)); rest(300); CHECK(near(player_get().position_ms, 5100, 300) && player_get().duration_ms == 90000); player_pause(true); wait_state(PLAYER_PAUSED, 700); rest(900); player_seek(30000); rest(200); player_pause(false); rest(500); CHECK(near(player_get().position_ms, 30300, 300) && *again == once, "%d, dibuka %d kali", player_get().position_ms, *again - once);
    player_pause(true); rest(3400); CHECK(!*open); player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 2000) && *open); /* but not for ever: that would cost the battery */
    player_play(a, 90000, false); CHECK(wait_state(PLAYER_PLAYING, 2000));
    rest(200); player_play(hires, 0, false); CHECK(wait_state(PLAYER_PLAYING, 2000)); p0 = player_get().position_ms; rest(800); CHECK(near(player_get().position_ms - p0, 800, 100), "%d", player_get().position_ms - p0);
    /* A stream that ran dry goes on, without stopping the music or starting the headphones anew. */
    int *dry = dlsym(lib, "fake_alsa_ran_dry"), *prepared = dlsym(lib, "fake_alsa_prepared"), *times = dlsym(lib, "fake_alsa_opens"); int before = *times; *prepared = 0;
    for (int i = 0; i < 3; ++i) { *dry = 1; f0 = *far; rest(900); CHECK(!*dry && *prepared == i + 1 && *far - f0 > 20000 && player_get().state == PLAYER_PLAYING, "%d %d %lld", *dry, *prepared, *far - f0); }
    CHECK(*times == before, "%d", *times - before);
    /* From song to song the headphones stay connected to the same stream: starting one takes them a moment. */
    const char *one = song("satu.flac", "ms=1500"), *two = song("dua.flac", "ms=1400"); int *opens = dlsym(lib, "fake_alsa_opens"); player_play(one, 0, false); player_next(two); CHECK(wait_state(PLAYER_PLAYING, 2000)); int o = *opens; CHECK(wait_turn(1, 3000)); CHECK(*opens == o && player_get().song == hash_text(two) && player_get().position_ms < 150); CHECK(wait_state(PLAYER_ENDED, 3000)); CHECK(*opens == o);
    player_play(hires, 0, false); CHECK(wait_state(PLAYER_PLAYING, 2000));
    *gone = 1; uint64_t t0 = now_ms(); while (player_get().state == PLAYER_PLAYING && now_ms() - t0 < 6000) rest(20); CHECK(player_get().state != PLAYER_PLAYING && hw.frames == local, "%d", player_get().state); /* never out loud by itself */
    ao_route(""); player_play(a, 5000, false); CHECK(wait_state(PLAYER_PLAYING, 2000)); rest(300); CHECK(hw.frames > local && hw.dac_powered && !*open);
    *gone = 0; ao_alsa_library = "/tidak/ada.so"; ao_route("AA:BB:CC:00:00:01"); player_play(a, 0, false); rest(300); player_pause(true); rest(100); player_pause(false); rest(300);
    ao_route(""); dlclose(lib);
}
/* The sound is sent another way in the very moment the old one breaks off: while the player still tries that, or when it has just given up. It
 * must neither stay silent nor call it a failure. Only when the new way takes nothing either, that is told. */
static void part_pindah(void)
{
    if (!getenv("RIMAKATA_ALSA")) { printf("tanpa RIMAKATA_ALSA\n"); exit(2); }
    ao_alsa_library = getenv("RIMAKATA_ALSA"); void *lib = dlopen(ao_alsa_library, RTLD_NOW); if (!lib) exit(2);
    int *gone = dlsym(lib, "fake_alsa_gone"), *asked = dlsym(lib, "fake_alsa_asked"); const char *a = song("a.flac", "ms=200000\nwait=150") /* opens as slowly as on the Disc: what is said meanwhile is seen */, *to[] = {"", "AA:BB:CC:00:00:03"}; ao_set_volume(100); ao_set_far_volume(100);
    for (int i = 0; i < 8; ++i) {
        bool given_up = i & 1, fails = i & 2; const char *way = to[i / 4]; ao_route("AA:BB:CC:00:00:01"); player_play(a, 20000 + i * 1000, false); CHECK(wait_state(PLAYER_PLAYING, 4000), "%d", i); rest(400);
        *gone = 1; if (given_up) CHECK(wait_state(PLAYER_BAD_AUDIO, 6000), "%d", i); else { rest(700); CHECK(player_get().state == PLAYER_PLAYING, "%d", i); }
        int32_t at = player_get().position_ms; if (*way) *gone = fails; hw.dac_open_fails = !*way && fails ? 100000 : 0; int before = *asked; ao_route(way); player_seek(at); CHECK(player_get().state != PLAYER_BAD_AUDIO, "%d: masih dianggap gagal", i);
        bool bad = false; for (int k = 0; k < 500 && !bad && (fails || player_get().position_ms < at + 500); ++k) { rest(20); bad = player_get().state == PLAYER_BAD_AUDIO; }
        if (fails) CHECK(bad, "%d: keadaan %d, padahal tidak ada suara", i, player_get().state);
        else CHECK(!bad && player_get().state == PLAYER_PLAYING && near(player_get().position_ms, at + 500, 200), "%d: keadaan %d, gagal %d, %d dan %d", i, player_get().state, bad, player_get().position_ms, at);
        if (!*way) CHECK(*asked - before <= 1, "%d: %d kali lagi ke headphone yang lama", i, *asked - before); /* nobody waits there any more */
        *gone = hw.dac_open_fails = 0;
    }
    /* Paused meanwhile: it stays so, there as well. */
    ao_route("AA:BB:CC:00:00:01"); player_play(a, 50000, false); CHECK(wait_state(PLAYER_PLAYING, 4000)); rest(300); *gone = 1; rest(700); player_pause(true); ao_route(""); player_seek(50300); CHECK(wait_state(PLAYER_PAUSED, 6000)); long long f = hw.frames; rest(400); CHECK(player_get().state == PLAYER_PAUSED && hw.frames == f && near(player_get().position_ms, 50300, 20), "%d", player_get().position_ms);
    player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 2000)); rest(400); CHECK(hw.frames > f && near(player_get().position_ms, 50700, 300)); *gone = 0; dlclose(lib);
}

/* A DAC on the cable. The numbers it gets must be those of the song, whatever kind of samples it takes. */
static char place[11][200];
static const char *at_place(int i, const char *name, const char *text, size_t n) { snprintf(place[i], 200, "%s/%s", dir, name); if (text && !write_file(place[i], text, n)) exit(2); return place[i]; }
static void cards(const char *text) { at_place(0, "cards", text, strlen(text)); }
/* Headphones need two seconds to start, so while the music rests they are given silence, and that may never run out, whatever they tell about
 * themselves. The place in the song is that of the music, however much silence waits behind it. */
static void part_jeda(void)
{
    if (!getenv("RIMAKATA_ALSA")) { printf("tanpa RIMAKATA_ALSA\n"); exit(2); }
    ao_alsa_library = getenv("RIMAKATA_ALSA"); void *lib = dlopen(ao_alsa_library, RTLD_NOW); if (!lib) exit(2);
    int *extra = dlsym(lib, "fake_alsa_extra_ms"), *dry = dlsym(lib, "fake_alsa_dry"), *starts = dlsym(lib, "fake_alsa_starts"), *opens = dlsym(lib, "fake_alsa_opens"), *last = dlsym(lib, "fake_alsa_last"), *peak = dlsym(lib, "fake_alsa_peak");
    const char *a = song("a.flac", "ms=200000"), *b = song("b.flac", "ms=900"), *dxd = song("d.flac", "ms=60000\nrate=352800"); static const int holds[] = {0, 40, 90, 150, 300}; ao_set_far_volume(100);
    for (int i = 0; i < 5; ++i) {
        *extra = holds[i]; ao_route("AA:BB:CC:00:00:01"); player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(700); int d = *dry, s = *starts;
        uint64_t t = now_ms(); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 900)); int took = (int)(now_ms() - t); int32_t p = player_get().position_ms; CHECK(took < 480, "%d ms", took); CHECK(near(p, *last / 48, holds[i] > 200 ? 160 : 12), "%d ms: berhenti di %d, musik sampai %d", holds[i], p, *last / 48);
        rest(150); *peak = 0; rest(900); CHECK(*dry == d && *starts == s && *peak == 0 && player_get().position_ms == p, "%d ms: habis %d kali", holds[i], *dry - d);
        for (int k = 0; k < 4; ++k) { player_seek(20000 + k * 1000); rest(90 + k * 17); CHECK(player_get().position_ms == 20000 + k * 1000, "%d ms: %d, bukan %d", holds[i], player_get().position_ms, 20000 + k * 1000); }
        player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(800); CHECK(near(player_get().position_ms, 23000 + 800 - 150 - holds[i], 90), "%d ms: %d", holds[i], player_get().position_ms);
        /* To and fro, faster than anybody means it. */
        for (int k = 0; k < 6; ++k) { player_pause(!(k & 1)); rest(20 + k * 35); } rest(500); CHECK(player_get().state == PLAYER_PLAYING && *dry == d && *starts == s, "%d ms: habis %d kali", holds[i], *dry - d);
        /* After the last song they wait for another one. */
        player_play(b, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); CHECK(wait_state(PLAYER_ENDED, 3000) && near(player_get().position_ms, 900, 25), "%d", player_get().position_ms); rest(400); player_play(a, 5000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300); CHECK(*dry == d && *starts == s, "%d ms: habis %d kali", holds[i], *dry - d);
        /* A song that is opened to wait, as when the program starts: the headphones start meanwhile. */
        ao_route(""); ao_route("AA:BB:CC:00:00:01"); s = *starts; int o = *opens; player_play(a, 10000, true); CHECK(wait_state(PLAYER_PAUSED, 1500)); rest(350); CHECK(*opens == o + 1 && *starts == s + 1 && player_get().position_ms == 10000, "%d ms: %d kali mulai, di %d", holds[i], *starts - s, player_get().position_ms); d = *dry; rest(500); CHECK(*dry == d);
        ao_route("");
    }
    *extra = 0; ao_route("AA:BB:CC:00:00:01"); player_play(dxd, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(500); int d = *dry; player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 900)); rest(900); CHECK(*dry == d, "habis %d kali", *dry - d);
    ao_route(""); player_stop(); dlclose(lib); player_start(NULL);
}

static void part_usb(void)
{
    char name[60] = ""; mkdir(at_place(1, "card2", NULL, 0), 0755); at_place(1, "card2/pcm0p", "", 0); port.sound = dir;
    cards(""); CHECK(port_dac(name, 60) == -1); cards(" 0 [x2000 ]: x2000 - x2000\n"); CHECK(port_dac(name, 60) == -1); cards(" 1 [Mic ]: USB-Audio - Mic\n"); CHECK(port_dac(name, 60) == -1); cards(" 1 [Mic ]: USB-Audio - Mic\n   \n 2 [D ]: USB-Audio\n"); CHECK(port_dac(name, 60) == 2 && !strcmp(name, "USB DAC"));
    cards(" 0 [x2000 ]: x2000 - x2000\n    x\n 2 [PD6 ]: USB-Audio - AKLIAM PD6\n    AKLIAM\n"); CHECK(port_dac(name, 60) == 2 && !strcmp(name, "AKLIAM PD6"), "%s", name);
    const char *a = song("a.flac", "ms=200000"), *hires = song("h.flac", "ms=60000\nrate=192000"); hw.usb_card = 2; hw.usb_most_rate = 192000; ao_route(AO_USB); ao_set_usb_volume(100);
    /* A new cable starts in silence and gets louder slowly enough to react to. */
    hw.usb_most_bytes = 4; long long first = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(4800);
    double before = 0; for (int i = 0; i <= 4; ++i) { double db = 20 * log10(abs(hw.heard[first + i * 48000 + 1000]) / (480000.0 + i * 48000 + 1000)); CHECK(near((int)(db * 10), i == 4 ? 0 : -600 + i * 150, 12), "detik %d: %.1f dB", i, db); CHECK(i == 0 || db > before); before = db; }
    for (int bytes = 4; bytes >= 2; --bytes) {
        hw.usb_most_bytes = bytes; player_stop(); player_start(NULL); long long from = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(500);
        CHECK(hw.usb_format == bytes && ao_usb_bits() == bytes * 8 && !hw.dac_powered); int want = 10 * 48000 + 5000, cut = 32 - bytes * 8; CHECK(hw.heard[from + 5000] == (int)((unsigned)want >> cut << cut), "%d byte: %d, seharusnya %d", bytes, hw.heard[from + 5000], want);
        int32_t p0 = player_get().position_ms; rest(800); CHECK(near(player_get().position_ms - p0, 800, 60), "%d", player_get().position_ms - p0); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700));
    }
    hw.usb_most_bytes = 4; ao_set_usb_volume(0); long long from = hw.frames; player_play(a, 10000, false); wait_state(PLAYER_PLAYING, 1500); rest(300); CHECK(hw.heard[from + 5000] == 0); ao_set_usb_volume(50); from = hw.frames; player_play(a, 10000, false); wait_state(PLAYER_PLAYING, 1500); rest(2700); int half = hw.heard[from + 110000]; CHECK(near(half, 18657, 200), "%d", half); /* 0.6 dB a point: -30 dB */
    ao_set_usb_volume(5); rest(1200); long long low = hw.frames - 30000; CHECK(hw.heard[low] > 0 && hw.heard[low] < half / 15, "%d", hw.heard[low]); /* softer at once */ ao_set_usb_volume(100); rest(4700);
    player_play(hires, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300); CHECK(player_get().out_rate == 192000); hw.usb_most_rate = 96000; player_play(a, 0, false); wait_state(PLAYER_PLAYING, 1500); player_play(hires, 0, false); CHECK(wait_state(PLAYER_BAD_AUDIO, 3000)); /* more than it can take: said, not skipped silently */
    hw.usb_most_rate = 192000; player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300); long long local = hw.frames; hw.usb_gone = 1; cards(""); CHECK(wait_state(PLAYER_BAD_AUDIO, 4000)); rest(100); local = hw.frames; rest(300); CHECK(hw.frames == local && !hw.dac_powered);
    ao_route(""); player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(200); CHECK(hw.dac_powered && !ao_usb_bits());
}

/* A volume that is changed is heard at once, although half a second waits in the driver, and not a frame is lost or comes twice.
 * Each sample of these songs is its own number, so what is heard tells how loud it is and where in the song.
 * They look at what the other thread is still writing: that is meant to be, and would keep ThreadSanitizer busy for minutes. */
#define WATCHES __attribute__((no_sanitize_thread))
WATCHES static double heard_db(long long from, int start, long long i) { return hw.heard[i] ? 20 * log10(abs(hw.heard[i]) / (double)(start + i - from)) : -200; }
WATCHES static int off_place(long long from, int start, long long i, int volume) { return abs(hw.heard[i] - (int)((start + i - from) * pow(10, (volume - 100) * 0.03))); }
WATCHES static int heard_after(long long from, int start, long long since, double db, bool louder, int rate) { for (long long i = since; i < hw.frames; ++i) if (louder ? heard_db(from, start, i) >= db : heard_db(from, start, i) <= db) return (int)((i - since) * 1000 / rate); return 9999; }
WATCHES static void part_sigap(void)
{
    at_place(1, "card2", NULL, 0); mkdir(place[1], 0755); at_place(1, "card2/pcm0p", "", 0); port.sound = dir; cards(" 2 [PD6 ]: USB-Audio - AKLIAM PD6\n");
    const char *a = song("a.flac", "ms=200000"), *hires = song("h.flac", "ms=60000\nrate=192000"); hw.usb_card = 2; hw.usb_most_rate = 192000; hw.usb_most_bytes = 4; ao_route(AO_USB); ao_set_usb_volume(50);
    long long from = hw.frames; int start = 480000; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(2700); long long t = hw.frames; CHECK(fabs(heard_db(from, start, t - 100) + 30) < 0.1);
    ao_set_usb_volume(49); rest(400); int took = heard_after(from, start, t, -30.5, false, 48000); CHECK(took > 40 && took < 170, "%d ms", took); CHECK(hw.taken_back == 1 && off_place(from, start, hw.frames - 200, 49) <= 1, "%d", off_place(from, start, hw.frames - 200, 49));
    t = hw.frames; ao_set_usb_volume(51); rest(500); took = heard_after(from, start, t, -29.5, true, 48000); CHECK(took > 40 && took < 260, "%d ms", took); CHECK(off_place(from, start, hw.frames - 200, 51) <= 1);
    t = hw.frames; ao_set_usb_volume(0); rest(300); took = heard_after(from, start, t, -100, false, 48000); CHECK(took < 170 && hw.heard[hw.frames - 10] == 0, "%d ms", took); /* silence at once */
    /* Louder still comes gently, however far a finger slid: 15 dB a second. */
    ao_set_usb_volume(30); rest(1900); t = hw.frames; CHECK(fabs(heard_db(from, start, t - 100) + 42) < 0.1, "%.1f", heard_db(from, start, t - 100)); ao_set_usb_volume(80); rest(1100); CHECK(fabs(heard_db(from, start, t + 48000) + 42 - 15) < 2.6, "%.1f", heard_db(from, start, t + 48000)); rest(1500); CHECK(off_place(from, start, hw.frames - 200, 80) <= 1);
    /* A finger that goes to and fro, key by key and in leaps. */
    int back = hw.taken_back; unsigned seed = 7; for (int i = 0; i < 200; ++i) { ao_set_usb_volume(30 + rand_r(&seed) % 40); rest(rand_r(&seed) % 25); } ao_set_usb_volume(45); rest(1500); CHECK(hw.taken_back - back > 10 && hw.taken_back - back < 60 && !hw.underruns, "%d kali, %d kosong", hw.taken_back - back, hw.underruns); CHECK(off_place(from, start, hw.frames - 200, 45) <= 1, "%d", off_place(from, start, hw.frames - 200, 45));
    double worst = 0; for (long long i = t; i < hw.frames; ++i) { double step = fabs(heard_db(from, start, i) - heard_db(from, start, i - 1)); if (hw.heard[i] > 2000 && step > worst) worst = step; } CHECK(worst < 0.6, "%.2f dB dari satu contoh ke berikutnya", worst); /* no click */
    int32_t p0 = player_get().position_ms; ao_set_usb_volume(44); rest(500); ao_set_usb_volume(45); rest(500); CHECK(near(player_get().position_ms - p0, 1000, 60), "%d", player_get().position_ms - p0);
    /* Paused, jumped and played on while it changes. */
    ao_set_usb_volume(60); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); ao_set_usb_volume(40); rest(200); player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); ao_set_usb_volume(41); player_seek(50000); ao_set_usb_volume(42); rest(900); CHECK(player_get().state == PLAYER_PLAYING && near(player_get().position_ms, 50900, 120), "%d", player_get().position_ms);
    /* Other kinds of samples, and a high rate, where half a second is a lot. */
    for (int bytes = 3; bytes >= 2; --bytes) { hw.usb_most_bytes = bytes; player_stop(); player_start(NULL); ao_set_usb_volume(70); from = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(1200); t = hw.frames; ao_set_usb_volume(60); rest(400); took = heard_after(from, start, t, -23.5, false, 48000); CHECK(took < 170 && off_place(from, start, hw.frames - 200, 60) <= 1 << (32 - bytes * 8), "%d byte: %d ms, %d", bytes, took, off_place(from, start, hw.frames - 200, 60)); }
    hw.usb_most_bytes = 4; player_stop(); player_start(NULL); from = hw.frames; if (hw.heard_room - from > 192000 * 3) { player_play(hires, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(1200); t = hw.frames; ao_set_usb_volume(50); rest(400); took = heard_after(from, 1920000, t, -29.5, false, 192000); CHECK(took < 170 && off_place(from, 1920000, hw.frames - 200, 50) <= 1 && !hw.underruns, "192 kHz: %d ms, %d", took, off_place(from, 1920000, hw.frames - 200, 50)); } else CHECK(0, "catatan penuh");
    /* A driver that gives nothing back: then it takes as long as what waits, as before. */
    hw.keeps_all = 1; player_stop(); player_start(NULL); ao_set_usb_volume(50); from = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(2700); t = hw.frames; back = hw.taken_back; ao_set_usb_volume(40); rest(900); took = heard_after(from, start, t, -35, false, 48000); CHECK(hw.taken_back == back && took > 300 && took < 700 && off_place(from, start, hw.frames - 200, 40) <= 1, "%d ms", took);
    /* Pulled out in the middle of it. */
    hw.keeps_all = 0; hw.usb_gone = 1; ao_set_usb_volume(41); CHECK(wait_state(PLAYER_BAD_AUDIO, 4000)); hw.usb_gone = 0;
}

/* What begins anew begins where the ear is, and nothing ticks. */
WATCHES static void part_halus(void)
{
    at_place(1, "card2", NULL, 0); mkdir(place[1], 0755); at_place(1, "card2/pcm0p", "", 0); port.sound = dir; cards(" 2 [PD6 ]: USB-Audio - AKLIAM PD6\n");
    const char *a = song("a.flac", "ms=200000"); hw.usb_card = 2; hw.usb_most_rate = 192000; hw.usb_most_bytes = 4; ao_route(AO_USB); long long from, t; int start = 480000; unsigned seed;
    /* Turned up, and at once another song, a jump or a pause: that begins as loud as what was heard last, not as loud as what was still waiting. */
    for (int what = 0; what < 6; ++what) {
        static const char *const names[] = {"jeda", "lompat", "lagu lain"}; const char *b = song("b.flac", "ms=190000"); ao_set_usb_volume(10); from = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(600);
        t = hw.frames; ao_set_usb_volume(40); rest(what < 3 ? 130 : 420); if (what % 3 == 0) { player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); long long cut = hw.frames; player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(150); double jump = heard_db(from, start, cut + 40) - heard_db(from, start, cut - 1); CHECK(fabs(jump) < 0.7, "%s: %+.1f dB sekaligus", names[0], jump); continue; }
        if (what % 3 == 1) player_seek(60000); else player_play(b, 60000, false);
        rest(400); long long cut = 0; for (long long i = t; i < hw.frames && !cut; ++i) if (hw.heard[i - 1] > 0 && hw.heard[i] > 3L * hw.heard[i - 1]) cut = i; CHECK(cut, "%s", names[what % 3]); if (!cut) continue;
        double jump = 20 * log10(hw.heard[cut + 40] / 2880040.0) - heard_db(from, start, cut - 1); CHECK(fabs(jump) < 0.7, "%s: %+.1f dB sekaligus", names[what % 3], jump);
    }
    /* Softer never ticks, wherever in the driver's ring the change begins. */
    ao_set_usb_volume(70); from = hw.frames; player_play(a, 10000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(1500); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); t = hw.frames; seed = 11; for (int i = 0; i < 60; ++i) { ao_set_usb_volume(i % 2 ? 70 : 20 + rand_r(&seed) % 45); rest(62 + rand_r(&seed) % 23); }
    double steep = 0, high = 0, last = 0; for (long long i = t; i < hw.frames; ++i) { double level = hw.heard[i] / (double)(start + i - from); if (last > 0 && high > 0 && (last - level) / high > steep) steep = (last - level) / high; high = fmax(level, high * 0.9995); last = level; } CHECK(steep > 0 && steep < 0.0075, "turun %.4f dari kerasnya dalam satu contoh", steep);
    hw.edge = (int)(ao_buffer() / 32 + 2) * 32; ao_set_usb_volume(70); rest(3600); t = hw.frames; int back = hw.taken_back; for (int i = 0; i < 12; ++i) { ao_set_usb_volume(62 - i * 4); rest(230); } hw.edge = 0; CHECK(hw.taken_back - back >= 8, "%d", hw.taken_back - back);
    steep = high = last = 0; for (long long i = t; i < hw.frames; ++i) { double level = hw.heard[i] / (double)(start + i - from); if (last > 0 && high > 0 && (last - level) / high > steep) steep = (last - level) / high; high = fmax(level, high * 0.9995); last = level; } CHECK(steep > 0 && steep < 0.0075, "turun %.4f dari kerasnya dalam satu contoh, di tepi", steep);
}

/* One song after the other without a break: every sample of both, and nothing in between. */
static bool wait_turn(unsigned int turns, int ms) { for (uint64_t end = now_ms() + (uint64_t)ms; now_ms() < end; usleep(1000)) if (player_get().turns == turns) return true; printf("  lanjutan %u, menunggu %u, keadaan %d\n", player_get().turns, turns, player_get().state); return false; }
static int breaks(long long from, int first, int second) /* samples that are not where they should be; a pause may repeat a few */
{
    int bad = 0; for (long long i = from + 1; i < from + first + second && i < hw.frames && i < hw.heard_room; ++i) { int jump = hw.heard[i] - hw.heard[i - 1]; bad += jump != 1 && !(hw.heard[i] == 0 && hw.heard[i - 1] == first - 1) && !(jump <= 0 && jump > -12); } return bad;
}
static void part_gapless(void)
{
    unsigned int turned;
    const char *a = song("a.flac", "ms=1500"), *b = song("b.flac", "ms=1300"), *c = song("c.flac", "ms=900\nrate=44100"), *tiny = song("t.flac", "ms=30"), *half = song("h.flac", "ms=1200\nrate=24000");
    long long from = hw.frames; player_play(a, 0, false); player_next(b); CHECK(wait_state(PLAYER_PLAYING, 1500)); int opens = hw.pcm_opens; int32_t last = 0; bool back = false, over = false;
    while (player_get().turns == 0 && hw.frames - from < 200000 && player_get().state == PLAYER_PLAYING) { player_status p = player_get(); if (p.turns) break; back |= p.position_ms < last - 20; /* told ahead by the clock, then put right by what was heard */ over |= p.position_ms > 1500 || p.duration_ms != 1500 || p.song != hash_text(a); last = p.position_ms; usleep(1000); }
    player_status p = player_get(); CHECK(!back && !over && p.turns == 1 && p.song == hash_text(b) && p.duration_ms == 1300 && p.position_ms < 120 && near(last, 1500, 40) && hw.underruns == 0, "%d %d %d", p.position_ms, p.duration_ms, last);
    CHECK(wait_state(PLAYER_ENDED, 2500)); CHECK(hw.pcm_opens == opens && near((int)(hw.frames - from), 72000 + 62400, 600), "%lld", hw.frames - from); CHECK(breaks(from, 72000, 62400) == 0, "%d", breaks(from, 72000, 62400)); CHECK(player_get().turns == 1);
    /* Paused and resumed while the end of one and the beginning of the other wait side by side. */
    from = hw.frames; player_play(a, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1250) usleep(1000);
    for (int i = 0; i < 3; ++i) { player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 500)); int32_t at = player_get().position_ms; rest(60); p = player_get(); CHECK(p.position_ms == at && at >= 1200 && at <= 1500 && p.turns == 1 && p.song == hash_text(a), "%d", at); player_pause(false); wait_state(PLAYER_PLAYING, 500); rest(20); }
    CHECK(wait_turn(2, 1500) && player_get().position_ms < 120); player_pause(true); wait_state(PLAYER_PAUSED, 500); player_pause(false); CHECK(wait_state(PLAYER_ENDED, 2500)); CHECK(breaks(from, 72000, 62400) == 0, "%d", breaks(from, 72000, 62400));
    /* A jump in that moment is one in the song that is heard, and the other one still follows. */
    player_play(a, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1250) usleep(1000);
    player_seek(300); rest(200); p = player_get(); CHECK(p.song == hash_text(a) && near(p.position_ms, 500, 150) && p.turns == 2 && p.duration_ms == 1500, "%d", p.position_ms); CHECK(wait_turn(3, 2000) && player_get().song == hash_text(b));
    /* Another song in that moment: the one that waited is forgotten. */
    player_play(a, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1250) usleep(1000); unsigned int serial = player_play(half, 0, false); CHECK(wait_state(PLAYER_ENDED, 2500)); p = player_get(); CHECK(p.serial == serial && p.turns == 3 && p.song == hash_text(half));
    /* What can't follow like that: the song just ends, all of it. */
    const char *no[] = {c, song("r.flac", "broken=1"), "/tidak/ada.flac", ""};
    for (int i = 0; i < 4; ++i) { from = hw.frames; player_play(a, 0, false); player_next(no[i]); CHECK(wait_state(PLAYER_ENDED, 3500)); p = player_get(); CHECK(p.turns == 3 && p.song == hash_text(a) && near((int)(hw.frames - from), 72000, 600) && breaks(from, 72000, 0) == 0, "%d: %lld", i, hw.frames - from); if (i == 1) { player_seek(1000); CHECK(wait_state(PLAYER_PLAYING, 700)); rest(150); CHECK(near(player_get().position_ms, 1150, 120)); player_pause(true); wait_state(PLAYER_PAUSED, 700); } }
    player_play(a, 0, false); player_next(no[1]); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1250) usleep(1000); player_seek(200); rest(200); p = player_get(); CHECK(p.state == PLAYER_PLAYING && near(p.position_ms, 400, 150), "%d", p.position_ms);
    /* Changed one's mind in time; the same song again; songs shorter than what waits; one that has to be raised. */
    player_play(a, 0, false); player_next(c); player_next(b); player_next(a); CHECK(wait_turn(4, 2500)); player_next(tiny); CHECK(wait_turn(5, 2500)); player_next(half); if (!wait_turn(6, 600)) { CHECK(player_get().state == PLAYER_ENDED); player_play(b, 0, false); player_next(half); CHECK(wait_turn(6, 2500)); } p = player_get(); CHECK(p.raised == 2 && p.duration_ms == 1200 && p.out_rate == 48000); CHECK(wait_state(PLAYER_ENDED, 2500));
    /* Told in that moment that nothing follows, then a jump: it stays that way. */
    unsigned int t = player_get().turns; player_play(a, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1250) usleep(1000); player_next(""); player_seek(1200); CHECK(wait_state(PLAYER_ENDED, 2500)); p = player_get(); CHECK(p.turns == t && p.song == hash_text(a), "%u %u", p.turns, t);
    /* A song that is longer than its tag says, asked to go on from its end: not from the beginning. */
    const char *more = song("m.flac", "ms=1500\ncut=1900"); player_play(more, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1490) usleep(1000); player_seek(1500); rest(120); p = player_get(); CHECK(p.song == hash_text(b) || p.position_ms > 1400, "%d", p.position_ms); CHECK(wait_turn(t + 1, 1500)); wait_state(PLAYER_ENDED, 2500);
    /* The next one takes longer to open than the sound lasts: a fresh start, and all of it is heard. */
    const char *slow = song("s.flac", "ms=1300\nwait=900"); from = hw.frames; player_play(a, 0, false); player_next(slow); wait_state(PLAYER_PLAYING, 1500); opens = hw.pcm_opens; CHECK(wait_turn(t + 2, 4000)); CHECK(wait_state(PLAYER_ENDED, 2500)); CHECK(hw.pcm_opens == opens + 1 && breaks(from, 72000, 62400) == 0, "%d %d", hw.pcm_opens - opens, breaks(from, 72000, 62400)); turned = t + 2;
    /* The sound card fails in that moment. */
    player_play(a, 0, false); player_next(b); wait_state(PLAYER_PLAYING, 1500); while (player_get().position_ms < 1150) usleep(1000); hw.write_fails = 1; CHECK(wait_turn(turned + 1, 1500)); CHECK(wait_state(PLAYER_ENDED, 2500));
}

/* Hours of music without a break: the clock of the sound chip and that of the system part. By 4 percent here, so that it shows in half a minute. */
static void part_clocks(void)
{
    const char *a = song("a.flac", "ms=3000"), *b = song("b.flac", "ms=3000"); hw.speed = 1.04; long long from = hw.frames; int bad = 0;
    player_play(a, 0, false); player_next(b); CHECK(wait_state(PLAYER_PLAYING, 1500)); int opens = hw.pcm_opens; unsigned int turns = 0;
    for (uint64_t end = now_ms() + 31000; now_ms() < end; usleep(2000)) if (player_get().turns != turns) { turns = player_get().turns; player_next(turns % 2 ? a : b); }
    for (long long i = from + 1; i < hw.frames && i < hw.heard_room; ++i) bad += hw.heard[i] != hw.heard[i - 1] + 1 && !(hw.heard[i] == 0 && hw.heard[i - 1] == 143999);
    CHECK(turns >= 9 && hw.pcm_opens == opens && !bad && !hw.underruns, "%u lagu, dibuka lagi %d kali, %d lompatan", turns, hw.pcm_opens - opens, bad); hw.speed = 0;
}

/* Other programs are started while the music plays, and stay for a while: for the words from the internet, for instance. They must not keep the sound card.
 * On the listener's own Disc the next song waited 12.6 seconds for it, and going on after a pause 4.9, each time until the Wi-Fi was off again. */
static void quick(const char *when) { uint64_t t = now_ms(); CHECK(wait_state(PLAYER_PLAYING, 6000), "%s", when); int took = (int)(now_ms() - t); CHECK(took < 700, "%s: %d ms", when, took); rest(150); }
static void part_others(void)
{
    static const char stays[] = "sleep 3 > /dev/null 2>&1 &\nls -l /proc/$$/fd\n"; char out[4000]; const char *a = song("a.flac", "ms=20000"), *b = song("b.flac", "ms=20000"), *script = at_place(8, "lain.sh", stays, sizeof(stays) - 1);
    at_place(1, "card2", NULL, 0); mkdir(place[1], 0755); at_place(1, "card2/pcm0p", "", 0); port.sound = dir; cards(" 2 [PD6 ]: USB-Audio - AKLIAM PD6\n"); hw.usb_card = 2; hw.usb_most_rate = 192000; hw.usb_most_bytes = 4;
    for (int i = 0; i < 2; ++i) {
        const char *way = i ? "USB" : "colokan"; ao_route(i ? AO_USB : ""); player_play(a, 0, false); quick(way);
        CHECK(run_script(script, "x", "y", out, sizeof(out), 2500, NULL) == 0 && strstr(out, "lain.sh"), "%s", out);
        char *more; for (char *row = strtok_r(out, "\n", &more); row; row = strtok_r(NULL, "\n", &more)) { char *to = strstr(row, " -> "), *n = to; while (n && n > row && n[-1] != ' ') --n; CHECK(!to || atoi(n) < 3 || strstr(to, "lain.sh"), "%s: %s", way, row); }
        player_play(b, 0, false); quick(way);
        CHECK(run_script(script, "x", "y", out, sizeof(out), 2500, NULL) == 0); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 1000)); player_pause(false); quick(way);
        FILE *f = popen("sleep 3 > /dev/null 2>&1 & echo ya", "r"); CHECK(f && fgets(out, sizeof(out), f)); if (f) pclose(f); player_play(a, 0, false); quick(way);
    }
}

/* Charging, as the firmware's supervisor does it. */
static struct { unsigned long what[4000]; int count, plugged, level, broken; atomic_int news; } line;
static void charger_news(void) { ++line.news; }
static int ask_line(int fd, unsigned long what) { (void)fd; if (line.count < 4000) line.what[line.count++] = what; return line.broken == 1 ? -1 : 0; }
static long read_line(int fd, void *data, size_t size) { (void)fd; if (line.broken == 2) return -1; if (line.broken == 3) return 0; unsigned char c = (unsigned char)line.plugged; memcpy(data, size == 1 ? (void *)&c : (void *)&line.level, size); return size == 1 || line.broken == 4 ? 0 : (long)size; } /* 0: as the real driver of the plug does */
/* A change that has to come, however late the thread that looks for it gets its turn. Where nothing may change there is a rest instead. */
#define SOON(x) ({ for (int i_ = 0; i_ < 600 && !(x); ++i_) usleep(5000); (bool)(x); })
static int times(unsigned long what) { int n = 0; for (int i = 0; i < line.count; ++i) n += line.what[i] == what; return n; }
static void charging(const char *power, const char *role, bool protect)
{
    char p[100]; int n = 0; for (const char *w[] = {"mq_player", "--app", "./rimakata", "self", power, "y"}, **x = w; x < w + 6; ++x) n += snprintf(p + n, sizeof(p) - (size_t)n, "%s", *x) + 1;
    port.parent = at_place(2, "parent", p, (size_t)n); port.role = at_place(3, "role", role, strlen(role)); port.charger = at_place(4, "c", "", 0); port.plug = at_place(5, "p", "", 0); port.meter = at_place(6, "m", "", 0);
    port.request = ask_line; port.fetch = read_line; port.pace_ms = 10; port.retry_ms = 30; line.count = 0; line.news = 0; port_start(protect, charger_news); rest(150);
}
static void warm(const char *s) { at_place(9, "temp", s, strlen(s)); }
static void battery(const char *s) { port.battery = at_place(7, "b", s, strlen(s)); }
static void part_charge(void)
{
    enum { SINK = 0x20004e26, OFF = 0x20004928, ON = 0x20004929, METER = 0x2000410b, METER_END = 0x20004116 };
    battery("50\n"); line.plugged = 1; line.level = 900;
    charging("y", "device\n", true); CHECK(!port_ours() && !line.count); port_stop(); charging("y", "host\n", true); CHECK(!port_ours() && port_feeds() && !line.count); port_stop();
    charging("n", "host\n", true); CHECK(port_ours() && port_feeds() && !line.count); port_stop(); /* the DAC's power is not touched at all */
    charging("n", "host\n", true); CHECK(port_take_power() && !port_feeds() && !port_take_power()); CHECK(SOON(times(ON) == 3) && line.what[0] == METER && line.what[1] == SINK && line.what[2] == OFF); rest(80); CHECK(times(ON) == 3); port_stop(); /* only when asked */ charging("y", "host\n", true); CHECK(!port_take_power() && !line.count); port_stop();
    port.parent = "/tidak/ada"; port_start(true, NULL); CHECK(!port_ours()); port_stop();
    charging("n", "device\n", true); CHECK(SOON(times(ON) == 3) && port_ours() && !port_feeds() && line.what[0] == METER && line.what[1] == SINK && line.what[2] == OFF && times(OFF) == 1, "%d %d", times(ON), times(OFF));
    battery("80\n"); CHECK(SOON(times(OFF) == 2)); rest(80); CHECK(times(OFF) == 2 && times(ON) == 3); battery("79\n"); CHECK(SOON(times(ON) == 6));
    line.plugged = 0; CHECK(SOON(times(OFF) == 3)); line.level = 500; line.plugged = 1; rest(80); CHECK(times(ON) == 6); line.level = 501; CHECK(SOON(times(ON) == 9));
    battery("aneh\n"); CHECK(SOON(times(OFF) == 4)); battery("250\n"); rest(60); CHECK(times(ON) == 9); battery("20\n"); CHECK(SOON(times(ON) == 12)); port_stop(); CHECK(line.what[line.count - 1] == METER_END); int n = line.count; rest(60); CHECK(line.count == n);
    port.status = at_place(8, "s", "Discharging\n", 12); battery("95\n"); CHECK(port_battery() == 95 && port_charger() == CHARGER_NONE); charging("n", "device\n", false); CHECK(SOON(times(ON) == 3)); CHECK(port_battery() == 95 && SOON(port_charger() == CHARGER_FILLS)); /* the limit is off on the Disc */
    line.broken = 2; CHECK(SOON(port_charger() == CHARGER_NONE) && port_battery() == 95); n = times(ON); CHECK(SOON(line.what[line.count - 1] == METER_END || times(OFF) > 1)); rest(80); CHECK(times(ON) == n); line.broken = 0; CHECK(SOON(times(ON) == n + 3), "%d %d", times(ON), n); port_stop();
    line.broken = 1; charging("n", "device\n", true); CHECK(times(ON) == 0); port_stop(); line.broken = 0;
    port.status = at_place(8, "s", "Charging\n", 9); CHECK(port_battery() == 95 && port_charger() == CHARGER_FILLS); battery("101\n"); CHECK(port_battery() == -1); battery(""); CHECK(port_battery() == -1); port.status = at_place(8, "s", "Discharging\n", 12);
    /* Where the firmware looks after it: the numbers are from the listener's own Disc, and its gauge has no word. One that always says 0 tells nothing. */
    port.status = "/tidak/ada"; static const struct { const char *flows; bool cable; } gauge[] = {{"1363200\n", true}, {"800\n", true}, {"-1600\n", true}, {"-24000\n", false}, {"-136000\n", false}, {"0\n", false}, {"\n", false}};
    for (int i = 0; i < 7; ++i) { at_place(10, "current_now", gauge[i].flows, strlen(gauge[i].flows)); CHECK(port_powered() == gauge[i].cable && port_charger() == CHARGER_NONE, "%s", gauge[i].flows); }
    unlink(place[10]); CHECK(!port_powered()); port.status = at_place(8, "s", "Charging\n", 9); CHECK(port_powered()); port.status = at_place(8, "s", "Discharging\n", 12);
    /* Its own look at the cable counts more than the gauge. */
    at_place(10, "current_now", "800\n", 4); battery("50\n"); line.plugged = 0; charging("n", "device\n", true); CHECK(SOON(!port_powered())); line.plugged = 1; CHECK(SOON(port_powered())); port_stop(); unlink(place[10]);
    /* The drivers have ways of their own: nothing filled in, or an odd number, is no charger. The meter may well say 0 and have told something. */
    battery("50\n"); line.broken = 3; charging("n", "device\n", true); CHECK(times(ON) == 0); port_stop(); line.broken = 0; line.plugged = 2; charging("n", "device\n", true); CHECK(times(ON) == 0); port_stop(); line.plugged = 1; line.broken = 4; charging("n", "device\n", true); CHECK(SOON(times(ON) == 3)); port_stop(); line.broken = 0;
    /* The Disc's own limit is told apart from a charger that isn't there. */
    battery("80\n"); charging("n", "device\n", true); CHECK(SOON(port_charger() == CHARGER_HELD) && times(ON) == 0); line.plugged = 0; CHECK(SOON(port_charger() == CHARGER_NONE)); line.plugged = 1; CHECK(SOON(port_charger() == CHARGER_HELD)); battery("60\n"); CHECK(SOON(port_charger() == CHARGER_FILLS && times(ON) == 3)); port_stop(); CHECK(port_charger() == CHARGER_NONE); charging("n", "device\n", false); CHECK(SOON(port_charger() == CHARGER_FILLS)); battery("80\n"); rest(60); CHECK(port_charger() == CHARGER_FILLS); port_stop();
    /* Too cold or too hot: not, as on the firmware's own charging screen. It has to cool down a little first. */
    battery("50\n"); warm("551\n"); charging("n", "device\n", false); CHECK(SOON(port_charger() == CHARGER_WAITS) && times(ON) == 0); warm("530\n"); rest(60); CHECK(times(ON) == 0); warm("520\n"); CHECK(SOON(times(ON) == 3)); warm("550\n"); rest(60); CHECK(times(OFF) == 1); warm("560\n"); CHECK(SOON(times(OFF) == 2)); warm("-1\n"); rest(60); CHECK(times(ON) == 3); warm("0\n"); CHECK(SOON(times(ON) == 6)); warm("aneh\n"); rest(60); CHECK(times(OFF) == 2); unlink(place[9]); rest(60); CHECK(times(OFF) == 2 && times(ON) == 6); port_stop();
    /* Whoever shows it is told of every change, and only once. */
    battery("50\n"); line.plugged = 0; charging("n", "device\n", true); CHECK(!line.news && port_charger() == CHARGER_NONE); line.plugged = 1; CHECK(SOON(line.news == 1)); rest(60); CHECK(line.news == 1 && port_charger() == CHARGER_FILLS); battery("80\n"); CHECK(SOON(line.news == 2)); rest(60); CHECK(line.news == 2 && port_charger() == CHARGER_HELD);
    line.plugged = 0; CHECK(SOON(line.news == 3)); rest(60); CHECK(line.news == 3 && port_charger() == CHARGER_NONE); line.plugged = 1; CHECK(SOON(line.news == 4)); rest(60); CHECK(line.news == 4); port_stop(); CHECK(line.news == 4 && port_charger() == CHARGER_NONE, "%d", line.news);
    /* When the port is turned round, the plug still has what the Disc gave the DAC: 1771 on the listener's own Disc, and 47 a second later. */
    battery("50\n"); line.level = 1771; charging("n", "host\n", true); port.pace_ms = 300; CHECK(port_take_power()); rest(60); line.level = 47; rest(500); CHECK(times(ON) == 0 && port_charger() == CHARGER_NONE); line.level = 1662; CHECK(SOON(times(ON) >= 1 && port_charger() == CHARGER_FILLS)); port_stop(); line.level = 900;
    port.charger = "/tidak/ada"; line.count = 0; port_start(true, NULL); rest(80); CHECK(times(ON) == 0 && times(OFF) == 0); port_stop();
    for (int i = 0; i < line.count; ++i) CHECK(line.what[i] == METER || line.what[i] == METER_END); /* never anything unknown to a power chip */
}

/* One-bit songs. They come at 176.4 kHz where every number is played as it is, and at 44.1 where the system would lower the rate itself. */
static const char *one_bit(const char *name, int rate, int ms)
{
    static char p[6][200]; static int i; i = (i + 1) % 6; snprintf(p[i], sizeof(p[i]), "%s/%s", dir, name);
    size_t n = (size_t)((int64_t)rate / 8 * ms / 1000); uint8_t *b[2]; b[0] = fake_bits(n, rate, 1000, 0.5); b[1] = b[0];
    if (!(strstr(name, "dsf") ? fake_dsf(p[i], rate, 2, b, n, true, NULL) : fake_dff(p[i], rate, 2, b, n, strstr(name, "rapat") ? "DST " : "DSD ", NULL))) exit(2);
    free(b[0]); return p[i];
}
static int loudest(long long from, int n) { int most = 0; for (long long i = from; i < from + n && i < hw.heard_room; ++i) most = abs(hw.heard[i]) > most ? abs(hw.heard[i]) : most; return most; }
static int decoder_asked(void) { void *l = dlopen(getenv("RIMAKATA_DECODER"), RTLD_NOW | RTLD_NOLOAD); int *n = l ? dlsym(l, "fake_decoder_asked") : NULL; if (!n) exit(2); return *n; }
static void part_dsd(void)
{
    if (!getenv("RIMAKATA_ALSA")) { printf("tanpa RIMAKATA_ALSA\n"); exit(2); }
    ao_alsa_library = getenv("RIMAKATA_ALSA"); void *lib = dlopen(ao_alsa_library, RTLD_NOW); if (!lib) exit(2);
    int *opens = dlsym(lib, "fake_alsa_opens"), *peak = dlsym(lib, "fake_alsa_peak"); long long *far = dlsym(lib, "fake_alsa_frames");
    const char *a = one_bit("a.dsf", 2822400, 6000), *rare = one_bit("j.dff", 3072000, 2000), *brief = one_bit("p.dsf", 2822400, 700), *flac = song("f.flac", "ms=900\nrate=44100"); ao_set_volume(100); ao_set_far_volume(100);
    long long from = hw.frames; player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(500);
    player_status s = player_get(); CHECK(s.out_rate == 176400 && s.duration_ms == 6000 && s.raised == 1 && s.gain_db == 0 && near(s.position_ms, 500, 120) && hw.underruns == 0, "%d Hz, %d dari %d ms", s.out_rate, s.position_ms, s.duration_ms);
    CHECK(near(loudest(from + 1000, 50000) / 1000000, 1077, 8), "%d", loudest(from + 1000, 50000)); /* the tone alone is 1073.7; the rest is what DSD has above hearing */
    player_seek(3000); rest(300); CHECK(near(player_get().position_ms, 3250, 150)); player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 700)); int once = hw.pcm_opens;
    /* One after the other without a break, as with any songs of the same rate. */
    player_play(brief, 0, false); player_next(brief); CHECK(wait_state(PLAYER_PLAYING, 1500)); once = hw.pcm_opens; CHECK(wait_turn(1, 2000) && hw.pcm_opens == once && hw.underruns == 0, "%u kali, dibuka lagi %d kali, %d kosong", player_get().turns, hw.pcm_opens - once, hw.underruns); CHECK(wait_state(PLAYER_ENDED, 2000)); player_seek(100); CHECK(wait_state(PLAYER_PLAYING, 700));
    player_play(rare, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); CHECK(player_get().out_rate == 192000 && player_get().duration_ms == 2000);
    /* A concert cut into songs in the middle of the music: nothing is heard of the cut. */
    { uint8_t *all = fake_bits(352800, 2822400, 100, 0.5); size_t cut = 176400 / 3528 * 3528 + 880; char x[200], y[200]; snprintf(x, sizeof(x), "%s/konser1.dsf", dir); snprintf(y, sizeof(y), "%s/konser2.dsf", dir);
      if (!fake_dsf(x, 2822400, 2, (uint8_t *[]){all, all}, cut, true, NULL) || !fake_dsf(y, 2822400, 2, (uint8_t *[]){all + cut, all + cut}, 352800 - cut, true, NULL)) exit(2); free(all);
      player_play(x, 0, false); player_next(y); from = hw.frames; CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(900); CHECK(player_get().song == hash_text(y) && player_get().state == PLAYER_PLAYING); int jump = 0; for (long long i = from + 20000; i < from + 150000 && i < hw.frames && i < hw.heard_room; ++i) { int d = abs(hw.heard[i] / 2 - hw.heard[i - 1] / 2); jump = d > jump ? d : jump; } CHECK(jump < 1 << 24 && jump > 1 << 20, "loncatan %.3f, %lld dari %lld", jump / 1073741824.0, from, hw.frames); }
    /* To the headphones in the middle of a song, and back: the place stays, the rate changes. */
    player_play(a, 1000, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(200); ao_route("AA:BB:CC:00:00:01"); player_seek(2000); rest(900); long long f0 = *far; *peak = 0; rest(500);
    CHECK(player_get().out_rate == 44100 && player_get().state == PLAYER_PLAYING && near(player_get().position_ms, 3200, 300) && near((int)(*far - f0), 22050, 4000), "%d Hz, %d ms, %lld", player_get().out_rate, player_get().position_ms, *far - f0); CHECK(near(*peak, 16384, 100), "%d", *peak);
    player_seek(1000); rest(200); CHECK(player_get().out_rate == 44100 && near(player_get().position_ms, 1100, 250)); int o = *opens;
    player_play(flac, 0, false); player_next(brief); CHECK(wait_state(PLAYER_PLAYING, 1500)); CHECK(wait_turn(3, 2500) && *opens == o && player_get().out_rate == 44100, "%d kali", *opens - o); /* both at 44.1: no break */
    player_play(a, 1000, true); CHECK(wait_state(PLAYER_PAUSED, 1500)); ao_route(""); player_seek(1500); rest(100); CHECK(player_get().state == PLAYER_PAUSED && player_get().position_ms == 1500 && player_get().out_rate == 176400, "%d, %d ms, %d Hz", player_get().state, player_get().position_ms, player_get().out_rate);
    player_pause(false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300); CHECK(near(player_get().position_ms, 1750, 150));
    /* A small DAC on the cable that doesn't know such rates still plays it. */
    hw.usb_card = 2; hw.usb_most_bytes = 4; hw.usb_most_rate = 192000; port.sound = dir; mkdir(at_place(1, "card2", NULL, 0), 0755); at_place(1, "card2/pcm0p", "", 0); cards(" 2 [PD6 ]: USB-Audio - AKLIAM PD6\n");
    ao_route(AO_USB); player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); CHECK(player_get().out_rate == 176400); hw.usb_most_rate = 96000; player_play(a, 0, false); player_stop(); player_start(NULL); player_play(a, 500, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); rest(300);
    CHECK(player_get().out_rate == 44100 && near(player_get().position_ms, 750, 150), "%d Hz", player_get().out_rate);
    /* The cable goes in while the song plays, or waits: it goes on there, and back at the sockets it is whole again. */
    for (int i = 0; i < 2; ++i) {
        ao_route(""); player_seek(1000); CHECK(wait_state(PLAYER_PLAYING, 700)); rest(200); CHECK(player_get().out_rate == 176400 && near(player_get().position_ms, 1200, 150), "%d Hz, %d ms", player_get().out_rate, player_get().position_ms);
        if (i) { player_pause(true); CHECK(wait_state(PLAYER_PAUSED, 700)); }
        ao_route(AO_USB); player_seek(2000); rest(200); if (i) { CHECK(player_get().state == PLAYER_PAUSED); player_pause(false); } CHECK(wait_state(PLAYER_PLAYING, 700)); rest(200);
        CHECK(player_get().state == PLAYER_PLAYING && player_get().out_rate == 44100 && near(player_get().position_ms, 2300, 200), "%d: %d, %d Hz, %d ms", i, player_get().state, player_get().out_rate, player_get().position_ms);
    }
    ao_route("");
    /* Packed as DST, or no DSD at all behind the name: refused, never given to anybody who might play the bits as noise. */
    char p[200]; snprintf(p, sizeof(p), "%s/palsu.dsf", dir); write_file(p, "FAKE\nms=9000\n", 13); char other[200]; snprintf(other, sizeof(other), "%s/samaran.wav", dir); const char *no[] = {one_bit("rapat.dff", 2822400, 100), p, other}; if (rename(no[0], other)) exit(2); one_bit("rapat.dff", 2822400, 100);
    int asked = decoder_asked(); for (int i = 0; i < 3; ++i) { player_play(no[i], 0, false); CHECK(wait_state(PLAYER_BAD_FILE, 1500), "%d", i); } CHECK(decoder_asked() == asked, "%d", decoder_asked() - asked);
    player_play(a, 0, false); CHECK(wait_state(PLAYER_PLAYING, 1500)); dlclose(lib);
}

int main(int argc, char **argv)
{
    const char *part = argc > 1 ? argv[1] : "basic";
    hw.heard_room = 48000 * 90; hw.heard = calloc((size_t)hw.heard_room, sizeof(int));
    ao_take_back = fake_take_back;
    if (!mkdtemp(dir) || !decoder_load() || !player_start(NULL)) return 2;
    if (!strcmp(part, "basic")) part_basic();
    else if (!strcmp(part, "bad")) part_bad();
    else if (!strcmp(part, "storm")) part_storm();
    else if (!strcmp(part, "units")) part_units();
    else if (!strcmp(part, "tune")) part_tune();
    else if (!strcmp(part, "bluetooth")) part_bluetooth();
    else if (!strcmp(part, "pindah")) part_pindah();
    else if (!strcmp(part, "jeda")) part_jeda();
    else if (!strcmp(part, "halus")) part_halus();
    else if (!strcmp(part, "usb")) part_usb();
    else if (!strcmp(part, "sigap")) part_sigap();
    else if (!strcmp(part, "charge")) part_charge();
    else if (!strcmp(part, "gapless")) part_gapless();
    else if (!strcmp(part, "dsd")) part_dsd();
    else if (!strcmp(part, "clocks")) part_clocks();
    else if (!strcmp(part, "lain")) part_others();
    else part_sleep();
    CHECK(hw.silent == 0, "%lld bagian dikirim ke jalur bisu", hw.silent); /* everything sent was heard */
    player_stop(); decoder_unload();
    CHECK(hw.dac_powered == 0);
    free(hw.heard);
    char cmd[sizeof(dir) + 20]; snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir); if (system(cmd)) return 2;
    char name[40]; snprintf(name, sizeof(name), "pemutar %s", part);
    return CHECK_DONE(name);
}
