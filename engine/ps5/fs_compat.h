// Forced into every NetSurf source file of the PS5 build (-include): declarations FreeBSD's headers hide once a
// file asks for strict POSIX, which NetSurf does.
#pragma once
#ifndef __ASSEMBLER__
#include <strings.h>
struct in_addr;
int inet_aton(const char *cp, struct in_addr *addr);
char *strcasestr(const char *haystack, const char *needle);
#endif
