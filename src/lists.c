#include "lists.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "util.h"

#define MAX_SONGS 20000
#define MAX_FILE (4 << 20)
#define LIKED "Disukai"
#define LIKES LIKED ".m3u8"
#define NAME_MOST 60

typedef struct {
    char **rows;
    int count;
    bool cut; /* there is more in the file, or nobody knows what: it stays as it is */
} rows;

static struct {
    char *path, *name;
    bool ours, stock;
    int size;
} *lists;
static int list_count;
static rows likes;
static char folder[600], root[600], stock[600], memory[600];

/* ---- files ---- */

static void rows_free(rows *r)
{
    for (int i = 0; i < r->count; ++i)
        free(r->rows[i]);
    free(r->rows);
    *r = (rows){0};
}

static bool rows_add(rows *r, const char *text)
{
    if (r->count >= MAX_SONGS)
        return false;
    if (r->count % 64 == 0) {
        char **more = realloc(r->rows, sizeof(char *) * (size_t)(r->count + 64));
        if (!more)
            return false;
        r->rows = more;
    }
    return (r->rows[r->count] = text_dup(text)) && ++r->count;
}

/* Joins folder and name, and takes out "." and "..". */
static void tidy(char *out, size_t size, const char *dir, const char *name)
{
    char all[2100];
    snprintf(all, sizeof(all), "%s/%s", *name == '/' ? "" : dir, name);
    size_t n = 0;
    out[0] = '\0';
    for (char *next = NULL, *part = strtok_r(all, "/", &next); part; part = strtok_r(NULL, "/", &next)) {
        if (!strcmp(part, "."))
            continue;
        if (!strcmp(part, "..")) {
            while (n && out[--n] != '/')
                ;
            out[n] = '\0';
        } else
            n += (size_t)snprintf(out + n, size - n, "/%s", part);
        if (n >= size) {
            out[0] = '\0';
            return;
        }
    }
}

/* Songs as full paths. A path from another computer ("E:\Music\a.flac") is taken from the card's root. */
static rows load(const char *file)
{
    rows r = {0};
    errno = 0;
    char *data = read_file(file, MAX_FILE, NULL), *next = NULL, dir[1024];
    r.cut = !data && errno != ENOENT;
    path_dir(dir, sizeof(dir), file);
    char *text = data && !strncmp(data, "\xEF\xBB\xBF", 3) ? data + 3 : data;
    for (char *row = text ? strtok_r(text, "\r\n", &next) : NULL; row; row = strtok_r(NULL, "\r\n", &next)) {
        while (*row == ' ')
            ++row;
        if (!*row || *row == '#')
            continue;
        for (char *c = row; *c; ++c)
            if (*c == '\\')
                *c = '/';
        char path[1024];
        if (((row[0] | 32) >= 'a' && (row[0] | 32) <= 'z') && row[1] == ':')
            tidy(path, sizeof(path), root, row + 2 + (row[2] == '/'));
        else
            tidy(path, sizeof(path), dir, row);
        if (*path && !rows_add(&r, path)) {
            r.cut = true;
            break;
        }
    }
    free(data);
    return r;
}

/* Written relative to the file, so it also works in a computer's card reader. */
static bool save(const char *file, const rows *r)
{
    if (r->cut)
        return false;
    char *data = NULL, up[100] = "", dir[1024];
    size_t length = 0, base = strlen(root);
    path_dir(dir, sizeof(dir), file);
    bool inside = base > 1 && !strncmp(dir, root, base) && (dir[base] == '/' || !dir[base]);
    for (const char *p = dir + base; inside && *p; ++p)
        if (*p == '/' && strlen(up) + 4 < sizeof(up))
            strcat(up, "../");
    FILE *f = open_memstream(&data, &length);
    if (!f)
        return false;
    fputs("#EXTM3U\n", f);
    for (int i = 0; i < r->count; ++i) {
        bool near = inside && !strncmp(r->rows[i], root, base) && r->rows[i][base] == '/';
        fprintf(f, "%s%s\n", near ? up : "", near ? r->rows[i] + base + 1 : r->rows[i]);
    }
    /* What is too long to be read again isn't written either. */
    bool ok = fclose(f) == 0 && length <= MAX_FILE && make_dirs(dir) && write_on_card(file, data, length);
    free(data);
    return ok;
}

/* ---- songs in the library ---- */

static const library *order_of;
static int compare_order(const void *a, const void *b)
{
    return strcasecmp(order_of->tracks[*(const int *)a].path, order_of->tracks[*(const int *)b].path);
}

/* The songs of the collection by their paths. */
static int *order_all(const library *lib)
{
    int n = lib ? lib->track_count : 0, *order = malloc(sizeof(int) * (size_t)(n + 1));
    for (int i = 0; order && i < n; ++i)
        order[i] = i;
    order_of = lib;
    if (order && n)
        qsort(order, (size_t)n, sizeof(int), compare_order);
    return order;
}

static int *ready; /* while all lists are looked at, once for all of them */

/* The card doesn't care about capitals, so neither does this. place, when wanted: the row each song came from. */
static int *match(const rows *r, const library *lib, int *count, int **place)
{
    *count = 0;
    int n = lib ? lib->track_count : 0;
    int *order = ready ? ready : order_all(lib), *out = malloc(sizeof(int) * (size_t)(r->count + 1));
    if (place)
        *place = malloc(sizeof(int) * (size_t)(r->count + 1));
    if (order && out && (!place || *place)) {
        for (int i = 0; i < r->count; ++i) {
            int low = 0, high = n;
            while (low < high) {
                int mid = (low + high) / 2;
                if (strcasecmp(lib->tracks[order[mid]].path, r->rows[i]) < 0)
                    low = mid + 1;
                else
                    high = mid;
            }
            if (low < n && !strcasecmp(lib->tracks[order[low]].path, r->rows[i])) {
                if (place)
                    (*place)[*count] = i;
                out[(*count)++] = order[low];
            }
        }
    }
    if (order != ready)
        free(order);
    return out;
}

/* ---- lists ---- */

static void add_list(const char *path, bool ours, bool from_disc)
{
    void *more = realloc(lists, sizeof(*lists) * (size_t)(list_count + 1));
    if (!more)
        return;
    lists = more;
    char stem[1024], name[200];
    path_stem(stem, sizeof(stem), path);
    text_clean(name, sizeof(name), path_name(stem));
    lists[list_count].path = text_dup(path);
    lists[list_count].name = text_dup(name);
    lists[list_count].ours = ours;
    lists[list_count].stock = from_disc;
    lists[list_count].size = 0;
    if (lists[list_count].path && lists[list_count].name)
        ++list_count;
}

static int compare_list(const void *a, const void *b)
{
    const typeof(*lists) *x = a, *y = b;
    return x->ours != y->ours ? y->ours - x->ours : library_compare_names(x->name, y->name);
}

static void forget_lists(void)
{
    while (list_count) {
        --list_count;
        free(lists[list_count].path);
        free(lists[list_count].name);
    }
    free(lists);
    lists = NULL;
}

/* New favourites of the Disc's own player become favourites here, once. */
static void take_over_likes(void)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/" LIKES, stock);
    rows theirs = load(path), seen = load(memory);
    bool fresh = false, more = false, now = !seen.cut && !likes.cut; /* or the next time */
    for (int i = 0; now && i < theirs.count; ++i) {
        bool known = false;
        for (int k = 0; k < seen.count && !known; ++k)
            known = !strcasecmp(seen.rows[k], theirs.rows[i]);
        if (known || !rows_add(&seen, theirs.rows[i]))
            continue;
        fresh = true;
        if (!likes_has(theirs.rows[i]))
            more |= rows_add(&likes, theirs.rows[i]);
    }
    snprintf(path, sizeof(path), "%s/" LIKES, folder);
    if (fresh && (!more || save(path, &likes)))
        save(memory, &seen);
    rows_free(&theirs);
    rows_free(&seen);
}

static void add_folder(const char *dir, bool ours)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && list_count < 200)
        if (e->d_name[0] != '.' && has_ext(e->d_name, "m3u8") && strcmp(e->d_name, LIKES)) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
            add_list(path, ours, !ours);
        }
    if (d)
        closedir(d);
}

void lists_init(const char *dir, const char *music_root, const char *disc, const char *seen)
{
    snprintf(stock, sizeof(stock), "%s", disc);
    snprintf(memory, sizeof(memory), "%s", seen);
    snprintf(folder, sizeof(folder), "%s", dir);
    snprintf(root, sizeof(root), "%s", music_root);
    lists_refresh(NULL);
}

void lists_free(void)
{
    forget_lists();
    rows_free(&likes);
}

void lists_refresh(const library *lib)
{
    forget_lists();
    rows_free(&likes);
    char path[1024];
    snprintf(path, sizeof(path), "%s/" LIKES, folder);
    likes = load(path);
    take_over_likes();
    add_folder(folder, true);
    add_folder(stock, false);
    for (int i = 0; lib && i < lib->list_count; ++i)
        add_list(lib->lists[i], false, false);
    if (list_count)
        qsort(lists, (size_t)list_count, sizeof(*lists), compare_list);
    ready = lib && list_count ? order_all(lib) : NULL;
    for (int i = 0; lib && i < list_count; ++i)
        free(lists_tracks(i, lib, &lists[i].size));
    free(ready);
    ready = NULL;
}

int lists_count(void) { return list_count; }
const char *lists_name(int i) { return i >= 0 && i < list_count ? lists[i].name : ""; }
bool lists_ours(int i) { return i >= 0 && i < list_count && lists[i].ours; }
bool lists_from_disc(int i) { return i >= 0 && i < list_count && lists[i].stock; }
int lists_size(int i) { return i >= 0 && i < list_count ? lists[i].size : 0; }

int lists_find(const char *name)
{
    for (int i = 0; i < list_count; ++i)
        if (!strcasecmp(lists[i].name, name))
            return i;
    return -1;
}

int *lists_tracks(int i, const library *lib, int *count)
{
    *count = 0;
    if (i < 0 || i >= list_count)
        return NULL;
    rows r = load(lists[i].path);
    int *out = r.cut && !r.count ? NULL : match(&r, lib, count, NULL);
    rows_free(&r);
    lists[i].size = *count;
    return out;
}

/* What a FAT card can't have in a file name becomes a space. Empty when nothing is left. */
static const char *name_for_card(char stem[NAME_MOST + 1], const char *wish)
{
    size_t n = whole_letters(wish, NAME_MOST);
    for (size_t i = 0; i < n; ++i)
        stem[i] = strchr("\\/:*?\"<>|", wish[i]) || (unsigned char)wish[i] < 32 ? ' ' : wish[i];
    while (n && (stem[n - 1] == ' ' || stem[n - 1] == '.'))
        --n;
    stem[n] = '\0';
    return stem + strspn(stem, " .");
}

int lists_create(const char *wish)
{
    char name[80], path[1024], stem[NAME_MOST + 1];
    const char *start = name_for_card(stem, wish);
    for (int k = *start ? 0 : 1; k < 1000; ++k) {
        if (!*start)
            snprintf(name, sizeof(name), "Playlist %d", k);
        else if (k)
            snprintf(name, sizeof(name), "%s %d", start, k + 1);
        else
            snprintf(name, sizeof(name), "%s", start);
        snprintf(path, sizeof(path), "%s/%s.m3u8", folder, name);
        if (lists_find(name) < 0 && !file_exists(path) && strcasecmp(name, LIKED)) {
            rows none = {0};
            if (!save(path, &none))
                return -1;
            add_list(path, true, false);
            qsort(lists, (size_t)list_count, sizeof(*lists), compare_list);
            return lists_find(name);
        }
    }
    return -1;
}

/* A copy under another name, and only then the old one goes: whenever the power goes, the card has the whole list. */
static bool copy_list(const char *from, const char *to)
{
    size_t length;
    char *data = read_file(from, MAX_FILE, &length);
    bool ok = data && write_on_card(to, data, length);
    if (data && !ok)
        unlink(to);
    free(data);
    return ok;
}

int lists_rename(int i, const char *wish)
{
    char stem[NAME_MOST + 1], path[1024], between[1024];
    if (!lists_ours(i))
        return LISTS_FAILED;
    const char *name = name_for_card(stem, wish);
    if (!*name || !strcmp(name, lists[i].name))
        return i;
    snprintf(path, sizeof(path), "%s/%s.m3u8", folder, name);
    bool same = !strcasecmp(path, lists[i].path); /* for the card. A copy under that name would be this very file */
    int other = lists_find(name);
    if ((other >= 0 && other != i) || (!same && file_exists(path)) || !strcasecmp(name, LIKED))
        return LISTS_TAKEN;
    snprintf(between, sizeof(between), "%s/%s~.m3u8", folder, name);
    if (same && file_exists(between))
        return LISTS_TAKEN;
    if (!copy_list(lists[i].path, same ? between : path))
        return LISTS_FAILED;
    bool ok = !unlink(lists[i].path);
    if (!ok)
        unlink(same ? between : path);
    else if (same && (ok = copy_list(between, path)))
        unlink(between);
    if (!ok && file_exists(lists[i].path))
        return LISTS_FAILED;
    char called[NAME_MOST + 2], *now = text_dup(ok ? path : between), *title;
    snprintf(called, sizeof(called), "%s%s", name, ok ? "" : "~"); /* what the card has now, whole */
    if (now && (title = text_dup(called))) {
        free(lists[i].path);
        free(lists[i].name);
        lists[i].path = now;
        lists[i].name = title;
    } else
        free(now);
    qsort(lists, (size_t)list_count, sizeof(*lists), compare_list);
    return ok ? lists_find(name) : LISTS_FAILED;
}

int lists_import(const library *lib)
{
    int made = 0;
    int before = list_count; /* the ones made now come after; they aren't looked at again */
    for (int i = 0; lib && i < before; ++i) {
        if (lists_ours(i) || lists_from_disc(i))
            continue;
        if (lists_find(lists_name(i)) >= 0) /* one of ours already carries that name: it was imported before */
            continue;
        int count = 0, *tracks = lists_tracks(i, lib, &count);
        if (!tracks || !count) {
            free(tracks);
            continue;
        }
        int mine = lists_create(lists_name(i));
        bool okay = mine >= 0;
        for (int k = 0; okay && k < count; ++k)
            okay = lists_add(mine, lib->tracks[tracks[k]].path);
        free(tracks);
        if (okay)
            ++made;
    }
    return made;
}

/* What a computer reads: one path a line, in the order of the list, and no names to look up. */
bool lists_export(int i, const char *to)
{
    if (!lists_ours(i) || !to || !*to)
        return false;
    size_t length = 0;
    char *data = read_file(lists[i].path, 4 << 20, &length);
    if (!data)
        return false;
    size_t used = 0;
    for (size_t k = 0; k < length; ++k)
        if (data[k] != '\r') /* .m3u8 with Windows line ends is fine for both */
            data[used++] = data[k];
    char fresh[1200];
    snprintf(fresh, sizeof(fresh), "%s" FRESH, to);
    bool okay = write_on_card(fresh, data, used) && replace_on_card(fresh, to);
    if (!okay)
        unlink(fresh);
    free(data);
    return okay;
}

bool lists_add(int i, const char *song)
{
    if (!lists_ours(i))
        return false;
    rows r = load(lists[i].path);
    bool ok = rows_add(&r, song) && save(lists[i].path, &r);
    lists[i].size += ok;
    rows_free(&r);
    return ok;
}

int lists_add_all(int i, const library *lib, const int *tracks, int count)
{
    if (!lists_ours(i))
        return -1;
    rows r = load(lists[i].path);
    int known, *there = match(&r, lib, &known, NULL), added = 0;
    bool *has = calloc((size_t)lib->track_count + 1, sizeof(bool)), ok = there && has;
    for (int k = 0; ok && k < known; ++k)
        has[there[k]] = true;
    for (int k = 0; ok && k < count; ++k)
        if (!has[tracks[k]]) {
            ok = rows_add(&r, lib->tracks[tracks[k]].path);
            has[tracks[k]] = true;
            added += ok;
        }
    ok = ok && (!added || save(lists[i].path, &r));
    lists[i].size += ok ? added : 0;
    free(there);
    free(has);
    rows_free(&r);
    return ok ? added : -1;
}

bool lists_remove(int i, const library *lib, int place)
{
    if (!lists_ours(i))
        return false;
    rows r = load(lists[i].path);
    int count, *row = NULL, *found = match(&r, lib, &count, &row);
    bool ok = found && row && place >= 0 && place < count;
    if (ok) {
        int k = row[place];
        free(r.rows[k]);
        memmove(r.rows + k, r.rows + k + 1, sizeof(char *) * (size_t)(--r.count - k));
        ok = save(lists[i].path, &r);
        lists[i].size -= ok;
    }
    free(found);
    free(row);
    rows_free(&r);
    return ok;
}

bool lists_move(int i, const library *lib, int from, int to)
{
    if (!lists_ours(i) || from == to)
        return false;
    rows r = load(lists[i].path);
    int count, *row = NULL, *found = match(&r, lib, &count, &row);
    bool ok = found && row && from >= 0 && from < count && to >= 0 && to < count;
    if (ok) {
        int a = row[from], b = row[to];
        char *song = r.rows[a];
        if (a < b)
            memmove(r.rows + a, r.rows + a + 1, sizeof(char *) * (size_t)(b - a));
        else
            memmove(r.rows + b + 1, r.rows + b, sizeof(char *) * (size_t)(a - b));
        r.rows[b] = song;
        ok = save(lists[i].path, &r);
    }
    free(found);
    free(row);
    rows_free(&r);
    return ok;
}

bool lists_put(int i, const library *lib, int place, const char *song)
{
    if (!lists_ours(i))
        return false;
    rows r = load(lists[i].path);
    int count, *row = NULL, *found = match(&r, lib, &count, &row);
    bool ok = found && row && place >= 0 && place <= count;
    int to = ok && place < count ? row[place] : r.count;
    if (ok && (ok = rows_add(&r, song))) {
        char *last = r.rows[r.count - 1];
        memmove(r.rows + to + 1, r.rows + to, sizeof(char *) * (size_t)(r.count - 1 - to));
        r.rows[to] = last;
        ok = save(lists[i].path, &r);
        lists[i].size += ok;
    }
    free(found);
    free(row);
    rows_free(&r);
    return ok;
}

bool lists_delete(int i)
{
    if (!lists_ours(i) || unlink(lists[i].path))
        return false;
    free(lists[i].path);
    free(lists[i].name);
    memmove(lists + i, lists + i + 1, sizeof(*lists) * (size_t)(--list_count - i));
    return true;
}

/* ---- favourites ---- */

static int like_place(const char *song)
{
    for (int i = likes.count - 1; i >= 0; --i)
        if (!strcasecmp(likes.rows[i], song))
            return i;
    return -1;
}

bool likes_has(const char *song)
{
    return like_place(song) >= 0;
}

/* The card broke off while they were written: what it holds now is what counts, and that may be either. */
static bool likes_as_kept(const char *file, const char *song)
{
    rows kept = load(file);
    if (kept.count && !kept.cut) {
        rows_free(&likes);
        likes = kept;
    } else
        rows_free(&kept);
    return likes_has(song);
}

bool likes_toggle(const char *song)
{
    char path[1024];
    bool want = !likes_has(song);
    snprintf(path, sizeof(path), "%s/" LIKES, folder);
    if (likes.cut || !likes.count) { /* the card may have been away for a moment when they were read */
        rows_free(&likes);
        likes = load(path);
    }
    int k = like_place(song);
    if (k >= 0 && want)
        return true;
    if (k < 0) {
        if (!rows_add(&likes, song))
            return false;
        if (save(path, &likes))
            return true;
        free(likes.rows[--likes.count]);
        return likes_as_kept(path, song);
    }
    char *gone = likes.rows[k];
    memmove(likes.rows + k, likes.rows + k + 1, sizeof(char *) * (size_t)(--likes.count - k));
    if (save(path, &likes)) {
        free(gone);
        return false;
    }
    memmove(likes.rows + k + 1, likes.rows + k, sizeof(char *) * (size_t)(likes.count++ - k));
    likes.rows[k] = gone;
    return likes_as_kept(path, song);
}

int *likes_tracks(const library *lib, int *count)
{
    *count = 0;
    int *out = likes.cut && !likes.count ? NULL : match(&likes, lib, count, NULL);
    for (int i = 0; out && i < *count / 2; ++i) {
        int t = out[i];
        out[i] = out[*count - 1 - i];
        out[*count - 1 - i] = t;
    }
    return out;
}

int likes_count(void)
{
    return likes.count;
}
