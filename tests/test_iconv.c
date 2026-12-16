#include "../engine/ps5/iconv.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static size_t conv(const char *to, const char *from, const char *s, size_t n, char *o, size_t on, size_t *written) {
    iconv_t cd = iconv_open(to, from);
    assert(cd != (iconv_t)-1);
    char *in = (char *)s, *out = o;
    size_t il = n, ol = on, r = iconv(cd, &in, &il, &out, &ol);
    *written = on - ol;
    iconv_close(cd);
    return r;
}

int main(void) {
    char o[64];
    size_t w;
    assert(iconv_open("UTF-8", "KLINGON") == (iconv_t)-1 && errno == EINVAL);
    assert(conv("UTF-8", "ISO-8859-1", "caf\xE9", 4, o, sizeof o, &w) == 0 && w == 5 && !memcmp(o, "caf\xC3\xA9", 5));
    assert(conv("ISO-8859-1", "UTF-8", "caf\xC3\xA9", 5, o, sizeof o, &w) == 0 && w == 4 && !memcmp(o, "caf\xE9", 4));
    assert(conv("UTF-8", "WINDOWS-1252", "\x80\x96", 2, o, sizeof o, &w) == 0 && w == 6 && !memcmp(o, "\xE2\x82\xAC\xE2\x80\x93", 6));
    assert(conv("windows-1252", "utf-8", "\xE2\x82\xAC", 3, o, sizeof o, &w) == 0 && w == 1 && (unsigned char)o[0] == 0x80);
    assert(conv("UTF-8", "UTF-8", "\xF0\x9F\x8D\x8A", 4, o, sizeof o, &w) == 0 && w == 4);
    errno = 0;
    assert(conv("US-ASCII", "UTF-8", "a\xC3\xA9", 3, o, sizeof o, &w) == (size_t)-1 && errno == EILSEQ && w == 1);
    assert(conv("US-ASCII//TRANSLIT", "UTF-8", "a\xC3\xA9", 3, o, sizeof o, &w) == 1 && w == 2 && o[1] == '?');
    errno = 0;
    assert(conv("UTF-8", "UTF-8", "\xC3", 1, o, sizeof o, &w) == (size_t)-1 && errno == EINVAL);
    errno = 0;
    assert(conv("UTF-8", "UTF-8", "\xC0\x80", 2, o, sizeof o, &w) == (size_t)-1 && errno == EILSEQ);
    errno = 0;
    assert(conv("UTF-8", "ISO-8859-1", "\xE9\xE9", 2, o, 3, &w) == (size_t)-1 && errno == E2BIG && w == 2);
    puts("iconv: ok");
    return 0;
}
