#include "bt.h"

#include <ctype.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "guard.h"
#include "util.h"

static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake;
static void (*tell)(void);
static char script[600], slow_mark[700];
static bool running;
static atomic_bool quit, interrupt, leaving; /* the last one: the radio goes off or the app closes, and every link goes with that */
static bt_status now;
static struct {
    bool on, scan, drop, again;
    char address[18];
} want;

/* What the thread knows. */
#define MAX_LINKS 8
static struct {
    bool on;
    char linked[18];
    bool seen;         /* the system showed that link, so it can also show that it is gone */
    int missed;
    char tried[18];    /* the last one that was asked for, connected or not */
    char keep[18];     /* to come back to */
    int tries;
    uint64_t next_try;
    char avoid[18];    /* connected, but it takes no sound: left alone until it goes and comes back */
} my;
/* In looks, so 3 s each at first. */
static const int patience[] = {1, 3, 6, 10, 15, 20, 20};

/* The kernel's own list of connections. Asking for it costs next to nothing, unlike starting bluetoothctl. */
static int kernel_links(char (*list)[18], int max)
{
    struct {
        uint16_t device, count;
        struct {
            uint16_t handle;
            uint8_t address[6], type, outgoing;
            uint16_t state;
            uint32_t mode;
        } link[MAX_LINKS];
    } all = {.count = MAX_LINKS};
    int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, 1 /* HCI */), n = 0;
    if (fd < 0)
        return -1;
    bool ok = ioctl(fd, _IOR('H', 212, int), &all) == 0;
    close(fd);
    for (int i = 0; ok && i < all.count && i < MAX_LINKS && n < max; ++i) {
        const uint8_t *a = all.link[i].address;
        if (all.link[i].state == 1) /* fully connected */
            snprintf(list[n++], 18, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
    }
    return ok ? n : -1;
}

int (*bt_links)(char (*list)[18], int max) = kernel_links;
int bt_look_ms = 3000;

bool bt_is_address(const char *s)
{
    for (int i = 0; i < 17; ++i)
        if (i % 3 == 2 ? s[i] != ':' : !isxdigit((unsigned char)s[i]))
            return false;
    return s[17] == '\0';
}

static int run(const char *command, const char *argument, char *out, size_t size, int limit_ms)
{
    return run_script(script, command, argument, out, size, limit_ms, &interrupt);
}

bool bt_codec(const char *address, char *out, size_t size)
{
    if (!address || !bt_is_address(address) || !out || size < 2)
        return false;
    char said[200] = "";
    if (run("codec", address, said, sizeof(said), 2500) < 0)
        return false;
    char *start = said;
    while (*start == ' ' || *start == '\n' || *start == '\r')
        ++start;
    size_t n = strcspn(start, "\r\n");
    if (!n || n >= size)
        return false;
    memcpy(out, start, n);
    out[n] = '\0';
    return true;
}

/* Cleaning up is never cut short. */
static void turn_off(void)
{
    char out[200];
    run_script(script, "off", "", out, sizeof(out), 25000, NULL);
}

/* What is wished for shows at once, see bt_connect. So while something newer waits, how an older job went is no news: false. */
static bool show(bt_state state, bt_problem problem, const char *linked)
{
    pthread_mutex_lock(&lock);
    bool news = !my.on || (want.on && !want.drop && !want.address[0]);
    if (news) {
        now.joins += state == BT_CONNECTED && now.state == BT_CONNECTING; /* seen together, or the sound wouldn't go there */
        now.state = state;
        now.problem = problem;
        if (linked)
            snprintf(now.linked, sizeof(now.linked), "%s", linked);
    }
    pthread_mutex_unlock(&lock);
    tell();
    return news;
}

/* Rows of "address, tab, paired or -, tab, name". With keep, new ones that were found stay in the list. */
static void list(const char *command, int limit_ms, bool keep)
{
    static char out[8000];
    static bt_status fresh;
    if (run(command, "", out, sizeof(out), limit_ms) != 0)
        return;
    fresh.count = 0;
    char *next = NULL;
    for (char *row = strtok_r(out, "\n", &next); row && fresh.count < (int)ARRAY_LEN(fresh.list); row = strtok_r(NULL, "\n", &next)) {
        char *paired = strchr(row, '\t'), *name = paired ? strchr(paired + 1, '\t') : NULL;
        if (!name)
            continue;
        *paired++ = *name++ = '\0';
        if (!bt_is_address(row))
            continue;
        bt_device *d = &fresh.list[fresh.count++];
        snprintf(d->address, sizeof(d->address), "%s", row);
        text_clean(d->name, sizeof(d->name), *name ? name : row);
        d->paired = !strncmp(paired, "paired", 6);
    }
    for (int i = 0; keep && i < now.count && fresh.count < (int)ARRAY_LEN(fresh.list); ++i) { /* only this thread writes the list */
        bool there = now.list[i].paired;
        for (int k = 0; !there && k < fresh.count; ++k)
            there = !strcasecmp(fresh.list[k].address, now.list[i].address);
        if (!there)
            fresh.list[fresh.count++] = now.list[i];
    }
    pthread_mutex_lock(&lock);
    now.count = fresh.count;
    memcpy(now.list, fresh.list, sizeof(now.list));
    pthread_mutex_unlock(&lock);
}

static bool is_paired(const char *address)
{
    for (int i = 0; i < now.count; ++i) /* only this thread writes the list */
        if (now.list[i].paired && !strcasecmp(now.list[i].address, address))
            return true;
    return false;
}

static void try_later(void)
{
    my.next_try = now_ms() + (uint64_t)(patience[my.tries] * bt_look_ms);
}

/* Also when it was given up halfway: the link could still come about. It takes a second or two, and another wish doesn't cut it
 * short, or two pairs would be connected. */
static void unlink_now(void)
{
    char out[200];
    if (my.tried[0])
        run_script(script, "disconnect", my.tried, out, sizeof(out), 10000, &leaving);
    my.linked[0] = my.tried[0] = '\0';
}

static void switch_radio(void)
{
    char out[200];
    uint64_t from = now_ms();
    if (my.on) {
        memset(&my, 0, sizeof(my));
        show(BT_OFF, BT_FINE, "");
        turn_off();
        return;
    }
    memset(&my, 0, sizeof(my));
    show(BT_STARTING, BT_FINE, "");
    int code = run("on", slow_mark, out, sizeof(out), 60000);
    my.on = code == 0;
    out[strcspn(out, "\n")] = '\0';
    guard_soon("bluetooth: on %d in %d ms, %.120s", code, (int)(now_ms() - from), out);
    if (my.on)
        list("list", 8000, false);
    else {
        turn_off();
        pthread_mutex_lock(&lock);
        bool still = want.on;
        want.on = false;
        pthread_mutex_unlock(&lock);
        if (still)
            note("Bluetooth start: code %d, %.120s", code, out);
    }
    show(my.on ? BT_READY : BT_OFF, my.on || interrupt ? BT_FINE : BT_NO_START, "");
}

static void join(const char *address, bool by_itself)
{
    char out[200] = "", to[18];
    snprintf(to, sizeof(to), "%s", address);
    if (!show(BT_CONNECTING, BT_FINE, to))
        return;
    if (strcasecmp(my.tried, to))
        unlink_now();
    snprintf(my.tried, sizeof(my.tried), "%s", to);
    my.linked[0] = '\0';
    my.seen = false;
    my.missed = 0;
    uint64_t from = now_ms();
    int code = interrupt ? -1 : run("connect", to, out, sizeof(out), 110000);
    bool given_up = interrupt;
    for (char *c = out; *c; ++c)
        *c = *c == '\n' ? ' ' : *c;
    guard_soon("bluetooth: connect%s %d in %d ms, %.120s", by_itself ? " by itself" : "", code, (int)(now_ms() - from), out);
    if (code == 0) {
        snprintf(my.linked, sizeof(my.linked), "%s", to);
        snprintf(my.keep, sizeof(my.keep), "%s", to);
        my.tries = 0;
        my.avoid[0] = '\0';
        show(BT_CONNECTED, BT_FINE, to);
    } else if (!given_up) {
        note("Bluetooth connect: code %d, %.120s", code, out);
        snprintf(my.avoid, sizeof(my.avoid), "%s", to);
    }
    if (!given_up)
        list("list", 8000, code != 0); /* new ones are known now, and what didn't answer can be tried once more */
    if (code == 0) {
        tell();
        return;
    }
    if (!by_itself) {
        snprintf(my.keep, sizeof(my.keep), "%s", !given_up && is_paired(to) ? to : "");
        my.tries = 0;
        try_later();
    } else if (++my.tries < (int)ARRAY_LEN(patience))
        try_later();
    show(BT_READY, given_up ? BT_FINE : BT_NO_LINK, "");
}

/* Now and then, while nothing is asked for: is the link still there, or did it come back? */
static void look(void)
{
    char list[MAX_LINKS][18];
    int n = bt_links(list, MAX_LINKS);
    const char *came = NULL;
    bool there = false, avoided = false;
    for (int i = 0; i < n; ++i) {
        there |= !strcasecmp(list[i], my.linked);
        if (!strcasecmp(list[i], my.avoid))
            avoided = true;
        else if (!strcasecmp(list[i], my.keep) || (!came && is_paired(list[i])))
            came = list[i];
    }
    if (n >= 0 && !avoided)
        my.avoid[0] = '\0';
    if (my.linked[0]) {
        if (there) {
            if (!my.seen)
                guard_soon("bluetooth: the system shows the link");
            my.seen = true;
            my.missed = 0;
        } else if (n >= 0 && my.seen && ++my.missed >= 2) {
            guard_soon("bluetooth: the link is gone");
            my.linked[0] = '\0';
            my.tries = 0;
            try_later();
            show(BT_READY, BT_LOST, "");
        }
    } else if (came)
        join(came, true);
    else if (my.keep[0] && my.tries < (int)ARRAY_LEN(patience) && now_ms() >= my.next_try)
        join(my.keep, true);
}

static void *work(void *unused)
{
    memset(&my, 0, sizeof(my));
    for (;;) {
        char address[18];
        struct timespec until;
        clock_gettime(CLOCK_MONOTONIC, &until);
        until.tv_sec += bt_look_ms / 1000;
        until.tv_nsec += bt_look_ms % 1000 * 1000000L;
        until.tv_sec += until.tv_nsec / 1000000000;
        until.tv_nsec %= 1000000000;
        bool idle = false;
        pthread_mutex_lock(&lock);
        while (!quit && !idle && want.on == my.on && !(my.on && (want.scan || want.drop || want.again || want.address[0]))) {
            if (!my.on)
                pthread_cond_wait(&wake, &lock);
            else
                idle = pthread_cond_timedwait(&wake, &lock, &until) != 0;
        }
        bool turn = want.on != my.on, scan = false, drop = false, again = false;
        address[0] = '\0';
        if (!turn) {
            scan = want.scan;
            drop = want.drop;
            again = want.again;
            memcpy(address, want.address, sizeof(address));
            want.scan = want.drop = want.again = false;
            want.address[0] = '\0';
        }
        interrupt = leaving = quit;
        pthread_mutex_unlock(&lock);
        if (quit)
            break;
        if (turn)
            switch_radio();
        else if (drop) {
            /* The system may show the link a little longer: that is not them coming back. */
            snprintf(my.avoid, sizeof(my.avoid), "%s", my.tried);
            unlink_now();
            my.keep[0] = '\0';
            show(BT_READY, BT_FINE, "");
        } else if (address[0])
            join(address, false);
        else if (again && my.linked[0]) {
            guard_soon("bluetooth: no more sound, connecting again");
            snprintf(address, sizeof(address), "%s", my.linked);
            my.tries = 0;
            join(address, true);
        } else if (scan) {
            if (show(BT_SCANNING, BT_FINE, NULL)) {
                list("scan", 25000, false);
                show(my.linked[0] ? BT_CONNECTED : BT_READY, BT_FINE, NULL);
            }
        } else if (idle)
            look();
    }
    if (my.on)
        turn_off();
    return unused;
}

bool bt_start(const char *path, const char *slow, void (*changed)(void))
{
    snprintf(script, sizeof(script), "%s", path);
    snprintf(slow_mark, sizeof(slow_mark), "%s", slow);
    tell = changed;
    memset(&now, 0, sizeof(now));
    memset(&want, 0, sizeof(want));
    quit = interrupt = leaving = false;
    pthread_condattr_t steady; /* the clock of the Disc may be set while this waits */
    pthread_condattr_init(&steady);
    pthread_condattr_setclock(&steady, CLOCK_MONOTONIC);
    pthread_cond_init(&wake, &steady);
    pthread_condattr_destroy(&steady);
    return running = pthread_create(&thread, NULL, work, NULL) == 0;
}

void bt_stop(void)
{
    if (!running)
        return;
    pthread_mutex_lock(&lock);
    quit = interrupt = leaving = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    pthread_join(thread, NULL);
    pthread_cond_destroy(&wake);
    running = false;
}

void bt_get(bt_status *out)
{
    pthread_mutex_lock(&lock);
    *out = now;
    pthread_mutex_unlock(&lock);
}

void bt_turn(bool on)
{
    pthread_mutex_lock(&lock);
    if (want.on && !on) /* don't wait for a search or a connection nobody wants any more */
        interrupt = leaving = true;
    want.on = on;
    if (!on)
        want.address[0] = '\0';
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void bt_scan(void)
{
    pthread_mutex_lock(&lock);
    if (now.state != BT_CONNECTING) /* or the search would hide how that went */
        want.scan = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

/* The thread may still be busy with something else, or first has to let others go. Whoever looks sees the wish all the same, and never
 * again how it was before. Needs the lock. */
static void show_wish(bt_state state, const char *linked)
{
    now.state = state;
    now.problem = BT_FINE;
    snprintf(now.linked, sizeof(now.linked), "%s", linked);
}

void bt_connect(const char *address)
{
    if (!bt_is_address(address))
        return;
    pthread_mutex_lock(&lock);
    if (want.on) {
        snprintf(want.address, sizeof(want.address), "%s", address);
        want.drop = want.again = false;
        if (now.state == BT_SCANNING || (now.state == BT_CONNECTING && strcasecmp(now.linked, address)))
            interrupt = true;
        show_wish(BT_CONNECTING, address);
    }
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void bt_disconnect(void)
{
    pthread_mutex_lock(&lock);
    if (want.on) {
        want.drop = true;
        want.again = false;
        want.address[0] = '\0';
        if (now.state == BT_CONNECTING || now.state == BT_SCANNING)
            interrupt = true;
        show_wish(BT_READY, "");
    }
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}

void bt_again(void)
{
    pthread_mutex_lock(&lock);
    want.again = true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
}
