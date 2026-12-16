#include "fs_adblock.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Open addressing over offsets into one text arena. Names are stored lower case.
static char *arena;
static size_t arena_len, arena_cap;
static uint32_t *slots;   // offset + 1 into arena, 0 = empty
static unsigned slot_n, host_n, refused;
static int enabled = 1;

static uint32_t hash(const char *s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

static int find(const char *s, size_t n, unsigned *at) {
    if (!slot_n)
        return 0;
    unsigned i = hash(s, n) & (slot_n - 1);
    for (;; i = (i + 1) & (slot_n - 1)) {
        if (!slots[i]) {
            if (at)
                *at = i;
            return 0;
        }
        const char *have = arena + slots[i] - 1;
        if (!strncmp(have, s, n) && !have[n])
            return 1;
    }
}

static int grow(void) {
    unsigned n = slot_n ? slot_n * 2 : 4096;
    uint32_t *fresh = calloc(n, sizeof *fresh);
    if (!fresh)
        return -1;
    for (unsigned i = 0; i < slot_n; i++)
        if (slots[i]) {
            const char *s = arena + slots[i] - 1;
            unsigned j = hash(s, strlen(s)) & (n - 1);
            while (fresh[j])
                j = (j + 1) & (n - 1);
            fresh[j] = slots[i];
        }
    free(slots);
    slots = fresh;
    slot_n = n;
    return 0;
}

static int insert(const char *s, size_t n) {
    unsigned at;
    if ((host_n + 1) * 2 > slot_n && grow())
        return -1;
    if (find(s, n, &at))
        return 0;
    if (arena_len + n + 1 > arena_cap) {
        size_t cap = arena_cap ? arena_cap * 2 : 65536;
        while (cap < arena_len + n + 1)
            cap *= 2;
        char *bigger = realloc(arena, cap);
        if (!bigger)
            return -1;
        arena = bigger;
        arena_cap = cap;
    }
    memcpy(arena + arena_len, s, n);
    arena[arena_len + n] = 0;
    slots[at] = (uint32_t)arena_len + 1;
    arena_len += n + 1;
    host_n++;
    return 1;
}

static int hostchar(int c) { return isalnum(c) || c == '-' || c == '.' || c == '_'; }

int fs_adblock_add(const char *text, size_t len) {
    int added = 0;
    const char *p = text, *end = text + len;
    while (p < end) {
        const char *eol = memchr(p, '\n', (size_t)(end - p));
        if (!eol)
            eol = end;
        const char *s = p, *e = eol;
        p = eol + 1;
        while (s < e && isspace((unsigned char)*s))
            s++;
        if (s == e || *s == '#' || *s == '!')
            continue;
        // hosts-file form: an address, then the name
        if (!strncmp(s, "0.0.0.0", 7) || !strncmp(s, "127.0.0.1", 9)) {
            while (s < e && !isspace((unsigned char)*s))
                s++;
            while (s < e && isspace((unsigned char)*s))
                s++;
        }
        const char *t = s;
        while (t < e && hostchar((unsigned char)*t))
            t++;
        size_t n = (size_t)(t - s);
        while (n && s[n - 1] == '.')
            n--;
        // a bare top-level name or "localhost" would block far too much
        if (n < 4 || n > 253 || !memchr(s, '.', n) || (n == 9 && !strncmp(s, "localhost", 9)))
            continue;
        char name[256];
        for (size_t i = 0; i < n; i++)
            name[i] = (char)tolower((unsigned char)s[i]);
        int r = insert(name, n);
        if (r < 0)
            return -1;
        added += r;
    }
    return added;
}

int fs_adblock_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    int added = -1;
    if (!fseek(f, 0, SEEK_END)) {
        long size = ftell(f);
        char *buf = size > 0 && size < (32 << 20) ? malloc((size_t)size) : NULL;
        rewind(f);
        if (buf && fread(buf, 1, (size_t)size, f) == (size_t)size)
            added = fs_adblock_add(buf, (size_t)size);
        else if (size == 0)
            added = 0;
        free(buf);
    }
    fclose(f);
    return added;
}

void fs_adblock_enable(int on) { enabled = !!on; }
int fs_adblock_enabled(void) { return enabled; }
unsigned fs_adblock_hosts(void) { return host_n; }
unsigned fs_adblock_count(void) { return refused; }
void fs_adblock_refused(void) { refused++; }

int fs_adblock_blocked(const char *host) {
    if (!enabled || !host || !host_n)
        return 0;
    char name[256];
    size_t n = strlen(host);
    while (n && host[n - 1] == '.')
        n--;
    if (!n || n > 253)
        return 0;
    for (size_t i = 0; i < n; i++)
        name[i] = (char)tolower((unsigned char)host[i]);
    name[n] = 0;
    // the name itself, then each parent that still has a dot in it
    for (const char *s = name; s && strchr(s, '.'); s = strchr(s, '.') ? strchr(s, '.') + 1 : NULL)
        if (find(s, strlen(s), NULL))
            return 1;
    return 0;
}

void fs_adblock_clear(void) {
    free(arena);
    free(slots);
    arena = NULL;
    slots = NULL;
    arena_len = arena_cap = 0;
    slot_n = host_n = refused = 0;
}
