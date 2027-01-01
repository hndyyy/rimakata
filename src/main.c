#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <link.h>
#include <malloc.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <lvgl/lvgl.h>

#include "decoder.h"
#include "disc_hw.h"
#include "fbdev.h"
#include "guard.h"
#include "power.h"
#include "stock.h"
#include "ui.h"
#include "util.h"

/* Where newer versions come from: owner/repository on GitHub, set by the Makefile. A fork of its own changes it there. */
#ifndef RK_FORK
#define RK_FORK "devarify/rimakata"
#endif

#define SIZE 360
#define POWEROFF "/sbin/poweroff"
#define AGAIN "lanjut" /* started by the version before, after an update */

static volatile sig_atomic_t stop;
static char self[600]; /* the file of this program: an update puts another one in its place, so it is remembered from the start */
static lv_color_t pixels[SIZE * SIZE];
static int touch_fd = -1;
static struct {
    int x, y;
    bool down;
} touch;
static bool stale; /* the finger came down on the logo: that was meant for nobody */

static void on_signal(int number)
{
    (void)number;
    stop = 1;
}

static int open_touch(void)
{
    glob_t found = {0};
    int fd = -1;
    if (glob("/dev/input/event*", 0, NULL, &found) == 0)
        for (size_t i = 0; i < found.gl_pathc && fd < 0; ++i) {
            char name[64] = "";
            fd = open(found.gl_pathv[i], O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd >= 0 && (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0 || strcmp(name, "cst816t"))) {
                close(fd);
                fd = -1;
            }
        }
    globfree(&found);
    return fd;
}

/* Where the finger was lately and when it went, as the kernel saw it, in ms. */
#define TRAIL 16
#define TRAIL_MS 80
static struct { int64_t at; int x, y; } trail[TRAIL];
static unsigned steps;
static int64_t lifted;

static void follow(int64_t at)
{
    static bool was_down;
    if (touch.down && !was_down)
        steps = 0;
    was_down = touch.down;
    if (!touch.down) {
        lifted = at;
        return;
    }
    trail[steps % TRAIL].at = at;
    trail[steps % TRAIL].x = touch.x;
    trail[steps++ % TRAIL].y = touch.y;
}

/* A list goes on as fast as the finger was when it went. LVGL takes the mean of what its readings differ, and between two
 * reports of the panel that is nothing at all: after a quick stroke the list stood still at once. */
static void let_go(lv_indev_t *finger)
{
    lv_point_t speed = {0, 0};
    unsigned have = steps < TRAIL ? steps : TRAIL, n = 0;
    while (n < have && trail[(steps - 1 - n) % TRAIL].at <= lifted && lifted - trail[(steps - 1 - n) % TRAIL].at <= TRAIL_MS)
        ++n;
    if (n > 1) {
        int last = (int)((steps - 1) % TRAIL), first = (int)((steps - n) % TRAIL), ms = (int)(lifted - trail[first].at);
        if (ms < 10)
            ms = 10;
        /* In pixels a picture, and turned as the picture is. */
        speed.x = (lv_coord_t)((trail[first].x - trail[last].x) * 1000 / (ms * 60));
        speed.y = (lv_coord_t)((trail[first].y - trail[last].y) * 1000 / (ms * 60));
    }
    steps = 0;
    finger->proc.types.pointer.scroll_throw_vect = finger->proc.types.pointer.scroll_throw_vect_ori = speed;
}

/* Reads up to the next complete report, so a quick tap is never lost between two frames. */
static bool read_report(void)
{
    struct input_event e;
    while (read(touch_fd, &e, sizeof(e)) == sizeof(e)) {
        if (e.type == EV_ABS && (e.code == ABS_X || e.code == ABS_MT_POSITION_X))
            touch.x = e.value;
        else if (e.type == EV_ABS && (e.code == ABS_Y || e.code == ABS_MT_POSITION_Y))
            touch.y = e.value;
        else if (e.type == EV_ABS && e.code == ABS_MT_TRACKING_ID)
            touch.down = e.value >= 0;
        else if (e.type == EV_KEY && e.code == BTN_TOUCH)
            touch.down = e.value != 0;
        else if (e.type == EV_SYN && e.code == SYN_REPORT) {
            follow((int64_t)e.time.tv_sec * 1000 + e.time.tv_usec / 1000);
            return true;
        } else if (e.type == EV_SYN && e.code == SYN_DROPPED) {
            touch.down = false;
            steps = 0;
        }
    }
    return false;
}

static int clamp(int v)
{
    return v < 0 ? 0 : v >= SIZE ? SIZE - 1 : v;
}

static void read_touch(lv_indev_drv_t *driver, lv_indev_data_t *data)
{
    (void)driver;
    static bool was_down;
    bool more = read_report();
    if (power_touch_sleeps()) /* left over from before, and it doesn't tell when a finger goes */
        touch.down = false;
    stale &= touch.down;
    bool down = touch.down && !stale;
    int x = clamp(touch.x), y = clamp(touch.y);
    /* The panel is mounted upside down; LVGL turns these points together with the picture. */
    bool pass = ui_touch(down, SIZE - 1 - x, SIZE - 1 - y);
    data->point.x = (lv_coord_t)x;
    data->point.y = (lv_coord_t)y;
    data->state = down && pass ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = more;
    if (was_down && data->state == LV_INDEV_STATE_RELEASED)
        let_go(lv_indev_get_act());
    was_down = data->state == LV_INDEV_STATE_PRESSED;
}

/* A picture was drawn, and with it the panel was waited for. */
static bool drawn;

static void on_picture(lv_disp_drv_t *driver, uint32_t ms, uint32_t pixels_drawn)
{
    (void)driver, (void)ms, (void)pixels_drawn;
    drawn = true;
}

static void read_keys(int *fd)
{
    for (int i = 0; *fd >= 0 && i < 32; ++i) {
        unsigned int code;
        int value, result = disc_hw_keys_read(*fd, &code, &value);
        if (result == 1)
            ui_key(code, value);
        else {
            if (result != -EAGAIN && result != -EINTR) {
                note("Keys: %s", strerror(-result));
                close(*fd);
                *fd = -1;
            }
            return;
        }
    }
}

static void loop(void)
{
    while (read_report()) /* whoever got impatient has tapped on a page that wasn't there yet */
        ;
    stale = touch.down;
    int keys = disc_hw_keys_open();
    uint64_t before = now_ms();
    while (!stop && !ui_done() && fbdev_is_ready()) {
        read_keys(&keys);
        uint64_t now = now_ms();
        lv_tick_inc((uint32_t)(now - before));
        before = now;
        drawn = false;
        int wait = ui_step(); /* it draws a new page itself */
        uint32_t due = lv_timer_handler();
        if (ui_busy())
            wait = 8;
        /* Who sleeps after a picture, or with one waiting, misses the next turn of the panel, and what moves gets half as many. */
        if (drawn)
            wait = 0;
        else if (lv_disp_get_default()->inv_p && due < (uint32_t)wait)
            wait = (int)due;
        struct pollfd fds[] = {{.fd = ui_wake_fd(), .events = POLLIN}, {.fd = touch_fd, .events = POLLIN}, {.fd = keys, .events = POLLIN}};
        poll(fds, 3, wait);
    }
    if (keys >= 0)
        close(keys);
}

/* The program lives on the card: hold its pages in memory, so pulling the card out doesn't crash it. All of it has to be
 * read for that, so the first page doesn't wait for it. */
static struct {
    void *at;
    size_t size;
} parts[16];
static size_t part_count;

static int find_parts(struct dl_phdr_info *info, size_t size, void *folder)
{
    (void)size;
    if (info->dlpi_name[0] && strncmp(info->dlpi_name, folder, strlen(folder)))
        return 0;
    for (int i = 0; i < info->dlpi_phnum && part_count < ARRAY_LEN(parts); ++i)
        if (info->dlpi_phdr[i].p_type == PT_LOAD) {
            parts[part_count].at = (void *)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
            parts[part_count++].size = info->dlpi_phdr[i].p_memsz;
        }
    return 0;
}

static void *hold_parts(void *unused)
{
    (void)unused;
    for (size_t i = 0; i < part_count; ++i)
        mlock(parts[i].at, parts[i].size);
    return NULL;
}

static void keep_in_memory(char *folder)
{
    pthread_t thread;
    dl_iterate_phdr(find_parts, folder);
    if (pthread_create(&thread, NULL, hold_parts, NULL) == 0)
        pthread_detach(thread);
}

static void app_folder(char *out, size_t size)
{
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    self[n > 0 ? n : 0] = '\0';
    path_dir(out, size, n > 0 ? self : "./x");
}

/* If memory ever runs out in spite of all care, the system shall end Rimakata and not something the Disc needs to stay up. */
static void step_back(void)
{
    int fd = open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        if (write(fd, "900", 3) != 3)
            note("oom_score_adj: %s", strerror(errno));
        close(fd);
    }
    mallopt(M_MMAP_THRESHOLD, 128 << 10); /* large blocks go back to the system at once */
    mallopt(M_ARENA_MAX, 2);
}

static char *const poweroff[] = {"poweroff", NULL};

/* The Disc is to go off, and something in here doesn't end: it must not lie there in the dark until its battery is empty. So the
 * system is asked all the same, and if that is of no use either, the Disc's own player shall come back. */
static void overdue(int number)
{
    static volatile sig_atomic_t asked;
    (void)number;
    if (asked++)
        _exit(1);
    int kept = errno;
    alarm(60);
    if (!vfork()) {
        execve(POWEROFF, poweroff, environ);
        _exit(127);
    }
    errno = kept;
}

/* It was only to be closed, and something doesn't end: nobody shall be left in front of a picture that answers nothing. */
static void give_up(int number)
{
    (void)number;
    _exit(1);
}

/* As in the example of the Disc's makers: everything is closed by now, and the system is asked. It ends this program too, and
 * that is waited for: if it left first, the Disc's own player would come back for a moment and light up the room. */
static void switch_off(void)
{
    pid_t pid = 0;
    int status = 0;
    sync();
    int error = posix_spawn(&pid, POWEROFF, NULL, NULL, poweroff, environ);
    if (error) {
        guard_still_on("the Disc was not switched off: %s", strerror(error));
        return;
    }
    for (int i = 0; i < 30; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid && WIFEXITED(status) && WEXITSTATUS(status)) {
            guard_still_on("the Disc was not switched off: poweroff ended with %d", WEXITSTATUS(status));
            return;
        }
        sleep(1);
    }
    guard_still_on("the Disc was not switched off: it is still on");
}

/* The version that was just fetched takes over in this same process, so for the Disc's own player the app was never closed. The
 * last picture stays until the new one draws, which has to know what lay on the screen before the app was opened. */
static void open_again(const struct fb_var_screeninfo *original)
{
    char row[12], nap[30];
    ui_nap n = ui_nap_left();
    snprintf(row, sizeof(row), "%u", original->yoffset);
    snprintf(nap, sizeof(nap), "%d/%d", n.left, n.whole);
    alarm(0); /* it would go along, and there nobody waits for it */
    execv(self, (char *[]){self, AGAIN, row, nap, NULL});
    guard_after("the new version was not opened: %s", strerror(errno));
}

int main(int argc, char **argv)
{
    bool again = argc > 2 && !strcmp(argv[1], AGAIN); /* later versions may say more than this one does */
    long age = again ? process_age_ms(getpid()) : 0; /* of the version before */
    step_back();
    guard_signals();
    char app[600];
    app_folder(app, sizeof(app));
    struct sigaction action = {.sa_handler = on_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    signal(SIGPIPE, SIG_IGN);
    setenv("RES_OPTIONS", "timeout:3 attempts:2", 1);

    const char *mode = getenv("FIIO_APP_AUDIO_MODE");
    if (mode && !strcmp(mode, "managed"))
        fprintf(stderr, "Tap app.json again: the player still thinks it owns the sound\n");

    struct fb_var_screeninfo original;
    int fb = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &original) < 0 || original.xres != SIZE || original.yres != SIZE ||
        original.bits_per_pixel != 32 || original.yres_virtual < 2 * SIZE) {
        fprintf(stderr, "This needs the 360 x 360 screen of the Snowsky Disc\n");
        return 1;
    }
    if (again)
        original.yoffset = atoi(argv[2]) == SIZE ? SIZE : 0;
    touch_fd = open_touch();
    if (touch_fd < 0) {
        fprintf(stderr, "Touch screen not found\n");
        return 1;
    }
    lv_init();
    fbdev_init();
    int result = 1;
    if (fbdev_is_ready()) {
        static lv_disp_draw_buf_t buffer;
        static lv_disp_drv_t display;
        static lv_indev_drv_t pointer;
        lv_disp_draw_buf_init(&buffer, pixels, NULL, SIZE * SIZE);
        lv_disp_drv_init(&display);
        display.draw_buf = &buffer;
        display.flush_cb = fbdev_flush;
        display.hor_res = display.ver_res = SIZE;
        display.rotated = LV_DISP_ROT_180;
        display.sw_rotate = 1;
        display.monitor_cb = on_picture;
        lv_disp_t *disp = lv_disp_drv_register(&display);
        lv_indev_drv_init(&pointer);
        pointer.type = LV_INDEV_TYPE_POINTER;
        pointer.read_cb = read_touch;
        pointer.scroll_throw = 5; /* percent of its speed that a list loses with each picture */
        lv_indev_t *finger = lv_indev_drv_register(&pointer);
        /* The panel sets the pace, about 60 a second. Shorter than that, so nothing is still a millisecond too early then. */
        lv_timer_set_period(_lv_disp_get_refr_timer(disp), 10);
        lv_timer_set_period(finger->driver->read_timer, 10);
        lv_timer_set_period(lv_anim_get_timer(), 10);

        static const http_server server = {.host = "lrclib.net", .port = "443", .base = "/api"};
        static const http_server spare = {.host = "api.lrcmux.dev", .port = "443", .base = "/compat/lrclib/api"};
        static const http_server translator = {.host = "api.mymemory.translated.net", .port = "443", .base = ""};
        static char dist_base[220], dist_api[260];
        snprintf(dist_base, sizeof(dist_base), "/%s/main/dist", RK_FORK);
        snprintf(dist_api, sizeof(dist_api), "/repos/%s/contents/dist", RK_FORK);
        static http_server files = {.host = "raw.githubusercontent.com", .port = "443", .accept = "*/*"};
        static http_server api = {.host = "api.github.com", .port = "443", .accept = "application/vnd.github.raw+json"};
        files.base = dist_base;
        api.base = dist_api;
        ui_options options = {.music = "/tmp/sdcard", .data = "/usr/data/rimakata", .app = app,
                              .cjk_font = "/usr/project/config/fonts/SourceHanSans-Regular.ttc", .server = &server, .spare = &spare, .translate = &translator, .update = &files, .update_again = &api, .stock_songs = STOCK_SONGS, .stock_settings = STOCK_SETTINGS, .stock_wifi = STOCK_WIFI,
                              .can_switch_off = access(POWEROFF, X_OK) == 0 && geteuid() == 0};
        if (again)
            guard_goes_on();
        if (again && argc > 3 && sscanf(argv[3], "%d/%d", &options.nap.left, &options.nap.whole) != 2)
            options.nap = (ui_nap){0};
        ui_welcome(&options);
        long logo = process_age_ms(getpid()) - age;
        if (decoder_load()) {
            long decoder = process_age_ms(getpid()) - age;
            ui_start();
            ui_step();
            lv_refr_now(NULL);
            long page = process_age_ms(getpid()) - age;
            if (again)
                guard_step("opened: logo after %ld ms, decoder %ld, first page %ld; started by the version before", logo, decoder, page);
            else
                guard_step("opened: logo after %ld ms, decoder %ld, first page %ld; started by one that is %ld ms older", logo, decoder, page, process_age_ms(getppid()) - page);
            keep_in_memory(app);
            loop();
            action.sa_handler = ui_switch_off() ? overdue : give_up; /* for all that follows, until this program has ended */
            action.sa_flags = SA_RESTART;
            sigaction(SIGALRM, &action, NULL);
            alarm(90);
            ui_stop();
            decoder_unload();
            result = fbdev_is_ready() ? 0 : 1;
        } else {
            guard_step("no decoder in this firmware");
            guard_stop();
        }
    }
    fbdev_exit();
    if (ui_opens_again() && !stop)
        open_again(&original);
    if (ui_switch_off()) {
        if (!stop) /* somebody ended it from outside meanwhile */
            switch_off();
        power_restore(); /* it is still there: so the Disc's own player takes over, as always */
    }
    ioctl(fb, FBIOPAN_DISPLAY, &original);
    close(fb);
    close(touch_fd);
    return result;
}
