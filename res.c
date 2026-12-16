// res.c - the engine's files (fonts, style sheets, messages, the start page, the ad host list) travel inside the app
// (res.S: build/res.bin) and are written to <app folder>/res when this build's copy isn't there yet.
// res.bin: for each file a NUL-terminated name, a 4-byte little-endian size, the bytes; then an empty name.
#include "phone.h"
#include "app_gen.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef FS_EMBED_RES
extern const uint8_t fs_res_start[], fs_res_end[];
#define STAMP APP_VERSION " " __DATE__ " " __TIME__

static void make_dirs(char *path) {
    for (char *p = path + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            mkdir(path, 0777);
            *p = '/';
        }
}

void fs_res_unpack(const char *dir) {
    char path[700], have[96] = "";
    snprintf(path, sizeof path, "%s/res/stamp", dir);
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t n = fread(have, 1, sizeof have - 1, f);
        have[n] = 0;
        fclose(f);
    }
    if (!strcmp(have, STAMP))
        return;
    int files = 0, failed = 0;
    for (const uint8_t *p = fs_res_start; p < fs_res_end && *p;) {
        const char *name = (const char *)p;
        size_t nn = strnlen(name, (size_t)(fs_res_end - p));
        if (p + nn + 5 > fs_res_end)
            break;
        uint32_t size;
        memcpy(&size, p + nn + 1, 4);
        p += nn + 5;
        if (size > (size_t)(fs_res_end - p) || strstr(name, ".."))
            break;
        snprintf(path, sizeof path, "%s/res/%s", dir, name);
        make_dirs(path);
        f = fopen(path, "wb");
        if (!f || fwrite(p, 1, size, f) != size)
            failed++;
        if (f)
            fclose(f);
        files++;
        p += size;
    }
    phone_log("resources: %d files written, %d failed", files, failed);
    if (failed)
        return;
    snprintf(path, sizeof path, "%s/res/stamp", dir);
    f = fopen(path, "wb");
    if (f) {
        fputs(STAMP, f);
        fclose(f);
    }
}
#else
void fs_res_unpack(const char *dir) { (void)dir; }
#endif
