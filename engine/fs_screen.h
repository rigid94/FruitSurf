// fs_screen.h - the bridge between the browser engine (NetSurf's framebuffer front end, on its own thread) and the
// phone app (app.c, on the SDK's main loop). The engine draws into one 32-bit picture; the app reads it, and posts the
// pointer, buttons and commands the other way. Implemented in surface/fs_phone.c, which is built into libnsfb as its
// "ram" surface.
#pragma once
#include <stdint.h>

struct fs_screen_info {
    const uint8_t *pixels;   // B, G, R, x per pixel, rows `stride` bytes apart; stays valid while the engine runs
    int width, height, stride;
};
int fs_screen_get(struct fs_screen_info *info);   // 1 once the engine has made its screen
unsigned fs_screen_generation(void);              // goes up each time the engine finished drawing something

// app -> engine (any thread)
void fs_screen_pointer(int x, int y);             // the pointer is here now
void fs_screen_button(int down);                  // its button went down (1) or up (0)
void fs_screen_wheel(int steps);                  // scroll: > 0 down, < 0 up
void fs_screen_quit(void);                        // leave the engine's main loop
enum { FS_CMD_OPEN = 1, FS_CMD_TYPE, FS_CMD_BACK, FS_CMD_FORWARD, FS_CMD_RELOAD, FS_CMD_STOP, FS_CMD_PAGE };
void fs_screen_command(int what, const char *text, int value);   // run on the engine's thread; text is copied

// engine side: who runs the commands (gui.c registers it; called from the surface's input wait, on the engine thread)
typedef void (*fs_command_fn)(int what, const char *text, int value);
void fs_screen_on_command(fs_command_fn fn);
// engine -> app: the page's address (NULL: unchanged), whether it is loading and whether a text field has the caret
// (-1: unchanged)
void fs_screen_status(const char *url, int loading, int caret);
void fs_screen_status_get(char *url, int cap, int *loading, int *caret);
// engine -> app: the page led to a video file (a link to one, or a press on a page's <video>): play it. cookies: the
// line its server should get, or "". take: 1 once for each video handed over.
void fs_screen_video(const char *url, const char *cookies);
int fs_screen_video_take(char *url, int url_cap, char *cookies, int cookies_cap);
