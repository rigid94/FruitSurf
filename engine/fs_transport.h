// fs_transport.h - one HTTP request, start to finish, on the calling thread. The browser's fetcher (fs_http.c) is
// written against this; the console's side is engine/ps5/fs_transport_sce.c (libSceHttp), the PC's, for testing,
// engine/pc/fs_transport_curl.c. A transport follows no redirects, keeps no cookies and decodes nothing: the fetcher
// does those, the same way on both.
#ifndef FS_TRANSPORT_H
#define FS_TRANSPORT_H
#include <stddef.h>

struct fs_transfer {
    const char *url;
    const char *agent;
    int post;                     // 0: GET, 1: POST of body
    const char *const *headers;   // "Name: value" lines, ends with NULL
    const void *body;
    size_t body_len;
    void *ctx;
    // The answers, in this order: status once (again if the server sends a 1xx first), header once per line (no
    // line ending), data as it arrives. Any of them returning nonzero ends the transfer; so does stopped() when
    // it is asked, which is as often as the transport can.
    int (*status)(void *ctx, int code);
    int (*header)(void *ctx, const char *line, size_t len);
    int (*data)(void *ctx, const void *bytes, size_t len);
    int (*stopped)(void *ctx);
    char why[120];                // filled when it fails
};

int fs_transport_init(void);                   // 0 or -1; once, before any transfer
int fs_transport_run(struct fs_transfer *t);   // 0: the whole answer was delivered; -1: failed or stopped
#endif
