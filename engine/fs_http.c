// fs_http.c - NetSurf's http: and https: fetcher in FruitSurf, in place of the curl one (the console has no curl).
//
// Each fetch runs on a thread of its own, blocking in a transport (fs_transport.h: libSceHttp on the console, curl
// on the PC). The thread only fills the fetch's queue; everything NetSurf sees happens in poll(), on the engine's
// thread, because NetSurf's core is single threaded. What a transport doesn't do is done here, so it is the same
// and tested on both: cookies (NetSurf's own store), redirects (reported, NetSurf follows), gzip, form posts.
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <zlib.h>
#include <libwapcaplet/libwapcaplet.h>

#include "utils/corestrings.h"
#include "utils/errors.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/useragent.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/urldb.h"
#include "content/fetchers/fs_http.h"
#include "content/fetchers/fs_transport.h"

#define WINDOW (4u << 20)   // a thread waits while this much of its answer is still to be taken by the engine

struct chunk {
    struct chunk *next;
    size_t len;
    uint8_t bytes[];
};

struct fs_fetch {
    struct fs_fetch *next;
    struct fetch *parent;
    nsurl *url;
    bool only_2xx, post;
    char *body;
    size_t body_len;
    char **headers;   // the request's, ends with NULL
    int nheaders;
    pthread_t thread;
    bool started;
    volatile bool stop;   // tells the thread to give up
    // filled by the thread, under the lock
    int status;
    char *answer;   // the answer's header lines, a NUL after each
    size_t answer_len, answer_cap;
    bool headers_done, done;
    int result;
    char why[120];
    struct chunk *first, *last;
    size_t waiting;
    // the engine's side only
    bool aborted;        // NetSurf gave it up: no more callbacks
    bool ended;          // the last callback has been made
    bool headers_sent;
    bool gzip;           // the answer says it is gzip
    int unpacking;       // 0: not known yet, 1: yes, 2: no (the transport already unpacked it)
    z_stream z;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct fs_fetch *active;
static bool polling;

// ---- the thread ----
static int on_status(void *ctx, int code) {
    struct fs_fetch *c = ctx;
    pthread_mutex_lock(&lock);
    c->status = code;
    c->answer_len = 0;
    pthread_mutex_unlock(&lock);
    return c->stop;
}
static int on_header(void *ctx, const char *line, size_t len) {
    struct fs_fetch *c = ctx;
    int bad = 0;
    pthread_mutex_lock(&lock);
    if (!c->headers_done) {   // (lines after the body, a chunked answer's trailers, are dropped)
        if (c->answer_len + len + 1 > c->answer_cap) {
            size_t cap = (c->answer_len + len + 1) * 2;
            char *p = realloc(c->answer, cap);
            if (p) {
                c->answer = p;
                c->answer_cap = cap;
            } else
                bad = 1;
        }
        if (!bad) {
            memcpy(c->answer + c->answer_len, line, len);
            c->answer[c->answer_len + len] = 0;
            c->answer_len += len + 1;
        }
    }
    pthread_mutex_unlock(&lock);
    return bad || c->stop;
}
static int on_data(void *ctx, const void *bytes, size_t len) {
    struct fs_fetch *c = ctx;
    struct chunk *k = malloc(sizeof *k + len);
    if (!k)
        return 1;
    k->next = NULL;
    k->len = len;
    memcpy(k->bytes, bytes, len);
    pthread_mutex_lock(&lock);
    c->headers_done = true;
    if (c->last)
        c->last->next = k;
    else
        c->first = k;
    c->last = k;
    c->waiting += len;
    while (c->waiting > WINDOW && !c->stop) {
        pthread_mutex_unlock(&lock);
        nanosleep(&(struct timespec){0, 5 * 1000 * 1000}, NULL);
        pthread_mutex_lock(&lock);
    }
    pthread_mutex_unlock(&lock);
    return c->stop;
}
static int on_stopped(void *ctx) { return ((struct fs_fetch *)ctx)->stop; }

static void *transfer(void *arg) {
    struct fs_fetch *c = arg;
    struct fs_transfer t = {
        .url = nsurl_access(c->url), .agent = user_agent_string(), .post = c->post,
        .headers = (const char *const *)c->headers, .body = c->body, .body_len = c->body_len, .ctx = c,
        .status = on_status, .header = on_header, .data = on_data, .stopped = on_stopped,
    };
    int r = fs_transport_run(&t);
    pthread_mutex_lock(&lock);
    c->result = r;
    memcpy(c->why, t.why, sizeof c->why);
    c->why[sizeof c->why - 1] = 0;
    c->headers_done = true;
    c->done = true;
    pthread_mutex_unlock(&lock);
    return NULL;
}

// ---- the request ----
static bool add_header(struct fs_fetch *c, const char *line) {
    char **h = realloc(c->headers, (size_t)(c->nheaders + 2) * sizeof *h);
    if (!h)
        return false;
    c->headers = h;
    if (!(h[c->nheaders] = strdup(line)))
        return false;
    h[++c->nheaders] = NULL;
    return true;
}

// A form with files or "multipart/form-data": the parts between boundary lines. (A file is sent whole from memory.)
static bool body_add(struct fs_fetch *c, size_t *cap, const void *p, size_t n) {
    if (c->body_len + n > *cap) {
        size_t want = (c->body_len + n) * 2 + 256;
        char *b = realloc(c->body, want);
        if (!b)
            return false;
        c->body = b;
        *cap = want;
    }
    memcpy(c->body + c->body_len, p, n);
    c->body_len += n;
    return true;
}
static bool body_text(struct fs_fetch *c, size_t *cap, const char *a, const char *b, const char *d) {
    return body_add(c, cap, a, strlen(a)) && body_add(c, cap, b, strlen(b)) && body_add(c, cap, d, strlen(d));
}
static bool multipart_body(struct fs_fetch *c, const struct fetch_multipart_data *parts) {
    char boundary[48], line[400];
    size_t cap = 0;
    bool ok = true;
    snprintf(boundary, sizeof boundary, "----FruitSurf%08x%08x", (unsigned)rand(), (unsigned)rand());
    for (const struct fetch_multipart_data *p = parts; ok && p; p = p->next) {
        ok = body_text(c, &cap, "--", boundary, "\r\nContent-Disposition: form-data; name=\"") &&
             body_text(c, &cap, p->name ? p->name : "", "\"", "");
        if (ok && !p->file) {
            ok = body_text(c, &cap, "\r\n\r\n", p->value ? p->value : "", "\r\n");
            continue;
        }
        const char *base = p->value ? strrchr(p->value, '/') : NULL;
        ok = ok && body_text(c, &cap, "; filename=\"", base ? base + 1 : p->value ? p->value : "",
                             "\"\r\nContent-Type: application/octet-stream\r\n\r\n");
        FILE *f = ok && p->rawfile && p->rawfile[0] ? fopen(p->rawfile, "rb") : NULL;
        if (f) {
            for (size_t k; ok && (k = fread(line, 1, sizeof line, f)) > 0; )
                ok = body_add(c, &cap, line, k);
            fclose(f);
        }
        ok = ok && body_add(c, &cap, "\r\n", 2);
    }
    ok = ok && body_text(c, &cap, "--", boundary, "--\r\n");
    snprintf(line, sizeof line, "Content-Type: multipart/form-data; boundary=%s", boundary);
    return ok && add_header(c, line);
}

static void fs_http_free(void *ctx) {
    struct fs_fetch *c = ctx;
    for (struct chunk *k = c->first, *next; k; k = next) {
        next = k->next;
        free(k);
    }
    for (int i = 0; i < c->nheaders; i++)
        free(c->headers[i]);
    free(c->headers);
    free(c->body);
    free(c->answer);
    if (c->unpacking == 1)
        inflateEnd(&c->z);
    if (c->url)
        nsurl_unref(c->url);
    free(c);
}

static void *fs_http_setup(struct fetch *parent, nsurl *url, bool only_2xx, bool downgrade_tls, const char *post_urlenc,
                           const struct fetch_multipart_data *post_multipart, const char **headers) {
    struct fs_fetch *c = calloc(1, sizeof *c);
    char line[100];
    bool ok;
    (void)downgrade_tls;
    if (!c)
        return NULL;
    c->parent = parent;
    c->url = nsurl_ref(url);
    c->only_2xx = only_2xx;
    ok = add_header(c, "Accept: */*") && add_header(c, "Accept-Encoding: gzip");
    if (ok && nsoption_charp(accept_language) && nsoption_charp(accept_language)[0]) {
        snprintf(line, sizeof line, "Accept-Language: %.60s, *;q=0.1", nsoption_charp(accept_language));
        ok = add_header(c, line);
    }
    for (int i = 0; ok && headers && headers[i]; i++)
        ok = add_header(c, headers[i]);
    if (ok && post_urlenc) {
        c->post = true;
        c->body = strdup(post_urlenc);
        c->body_len = strlen(post_urlenc);
        ok = c->body && add_header(c, "Content-Type: application/x-www-form-urlencoded");
    } else if (ok && post_multipart) {
        c->post = true;
        ok = multipart_body(c, post_multipart);
    }
    if (!ok) {
        fs_http_free(c);
        return NULL;
    }
    return c;
}

static bool fs_http_start(void *ctx) {
    struct fs_fetch *c = ctx;
    pthread_attr_t attr;
    char *cookies = urldb_get_cookie(c->url, true);   // as late as possible: an earlier answer may have set some
    if (cookies && cookies[0]) {
        char *line = malloc(strlen(cookies) + 9);
        if (line) {
            sprintf(line, "Cookie: %s", cookies);
            add_header(c, line);
            free(line);
        }
    }
    free(cookies);
    c->next = active;
    active = c;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1024 * 1024);
    if (pthread_create(&c->thread, &attr, transfer, c)) {
        snprintf(c->why, sizeof c->why, "couldn't start a network thread");
        c->result = -1;
        c->headers_done = c->done = true;
    } else
        c->started = true;
    pthread_attr_destroy(&attr);
    return true;
}

static void fs_http_abort(void *ctx) {
    struct fs_fetch *c = ctx;
    c->aborted = true;   // poll() lets go of it once its thread has stopped
    c->stop = true;
}

// ---- the answer, on the engine's thread ----
static void say(struct fs_fetch *c, fetch_msg_type type, const void *p, size_t len) {
    fetch_msg msg;
    msg.type = type;
    if (type == FETCH_HEADER || type == FETCH_DATA) {
        msg.data.header_or_data.buf = p;
        msg.data.header_or_data.len = len;
    } else if (type == FETCH_REDIRECT)
        msg.data.redirect = p;
    else if (type == FETCH_ERROR)
        msg.data.error = p;
    fetch_send_callback(&msg, c->parent);
}
static void end(struct fs_fetch *c, fetch_msg_type type, const char *text) {
    say(c, type, text, 0);
    c->ended = true;
    c->stop = true;
}
static const char *value_of(const char *line, const char *name) {
    size_t n = strlen(name);
    if (strncasecmp(line, name, n))
        return NULL;
    for (line += n; *line == ' ' || *line == '\t'; line++)
        ;
    return line;
}

// The status and headers are in: NetSurf gets every header line, then what the status means.
static void send_headers(struct fs_fetch *c, int status) {
    const char *location = NULL, *v;
    c->headers_sent = true;
    fetch_set_http_code(c->parent, status);
    for (size_t i = 0; i < c->answer_len && !c->aborted; i += strlen(c->answer + i) + 1) {
        const char *line = c->answer + i;
        say(c, FETCH_HEADER, line, strlen(line));
        if (c->aborted)
            return;
        if ((v = value_of(line, "Set-Cookie:")))
            fetch_set_cookie(c->parent, v);
        else if ((v = value_of(line, "Location:")))
            location = v;
        else if ((v = value_of(line, "Content-Encoding:")))
            c->gzip = !strncasecmp(v, "gzip", 4) || !strncasecmp(v, "x-gzip", 6);
    }
    if (c->aborted)
        return;
    if (status == 304 && !c->post)
        end(c, FETCH_NOTMODIFIED, NULL);
    else if (status >= 300 && status < 400 && location)
        end(c, FETCH_REDIRECT, location);
    else if (c->only_2xx && (status < 200 || status > 299))
        end(c, FETCH_ERROR, messages_get("Not2xx"));
}

// A piece of the body: as it is, or unpacked when the answer is gzip. (libSceHttp may unpack by itself: what
// decides is whether the body starts with gzip's two marker bytes.)
static void send_data(struct fs_fetch *c, const uint8_t *bytes, size_t len) {
    static uint8_t out[32 * 1024];
    if (!len)
        return;
    if (c->unpacking == 0) {
        bool marked = bytes[0] == 0x1f && (len < 2 || bytes[1] == 0x8b);
        c->unpacking = c->gzip && marked && inflateInit2(&c->z, 15 + 32) == Z_OK ? 1 : 2;
    }
    if (c->unpacking == 2) {
        say(c, FETCH_DATA, bytes, len);
        return;
    }
    c->z.next_in = (Bytef *)bytes;
    c->z.avail_in = (uInt)len;
    while (!c->aborted && !c->ended) {
        c->z.next_out = out;
        c->z.avail_out = sizeof out;
        int r = inflate(&c->z, Z_NO_FLUSH);
        size_t made = sizeof out - c->z.avail_out;
        if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) {
            end(c, FETCH_ERROR, "The page's compressed data is damaged");
            return;
        }
        if (made)
            say(c, FETCH_DATA, out, made);
        if (r == Z_STREAM_END && c->z.avail_in)   // another gzip member follows
            inflateReset(&c->z);
        else if (r == Z_STREAM_END || (!c->z.avail_in && c->z.avail_out) || (r == Z_BUF_ERROR && !made))
            return;
    }
}

static void unlink_fetch(struct fs_fetch *c) {
    for (struct fs_fetch **p = &active; *p; p = &(*p)->next)
        if (*p == c) {
            *p = c->next;
            return;
        }
}

// One fetch's turn. It is let go (and freed, through NetSurf) once nothing more will be said and its thread is done.
static void turn(struct fs_fetch *c) {
    struct chunk *k = NULL;
    int status, result;
    bool headers_done, done;
    char why[120];
    pthread_mutex_lock(&lock);
    status = c->status;
    result = c->result;
    headers_done = c->headers_done;
    done = c->done;
    if (!c->aborted && !c->ended) {
        k = c->first;
        c->first = c->last = NULL;
        c->waiting = 0;
    }
    memcpy(why, c->why, sizeof why);
    pthread_mutex_unlock(&lock);

    if (!c->aborted && !c->ended && headers_done && status && !c->headers_sent)
        send_headers(c, status);
    for (struct chunk *next; k; k = next) {
        next = k->next;
        if (!c->aborted && !c->ended)
            send_data(c, k->bytes, k->len);
        free(k);
    }
    if (done && !c->aborted && !c->ended) {
        if (result == 0 && c->headers_sent)
            end(c, FETCH_FINISHED, NULL);
        else
            end(c, FETCH_ERROR, why[0] ? why : "The connection failed");
    }
    if ((c->aborted || c->ended) && (done || !c->started)) {
        if (c->started)
            pthread_join(c->thread, NULL);
        unlink_fetch(c);
        fetch_remove_from_queues(c->parent);
        fetch_free(c->parent);   // (frees c: fs_http_free)
    }
}

static void fs_http_poll(lwc_string *scheme) {
    (void)scheme;
    if (polling)   // a callback can come back here
        return;
    polling = true;
    // a callback may start fetches (added at the front) or abort any (only marked): the next one is read first
    for (struct fs_fetch *c = active, *next; c; c = next) {
        next = c->next;
        turn(c);
    }
    polling = false;
}

static bool fs_http_initialise(lwc_string *scheme) {
    static int ready;
    (void)scheme;
    if (!ready)
        ready = fs_transport_init() ? -1 : 1;
    return ready > 0;
}
static void fs_http_finalise(lwc_string *scheme) {
    (void)scheme;
    for (struct fs_fetch *c = active; c; c = c->next)
        c->stop = true;
}
static bool fs_http_acceptable(const nsurl *url) {
    (void)url;
    return true;
}

nserror fs_http_register(void) {
    const struct fetcher_operation_table ops = {
        .initialise = fs_http_initialise, .acceptable = fs_http_acceptable, .setup = fs_http_setup,
        .start = fs_http_start, .abort = fs_http_abort, .free = fs_http_free, .poll = fs_http_poll,
        .finalise = fs_http_finalise,
    };
    nserror r = fetcher_add(lwc_string_ref(corestring_lwc_http), &ops);
    return r != NSERROR_OK ? r : fetcher_add(lwc_string_ref(corestring_lwc_https), &ops);
}
