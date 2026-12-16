// fs_url.h - what the player typed into "Address or search" -> the address to open.
#pragma once
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define FS_SEARCH "https://html.duckduckgo.com/html/?q="

// 0: out holds the address. -1: nothing typed, or it doesn't fit.
static inline int fs_url_from_input(const char *in, char *out, size_t cap) {
    while (*in && isspace((unsigned char)*in))
        in++;
    size_t n = strlen(in);
    while (n && isspace((unsigned char)in[n - 1]))
        n--;
    if (!n)
        return -1;
    int space = 0, dot = 0;
    for (size_t i = 0; i < n; i++) {
        space |= isspace((unsigned char)in[i]) != 0;
        dot |= in[i] == '.';
    }
    if (!space && (memchr(in, ':', n) && (strstr(in, "://") || !strncmp(in, "about:", 6))))
        return snprintf(out, cap, "%.*s", (int)n, in) < (int)cap ? 0 : -1;
    if (!space && (dot || !strncmp(in, "localhost", 9)))
        return snprintf(out, cap, "https://%.*s", (int)n, in) < (int)cap ? 0 : -1;
    // a search: the words, percent-encoded
    size_t at = (size_t)snprintf(out, cap, "%s", FS_SEARCH);
    if (at >= cap)
        return -1;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)in[i];
        if (at + 4 > cap)
            return -1;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            out[at++] = (char)c;
        else if (c == ' ')
            out[at++] = '+';
        else
            at += (size_t)snprintf(out + at, cap - at, "%%%02X", c);
    }
    out[at] = 0;
    return 0;
}
