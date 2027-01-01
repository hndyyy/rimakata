#include "clock.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "util.h"

#ifdef RK_TEST
atomic_bool test_clock_lost;
#define LOST test_clock_lost
#else
#define LOST false
#endif

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* answers come in on the network thread */
static int64_t ahead; /* of clock_awake, in ms since 1970; 0: nobody has said it yet */
static char file[600], this_time[40]; /* where it is kept, and the name the system gives to the time since it was switched on */
#define KEPT_MS 120000 /* Some servers keep an answer for a minute, and then it says when it was made. So this much earlier isn't news. */

/* Later than this version, and early enough for a system that counts seconds in 32 bits. */
static bool likely(int64_t seconds)
{
    return seconds >= RK_BUILD_TIME && seconds < INT32_MAX;
}

bool clock_lost(void)
{
    return LOST || time(NULL) < RK_BUILD_TIME;
}

int64_t clock_awake(void)
{
    struct timespec t = {0};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void clock_start(const char *path)
{
    int64_t before = 0;
    char id[40] = "", whose[40];
    long long value;
    boot_name(id);
    char *data = read_file(path, 200, NULL);
    if (data && *id && sscanf(data, "%39s %lld", whose, &value) == 2 && !strcmp(whose, id) && value > 0 && likely((value + clock_awake()) / 1000))
        before = value;
    free(data);
    pthread_mutex_lock(&lock);
    ahead = before;
    snprintf(file, sizeof(file), "%s", path);
    snprintf(this_time, sizeof(this_time), "%s", id);
    pthread_mutex_unlock(&lock);
}

/* "Mon, 28 Dec 2026 14:45:57 GMT" as seconds since 1970, or 0. */
static int64_t read_date(const char *s)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char name[4], zone[5];
    int day, year, hour, minute, second;
    if (sscanf(s, " %*3s, %2d %3s %4d %2d:%2d:%2d %4s", &day, name, &year, &hour, &minute, &second, zone) != 7 || strcmp(zone, "GMT") || strlen(name) != 3)
        return 0;
    const char *month = strstr(months, name);
    if (!month || (month - months) % 3 || day < 1 || day > 31 || year < 1970 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60)
        return 0;
    int m = (int)(month - months) / 3 + 1, y = year - (m <= 2);
    /* The days since 1970, counted in years that begin with March. */
    int64_t days = (int64_t)y * 365 + y / 4 - y / 100 + y / 400 + (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + day - 1 - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

void clock_hear(const char *head, int64_t came)
{
    int64_t said = 0;
    for (const char *row = strstr(head, "\r\n"); row && !said; row = strstr(row + 2, "\r\n"))
        if (!strncasecmp(row + 2, "Date:", 5))
            said = read_date(row + 7);
    if (!likely(said))
        return;
    char path[600], text[80];
    pthread_mutex_lock(&lock);
    int64_t fresh = said * 1000 - came, off = fresh - ahead;
    if (off <= 0 && off > -KEPT_MS) {
        pthread_mutex_unlock(&lock);
        return;
    }
    ahead = fresh;
    snprintf(path, sizeof(path), "%s", file);
    snprintf(text, sizeof(text), "%s %lld\n", this_time, (long long)fresh);
    pthread_mutex_unlock(&lock);
    if (text[0] != ' ' && (off > 5000 || off < -5000)) /* a second more or less isn't worth writing */
        write_file(path, text, strlen(text));
}

int64_t clock_now(void)
{
    pthread_mutex_lock(&lock);
    int64_t by = ahead;
    pthread_mutex_unlock(&lock);
    return by ? (clock_awake() + by) / 1000 : clock_lost() ? 0 : (int64_t)time(NULL);
}

bool clock_local(struct tm *here)
{
    time_t t = (time_t)clock_now();
    /* Without a zone it would be the time in London, and that is wrong nearly everywhere. */
    return t && (getenv("TZ") || access("/etc/localtime", R_OK) == 0) && localtime_r(&t, here);
}
