#include "iconv.h"
#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { E_UTF8 = 1, E_ASCII, E_LATIN1, E_CP1252 };
struct fs_iconv {
    int from, to, translit;
};

// Windows-1252's 0x80..0x9F (0 = unassigned)
static const uint16_t cp1252[32] = {0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

static int encoding(const char *name, int *translit) {
    char n[32];
    size_t i = 0;
    for (; name[i] && name[i] != '/' && i < sizeof n - 1; i++)
        n[i] = (char)toupper((unsigned char)name[i]);
    n[i] = 0;
    if (translit && strstr(name, "//TRANSLIT"))
        *translit = 1;
    if (!strcmp(n, "UTF-8") || !strcmp(n, "UTF8"))
        return E_UTF8;
    if (!strcmp(n, "US-ASCII") || !strcmp(n, "ASCII") || !strcmp(n, "ANSI_X3.4-1968") || !strcmp(n, "646"))
        return E_ASCII;
    if (!strcmp(n, "ISO-8859-1") || !strcmp(n, "ISO8859-1") || !strcmp(n, "LATIN1") || !strcmp(n, "ISO_8859-1"))
        return E_LATIN1;
    if (!strcmp(n, "WINDOWS-1252") || !strcmp(n, "CP1252"))
        return E_CP1252;
    return 0;
}

iconv_t iconv_open(const char *to, const char *from) {
    int translit = 0, t = encoding(to, &translit), f = encoding(from, NULL);
    if (!t || !f) {
        errno = EINVAL;
        return (iconv_t)-1;
    }
    struct fs_iconv *cd = malloc(sizeof *cd);
    if (!cd)
        return (iconv_t)-1;
    cd->from = f;
    cd->to = t;
    cd->translit = translit;
    return cd;
}

int iconv_close(iconv_t cd) {
    free(cd);
    return 0;
}

// One character from in: bytes used, 0 = incomplete (EINVAL), -1 = invalid (EILSEQ)
static int get(int enc, const unsigned char *s, size_t n, uint32_t *c) {
    if (enc != E_UTF8) {
        *c = s[0];
        if (enc == E_ASCII && s[0] > 0x7F)
            return -1;
        if (enc == E_CP1252 && s[0] >= 0x80 && s[0] < 0xA0) {
            if (!cp1252[s[0] - 0x80])
                return -1;
            *c = cp1252[s[0] - 0x80];
        }
        return 1;
    }
    if (s[0] < 0x80) {
        *c = s[0];
        return 1;
    }
    int len = s[0] >= 0xF0 ? 4 : s[0] >= 0xE0 ? 3 : s[0] >= 0xC2 ? 2 : 0;
    if (!len || s[0] > 0xF4)
        return -1;
    if (n < (size_t)len) {
        for (size_t i = 1; i < n; i++)
            if ((s[i] & 0xC0) != 0x80)
                return -1;
        return 0;
    }
    uint32_t v = s[0] & (0xFF >> (len + 1));
    for (int i = 1; i < len; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return -1;
        v = v << 6 | (s[i] & 0x3F);
    }
    static const uint32_t least[5] = {0, 0, 0x80, 0x800, 0x10000};
    if (v < least[len] || v > 0x10FFFF || (v >= 0xD800 && v < 0xE000))
        return -1;
    *c = v;
    return len;
}

// One character to out: bytes written, 0 = no room (E2BIG), -1 = can't be written in this encoding (EILSEQ)
static int put(int enc, uint32_t c, unsigned char *o, size_t n) {
    if (enc == E_UTF8) {
        int len = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (n < (size_t)len)
            return 0;
        if (len == 1)
            o[0] = (unsigned char)c;
        else {
            for (int i = len - 1; i > 0; i--, c >>= 6)
                o[i] = (unsigned char)(0x80 | (c & 0x3F));
            o[0] = (unsigned char)((0xF00 >> len) | c);
        }
        return len;
    }
    if (!n)
        return 0;
    if (c < 0x80 || (enc != E_ASCII && c >= 0xA0 && c <= 0xFF)) {
        o[0] = (unsigned char)c;
        return 1;
    }
    if (enc == E_CP1252)
        for (int i = 0; i < 32; i++)
            if (cp1252[i] == c) {
                o[0] = (unsigned char)(0x80 + i);
                return 1;
            }
    return -1;
}

size_t iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft) {
    if (!in || !*in)
        return 0;   // nothing to reset: no state is kept
    size_t changed = 0;
    while (*inleft) {
        uint32_t c;
        int used = get(cd->from, (const unsigned char *)*in, *inleft, &c);
        if (used <= 0) {
            errno = used ? EILSEQ : EINVAL;
            return (size_t)-1;
        }
        int wrote = put(cd->to, c, (unsigned char *)*out, *outleft);
        if (wrote < 0 && cd->translit) {
            wrote = put(cd->to, '?', (unsigned char *)*out, *outleft);
            changed++;
        }
        if (wrote <= 0) {
            errno = wrote ? EILSEQ : E2BIG;
            return (size_t)-1;
        }
        *in += used;
        *inleft -= (size_t)used;
        *out += wrote;
        *outleft -= (size_t)wrote;
    }
    return changed;
}
