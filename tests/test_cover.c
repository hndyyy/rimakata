/* Pictures of every kind: read right, with little memory, and never a crash. Also the mark for a visit that broke off.
 * test_cover <folder with pictures> */
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"
#include "cover.h"
#include "fake_hw.h"
#include "guard.h"
#include "jpeg.h"
#include "tags.h"
#include "util.h"

#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#include "stb_image.h"

static char root[] = "/tmp/rimakata-gambar-XXXXXX";
static atomic_bool halted;

static const char *at(const char *name)
{
    static char p[4][600]; static int i; i = (i + 1) % 4;
    snprintf(p[i], sizeof(p[i]), "%s/%s", root, name); return p[i];
}

/* How far a small picture is from the averages of the large one. */
static double distance(const uint8_t *mine, int w, int h, const uint8_t *full, int W, int H)
{
    int s = W / w; double off = 0; (void)H;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) {
                int sum = 0; for (int v = 0; v < s; ++v) for (int u = 0; u < s; ++u) sum += full[((y * s + v) * W + x * s + u) * 3 + c];
                double d = (double)sum / (s * s) - mine[(y * w + x) * 3 + c]; off += d < 0 ? -d : d;
            }
    return off / (w * h * 3.0);
}

static uint8_t *load(const char *path, int least, bool coarse, int *w, int *h, int *fw)
{
    int fh; FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f);
    uint8_t *out = jpeg_read(f, n, least, coarse, &halted, w, h, fw, &fh); fclose(f); return out;
}

static long status(const char *row)
{
    char s[8000]; FILE *f = fopen("/proc/self/status", "r"); size_t n = f ? fread(s, 1, sizeof(s) - 1, f) : 0; if (f) fclose(f); s[n] = 0;
    char *p = strstr(s, row); return p ? atol(p + strlen(row)) : 0;
}

static void copy(const char *from, const char *to)
{
    size_t n; char *d = read_file(from, 8 << 20, &n); CHECK(d && write_file(to, d, n), "%s", from); free(d);
}

static void test_right(const char *folder)
{
    static const struct { const char *name; int w, h; } all[] = {
        {"444-3000.jpg", 375, 375}, {"420-3600.jpg", 450, 450}, {"422-1500.jpg", 375, 350}, {"420-901.jpg", 450, 601}, {"444-500.jpg", 500, 500},
        {"420-300.jpg", 300, 300}, {"abu-800.jpg", 400, 400}, {"prog-2880.jpg", 360, 360}, {"prog-2560.jpg", 320, 325}, {"prog-640.jpg", 80, 80}};
    char path[600];
    for (size_t i = 0; i < ARRAY_LEN(all); ++i) {
        int w, h, fw, W = 0, H = 0, n; snprintf(path, sizeof(path), "%s/%s", folder, all[i].name);
        bool prog = all[i].name[0] == 'p' && all[i].w < 360;
        if (prog) CHECK(!load(path, 360, false, &w, &h, &fw) && fw > 0, "%s: seharusnya ditolak dulu", all[i].name);
        uint8_t *mine = load(path, all[i].w == 375 && all[i].h == 350 ? 340 : 360, prog, &w, &h, &fw), *full = stbi_load(path, &W, &H, &n, 3);
        CHECK(mine && full && w == all[i].w && h == all[i].h && fw == W, "%s: %d x %d", all[i].name, mine ? w : 0, mine ? h : 0);
        if (mine && full) { double off = distance(mine, w, h, full, W, H); printf("  %-14s beda %.2f\n", all[i].name, off); CHECK(off < (all[i].name[0] == 'p' ? 7 : 2.5), "%s: beda rata-rata %.2f", all[i].name, off); }
        free(mine); stbi_image_free(full);
    }
    int w, h, fw; snprintf(path, sizeof(path), "%s/cmyk-700.jpg", folder); CHECK(!load(path, 360, true, &w, &h, &fw));
    halted = true; snprintf(path, sizeof(path), "%s/420-3600.jpg", folder); uint64_t t = now_ms(); CHECK(!load(path, 360, false, &w, &h, &fw) && now_ms() - t < 200); halted = false;
}

/* As the app does it, with the memory of the Disc. */
static void test_memory(const char *folder)
{
    static const char *const all[] = {"444-3000.jpg", "420-3600.jpg", "prog-2880.jpg", "prog-2560.jpg", "prog-640.jpg", "422-1500.jpg", "cmyk-700.jpg"};
    char from[600]; mkdir(at("album"), 0755); mkdir(at("simpan"), 0755); write_file(at("album/lagu.flac"), "bukan lagu", 10);
    for (size_t i = 0; i < ARRAY_LEN(all); ++i) {
        snprintf(from, sizeof(from), "%s/%s", folder, all[i]); copy(from, at("album/cover.jpg"));
        setenv("RIMAKATA_MEMORY", "2000", 1);
        FILE *f = fopen("/proc/self/clear_refs", "w"); if (f) { fputs("5", f); fclose(f); }
        long before = status("VmRSS:"); cover *c = cover_make(at("album/lagu.flac"), i + 1, at("simpan"), true); long peak = status("VmHWM:") - before;
        char kept[60]; snprintf(kept, sizeof(kept), "simpan/%016zx.besar", i + 1);
        CHECK(c && c->full && file_exists(at(kept)), "%s", all[i]); CHECK(peak < 34 << 10, "%s memakai %ld KB", all[i], peak); printf("  %-14s puncak %.1f MB\n", all[i], (double)peak / 1024); cover_free(c);
        /* Little memory: small needs still work, large ones are left alone, and nothing is stored for good. */
        for (int mb = 0; mb <= 40; mb += 20) {
            char s[20]; snprintf(s, sizeof(s), "%ld", status("VmRSS:") / 1024 + mb); setenv("RIMAKATA_MEMORY", s, 1); snprintf(kept, sizeof(kept), "simpan/%016zx.besar", 100 * i + 50 + (size_t)mb);
            c = cover_make(at("album/lagu.flac"), 100 * i + 50 + (size_t)mb, at("simpan"), true); CHECK(c && c->full && c->thumb);
            CHECK(file_exists(at(kept)) == (mb >= (i == 6 ? 40 : 20)), "%s dengan %d MB", all[i], mb); cover_free(c);
        }
    }
    unsetenv("RIMAKATA_MEMORY");
    /* Careful mode reads nothing new, but still shows what is kept. */
    CHECK(covers_start(at("simpan"), true, NULL)); cover_job job = {.id = 999}; snprintf(job.path, sizeof(job.path), "%s", at("album/lagu.flac")); covers_want(true, &job, 1);
    for (int i = 0; i < 100 && !covers_get(true, 999); ++i) usleep(20000);
    CHECK(covers_get(true, 999)); covers_stop(); CHECK(!file_exists(at("simpan/00000000000003e7.besar"))); CHECK(covers_start(at("simpan"), false, NULL)); covers_stop();
}

/* The picture lies in the song: found without reading it, also behind a large tag. */
static void test_place(const char *folder)
{
    char from[600]; size_t n; snprintf(from, sizeof(from), "%s/444-3000.jpg", folder); uint8_t *art = (uint8_t *)read_file(from, 8 << 20, &n);
    uint8_t head[] = {'f', 'L', 'a', 'C', 0, 0, 0, 34}, info[34] = {[10] = 0x0A, [11] = 0xC4, [12] = 0x42}, mime[] = "image/jpeg"; size_t whole = 32 + 10 + n;
    FILE *f = fopen(at("album/isi.flac"), "wb"); fwrite(head, 1, 8, f); fwrite(info, 1, 34, f);
    uint8_t h[4] = {128 | 6, (uint8_t)(whole >> 16), (uint8_t)(whole >> 8), (uint8_t)whole}, p[42] = {[3] = 3, [7] = 10};
    memcpy(p + 8, mime, 10); p[38] = (uint8_t)(n >> 24); p[39] = (uint8_t)(n >> 16); p[40] = (uint8_t)(n >> 8); p[41] = (uint8_t)n;
    fwrite(h, 1, 4, f); fwrite(p, 1, 42, f); fwrite(art, 1, n, f); fclose(f);
    tags_place place; CHECK(tags_picture(at("album/isi.flac"), 64 << 20, &place) && !place.data && place.at == 8 + 34 + 4 + 42 && place.length == n, "%lld %zu", (long long)place.at, place.length);
    CHECK(!tags_picture(at("album/isi.flac"), 1000, &place));
    unlink(at("album/cover.jpg")); cover *c = cover_make(at("album/isi.flac"), 777, at("simpan"), true); CHECK(c && file_exists(at("simpan/0000000000000309.besar"))); cover_free(c);
    CHECK(truncate(at("album/isi.flac"), (off_t)(n / 2)) == 0 && !tags_picture(at("album/isi.flac"), 64 << 20, &place)); free(art);
}

/* The picture out of focus: dark enough for white words everywhere, and without an edge, whatever the cover looks like. */
static void test_scene(void)
{
    static uint32_t full[COVER_FULL * COVER_FULL]; cover c = {.full = full}; int worst = 0; double least = 99;
    static const uint32_t inks[] = {0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0xFF86A5, 0x808080};
    for (size_t g = 0; g < ARRAY_LEN(inks); ++g) for (size_t k = 0; k < ARRAY_LEN(inks); ++k) {
        for (int i = 0; i < COVER_FULL * COVER_FULL; ++i) { int x = i % COVER_FULL - 180, y = i / COVER_FULL - 180; full[i] = 0xFF000000 | ((k % 3 == 0 ? x * x + y * y < 31 * 31 : k % 3 == 1 ? x > 0 && y > 0 : (x + 400) / 40 % 3 == 0) ? inks[k] : inks[g]); }
        cover_scene s; CHECK(cover_scene_make(77, &c, 0, &s) && s.back && !s.disc); int step = 0; double low = 99;
        for (int i = 0; s.back && i < COVER_FULL * (COVER_FULL - 1) - 1; ++i) for (int b = 0; b < 24; b += 8) {
            int here = (int)(s.back[i] >> b & 255), right = (int)(s.back[i + 1] >> b & 255), under = (int)(s.back[i + COVER_FULL] >> b & 255);
            if (i % COVER_FULL < COVER_FULL - 1 && abs(here - right) > step) step = abs(here - right);
            if (abs(here - under) > step) step = abs(here - under);
            if (!b && i % 37 == 0) { double q = contrast(0xFFFFFF, s.back[i] & 0xFFFFFF); low = q < low ? q : low; }
        }
        CHECK(step <= 8, "%06X di atas %06X: loncat %d", inks[k], inks[g], step); CHECK(low >= 6.5 && contrast(0xFFFFFF, s.mean) >= 6.5, "%06X di atas %06X: kontras %.1f", inks[k], inks[g], low);
        worst = step > worst ? step : worst; least = low < least ? low : least; cover_scene_free(&s);
    }
    printf("  sampul buram: beda titik bersebelahan paling besar %d, kontras paling rendah %.1f\n", worst, least);
}

/* A small file that says it is a small picture, and unpacks to fifty megabytes. */
static void test_swollen(void)
{
    enum { ROUNDS = 200000 }; static uint8_t z[ROUNDS * 13 / 8 + 100]; size_t bit = 0; uint8_t head[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 1, 0xF4, 0, 0, 1, 0xF4, 8, 2, 0, 0, 0, 0, 0, 0, 0};
    #define BITS(v, n) for (int b = (n) - 1; b >= 0; --b, ++bit) if ((v) >> b & 1) z[bit / 8] |= (uint8_t)(1 << bit % 8)
    z[0] = 0x78; z[1] = 0x01; bit = 16; BITS(1, 1); BITS(2, 2); BITS(0x30, 8); for (int i = 0; i < ROUNDS; ++i) { BITS(0xC5, 8); BITS(0, 5); } BITS(0, 7); size_t n = bit / 8 + 5; uint8_t part[8] = {(uint8_t)(n >> 24), (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n, 'I', 'D', 'A', 'T'}, end[] = {0, 0, 0, 0, 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0, 0, 0, 0};
    unlink(at("album/cover.jpg")); FILE *f = fopen(at("album/cover.png"), "wb"); fwrite(head, 1, sizeof(head), f); fwrite(part, 1, 8, f); fwrite(z, 1, n, f); fwrite(end, 1, sizeof(end), f); fclose(f); setenv("RIMAKATA_MEMORY", "2000", 1);
    f = fopen("/proc/self/clear_refs", "w"); if (f) { fputs("5", f); fclose(f); } long before = status("VmRSS:"); cover *c = cover_make(at("album/lagu.flac"), 4242, at("simpan"), true); long peak = status("VmHWM:") - before; printf("  gambar yang membengkak: %zu KB, puncak %.1f MB\n", n >> 10, (double)peak / 1024); CHECK(c && c->full && peak < 34 << 10, "%ld KB", peak); cover_free(c); unsetenv("RIMAKATA_MEMORY"); unlink(at("album/cover.png"));
}

static void test_broken(const char *folder)
{
    static const char *const all[] = {"420-300.jpg", "444-500.jpg", "prog-640.jpg", "422-1500.jpg", "abu-800.jpg"}; char path[600]; srand(11); int read = 0, tried = 0;
    for (size_t i = 0; i < ARRAY_LEN(all); ++i) {
        snprintf(path, sizeof(path), "%s/%s", folder, all[i]); size_t n; uint8_t *d = (uint8_t *)read_file(path, 8 << 20, &n), *b = malloc(n);
        for (int k = 0; d && k < 260; ++k, ++tried) {
            memcpy(b, d, n); size_t cut = k % 4 ? n : (size_t)rand() % n + 1, zone = k % 3 ? (cut < 700 ? cut : 700) : cut;
            for (int e = rand() % 9; e >= 0; --e) b[(size_t)rand() % zone] = (uint8_t)(rand() % 3 ? rand() : 255);
            FILE *f = fmemopen(b, cut, "rb"); int w, h, fw, fh; uint8_t *out = jpeg_read(f, cut, 360, k & 1, &halted, &w, &h, &fw, &fh); read += out != NULL;
            if (out) CHECK(w > 0 && h > 0 && (long)w * h < 6 << 20); free(out); fclose(f);
        }
        if (d) { int w, h, fw, fh; FILE *f = fmemopen(d, n * 4 / 5, "rb"); uint8_t *out = jpeg_read(f, n * 4 / 5, 300, true, &halted, &w, &h, &fw, &fh); CHECK(out, "%s terpotong seperlima", all[i]); free(out); fclose(f);
                 f = fmemopen(d, n, "rb"); out = jpeg_read(f, 600, 300, true, &halted, &w, &h, &fw, &fh); CHECK(!out); free(out); fclose(f); }
        free(d); free(b);
    }
    printf("  %d dari %d gambar rusak masih terbaca\n", read, tried);
}

static bool holds(const char *file, const char *what)
{
    char *s = read_file(file, 1 << 20, NULL); bool yes = s && strstr(s, what); free(s); return yes;
}
/* The same within that time. */
static bool comes(const char *file, const char *what, int ms) { for (int i = 0; i <= ms / 20; ++i) { if (holds(file, what)) return true; usleep(20000); } return false; }
/* All of these, one after the other. */
static bool in_order(const char *file, const char *const *rows, int count)
{
    char *s = read_file(file, 1 << 20, NULL), *p = s; for (int i = 0; p && i < count; ++i) if ((p = strstr(p, rows[i]))) p += strlen(rows[i]); free(s); return p != NULL;
}

static int times_in(const char *file, const char *what)
{
    char *s = read_file(file, 1 << 20, NULL); int n = 0; for (char *p = s; p && (p = strstr(p, what)); p += strlen(what)) ++n; free(s); return n;
}

static void test_guard(void)
{
    const char *data = at("data"), *app = at("app"); char d[600], a[600]; snprintf(d, sizeof(d), "%s", data); snprintf(a, sizeof(a), "%s", app); mkdir(d, 0755); mkdir(a, 0755);
    CHECK(!guard_start(d, a)); guard_step("langkah %d", 1); CHECK(file_exists(at("data/belum-selesai")) && comes(at("app/jejak.txt"), "langkah 1", 600) && holds(at("app/jejak.txt"), " MB ")); guard_stop();
    CHECK(!file_exists(at("data/belum-selesai")) && holds(at("app/jejak.txt"), "closed")); guard_step("sesudah"); guard_soon("sesudah"); usleep(100000); CHECK(!holds(at("app/jejak.txt"), "sesudah"));
    /* The card takes its time: whoever tells a step doesn't wait for it, and nothing is lost or mixed up. */
    hw.card_ms = 600; uint64_t t = now_ms(); CHECK(!guard_start(d, a)); for (int i = 0; i < 12; ++i) if (i % 3) guard_step("baris %02d", i); else guard_soon("baris %02d", i); CHECK(now_ms() - t < 500, "%d ms", (int)(now_ms() - t));
    static const char *const twelve[] = {"Rimakata ", "baris 00", "baris 01", "baris 02", "baris 03", "baris 04", "baris 05", "baris 06", "baris 07", "baris 08", "baris 09", "baris 10", "baris 11"};
    CHECK(comes(at("app/jejak.txt"), "baris 11", 3000) && in_order(at("app/jejak.txt"), twelve, 13)); t = now_ms(); guard_step("terakhir"); CHECK(now_ms() - t < 100, "%d ms", (int)(now_ms() - t)); guard_stop(); static const char *const end[] = {"baris 11", "terakhir", "closed"}; CHECK(in_order(at("app/jejak.txt"), end, 3)); hw.card_ms = 0;
    /* It goes there at once though, not within two seconds. */
    CHECK(!guard_start(d, a)); usleep(300000); guard_step("segera"); CHECK(comes(at("app/jejak.txt"), "segera", 700)); guard_stop();
    /* A restart: the process is simply gone. What it told a moment before is safe. */
    if (fork() == 0) { guard_start(d, a); guard_step("sebelum mati"); usleep(400000); _exit(0); }
    sleep(1); CHECK(file_exists(at("data/belum-selesai")));
    /* The visit after that waits for the card at each step, so its trace would end exactly where it broke off. */
    if (fork() == 0) { guard_start(d, a); guard_step("persis sebelum mati"); _exit(0); }
    sleep(1); CHECK(holds(at("app/jejak-restart.txt"), "sebelum mati") && holds(at("app/jejak.txt"), "careful") && holds(at("app/jejak.txt"), "persis sebelum mati")); setenv("RIMAKATA_GOOD_MS", "1500", 1);
    CHECK(guard_start(d, a)); CHECK(holds(at("app/jejak-restart.txt"), "persis sebelum mati") && holds(at("app/jejak.txt"), "careful")); guard_soon("halaman"); CHECK(comes(at("app/jejak.txt"), "went well", 6000) && holds(at("app/jejak.txt"), "halaman"));
    CHECK(!file_exists(at("data/belum-selesai"))); /* that minute was fine */
    hw.card_ms = 600; t = now_ms(); guard_step("tidak menunggu lagi"); CHECK(now_ms() - t < 100, "%d ms", (int)(now_ms() - t)); hw.card_ms = 0;
    /* It never grows without end. */
    guard_stop(); setenv("RIMAKATA_GOOD_MS", "60000", 1); CHECK(write_file(at("data/belum-selesai"), "1\n", 2) && guard_start(d, a)); for (int i = 0; i < 600; ++i) guard_step("%0900d", i);
    /* When it is full, the last steps are still known, in whole rows: a report is about those. */
    static char few[GUARD_LAST + 1]; int whole = 0; guard_step("yang terakhir"); guard_last(few); sscanf(few, "%*f %*f MB %n", &whole); const char *z = strstr(few, "yang terakhir\n"); CHECK(z && !z[14] && whole > 0 && strlen(few) > 5000, "%d, %d byte: %.40s", whole, (int)strlen(few), few); guard_stop(); struct stat st; CHECK(stat(at("app/jejak.txt"), &st) == 0 && st.st_size > 120 << 10 && st.st_size < 135 << 10, "%ld", (long)st.st_size);
    /* No card and no data folder: nothing happens, and it isn't careful for ever. */
    CHECK(!guard_start("/tidak/ada", "/tidak/ada")); guard_step("x"); guard_last(few); CHECK(strstr(few, "  x\n") && !strstr(few, "yang terakhir")); guard_stop(); unsetenv("RIMAKATA_GOOD_MS");
    pid_t p = fork(); if (!p) { guard_start(d, a); guard_signals(); abort(); }
    sleep(1); CHECK(holds(at("app/jejak.txt"), "crash: signal 06")); CHECK(guard_start(d, a)); guard_stop();
    /* What still waited for the card goes before the crash, and only once, also when the other thread comes by meanwhile. */
    if (fork() == 0) { hw.card_ms = 800; guard_start(d, a); guard_signals(); usleep(300000); hw.crash_ms = 1200; guard_step("belum tertulis"); abort(); }
    usleep(2000000); static const char *const last[] = {"Rimakata ", "belum tertulis", "crash: signal 06"}; CHECK(in_order(at("app/jejak.txt"), last, 3)); CHECK(times_in(at("app/jejak.txt"), "belum tertulis") == 1, "%d kali", times_in(at("app/jejak.txt"), "belum tertulis")); CHECK(guard_start(d, a)); guard_stop();
}

/* Whoever comes with a question has often opened the app again before. So the visit before the last is still there, and the last one that broke off stays until another one does. */
static void visit(const char *d, const char *a, const char *step) { CHECK(!guard_start(d, a)); guard_step("%s", step); guard_stop(); }
static void test_visits(void)
{
    char d[600], a[600], now[600], last[600], broken[600]; snprintf(d, sizeof(d), "%s", at("data2")); snprintf(a, sizeof(a), "%s", at("app2")); mkdir(d, 0755); mkdir(a, 0755);
    snprintf(now, sizeof(now), "%s/jejak.txt", a); snprintf(last, sizeof(last), "%s/jejak-lalu.txt", a); snprintf(broken, sizeof(broken), "%s/jejak-restart.txt", a);
    visit(d, a, "kunjungan satu"); CHECK(!file_exists(last) && !file_exists(broken)); visit(d, a, "kunjungan dua");
    CHECK(holds(now, "kunjungan dua") && !holds(now, "satu") && holds(last, "kunjungan satu") && holds(last, "closed") && times_in(last, "Rimakata ") == 1 && !file_exists(broken));
    /* The Disc restarts long after the first minute: nothing is careful, but it can still be read, and not only until the next visit. */
    if (fork() == 0) { setenv("RIMAKATA_GOOD_MS", "100", 1); guard_start(d, a); guard_step("kunjungan tiga"); for (int i = 0; i < 300 && !holds(now, "went well"); ++i) usleep(20000); guard_step("tepat sebelum mati"); usleep(400000); _exit(0); }
    CHECK(comes(now, "tepat sebelum mati", 8000)); usleep(500000); visit(d, a, "kunjungan empat");
    static const char *const three[] = {"Rimakata ", "kunjungan tiga", "tepat sebelum mati"}; CHECK(in_order(broken, three, 3) && !holds(broken, "closed") && holds(last, "kunjungan dua") && holds(now, "kunjungan empat"));
    visit(d, a, "kunjungan lima"); CHECK(holds(broken, "kunjungan tiga") && holds(last, "kunjungan empat") && holds(now, "kunjungan lima") && !holds(now, "empat"));
    /* What went wrong after the end stands behind "closed": that one was closed all the same. */
    guard_after("versi baru tidak terbuka"); visit(d, a, "kunjungan enam"); CHECK(holds(last, "versi baru tidak terbuka") && holds(broken, "kunjungan tiga"));
    /* The version that was just fetched goes on with the steps of the one before. If it breaks off, that is no closed visit, whatever stands in the middle. */
    if (fork() == 0) { setenv("RIMAKATA_GOOD_MS", "100", 1); guard_goes_on(); guard_start(d, a); for (int i = 0; i < 300 && !holds(now, "went well"); ++i) usleep(20000); guard_step("versi baru"); usleep(400000); _exit(0); }
    CHECK(comes(now, "versi baru", 8000)); CHECK(holds(now, "kunjungan enam") && holds(last, "kunjungan lima")); usleep(500000); visit(d, a, "kunjungan tujuh"); CHECK(holds(broken, "kunjungan enam") && holds(broken, "versi baru") && !holds(broken, "tiga") && holds(last, "kunjungan lima"));
    /* An empty one, one of something else, and none at all. */
    CHECK(write_file(now, "", 0)); visit(d, a, "kunjungan delapan"); CHECK(holds(now, "delapan")); CHECK(write_file(now, "closed", 6)); visit(d, a, "kunjungan sembilan"); unlink(now); visit(d, a, "kunjungan sepuluh"); CHECK(holds(now, "sepuluh"));
    /* Twenty visits leave three files, not twenty. */
    for (int i = 0; i < 20; ++i) visit(d, a, "lagi"); int n = 0; DIR *f = opendir(a); for (struct dirent *e; f && (e = readdir(f));) n += e->d_name[0] != '.'; if (f) closedir(f); CHECK(n == 3, "%d", n);
}

int main(int argc, char **argv)
{
    if (argc < 3 || !mkdtemp(root)) return 2;
    if (!strcmp(argv[2], "baca")) { test_right(argv[1]); test_memory(argv[1]); test_swollen(); test_place(argv[1]); test_scene(); }
    else if (!strcmp(argv[2], "rusak")) test_broken(argv[1]);
    else { test_guard(); test_visits(); }
    char cmd[100]; snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root); if (system(cmd)) return 2;
    return CHECK_DONE(argv[2]);
}
