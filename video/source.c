// source.c - see source.h. One thread downloads the file in order into a window of WINDOW bytes, with one request that
// stays open; the player reads out of the window. A read far from it (a seek, or an index at the file's end) drops
// the request and starts another there. The player's two readers (picture, sound) go through the same file close
// together, so KEEP bytes behind the newest read stay in the window.
#include "source.h"
#include "../engine/fs_transport.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define WINDOW (24 << 20)
#define KEEP (6 << 20)
#define NEAR (1 << 20)   // a read this little past the window's end waits for the download instead of moving it
#define AGENT "Mozilla/5.0 (PlayStation; Mobile) NetSurf/3.11 FruitSurf/0.1"

struct fs_video {
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t moved;
    char url[2048], next[2048], cookies[2100];
    uint8_t *win;
    int64_t lo, hi;      // the window holds bytes lo to hi, byte i at win[i % WINDOW]
    int64_t need;        // where the player last read
    int64_t size;        // the file's, -1: not known yet
    int64_t from;        // where the running request was asked to start
    int64_t skip;        // bytes of this answer to throw away (a server that can't start in the middle)
    int stop, jump;      // jump: the window was moved, drop the running request
    int status, tries, hops;
    char err[160];
    player *p;
};

static void set_error(struct fs_video *v, const char *text) {   // (with the lock)
    if (!v->err[0])
        snprintf(v->err, sizeof v->err, "%s", text);
    pthread_cond_broadcast(&v->moved);
}

static int on_status(void *ctx, int code) {
    struct fs_video *v = ctx;
    v->status = code;
    v->next[0] = 0;
    v->skip = code == 200 ? v->from : 0;   // (a server that ignores Range sends the whole file)
    return v->stop || v->jump;
}
static int on_header(void *ctx, const char *line, size_t len) {
    struct fs_video *v = ctx;
    char b[2048];
    if (len >= sizeof b)
        return 0;
    memcpy(b, line, len);
    b[len] = 0;
    pthread_mutex_lock(&v->mu);
    if (v->status == 206 && !strncasecmp(b, "content-range:", 14)) {
        const char *slash = strrchr(b, '/');
        if (slash && slash[1] >= '0' && slash[1] <= '9')
            v->size = atoll(slash + 1);
    } else if (v->status == 200 && !strncasecmp(b, "content-length:", 15))
        v->size = atoll(b + 15);
    else if (v->status >= 300 && v->status < 400 && !strncasecmp(b, "location:", 9)) {
        const char *to = b + 9;
        while (*to == ' ')
            to++;
        snprintf(v->next, sizeof v->next, "%s", to);
    }
    pthread_mutex_unlock(&v->mu);
    return 0;
}

// Formats this player has no reader for, told by their first bytes.
static const char *unreadable(const uint8_t *b, size_t n) {
    if (n >= 4 && !memcmp(b, "\x1a\x45\xdf\xa3", 4))
        return "This is a WebM video. Only MP4 (H.264) plays here.";
    if (n >= 7 && !memcmp(b, "#EXTM3U", 7))
        return "This is an HLS stream. Only MP4 files play here.";
    return NULL;
}

static int on_data(void *ctx, const void *bytes, size_t len) {
    struct fs_video *v = ctx;
    const uint8_t *p = bytes;
    int bad = 0;
    if (v->status != 200 && v->status != 206)
        return 0;   // (an error page's text)
    pthread_mutex_lock(&v->mu);
    if (v->skip) {
        size_t k = (int64_t)len < v->skip ? len : (size_t)v->skip;
        v->skip -= (int64_t)k;
        p += k;
        len -= k;
    }
    if (len && v->hi == 0) {
        const char *why = unreadable(p, len);
        if (why)
            set_error(v, why);
        else if (v->size < 0)
            set_error(v, "The server doesn't say how long this video is.");
    }
    while (len && !bad) {
        while (!v->stop && !v->jump && !v->err[0] && v->hi - v->need >= WINDOW - KEEP)
            pthread_cond_wait(&v->moved, &v->mu);
        if ((bad = v->stop || v->jump || v->err[0]))
            break;
        size_t room = (size_t)(WINDOW - KEEP - (v->hi - v->need)), at = (size_t)(v->hi % WINDOW), k = len;
        if (k > room)
            k = room;
        if (k > WINDOW - at)
            k = WINDOW - at;
        memcpy(v->win + at, p, k);
        v->hi += (int64_t)k;
        if (v->hi - v->lo > WINDOW)
            v->lo = v->hi - WINDOW;
        p += k;
        len -= k;
        v->tries = 0;
        pthread_cond_broadcast(&v->moved);
    }
    pthread_mutex_unlock(&v->mu);
    return bad;
}
static int on_stopped(void *ctx) {
    struct fs_video *v = ctx;
    pthread_mutex_lock(&v->mu);
    int s = v->stop || v->jump || v->err[0];
    pthread_mutex_unlock(&v->mu);
    return s;
}

static void *download(void *arg) {
    struct fs_video *v = arg;
    char range[64], cookie[2120];
    snprintf(cookie, sizeof cookie, "Cookie: %s", v->cookies);
    pthread_mutex_lock(&v->mu);
    while (!v->stop && !v->err[0]) {
        if (!v->jump && v->size >= 0 && v->hi >= v->size) {   // all of it is here: until a seek, or the end
            pthread_cond_wait(&v->moved, &v->mu);
            continue;
        }
        v->jump = 0;
        v->from = v->hi;
        snprintf(range, sizeof range, "Range: bytes=%lld-", (long long)v->from);
        const char *headers[] = {range, "Accept: */*", v->cookies[0] ? cookie : NULL, NULL};
        struct fs_transfer t = {.url = v->url, .agent = AGENT, .headers = headers, .ctx = v, .status = on_status,
                                .header = on_header, .data = on_data, .stopped = on_stopped};
        v->status = 0;
        pthread_mutex_unlock(&v->mu);
        int r = fs_transport_run(&t);
        pthread_mutex_lock(&v->mu);
        if (v->stop || v->jump || v->err[0])
            continue;
        if (v->status >= 300 && v->status < 400 && v->next[0] && ++v->hops <= 8) {
            if (!strncmp(v->next, "http://", 7) || !strncmp(v->next, "https://", 8))
                memcpy(v->url, v->next, sizeof v->url);
            else
                set_error(v, "The video's address leads nowhere.");
        } else if (v->status && v->status != 200 && v->status != 206) {
            char why[80];
            snprintf(why, sizeof why, "The server won't give the video (it answered %d).", v->status);
            set_error(v, why);
        } else if (r || v->hi < v->size || v->size < 0) {   // broke off: go on from there
            if (++v->tries > 4) {
                char why[160];
                snprintf(why, sizeof why, "The download stopped: %.120s", t.why[0] ? t.why : "the server closed it");
                set_error(v, why);
            } else {
                struct timespec at;
                clock_gettime(CLOCK_REALTIME, &at);
                at.tv_sec += 1;
                pthread_cond_timedwait(&v->moved, &v->mu, &at);
            }
        }
    }
    pthread_mutex_unlock(&v->mu);
    return NULL;
}

// The player's reads (its decode thread). Waits for bytes that are on their way.
static int read_at(void *ctx, int64_t off, uint8_t *buf, int len) {
    struct fs_video *v = ctx;
    int got = -1;
    pthread_mutex_lock(&v->mu);
    v->need = off;
    if (off < v->lo || off > v->hi + NEAR) {
        v->lo = v->hi = off;
        v->jump = 1;
    }
    pthread_cond_broadcast(&v->moved);
    while (!v->stop && !v->err[0] && off >= v->hi)
        pthread_cond_wait(&v->moved, &v->mu);
    if (!v->stop && off >= v->lo && off < v->hi) {
        size_t at = (size_t)(off % WINDOW), n = (size_t)(v->hi - off);
        if (n > (size_t)len)
            n = (size_t)len;
        if (n > WINDOW - at)
            n = WINDOW - at;
        memcpy(buf, v->win + at, n);
        got = (int)n;
    }
    pthread_mutex_unlock(&v->mu);
    return got;
}

struct fs_video *fs_video_open(const char *url, const char *cookies) {
    struct fs_video *v = calloc(1, sizeof *v);
    if (!v)
        return NULL;
    snprintf(v->url, sizeof v->url, "%s", url);
    snprintf(v->cookies, sizeof v->cookies, "%s", cookies ? cookies : "");
    v->size = -1;
    v->win = malloc(WINDOW);
    pthread_mutex_init(&v->mu, NULL);
    pthread_cond_init(&v->moved, NULL);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 1 << 20);
    int bad = !v->win || pthread_create(&v->thread, &at, download, v);
    pthread_attr_destroy(&at);
    if (bad) {
        free(v->win);
        free(v);
        return NULL;
    }
    return v;
}

player *fs_video_player(struct fs_video *v) {
    if (v->p)
        return v->p;
    pthread_mutex_lock(&v->mu);
    int ready = v->size > 0 && v->hi > 0 && !v->err[0];
    struct player_src src = {read_at, v, v->size};
    pthread_mutex_unlock(&v->mu);
    if (ready && !(v->p = player_open(&src, &src, 0))) {
        pthread_mutex_lock(&v->mu);
        set_error(v, "There is no memory left for the video.");
        pthread_mutex_unlock(&v->mu);
    }
    return v->p;
}

void fs_video_error(struct fs_video *v, char *out, int cap) {
    pthread_mutex_lock(&v->mu);
    snprintf(out, (size_t)cap, "%s", v->err);
    pthread_mutex_unlock(&v->mu);
    if (!out[0] && v->p && player_state(v->p) == PLAYER_FAILED)
        snprintf(out, (size_t)cap, "This video can't be played: %s.", player_error(v->p));
}

static void *finish(void *arg) {
    struct fs_video *v = arg;
    pthread_join(v->thread, NULL);
    player_close(v->p);
    free(v->win);
    pthread_cond_destroy(&v->moved);
    pthread_mutex_destroy(&v->mu);
    free(v);
    return NULL;
}
void fs_video_close(struct fs_video *v) {
    pthread_t t;
    if (!v)
        return;
    pthread_mutex_lock(&v->mu);
    v->stop = 1;
    pthread_cond_broadcast(&v->moved);
    pthread_mutex_unlock(&v->mu);
    if (!pthread_create(&t, NULL, finish, v))
        pthread_detach(t);
    else
        finish(v);
}
