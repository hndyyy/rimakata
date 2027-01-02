#include "store.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "autoeq.h"
#include "eq.h"
#include "theme.h"
#include "util.h"

static char folder[512];
static char last_saved[3600]; /* the settings as they were written */

/* A number for each of the songs it was last set for, without their names. */
typedef struct {
    uint64_t song;
    int ms;
} entry;
typedef struct {
    const char *file;
    int low, high, most, count;
    entry *list;
} table;
static entry shift_list[2000], place_list[100], sound_list[50];
#define SOUNDS ((22 + AUTOEQ_MOST) * CROSS_COUNT) /* as on the Disc, off, 20 presets and the curves from the card, each with any crossfeed */
static table shifts = {"geser", -10000, 10000, ARRAY_LEN(shift_list), 0, shift_list}, places = {"tempat", 0, 86400000, ARRAY_LEN(place_list), 0, place_list},
             sounds = {"suara", 1, SOUNDS, ARRAY_LEN(sound_list), 0, sound_list};

const char *store_path(const char *name, char *out, unsigned long size)
{
    snprintf(out, size, "%s/%s", folder, name);
    return out;
}

#define ROOM (16 << 20)

bool store_roomy(void)
{
    struct statvfs disk;
    return statvfs(folder, &disk) || (uint64_t)disk.f_bavail * disk.f_frsize >= ROOM;
}

static int limit(long value, long low, long high, long otherwise)
{
    return (int)(value < low || value > high ? otherwise : value);
}

static void table_load(table *t)
{
    char path[600], *data = read_file(store_path(t->file, path, sizeof(path)), 200000, NULL);
    t->count = 0;
    for (char *row = data; row && *row && t->count < t->most;) {
        unsigned long long song;
        int ms;
        if (sscanf(row, "%llx %d", &song, &ms) == 2 && ms >= t->low && ms <= t->high && ms)
            t->list[t->count++] = (entry){song, ms};
        row = strchr(row, '\n');
        if (row)
            ++row;
    }
    free(data);
}

static int table_get(const table *t, const char *song)
{
    uint64_t key = hash_text(song);
    for (int i = 0; i < t->count; ++i)
        if (t->list[i].song == key)
            return t->list[i].ms;
    return 0;
}

/* 0 forgets the song. When there are too many, the one that wasn't set for the longest time goes. */
static void table_set(table *t, const char *song, int ms)
{
    ms = ms > t->high ? t->high : ms < t->low ? t->low : ms;
    if (ms == table_get(t, song))
        return;
    uint64_t key = hash_text(song);
    int kept = 0;
    for (int i = 0; i < t->count; ++i)
        if (t->list[i].song != key)
            t->list[kept++] = t->list[i];
    if (ms) {
        if (kept == t->most)
            memmove(t->list, t->list + 1, sizeof(entry) * (size_t)--kept);
        t->list[kept++] = (entry){key, ms};
    }
    t->count = kept;
    char *data = NULL, path[600];
    size_t length = 0;
    FILE *f = open_memstream(&data, &length);
    if (!f)
        return;
    for (int i = 0; i < t->count; ++i)
        fprintf(f, "%016llx %d\n", (unsigned long long)t->list[i].song, t->list[i].ms);
    if (fclose(f) == 0)
        write_file(store_path(t->file, path, sizeof(path)), data, length);
    free(data);
}

int store_shift(const char *song) { return table_get(&shifts, song); }
void store_set_shift(const char *song, int ms) { table_set(&shifts, song, ms); }
int store_place(const char *song) { return table_get(&places, song); }
void store_set_place(const char *song, int ms) { table_set(&places, song, ms); }

bool store_sound(const char *device, int *eq, int *cross)
{
    int n = table_get(&sounds, device) - 1;
    if (n < 0)
        return false;
    *eq = n / CROSS_COUNT - 1;
    *cross = n % CROSS_COUNT;
    return true;
}

void store_set_sound(const char *device, int eq, int cross)
{
    table_set(&sounds, device, (eq + 1) * CROSS_COUNT + cross + 1);
}

int store_recent(recent_source *list, int max)
{
    char path[600], *data = read_file(store_path("riwayat", path, sizeof(path)), 65536, NULL), *next = NULL;
    int count = 0;
    for (char *row = data ? strtok_r(data, "\n", &next) : NULL; row && count < max; row = strtok_r(NULL, "\n", &next)) {
        char *name = strchr(row, ' ');
        long kind = strtol(row, NULL, 10);
        if (!isdigit((unsigned char)*row) || !name || kind > 99 || strlen(name + 1) >= sizeof(list[0].name))
            continue;
        memset(&list[count], 0, sizeof(list[0]));
        list[count].kind = (int)kind;
        strcpy(list[count++].name, name + 1);
    }
    free(data);
    return count;
}

void store_set_recent(const recent_source *list, int count)
{
    char *data = NULL, path[600];
    size_t length = 0;
    FILE *f = open_memstream(&data, &length);
    if (!f)
        return;
    for (int i = 0; i < count; ++i)
        if (!strchr(list[i].name, '\n')) /* a card can have even that in the name of a file */
            fprintf(f, "%d %s\n", list[i].kind, list[i].name);
    if (fclose(f) == 0)
        write_file(store_path("riwayat", path, sizeof(path)), data, length);
    free(data);
}

static bool unread; /* the settings are there but couldn't be read: they are better than what this visit knows, and stay */
static bool asked;  /* at this visit */

void store_init(const char *dir)
{
    asked = false;
    snprintf(folder, sizeof(folder), "%s", dir);
    char path[600];
    make_dirs(store_path("lirik", path, sizeof(path)));
    last_saved[0] = '\0';
    table_load(&shifts);
    table_load(&places);
    table_load(&sounds);
}

static void read_night(const char *value, saved_state *s)
{
    int kind, from, to, light;
    if (sscanf(value, "%d %d %d %d", &kind, &from, &to, &light) != 4 || kind < 0 || kind > 2 || from < 0 || from > 23 || to < 0 || to > 23 || from == to || light < !!kind || light > 100)
        return;
    s->night = kind;
    s->night_from = from;
    s->night_to = to;
    s->night_light = light;
}

static void read_light(const char *value, saved_state *s)
{
    int light, then;
    if (sscanf(value, "%d %d", &light, &then) != 2 || light < 5 || light > 100 || then < 1 || then > 100)
        return;
    s->light = light;
    s->light_then = then;
}

/* The same for each way the sound can go: microamps and minutes. One that makes no sense is forgotten, not the others. */
static void read_usage(const char *value, saved_state *s)
{
    usage u[USAGE_WAYS] = {0};
    sscanf(value, "%d %d %d %d %d %d", &u[0].microamps, &u[0].minutes, &u[1].microamps, &u[1].minutes, &u[2].microamps, &u[2].minutes);
    for (int i = 0; i < USAGE_WAYS; ++i)
        if (u[i].microamps >= 10000 && u[i].microamps <= 2000000 && u[i].minutes > 0 && u[i].minutes <= USAGE_MOST)
            s->used[i] = u[i];
}

saved_state store_load(void)
{
    saved_state s = {.volume = 40, .volume_before_14 = -1, .far_volume = 50, .usb_volume = 25, .eq = -1, .replay_gain = true, .ears = EARS_REST | EARS_USB, .carry_on = true, .translated = true, .lock = true, .lock_shows = 8, .dark_after = 30, .lyrics_dark = 300, .night_from = 21, .night_to = 6, .online = true, .disc_wifi = true};
    char path[600];
    char *data = NULL;
    store_path("terakhir", path, sizeof(path));
    for (int i = 0; i < 5 && !data; ++i) {
        if (i)
            usleep(20000);
        errno = 0;
        data = read_file(path, 8192, NULL);
        unread = !data && errno && errno != ENOENT;
        if (!unread)
            break;
    }
    if (unread)
        note("settings not read: %s", strerror(errno));
    /* What can't be read at two visits in a row is broken for good, and then new ones have to be kept. */
    char failed[600], aside[600];
    store_path("terakhir-gagal", failed, sizeof(failed));
    if (!unread)
        unlink(failed);
    else if (!asked && file_exists(failed) && rename(path, store_path("terakhir-rusak", aside, sizeof(aside))) == 0) {
        unread = false;
        unlink(failed);
    } else
        write_file(failed, "1", 1);
    asked = true;
    char *next = NULL;
    for (char *row = data ? strtok_r(data, "\n", &next) : NULL; row; row = strtok_r(NULL, "\n", &next)) {
        char *value = strchr(row, '=');
        if (!value)
            continue;
        *value++ = '\0';
        long n = strtol(value, NULL, 10);
        if (!strcmp(row, "lagu") && value[0] == '/' && strlen(value) < sizeof(s.path))
            strcpy(s.path, value);
        else if (!strcmp(row, "posisi"))
            s.position_ms = limit(n, 0, 86400000, 0);
        else if (!strcmp(row, "putar"))
            s.playing = n == 1;
        else if (!strcmp(row, "lirik"))
            s.on_lyrics = n == 1;
        else if (!strcmp(row, "volume-dac"))
            s.volume = limit(n, 0, 100, 40);
        else if (!strcmp(row, "volume"))
            s.volume_before_14 = limit(n, 0, 100, -1);
        else if (!strcmp(row, "volume-bt"))
            s.far_volume = limit(n, 0, 100, 50);
        else if (!strcmp(row, "volume-usb"))
            s.usb_volume = limit(n, 0, 100, 25);
        else if (!strcmp(row, "warna"))
            s.color = limit(n, 0, theme_count() - 1, 0);
        else if (!strcmp(row, "telinga"))
            s.ears = limit(n, 0, EARS_REST | EARS_USB, EARS_REST | EARS_USB);
        else if (!strcmp(row, "eq"))
            s.eq = limit(n, -1, 20 + AUTOEQ_MOST, -1);
        else if (!strcmp(row, "replaygain")) {
            s.replay_gain = n != 0;
            s.replay_gain_set = true;
        }
        else if (!strcmp(row, "preamp"))
            s.preamp = limit(n, -12, 12, 0);
        else if (!strcmp(row, "custom-ground"))
            s.custom_ground = (uint32_t)strtoul(value, NULL, 16);
        else if (!strcmp(row, "custom-ink"))
            s.custom_ink = (uint32_t)strtoul(value, NULL, 16);
        else if (!strcmp(row, "custom-accent"))
            s.custom_accent = (uint32_t)strtoul(value, NULL, 16);
        else if (!strcmp(row, "custom-dim"))
            s.custom_dim = (uint32_t)strtoul(value, NULL, 16);
        else if (!strcmp(row, "crossfeed"))
            s.cross = limit(n, 0, CROSS_COUNT - 1, CROSS_OFF);
        else if (!strcmp(row, "bluetooth") && strlen(value) < sizeof(s.bluetooth))
            strcpy(s.bluetooth, value);
        else if (!strcmp(row, "bahasa") && strlen(value) < sizeof(s.lang))
            strcpy(s.lang, value);
        else if (!strcmp(row, "acak"))
            s.shuffle = n == 1;
        else if (!strcmp(row, "lanjut"))
            s.carry_on = n != 0;
        else if (!strcmp(row, "kunci"))
            s.lock = n != 0;
        else if (!strcmp(row, "kunci-tampil"))
            s.lock_shows = limit(n, 3, 120, 8);
        else if (!strcmp(row, "kunci-jeda"))
            s.lock_after = limit(n, 0, 60, 0);
        else if (!strcmp(row, "kunci-wajah"))
            s.lock_face = limit(n, 0, FACE_COUNT - 1, FACE_DIGITS);
        else if (!strcmp(row, "kunci-menyala"))
            s.lock_stays = n == 1;
        else if (!strcmp(row, "layar-mati"))
            s.dark_after = limit(n, 10, 3600, 30);
        else if (!strcmp(row, "layar-lirik"))
            s.lyrics_dark = n == 0 ? 0 : limit(n, 10, 3600, 300);
        else if (!strcmp(row, "latar-lirik"))
            s.lyrics_back = limit(n, 0, BACK_COUNT - 1, BACK_ALBUM);
        else if (!strcmp(row, "huruf-lirik"))
            s.lyrics_size = limit(n, 0, LYRICS_SIZES - 1, 0);
        else if (!strcmp(row, "terjemahan"))
            s.translated = n != 0;
        else if (!strcmp(row, "terjemahan-online"))
            s.translate = n == 1; /* nothing else is a permission */
        else if (!strcmp(row, "huruf-menu"))
            s.menu_large = n == 1;
        else if (!strcmp(row, "urut-album"))
            s.album_sort = limit(n, 0, 3, 0);
        else if (!strcmp(row, "urut-lagu"))
            s.song_sort = limit(n, 0, 3, 0);
        else if (!strcmp(row, "malam"))
            read_night(value, &s);
        else if (!strcmp(row, "kecerahan"))
            read_light(value, &s);
        else if (!strcmp(row, "zona") && strlen(value) < sizeof(s.zone))
            strcpy(s.zone, value);
        else if (!strcmp(row, "baterai-mah"))
            s.battery_mah = limit(n, 100, 5000, 0);
        else if (!strcmp(row, "pemakaian"))
            read_usage(value, &s);
        else if (!strcmp(row, "lirik-online"))
            s.online = n != 0;
        else if (!strcmp(row, "lirik-cadangan"))
            s.spare = n == 1;
        else if (!strcmp(row, "wifi-disc"))
            s.disc_wifi = n != 0;
        else if (!strcmp(row, "kabar"))
            s.notice = n == 1;
        else if (!strcmp(row, "kabar-cek"))
            s.notice_known = strtoll(value, NULL, 10) > 0 ? strtoll(value, NULL, 10) : 0;
        else if (!strcmp(row, "kabar-versi") && newer_version(value, "0.0.0") && strlen(value) < sizeof(s.notice_version))
            strcpy(s.notice_version, value);
        else if (!strcmp(row, "kabar-buka"))
            s.notice_visits = limit(n, 0, INT_MAX - 1, 0);
        else if (!strcmp(row, "ulang"))
            s.repeat = limit(n, 0, 2, 0);
        else if (!strcmp(row, "sumber"))
            s.source = limit(n, 0, 99, 0);
        else if (!strcmp(row, "nama") && strlen(value) < sizeof(s.source_name))
            strcpy(s.source_name, value);
        else if (!strcmp(row, "sejak"))
            s.source_since = limit(n, 0, INT_MAX, 0);
        else if (!strcmp(row, "ke"))
            s.list_at = limit(n, 0, INT_MAX, 0);
        else if (!strcmp(row, "urutan") && sscanf(value, "%u %d %d", &s.order_seed, &s.order_first, &s.order_count) != 3)
            s.order_count = 0;
    }
    free(data);
    return s;
}

void store_save(const saved_state *s)
{
    if (unread)
        return;
    char data[sizeof(last_saved)], path[600], light[40] = "", zone[60] = "";
    if (s->light)
        snprintf(light, sizeof(light), "kecerahan=%d %d\n", s->light, s->light_then);
    if (s->zone[0])
        snprintf(zone, sizeof(zone), "zona=%s\n", s->zone);
    int n = snprintf(data, sizeof(data), "lagu=%s\nposisi=%d\nputar=%d\nlirik=%d\nvolume-dac=%d\nvolume-bt=%d\nvolume-usb=%d\nwarna=%d\ntelinga=%d\neq=%d\nreplaygain=%d\npreamp=%d\ncrossfeed=%d\nbluetooth=%s\nbahasa=%s\nacak=%d\nlanjut=%d\nkunci=%d\nkunci-tampil=%d\nkunci-jeda=%d\nlayar-mati=%d\nlayar-lirik=%d\nlatar-lirik=%d\nhuruf-lirik=%d\nhuruf-menu=%d\nurut-album=%d\nurut-lagu=%d\nmalam=%d %d %d %d\nbaterai-mah=%d\npemakaian=%d %d %d %d %d %d\nlirik-online=%d\nlirik-cadangan=%d\nwifi-disc=%d\nkabar=%d\nkabar-cek=%lld\nkabar-versi=%s\nkabar-buka=%d\nulang=%d\nsumber=%d\nsejak=%d\nurutan=%u %d %d\nke=%d\nnama=%s\nterjemahan=%d\nterjemahan-online=%d\nkunci-wajah=%d\nkunci-menyala=%d\n%s%scustom-ground=%06lX\ncustom-ink=%06lX\ncustom-accent=%06lX\ncustom-dim=%06lX\n", s->path,
                     (int)s->position_ms, s->playing, s->on_lyrics, s->volume, s->far_volume, s->usb_volume, s->color, s->ears, s->eq, s->replay_gain, s->preamp, s->cross, s->bluetooth, s->lang, s->shuffle, s->carry_on, s->lock, s->lock_shows, s->lock_after, s->dark_after, s->lyrics_dark, s->lyrics_back, s->lyrics_size, s->menu_large, s->album_sort, s->song_sort, s->night, s->night_from, s->night_to, s->night_light, s->battery_mah, s->used[0].microamps, s->used[0].minutes, s->used[1].microamps, s->used[1].minutes, s->used[2].microamps, s->used[2].minutes, s->online, s->spare, s->disc_wifi, s->notice, s->notice_known, s->notice_version, s->notice_visits, s->repeat, s->source,
                     s->source_since, s->order_seed, s->order_first, s->order_count, s->list_at, s->source_name, s->translated, s->translate, s->lock_face, s->lock_stays, light, zone, (unsigned long)s->custom_ground, (unsigned long)s->custom_ink, (unsigned long)s->custom_accent, (unsigned long)s->custom_dim);
    if (n > 0 && (size_t)n < sizeof(data) && strcmp(data, last_saved) && write_file(store_path("terakhir", path, sizeof(path)), data, (size_t)n))
        memcpy(last_saved, data, (size_t)n + 1);
}
