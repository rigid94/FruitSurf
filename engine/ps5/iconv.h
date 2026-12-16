// A small iconv for the PS5 build (its C library has none). NetSurf's core uses iconv only to convert short strings
// between UTF-8 and a page's or the system's encoding; pages themselves are decoded by libparserutils' own converters.
// Encodings: UTF-8, US-ASCII, ISO-8859-1 and Windows-1252 (its 0x80-0x9F block included). Others: iconv_open fails
// with EINVAL, which NetSurf reports as an unknown encoding.
#pragma once
#include <stddef.h>
typedef struct fs_iconv *iconv_t;
iconv_t iconv_open(const char *to, const char *from);
size_t iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft);
int iconv_close(iconv_t cd);
