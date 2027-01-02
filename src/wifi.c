#include "wifi.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "guard.h"
#include "http.h"
#include "store.h"
#include "util.h"

#define MAX_SAVED 12

/* Below this the script doesn't stay with the channel it knew either. */
#define FAINT (-75)

#define HEADER "ctrl_interface=/tmp/rimakata-wifi/ctrl\nupdate_config=0\n"

static char script_path[600], stock_conf[600];
static bool is_up, ending; /* ending: called off, and perhaps not gone yet */
static atomic_bool use_disc = true;

/* In memory only, like everything in /tmp: the file has the passwords of the Disc's own networks in it. */
#define RAM_DIR "/tmp/rimakata-wifi"

void wifi_init(const char *script, const char *disc)
{
    snprintf(stock_conf, sizeof(stock_conf), "%s", disc ? disc : "");
    snprintf(script_path, sizeof(script_path), "%s", script);
    is_up = false;
    use_disc = true;
    char old[600];
    unlink(store_path("wifi-semua.conf", old, sizeof(old))); /* up to 1.2.1 it was made there, and a power cut could leave it */
}

void wifi_use_disc(bool on)
{
    use_disc = on;
}

static size_t from_hex(const char *hex, unsigned char *out)
{
    size_t n = strlen(hex) / 2;
    if (n > 32)
        n = 32;
    for (size_t i = 0; i < n; ++i) {
        unsigned int byte = 0;
        sscanf(hex + i * 2, "%2x", &byte);
        out[i] = (unsigned char)byte;
    }
    return n;
}

/* wpa_cli prints unusual bytes as \xNN. */
static size_t unescape(const char *in, unsigned char *out)
{
    size_t n = 0;
    while (*in && n < 32) {
        unsigned int byte;
        if (in[0] == '\\' && in[1] == 'x' && isxdigit((unsigned char)in[2]) && isxdigit((unsigned char)in[3])) {
            sscanf(in + 2, "%2x", &byte);
            out[n++] = (unsigned char)byte;
            in += 4;
        } else if (in[0] == '\\' && in[1]) {
            out[n++] = in[1] == 'n' ? '\n' : in[1] == 't' ? '\t' : in[1] == 'r' ? '\r' : in[1] == 'e' ? 27 : (unsigned char)in[1];
            in += 2;
        } else
            out[n++] = (unsigned char)*in++;
    }
    out[n] = 0;
    return n;
}

/* What follows "ssid=" in such a file, as hex digits. False when that is no name. The row may be changed. */
static bool name_in(char *row, char out[65])
{
    char *end = strrchr(row, '"');
    unsigned char raw[33];
    size_t n = 0;
    if (*row == '"' && end > row) {
        n = (size_t)(end - row - 1);
        n = n > 32 ? 32 : n;
        memcpy(raw, row + 1, n);
    } else if (*row == 'P' && row[1] == '"' && end > row + 1) {
        *end = '\0';
        n = unescape(row + 2, raw);
    } else if (strspn(row, "0123456789abcdefABCDEF") == strlen(row) && strlen(row) <= 64)
        n = from_hex(row, raw);
    out[0] = '\0';
    for (size_t i = 0; i < n; ++i)
        sprintf(out + i * 2, "%02x", raw[i]);
    return n > 0;
}

/* Where to look first: a number made from the name of the network, its channel in MHz, and how often that was for nothing, each time in a row.
 * After MISSES of them it is left out, and those times count on, until MISSES_OVER. */
typedef struct {
    uint64_t name;
    int mhz, missed;
} place;

#define PLACE_FILE "wifi-dekat"
#define PLACE "%016" PRIx64 " %d %d\n"
#define MISSES 2
#define MISSES_OVER 10

static bool a_channel(int mhz)
{
    return (mhz >= 2412 && mhz <= 2484) || (mhz >= 4900 && mhz <= 7200);
}

static bool last_place(place *p)
{
    char path[600], *data = read_file(store_path(PLACE_FILE, path, sizeof(path)), 100, NULL), same[60];
    bool ok = data && sscanf(data, "%16" SCNx64 " %5d %3d", &p->name, &p->mhz, &p->missed) == 3;
    if (ok) {
        snprintf(same, sizeof(same), PLACE, p->name, p->mhz, p->missed);
        ok = !strcmp(data, same) && a_channel(p->mhz) && p->missed >= 0 && p->missed <= MISSES_OVER;
    }
    free(data);
    return ok;
}

static void keep_place(const place *p)
{
    char row[60], path[600];
    write_file(store_path(PLACE_FILE, path, sizeof(path)), row, (size_t)snprintf(row, sizeof(row), PLACE, p->name, p->mhz, p->missed));
}

static void forget_place(void)
{
    char path[600];
    unlink(store_path(PLACE_FILE, path, sizeof(path)));
}

/* The names in the file, in its order: wpa_supplicant lists the networks like that. */
static char listed[60][65];
static int listed_count;

/* Goes through the finished file. With a place to look at first, it also makes the file for that: the networks of that name only, and only there. */
static void look_through(const char *all, const char *near_path)
{
    place last;
    char row[600], name[65] = "", *data = NULL;
    size_t length = 0;
    const char *block = NULL;
    bool found = false;
    FILE *f = near_path && last_place(&last) ? open_memstream(&data, &length) : NULL;
    listed_count = 0;
    for (const char *from = all, *next; *from; from = next) {
        next = from + strcspn(from, "\n");
        next += *next == '\n';
        const char *word = from + strspn(from, " \t");
        if (!block && !strncmp(word, "network={", 9)) {
            block = from;
            name[0] = '\0';
        } else if (block && !strncmp(word, "ssid=", 5)) {
            snprintf(row, sizeof(row), "%.*s", (int)strcspn(word + 5, "\r\n"), word + 5);
            name_in(row, name);
        } else if (block && *word == '}') {
            if (listed_count < (int)ARRAY_LEN(listed))
                memcpy(listed[listed_count++], name, sizeof(name));
            if (f && name[0] && hash_text(name) == last.name) {
                fprintf(f, "%.*s\tscan_freq=%d\n}\n", (int)(from - block), block, last.mhz);
                found = true;
            }
            block = NULL;
        } else if (f && !block)
            fprintf(f, "%.*s", (int)(next - from), from);
    }
    if (f && (fclose(f) || !found)) /* nobody knows that network any more */
        forget_place();
    else if (f && (last.missed < MISSES || last.missed >= MISSES_OVER))
        write_file(near_path, data, length);
    free(data);
}

/* The file for wpa_supplicant: our own networks first, then those of the Disc's Settings as they are there.
 * It is made anew each time, so a network added on the Disc works here at once. */
static bool make_config(char *path, size_t size, bool to_join)
{
    char own[600], *mine = read_file(store_path("wifi.conf", own, sizeof(own)), 8192, NULL), *data = NULL;
    char *theirs = use_disc ? read_file(stock_conf, 65536, NULL) : NULL, *next = NULL;
    size_t length = 0;
    FILE *f = open_memstream(&data, &length);
    bool ok = f != NULL, inside = false;
    if (f) {
        fprintf(f, "%s", mine ? mine : HEADER);
        for (char *row = theirs ? strtok_r(theirs, "\r\n", &next) : NULL; row; row = strtok_r(NULL, "\r\n", &next)) {
            const char *word = row + strspn(row, " \t");
            if (!inside && !strncmp(word, "country=", 8))
                fprintf(f, "%s\n", word);
            inside |= !strncmp(word, "network={", 9);
            if (inside && strncmp(word, "disabled=", 9))
                fprintf(f, "%s\n", row);
            inside &= *word != '}';
        }
        if (inside) /* cut off: a half entry would make the whole file useless */
            fprintf(f, "}\n");
        mkdir(RAM_DIR, 0700);
        snprintf(path, size, RAM_DIR "/semua-%d.conf", (int)getpid());
        ok = fclose(f) == 0 && write_file(path, data, length);
        char near_path[640];
        snprintf(near_path, sizeof(near_path), "%s.dekat", path);
        if (ok)
            look_through(data, to_join ? near_path : NULL);
    }
    free(data);
    free(mine);
    free(theirs);
    return ok;
}

static int run(const char *command, char *out, size_t size, int limit_ms, atomic_bool *stop)
{
    char config[600], file[640];
    out[0] = '\0';
    if (!make_config(config, sizeof(config), !strcmp(command, "up")))
        return -1;
    int code = run_script(script_path, command, config, out, size, limit_ms, stop);
    static const char *const made[] = {"", ".dekat", ".semua"}; /* the last one by the script */
    for (size_t i = 0; i < ARRAY_LEN(made); ++i) {
        snprintf(file, sizeof(file), "%s%s", config, made[i]);
        unlink(file); /* read by now, and the passwords in it are not ours to keep */
    }
    return code;
}

typedef struct {
    char hex[65], key[65]; /* key empty: open network */
} saved_net;

static int load_saved(saved_net *list)
{
    char path[600];
    char *data = read_file(store_path("wifi.conf", path, sizeof(path)), 8192, NULL);
    int count = 0;
    for (char *p = data; p && (p = strstr(p, "\tssid=")) && count < MAX_SAVED;) {
        saved_net n = {0};
        p += 6;
        size_t k = strspn(p, "0123456789abcdef");
        char *end = strchr(p, '}'), *psk = strstr(p, "\tpsk=");
        if (k && k <= 64 && k % 2 == 0) {
            memcpy(n.hex, p, k);
            if (psk && end && psk < end && strspn(psk + 5, "0123456789abcdef") == 64)
                memcpy(n.key, psk + 5, 64);
            list[count++] = n;
        }
    }
    free(data);
    return count;
}

static bool store_saved(const saved_net *list, int count)
{
    char data[4096], path[600];
    int n = snprintf(data, sizeof(data), HEADER);
    for (int i = 0; i < count; ++i) {
        n += snprintf(data + n, sizeof(data) - (size_t)n, "network={\n\tssid=%s\n", list[i].hex);
        n += list[i].key[0] ? snprintf(data + n, sizeof(data) - (size_t)n, "\tkey_mgmt=WPA-PSK\n\tpsk=%s\n}\n", list[i].key)
                            : snprintf(data + n, sizeof(data) - (size_t)n, "\tkey_mgmt=NONE\n}\n");
    }
    return write_file(store_path("wifi.conf", path, sizeof(path)), data, (size_t)n);
}

/* The names of the networks the Disc knows, as hex digits. */
static int load_stock(char (*list)[65], int max)
{
    char *data = use_disc ? read_file(stock_conf, 65536, NULL) : NULL, *next = NULL;
    int count = 0;
    for (char *row = data ? strtok_r(data, "\r\n", &next) : NULL; row && count < max; row = strtok_r(NULL, "\r\n", &next)) {
        row += strspn(row, " \t");
        if (strncmp(row, "ssid=", 5))
            continue;
        count += name_in(row + 5, list[count]);
    }
    free(data);
    return count;
}

int wifi_from_disc(void)
{
    char list[40][65];
    return load_stock(list, 40);
}

bool wifi_has_saved(void)
{
    saved_net list[MAX_SAVED];
    return load_saved(list) > 0 || wifi_from_disc() > 0;
}

bool wifi_save(const char *hex, const char *password)
{
    saved_net list[MAX_SAVED + 1], add = {0};
    unsigned char name[33];
    size_t length = strlen(password);
    if (!*hex || strlen(hex) > 64 || (length && (length < 8 || length > 63)))
        return false;
    snprintf(add.hex, sizeof(add.hex), "%s", hex);
    if (length && !http_wifi_key(password, name, from_hex(hex, name), add.key))
        return false;
    wifi_forget(hex);
    forget_place(); /* it is for this one, and not for the last one, that somebody waits now */
    int count = load_saved(list + 1);
    if (count == MAX_SAVED)
        --count;
    list[0] = add; /* the newest is tried first */
    return store_saved(list, count + 1);
}

void wifi_forget(const char *hex)
{
    saved_net list[MAX_SAVED];
    int count = load_saved(list), kept = 0;
    for (int i = 0; i < count; ++i)
        if (strcmp(list[i].hex, hex))
            list[kept++] = list[i];
    if (kept != count)
        store_saved(list, kept);
    place last;
    if (last_place(&last) && last.name == hash_text(hex))
        forget_place();
}

void wifi_first(const char *hex, int mhz)
{
    forget_place(); /* also when there is no room for the new one */
    if (a_channel(mhz))
        keep_place(&(place){.name = hash_text(hex), .mhz = mhz});
}

bool wifi_import(const char *path)
{
    char *data = read_file(path, 1000, NULL);
    if (!data)
        return false;
    char *name = data;
    if (!strncmp(name, "\xEF\xBB\xBF", 3))
        name += 3;
    char *password = name + strcspn(name, "\r\n");
    if (*password) {
        *password++ = '\0';
        password += strspn(password, "\r\n");
        password[strcspn(password, "\r\n")] = '\0';
    }
    char hex[65] = "";
    size_t n = strlen(name);
    bool ok = n > 0 && n <= 32;
    for (size_t i = 0; ok && i < n; ++i)
        sprintf(hex + i * 2, "%02x", (unsigned char)name[i]);
    ok = ok && wifi_save(hex, password);
    free(data);
    return ok;
}

/* Why the script gave up, for the trace. Only what is known here goes there, so nothing that names a network ever can. */
static void reason(char *out, size_t size, const char *said)
{
    static const char *const words[][2] = {{"address", "joined but no address"}, {"busy", "another program has it"}, {"radio", "the radio doesn't come on"},
                                           {"silent", "wpa_supplicant doesn't answer"}, {"ended", "wpa_supplicant stopped by itself"}};
    int near;
    char state[24];
    *out = '\0';
    for (size_t i = 0; i < ARRAY_LEN(words); ++i)
        if (!strncmp(said, words[i][0], strlen(words[i][0])))
            snprintf(out, size, ", %s", words[i][1]);
    if (sscanf(said, "%4d %23[A-Z0-9_]", &near, state) == 2)
        snprintf(out, size, ", %d networks near, %s", near, state);
}

/* The script was told to end, and wpa_supplicant along with it, but that takes a moment. Until then the next one would take it for somebody else's. */
static void wait_for_the_end(void)
{
    if (ending)
        wifi_down();
}

int wifi_scan(wifi_net *list, int max, atomic_bool *stop)
{
    static char out[16384];
    char why[80] = "";
    wait_for_the_end();
    bool was_up = is_up;
    is_up = true;
    uint64_t from = now_ms();
    if (run("scan", out, sizeof(out), 30000, stop) != 0) {
        bool off = stop && *stop;
        ending = !was_up; /* what was there before isn't ended along with the script, and it may be connected */
        if (!off)
            reason(why, sizeof(why), out);
        guard_soon("wifi: %s %d ms%s", off ? "looking called off after" : "no list after", (int)(now_ms() - from), why);
        return -1;
    }
    saved_net saved[MAX_SAVED];
    char theirs[40][65];
    int known = load_saved(saved), stock = load_stock(theirs, 40), count = 0;
    char *next = NULL;
    for (char *row = strtok_r(out, "\n", &next); row; row = strtok_r(NULL, "\n", &next)) {
        /* bssid, frequency, signal, flags, name */
        char *field[5];
        int n = 0;
        for (char *p = row; p && n < 5; ++n) {
            field[n] = p;
            if (n < 4 && (p = strchr(p, '\t')))
                *p++ = '\0';
            else if (n == 4)
                p = NULL;
        }
        if (n < 5 || strlen(field[0]) != 17 || !*field[4])
            continue;
        unsigned char raw[33];
        size_t length = unescape(field[4], raw);
        wifi_net w = {.signal = atoi(field[2]), .mhz = atoi(field[1])};
        bool blank = true;
        for (size_t i = 0; i < length; ++i) {
            sprintf(w.hex + i * 2, "%02x", raw[i]);
            blank &= raw[i] == 0;
        }
        if (blank)
            continue;
        text_clean(w.name, sizeof(w.name), (char *)raw);
        bool secured = strstr(field[3], "WPA") || strstr(field[3], "WEP") || strstr(field[3], "RSN") || strstr(field[3], "SAE") || strstr(field[3], "OWE");
        w.open = !secured;
        w.usable = w.open || strstr(field[3], "PSK");
        for (int i = 0; i < known; ++i)
            w.saved |= !strcmp(saved[i].hex, w.hex);
        for (int i = 0; i < stock; ++i)
            w.disc |= !strcmp(theirs[i], w.hex);
        w.saved |= w.disc;
        int at = 0;
        while (at < count && strcmp(list[at].hex, w.hex))
            ++at;
        if (at == count) {
            if (count == max)
                continue;
            list[count++] = w;
        } else if (list[at].signal < w.signal)
            list[at] = w;
    }
    for (int i = 1; i < count; ++i) /* saved first, then the strongest */
        for (int k = i; k > 0 && (list[k].saved > list[k - 1].saved ||
                                  (list[k].saved == list[k - 1].saved && list[k].signal > list[k - 1].signal)); --k) {
            wifi_net t = list[k];
            list[k] = list[k - 1];
            list[k - 1] = t;
        }
    guard_soon("wifi: %d networks in %d ms", count, (int)(now_ms() - from));
    return count;
}

/* The number after this word, at the beginning of one of the rows the script wrote. */
static int number(const char *said, const char *word, int otherwise)
{
    for (const char *row = said; row; row = strchr(row, '\n') ? strchr(row, '\n') + 1 : NULL)
        if (!strncmp(row, word, strlen(word)))
            return atoi(row + strlen(word));
    return otherwise;
}

/* Where it was joined is where it is looked for first the next time. Hardly heard there, it is better looked for everywhere. */
static void remember(const char *said)
{
    enum { NOT_TRIED, THERE, MISSED };
    int near = number(said, "near=", NOT_TRIED), row = number(said, "row=", 0);
    place last, now = {.mhz = number(said, "freq=", 0)};
    bool known = last_place(&last);
    if (near == THERE) {
        if (!known || !last.missed)
            return;
        now = last;
        now.missed = 0;
    } else if (!now.mhz) { /* it can't tell where it is now, at most that it isn't where it was */
        if (near == MISSED)
            forget_place();
        return;
    } else {
        if (row < 1 || row > listed_count || !listed[row - 1][0] || number(said, "signal=", 0) < FAINT) {
            forget_place();
            return;
        }
        now.name = hash_text(listed[row - 1]);
        if (known && last.name == now.name && last.mhz == now.mhz) {
            now.missed = near == MISSED && last.missed >= MISSES ? MISSES : last.missed + (near == MISSED || last.missed >= MISSES);
            if (now.missed > MISSES_OVER || now.missed == last.missed)
                return;
        }
    }
    keep_place(&now);
}

wifi_result wifi_up(atomic_bool *stop)
{
    if (!wifi_has_saved())
        return WIFI_NO_NETWORK;
    char out[256], why[120] = "";
    wait_for_the_end();
    is_up = true;
    uint64_t from = now_ms();
    int code = run("up", out, sizeof(out), 60000, stop), radio, joined, address;
    bool there = code == 0, off = !there && stop && *stop;
    ending = code < 0; /* cut off. Also what was on before begins anew then: it may have joined somewhere by now, and another one is wanted next */
    const char *steps = strstr(out, "steps=");
    if (!there && !off)
        reason(why, sizeof(why), out);
    else if (there && steps && sscanf(steps, "steps=%7d %7d %7d", &radio, &joined, &address) == 3)
        snprintf(why, sizeof(why), ": radio %d, joined %d, address %d, signal %d%s", radio * 10, joined * 10, address * 10, number(out, "signal=", 0),
                 (const char *const[]){"", ", where it was", ", not where it was"}[(unsigned int)number(out, "near=", 0) % 3]);
    if (there)
        remember(out);
    else if (!strncmp(out, "address", 7)) /* not even everywhere */
        forget_place();
    guard_soon("wifi: %s %d ms%s", there ? "on in" : off ? "called off after" : "no connection after", (int)(now_ms() - from), why);
    return there ? WIFI_OK : WIFI_FAILED;
}

void wifi_down(void)
{
    char out[64];
    if (http_unanswered()) /* perhaps another network has the better way out */
        forget_place();
    if (is_up) {
        run("down", out, sizeof(out), 8000, NULL);
        guard_soon("wifi: off");
    }
    is_up = ending = false;
}
