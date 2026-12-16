// fs_transport_curl.c - the PC's transport (see fs_transport.h): libcurl, one easy handle per transfer.
#include "fs_transport.h"
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int fs_transport_init(void) { return curl_global_init(CURL_GLOBAL_ALL) == CURLE_OK ? 0 : -1; }

static size_t on_header(char *p, size_t size, size_t n, void *arg) {
    struct fs_transfer *t = arg;
    size_t len = size * n, l = len;
    while (l && (p[l - 1] == '\r' || p[l - 1] == '\n'))
        l--;
    if (l >= 12 && !strncmp(p, "HTTP/", 5)) {
        const char *sp = memchr(p, ' ', l);
        return sp && !t->status(t->ctx, atoi(sp + 1)) ? len : 0;
    }
    if (l && memchr(p, ':', l) && t->header(t->ctx, p, l))
        return 0;
    return len;
}
static size_t on_data(char *p, size_t size, size_t n, void *arg) {
    struct fs_transfer *t = arg;
    return t->data(t->ctx, p, size * n) ? 0 : size * n;
}
static int on_progress(void *arg, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    struct fs_transfer *t = arg;
    (void)a; (void)b; (void)c; (void)d;
    return t->stopped(t->ctx);
}

int fs_transport_run(struct fs_transfer *t) {
    CURL *c = curl_easy_init();
    struct curl_slist *list = NULL;
    char err[CURL_ERROR_SIZE] = "";
    if (!c) {
        snprintf(t->why, sizeof t->why, "no memory");
        return -1;
    }
    for (int i = 0; t->headers && t->headers[i]; i++)
        list = curl_slist_append(list, t->headers[i]);
    list = curl_slist_append(list, "Expect:");   // no "100-continue" pause before a POST
    curl_easy_setopt(c, CURLOPT_URL, t->url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, t->agent);
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, list);
    curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, err);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, t);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, t);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, t);
    if (t->post) {
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, t->body ? (const char *)t->body : "");
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)t->body_len);
    }
    CURLcode r = curl_easy_perform(c);
    if (r != CURLE_OK)
        snprintf(t->why, sizeof t->why, "%s", err[0] ? err : curl_easy_strerror(r));
    curl_slist_free_all(list);
    curl_easy_cleanup(c);
    return r == CURLE_OK ? 0 : -1;
}
