#include "backup.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "util.h"

/* The shape of the file: "RKBAK1", then for each one its name and its bytes; two bytes for the length of the name, four for
 * the bytes that follow. Only text is kept, so the lengths are what the files have. */
#define MAGIC "RKBAK1"
#define NAME_MOST 120
#define FILE_MOST (2 << 20)  /* settings are a few KB; this is only so that nothing runaway gets in */
#define WHOLE_MOST (24 << 20)

/* What is worth keeping. What is not in here is made again: covers, downloaded lyrics, the translation cache. */
static const char *const kept[] = {"terakhir", "putaran", "bintang", "geser", "tempat", "suara", "riwayat", "antrean", "dari-disc/sudah"};
static const char *const months = "bulan";

static char *path_of(const char *room, const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s/%s", room, name);
    return out;
}

static bool put_one(FILE *out, const char *path, const char *name)
{
    char *data = read_file(path, FILE_MOST, NULL);
    if (!data)
        return true; /* not there: nothing to keep, and that is fine */
    size_t length = strlen(data);
    size_t n = strlen(name) > NAME_MOST ? NAME_MOST : strlen(name);
    unsigned char head[2 + NAME_MOST + 4];
    head[0] = (unsigned char)(n >> 8);
    head[1] = (unsigned char)n;
    memcpy(head + 2, name, n);
    head[2 + n] = (unsigned char)(length >> 24);
    head[3 + n] = (unsigned char)(length >> 16);
    head[4 + n] = (unsigned char)(length >> 8);
    head[5 + n] = (unsigned char)length;
    bool okay = fwrite(head, 1, 6 + n, out) == 6 + n && (!length || fwrite(data, 1, length, out) == length);
    free(data);
    return okay;
}

bool backup_make(const char *room, const char *out)
{
    if (!room || !out || !*room || !*out)
        return false;
    char fresh[1200];
    snprintf(fresh, sizeof(fresh), "%s" FRESH, out);
    FILE *f = fopen(fresh, "wb");
    if (!f)
        return false;
    bool okay = fwrite(MAGIC, 1, strlen(MAGIC), f) == strlen(MAGIC);
    for (size_t i = 0; okay && i < ARRAY_LEN(kept); ++i) {
        char path[900], name[NAME_MOST + 8];
        snprintf(name, sizeof(name), "%s", kept[i]);
        okay = put_one(f, path_of(room, kept[i], path, sizeof(path)), name);
    }
    if (okay) {
        char folder[800];
        DIR *dir = opendir(path_of(room, months, folder, sizeof(folder)));
        struct dirent *e;
        while (okay && dir && (e = readdir(dir)))
            if (e->d_name[0] != '.') {
                char path[1000], label[NAME_MOST + 8];
                snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
                snprintf(label, sizeof(label), "%s/%s", months, e->d_name);
                okay = put_one(f, path, label);
            }
        if (dir)
            closedir(dir);
    }
    if (fclose(f) || !okay) {
        unlink(fresh);
        return false;
    }
    if (!replace_on_card(fresh, out)) {
        unlink(fresh);
        return false;
    }
    return true;
}

/* Only names that may be put back: the ones written above, or a month. Nothing with a path of its own. */
static bool allowed(const char *name)
{
    if (!*name || strstr(name, "..") || name[0] == '/')
        return false;
    for (size_t i = 0; i < ARRAY_LEN(kept); ++i)
        if (!strcmp(name, kept[i]))
            return true;
    size_t n = strlen(months);
    return !strncmp(name, months, n) && name[n] == '/' && !strchr(name + n + 1, '/');
}

static void make_room(const char *path)
{
    char folder[800];
    snprintf(folder, sizeof(folder), "%s", path);
    char *cut = strrchr(folder, '/');
    if (cut) {
        *cut = '\0';
        make_dirs(folder);
    }
}

static unsigned long read_u(const unsigned char *p, int bytes)
{
    unsigned long n = 0;
    for (int i = 0; i < bytes; ++i)
        n = n << 8 | p[i];
    return n;
}

bool backup_restore(const char *room, const char *in, int *count)
{
    if (count)
        *count = 0;
    if (!room || !in || !*room || !*in)
        return false;
    FILE *f = fopen(in, "rb");
    if (!f)
        return false;
    char magic[sizeof(MAGIC) - 1];
    bool okay = fread(magic, 1, sizeof(magic), f) == sizeof(magic) && !memcmp(magic, MAGIC, sizeof(magic));
    int written = 0;
    unsigned long whole = 0;
    while (okay) {
        unsigned char head[2 + NAME_MOST + 4];
        if (fread(head, 1, 2, f) != 2)
            break; /* the end */
        unsigned long n = read_u(head, 2);
        if (!n || n > NAME_MOST || fread(head + 2, 1, n + 4, f) != n + 4) {
            okay = false;
            break;
        }
        char name[NAME_MOST + 1];
        memcpy(name, head + 2, n);
        name[n] = '\0';
        unsigned long length = read_u(head + 2 + n, 4);
        if (length > FILE_MOST || whole + length > WHOLE_MOST) {
            okay = false;
            break;
        }
        if (!allowed(name)) { /* nothing of it is put anywhere, but it is passed over */
            if (fseek(f, (long)length, SEEK_CUR)) {
                okay = false;
                break;
            }
            continue;
        }
        char *body = malloc(length + 1);
        if (!body || fread(body, 1, length, f) != length) {
            free(body);
            okay = false;
            break;
        }
        body[length] = '\0';
        char path[1000];
        path_of(room, name, path, sizeof(path));
        make_room(path);
        if (write_file(path, body, length))
            ++written;
        else
            okay = false;
        whole += length;
        free(body);
    }
    fclose(f);
    if (count)
        *count = written;
    return okay;
}
