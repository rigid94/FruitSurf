// fs_phone.c - libnsfb's memory surface for FruitSurf (built in place of libnsfb/src/surface/ram.c): the picture the
// phone app reads, and a queue of input events and commands the app posts. See engine/fs_screen.h.
// With $FS_DUMP set (the PC screenshot tool) it also writes the picture to that file as a PPM after $FS_AFTER seconds
// and quits.
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "libnsfb.h"
#include "libnsfb_plot.h"
#include "libnsfb_event.h"

#include "nsfb.h"
#include "surface.h"
#include "plot.h"

#include "fs_screen.h"

#define QUEUE 256
struct item {
    int kind;   // 0 event, 1 command
    nsfb_event_t ev;
    int what, value;
    char *text;
};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static struct item queue[QUEUE];
static unsigned head, count;
static nsfb_t *screen;
static volatile unsigned generation;
static fs_command_fn on_command;
static char status_url[1024];
static int status_loading, status_caret;
static double started;

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void post(struct item it) {
    pthread_mutex_lock(&lock);
    if (count < QUEUE) {
        queue[(head + count++) % QUEUE] = it;
        it.text = NULL;
    }
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    free(it.text);   // (the queue was full: dropped)
}

static void post_event(int type, int key, int x, int y) {
    struct item it = {0};
    it.ev.type = type;
    if (type == NSFB_EVENT_MOVE_ABSOLUTE) {
        it.ev.value.vector.x = x;
        it.ev.value.vector.y = y;
        it.ev.value.vector.z = 0;
    } else if (type == NSFB_EVENT_CONTROL)
        it.ev.value.controlcode = key;
    else
        it.ev.value.keycode = key;
    post(it);
}

int fs_screen_get(struct fs_screen_info *info) {
    nsfb_t *s = screen;
    if (!s || !s->ptr)
        return 0;
    info->pixels = s->ptr;
    info->width = s->width;
    info->height = s->height;
    info->stride = s->linelen;
    return 1;
}
unsigned fs_screen_generation(void) { return generation; }
void fs_screen_pointer(int x, int y) { post_event(NSFB_EVENT_MOVE_ABSOLUTE, 0, x, y); }
void fs_screen_button(int down) { post_event(down ? NSFB_EVENT_KEY_DOWN : NSFB_EVENT_KEY_UP, NSFB_KEY_MOUSE_1, 0, 0); }
void fs_screen_wheel(int steps) {
    for (int i = 0; i < abs(steps) && i < 20; i++) {
        post_event(NSFB_EVENT_KEY_DOWN, steps > 0 ? NSFB_KEY_MOUSE_5 : NSFB_KEY_MOUSE_4, 0, 0);
        post_event(NSFB_EVENT_KEY_UP, steps > 0 ? NSFB_KEY_MOUSE_5 : NSFB_KEY_MOUSE_4, 0, 0);
    }
}
void fs_screen_quit(void) { post_event(NSFB_EVENT_CONTROL, NSFB_CONTROL_QUIT, 0, 0); }
void fs_screen_command(int what, const char *text, int value) {
    struct item it = {0};
    it.kind = 1;
    it.what = what;
    it.value = value;
    it.text = text ? strdup(text) : NULL;
    post(it);
}
void fs_screen_on_command(fs_command_fn fn) { on_command = fn; }
void fs_screen_status(const char *url, int loading, int caret) {
    pthread_mutex_lock(&lock);
    if (url)
        snprintf(status_url, sizeof status_url, "%s", url);
    if (loading >= 0)
        status_loading = loading;
    if (caret >= 0)
        status_caret = caret;
    pthread_mutex_unlock(&lock);
}
void fs_screen_status_get(char *url, int cap, int *loading, int *caret) {
    pthread_mutex_lock(&lock);
    if (url && cap > 0)
        snprintf(url, (size_t)cap, "%s", status_url);
    if (loading)
        *loading = status_loading;
    if (caret)
        *caret = status_caret;
    pthread_mutex_unlock(&lock);
}

static char video_url[2048], video_cookies[2048];
static int video_new;
void fs_screen_video(const char *url, const char *cookies) {
    if (strlen(url) >= sizeof video_url)
        return;
    pthread_mutex_lock(&lock);
    snprintf(video_url, sizeof video_url, "%s", url);
    snprintf(video_cookies, sizeof video_cookies, "%s", cookies && strlen(cookies) < sizeof video_cookies ? cookies : "");
    video_new = 1;
    pthread_mutex_unlock(&lock);
}
int fs_screen_video_take(char *url, int url_cap, char *cookies, int cookies_cap) {
    pthread_mutex_lock(&lock);
    int had = video_new;
    video_new = 0;
    if (had) {
        snprintf(url, (size_t)url_cap, "%s", video_url);
        snprintf(cookies, (size_t)cookies_cap, "%s", video_cookies);
    }
    pthread_mutex_unlock(&lock);
    return had;
}

static int phone_defaults(nsfb_t *nsfb) {
    nsfb->width = 0;
    nsfb->height = 0;
    nsfb->format = NSFB_FMT_ABGR8888;
    select_plotters(nsfb);
    return 0;
}

static int phone_initialise(nsfb_t *nsfb) {
    size_t size = (size_t)(nsfb->width * nsfb->height * nsfb->bpp) / 8;
    uint8_t *fbptr = realloc(nsfb->ptr, size);
    if (fbptr == NULL)
        return -1;
    memset(fbptr, 0xff, size);
    nsfb->ptr = fbptr;
    nsfb->linelen = (nsfb->width * nsfb->bpp) / 8;
    // the first surface made is the phone's screen; the front end makes more of these for off-screen pictures
    // (the pointer's, bitmaps), which the app must never mistake for it
    if (!screen) {
        started = now();
        screen = nsfb;
    }
    return 0;
}

static int phone_set_geometry(nsfb_t *nsfb, int width, int height, enum nsfb_format_e format) {
    if (nsfb->ptr != NULL && nsfb == screen)
        return -1;   // the phone's screen has one size: set before the surface is made
    if (width > 0)
        nsfb->width = width;
    if (height > 0)
        nsfb->height = height;
    if (format != NSFB_FMT_ANY)
        nsfb->format = format;
    select_plotters(nsfb);
    if (nsfb->ptr != NULL) {   // an off-screen surface changing size
        uint8_t *fbptr = realloc(nsfb->ptr, (size_t)(nsfb->width * nsfb->height * nsfb->bpp) / 8);
        if (fbptr == NULL)
            return -1;
        nsfb->ptr = fbptr;
    }
    nsfb->linelen = (nsfb->width * nsfb->bpp) / 8;
    return 0;
}

static int phone_finalise(nsfb_t *nsfb) {
    if (nsfb == screen)
        screen = NULL;
    free(nsfb->ptr);
    nsfb->ptr = NULL;
    return 0;
}

static int phone_update(nsfb_t *nsfb, nsfb_bbox_t *box) {
    (void)box;
    if (nsfb == screen)
        generation++;
    return 0;
}

static void dump(nsfb_t *nsfb, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", nsfb->width, nsfb->height);
    for (int y = 0; y < nsfb->height; y++) {
        const uint8_t *row = nsfb->ptr + (size_t)y * (size_t)nsfb->linelen;
        for (int x = 0; x < nsfb->width; x++)
            fputc(row[x * 4 + 2], f), fputc(row[x * 4 + 1], f), fputc(row[x * 4], f);
    }
    fclose(f);
}

static bool phone_input(nsfb_t *nsfb, nsfb_event_t *event, int timeout) {
    static int dumped;
    const char *path = getenv("FS_DUMP");
    if (path && !dumped) {
        const char *after = getenv("FS_AFTER");
        if (now() - started > (after ? atof(after) : 12)) {
            dump(nsfb, path);
            dumped = 1;
            event->type = NSFB_EVENT_CONTROL;
            event->value.controlcode = NSFB_CONTROL_QUIT;
            return true;
        }
        if (timeout < 0 || timeout > 100)
            timeout = 100;
    }
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    int ms = timeout < 0 ? 250 : timeout;   // "forever" wakes now and then, so a lost signal can't hang the engine
    until.tv_sec += ms / 1000;
    until.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    for (;;) {
        struct item it;
        int have = 0;
        pthread_mutex_lock(&lock);
        if (!count && ms > 0)
            pthread_cond_timedwait(&wake, &lock, &until);
        if (count) {
            it = queue[head];
            head = (head + 1) % QUEUE;
            count--;
            have = 1;
        }
        pthread_mutex_unlock(&lock);
        if (!have)
            break;
        if (it.kind == 0) {
            *event = it.ev;
            return true;
        }
        // a command: run it here, on the engine's thread, then look for the next thing without waiting again
        if (on_command)
            on_command(it.what, it.text, it.value);
        free(it.text);
        ms = 0;
    }
    if (timeout == 0)
        return false;
    event->type = NSFB_EVENT_CONTROL;
    event->value.controlcode = NSFB_CONTROL_TIMEOUT;
    return true;
}

const nsfb_surface_rtns_t ram_rtns = {
    .defaults = phone_defaults,
    .initialise = phone_initialise,
    .finalise = phone_finalise,
    .input = phone_input,
    .geometry = phone_set_geometry,
    .update = phone_update,
};

NSFB_SURFACE_DEF(ram, NSFB_SURFACE_RAM, &ram_rtns)
