// FruitSurf ad block: a set of ad and tracker host names. A request to a listed host, or to any name under one, is
// refused before it leaves the console. The list is plain text, one host a line ("#" comments, and hosts-file lines
// such as "0.0.0.0 ads.example.com" are read too).
#pragma once
#include <stddef.h>

int fs_adblock_add(const char *text, size_t len);   // add a list from memory; how many hosts it added, -1: no memory
int fs_adblock_load(const char *path);              // add a list from a file; hosts added, -1: can't read
void fs_adblock_enable(int on);                     // 1 (the default) blocks, 0 lets everything through
int fs_adblock_enabled(void);
int fs_adblock_blocked(const char *host);           // 1: this host is on the list (and blocking is on)
unsigned fs_adblock_hosts(void);                    // hosts in the set
unsigned fs_adblock_count(void);                    // requests refused so far
void fs_adblock_refused(void);                      // count one (the fetch layer calls it)
void fs_adblock_clear(void);
