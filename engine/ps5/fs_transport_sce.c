// fs_transport_sce.c - the console's transport (see fs_transport.h): libSceHttp + libSceSsl, as FruitBasket's store
// app and FruitTube use them.
//
// HTTPS here is encrypted but the server is NOT authenticated. A payload has no access to the system's root
// certificates, so every server fails verification with "unknown CA" (verify error 0x20; measured in the store app).
// The SSL callback accepts that one error and no other: a wrong name or an expired certificate still fail.
// The browser's start page tells the player.
#include "fs_transport.h"
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int sceNetInit(void);
int sceNetPoolCreate(const char *, int, int);
int sceSslInit(size_t);
int sceHttpInit(int, int, size_t);
int sceHttpCreateTemplate(int, const char *, int, int);
int sceHttpCreateConnectionWithURL(int, const char *, bool);
int sceHttpCreateRequestWithURL(int, int, const char *, uint64_t);
int sceHttpSendRequest(int, const void *, size_t);
int sceHttpGetStatusCode(int, int *);
int sceHttpReadData(int, void *, size_t);
int sceHttpDeleteRequest(int);
int sceHttpDeleteConnection(int);
int sceHttpsGetSslError(int, int *, uint32_t *);
int sceHttpsSetSslCallback(int, int (*)(int, unsigned int, void *const *, int, void *), void *);
int sceHttpSetResponseHeaderMaxSize(int, size_t);
int sceHttpAddRequestHeader(int, const char *, const char *, uint32_t);
int sceHttpSetAutoRedirect(int, int);
int sceHttpSetCookieEnabled(int, int);
int sceHttpSetAuthEnabled(int, int);
int sceHttpGetAllResponseHeaders(int, char **, size_t *);

#define VERIFY_UNKNOWN_CA 0x20
#define METHOD_GET 0
#define METHOD_POST 1
#define HEADER_REPLACE 0

static int g_tmpl = -1;
static pthread_mutex_t setup_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned refused_verify;   // the last certificate error that was refused (for the message)

static int ssl_cb(int ssl, unsigned int err, void *const *certs, int n, void *arg) {
    (void)ssl; (void)certs; (void)n; (void)arg;
    if (err & ~VERIFY_UNKNOWN_CA)
        refused_verify = err;
    return err & ~VERIFY_UNKNOWN_CA ? -1 : 0;
}


// The template (the settings every request starts from) is made at the first request, with that request's agent.
static int setup(const char *agent, char *why, size_t cap) {
    pthread_mutex_lock(&setup_lock);
    if (g_tmpl < 0) {
        // a page asks for several things at once: more room than the one-request-at-a-time apps give these
        int r = sceNetInit();
        int pool = sceNetPoolCreate("fruitsurf", 256 * 1024, 0);
        int ssl = pool < 0 ? -1 : sceSslInit(2 * 1024 * 1024);
        int http = ssl < 0 ? -1 : sceHttpInit(pool, ssl, 1024 * 1024);
        g_tmpl = http < 0 ? -1 : sceHttpCreateTemplate(http, agent, 2 /* HTTP/1.1 */, 1 /* keep the connection */);
        if (g_tmpl >= 0) {
            sceHttpsSetSslCallback(g_tmpl, ssl_cb, NULL);
            sceHttpSetResponseHeaderMaxSize(g_tmpl, 32 * 1024);   // the default, 5000 bytes, fails real sites
            sceHttpSetAutoRedirect(g_tmpl, 0);     // the browser follows redirects itself,
            sceHttpSetCookieEnabled(g_tmpl, 0);    // keeps the cookies itself
            sceHttpSetAuthEnabled(g_tmpl, 0);      // and shows a 401 page as it is
        } else
            snprintf(why, cap, "network setup failed: net %x pool %x ssl %x http %x template %x", r, pool, ssl, http, g_tmpl);
    }
    pthread_mutex_unlock(&setup_lock);
    return g_tmpl < 0 ? -1 : 0;
}
int fs_transport_init(void) { return 0; }

// The answer's headers come as one block: the status line, then "Name: value" lines.
static int give_headers(struct fs_transfer *t, int req) {
    char *h = NULL;
    size_t n = 0;
    if (sceHttpGetAllResponseHeaders(req, &h, &n) || !h)
        return 0;
    for (size_t i = 0; i < n; ) {
        size_t e = i;
        while (e < n && h[e] != '\n')
            e++;
        size_t l = e - i;
        while (l && (h[i + l - 1] == '\r' || h[i + l - 1] == ' '))
            l--;
        if (l && strncmp(h + i, "HTTP/", 5) && memchr(h + i, ':', l) && t->header(t->ctx, h + i, l))
            return -1;
        i = e + 1;
    }
    return 0;
}

int fs_transport_run(struct fs_transfer *t) {
    static _Thread_local uint8_t buf[32 * 1024];
    if (setup(t->agent, t->why, sizeof t->why))
        return -1;
    int c = sceHttpCreateConnectionWithURL(g_tmpl, t->url, true);
    if (c < 0) {
        snprintf(t->why, sizeof t->why, "couldn't make the connection (%x)", c);
        return -1;
    }
    int req = sceHttpCreateRequestWithURL(c, t->post ? METHOD_POST : METHOD_GET, t->url, t->post ? t->body_len : 0);
    if (req < 0) {
        snprintf(t->why, sizeof t->why, "couldn't make the request (%x)", req);
        sceHttpDeleteConnection(c);
        return -1;
    }
    int r = -1, e = 0, status = 0;
    for (int i = 0; !e && t->headers && t->headers[i]; i++) {
        char name[64];
        const char *colon = strchr(t->headers[i], ':');
        if (!colon || (size_t)(colon - t->headers[i]) >= sizeof name)
            continue;
        memcpy(name, t->headers[i], (size_t)(colon - t->headers[i]));
        name[colon - t->headers[i]] = 0;
        for (colon++; *colon == ' '; colon++)
            ;
        e = sceHttpAddRequestHeader(req, name, colon, HEADER_REPLACE);
    }
    if (e)
        snprintf(t->why, sizeof t->why, "couldn't set a request header (%x)", e);
    else if (t->stopped(t->ctx))
        ;
    else if ((e = sceHttpSendRequest(req, t->post ? t->body : NULL, t->post ? t->body_len : 0))) {
        int en = 0;
        uint32_t detail = 0;
        sceHttpsGetSslError(req, &en, &detail);
        if (en || detail)
            snprintf(t->why, sizeof t->why, "secure connection failed (%x, ssl %x, certificate check %x)", e, en,
                     detail ? detail : refused_verify);
        else
            snprintf(t->why, sizeof t->why, "couldn't reach the server (%x)", e);
    } else if ((e = sceHttpGetStatusCode(req, &status)))
        snprintf(t->why, sizeof t->why, "no answer from the server (%x)", e);
    else if (!t->status(t->ctx, status) && !give_headers(t, req)) {
        r = 0;
        for (int k; !t->stopped(t->ctx) && (k = sceHttpReadData(req, buf, sizeof buf)) != 0; ) {
            if (k < 0) {
                snprintf(t->why, sizeof t->why, "the connection broke (%x)", k);
                r = -1;
                break;
            }
            if (t->data(t->ctx, buf, (size_t)k)) {
                r = -1;
                break;
            }
        }
        if (!r && t->stopped(t->ctx))
            r = -1;
    }
    sceHttpDeleteRequest(req);
    sceHttpDeleteConnection(c);
    return r;
}
