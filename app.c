// FruitSurf - a small web browser for the GTA VI phone (a FruitBasket app).
// The pages are drawn by NetSurf 3.11's framebuffer front end, which runs on its own thread and paints a 384 x 640
// picture (engine/fs_screen.h). This file is the phone side: it cuts that picture into the screen's twelve textures,
// moves a pointer with the D-pad and opens the PS5 keyboard for addresses and text fields.
//   D-pad      move the pointer (hold: faster)        Cross     click
//   L1 / R1    page up / down                         Square    back
//   Triangle   address or search; with the caret in a text field: type into it
//   Circle     leave (the phone's own)
// A video the page leads to plays over the page (video/): picture slot 0, stretched over a 16:9 box. Then:
//   Cross      play / pause                           Left / Right   10 s back / on
//   Up / Down  volume                                 Circle, Square back to the page
#include "app_gen.h"
#include "phone.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app/fs_app.h"
#include "app/fs_bc7.h"
#include "app/fs_url.h"
#include "engine/fs_adblock.h"
#include "engine/fs_screen.h"
#include "video/source.h"

#define W 384
#define H 640
#define TILES 12
// the screen's textures in picture slot order (phonekit.portrait.hd_tiles): one 256 square, eleven 128 squares
static const struct {
    int x, y, side;
} tiles[TILES] = {{0, 0, 256},   {256, 0, 128},   {256, 128, 128}, {0, 256, 128},   {128, 256, 128}, {256, 256, 128},
                  {0, 384, 128}, {128, 384, 128}, {256, 384, 128}, {0, 512, 128},   {128, 512, 128}, {256, 512, 128}};
static int slot_of(int i) { return i ? PIC_HD0 + i - 1 : PIC_CANVAS; }

int nsfb_main(int argc, char **argv);   // NetSurf's framebuffer main(), renamed in the engine build
void fs_res_unpack(const char *dir);    // res.c: the engine's files (fonts, style sheets, messages) into <dir>/res

static pthread_t engine;
static int engine_started, engine_ended;
static int px = W / 2, py = H / 3;   // the pointer
static double pad_t, held_since, wheel_t, painted_t, move_x, move_y;   // (the app ticks every 4 ms while it is shown)
static int moving, button_down, visible, editing, typing;
static unsigned seen_generation;
static int force = 1;
static uint8_t shot[W * H * 4];           // the picture with the pointer drawn on it
static uint64_t sent[TILES];              // what each texture shows (a hash of its pixels), 0: nothing yet
static uint8_t packed[TILES][256 * 256];
static int packed_any;

static void *engine_thread(void *arg) {
    static char *argv[] = {"fruitsurf", "-f", "ram", "-w", "384", "-h", "640", "-b", "32", NULL};
    (void)arg;
    int r = nsfb_main(9, argv);
    phone_log("engine: ended (%d)", r);
    engine_ended = 1;
    return NULL;
}

void app_init(void) {
    char res[512], path[600];
    const char *given = getenv("FS_RES");   // tests: the engine's files are already somewhere
    if (given)
        snprintf(res, sizeof res, "%s", given);
    else {
        snprintf(res, sizeof res, "%s/res", phone_dir());
        fs_res_unpack(phone_dir());
        setenv("HOME", phone_dir(), 1);   // NetSurf keeps its cookies and settings under ~/.netsurf
    }
    setenv("NETSURFRES", res, 1);
    // ad block: the list that came with the app, then the player's own lines (hosts.txt in the app's folder)
    snprintf(path, sizeof path, "%s/hosts.txt", res);
    int listed = fs_adblock_load(path);
    snprintf(path, sizeof path, "%s/hosts.txt", phone_dir());
    int own = fs_adblock_load(path);
    fs_adblock_enable(phone_pref_int("adblock", 1));
    phone_log("ad block: %d hosts listed, %d of the player's, %s", listed, own < 0 ? 0 : own,
              fs_adblock_enabled() ? "on" : "off");

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8u << 20);   // page layout recurses deeply
    engine_started = !pthread_create(&engine, &attr, engine_thread, NULL);
    pthread_attr_destroy(&attr);
    if (!engine_started)
        phone_log("engine: the thread did not start");
}

static void video_close(void);
void app_stop(void) {
    video_close();
    if (engine_started && !engine_ended) {
        fs_screen_quit();
        for (int i = 0; i < 30 && !engine_ended; i++) {
            struct timespec ts = {0, 100 * 1000 * 1000};
            nanosleep(&ts, NULL);
        }
    }
}

// ---- the pointer
static const char *const arrow[] = {"X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ",
                                    "X....X      ", "X.....X     ", "X......X    ", "X.......X   ", "X........X  ",
                                    "X.........X ", "X......XXXXX", "X...X..X    ", "X..X X..X   ", "X.X  X..X   ",
                                    "XX    X..X  ", "X     X..X  ", "       XX   "};
static void draw_pointer(void) {
    for (int r = 0; r < (int)(sizeof arrow / sizeof *arrow); r++)
        for (int c = 0; arrow[r][c]; c++) {
            int x = px + c, y = py + r;
            if (arrow[r][c] == ' ' || x < 0 || y < 0 || x >= W || y >= H)
                continue;
            uint8_t v = arrow[r][c] == 'X' ? 0 : 255, *p = shot + ((size_t)y * W + (size_t)x) * 4;
            p[0] = p[1] = p[2] = v;
        }
}

void fs_app_pointer(int *x, int *y) {
    *x = px;
    *y = py;
}

// ---- a page's video
#define RATE 48000
#define LEAD 960   // sound kept ahead of the clock, in frames (20 ms)
static struct fs_video *video;
static int video_playing, video_shown, audio_h, volume = -1;   // video_shown: slot 0 holds the video's picture
static double pace_t, said_t;
static long pace_frames;
static uint8_t frame[BC7_BYTES];

static void video_close(void) {
    if (!video)
        return;
    fs_video_close(video);
    video = NULL;
    memset(sent, 0, sizeof sent);   // slot 0 gets the page's pixels back, then the page shows
    force = 1;
    painted_t = 0;
    phone_int(INT_VIDEO, 0);
    phone_int(INT_CIRCLE_APP, 0);
}

static void video_open(const char *url, const char *cookies) {
    static uint8_t black[256 * 256 * 4];
    video_close();
    if (button_down)
        fs_screen_button(0);
    button_down = 0;
    if (volume < 0)
        volume = phone_pref_int("volume", 100);
    if (audio_h <= 0)
        audio_h = phone_audio_open(PHONE_AUDIO_TV | PHONE_AUDIO_APP_SHOWN);
    fs_bc7_pack(black, 256 * 4, 256, frame);
    video = fs_video_open(url, cookies);
    phone_log("video: %s (sound %s)", video ? "opening" : "no memory", audio_h > 0 ? "open" : "not open");
    if (!video)
        return;
    video_playing = 1;
    video_shown = 0;
    pace_t = said_t = 0;
    phone_int(INT_VIDEO, 1);
    phone_int(INT_CIRCLE_APP, 1);   // Circle closes the video, not the app
}

static void video_pad(uint16_t pressed) {
    player *p = fs_video_player(video);
    if (pressed & (PHONE_PAD_CIRCLE | PHONE_PAD_SQUARE)) {
        video_close();
        return;
    }
    if (pressed & (PHONE_PAD_UP | PHONE_PAD_DOWN)) {
        volume += pressed & PHONE_PAD_UP ? 10 : -10;
        volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
        phone_pref_set_int("volume", volume);
    }
    if (!p)
        return;
    if (pressed & PHONE_PAD_CROSS) {
        if (player_state(p) == PLAYER_ENDED) {
            player_seek(p, 0);
            video_playing = 1;
        } else
            video_playing = !video_playing;
        pace_t = 0;
    }
    if (pressed & (PHONE_PAD_LEFT | PHONE_PAD_RIGHT)) {
        player_seek(p, player_clock(p) + (pressed & PHONE_PAD_RIGHT ? 10 : -10));
        pace_t = 0;
    }
}

static void clock_text(char *out, size_t n, double t) {
    int s = (int)t;
    if (s >= 3600)
        snprintf(out, n, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else
        snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

// Sound at the rate it plays, which is the clock, and the picture that goes with it.
static void video_tick(double now) {
    static int16_t pcm[512 * 2];
    char why[200], state[240], a[24], b[24];
    player *p = fs_video_player(video);
    int st = p ? player_state(p) : PLAYER_LOADING, fresh = 0;
    if (p && st == PLAYER_PLAYING && video_playing) {
        if (!pace_t) {
            pace_t = now;
            pace_frames = 0;
        }
        long due = (long)((now - pace_t) * RATE) + LEAD - pace_frames;
        if (due > RATE / 5) {   // a hitch: count from here instead of racing to catch up
            pace_t = now;
            pace_frames = 0;
            due = LEAD;
        }
        while (due >= 192) {
            int got = player_audio(p, pcm, due > 512 ? 512 : (int)due);
            if (!got) {   // loading: the clock waits
                pace_t = 0;
                break;
            }
            for (int i = 0, g = volume * volume * 256 / 10000; g < 256 && i < got * 2; i++)
                pcm[i] = (int16_t)(pcm[i] * g >> 8);
            if (audio_h > 0)
                phone_audio_write(audio_h, pcm, (unsigned)got);
            pace_frames += got;
            due -= got;
        }
    } else
        pace_t = 0;
    if (p)
        fresh = player_frame(p, frame);
    if (fresh || !video_shown) {
        phone_picture(PIC_CANVAS, frame, BC7_BYTES);
        video_shown = 1;
    }
    if (now - said_t < 0.2 && now >= said_t)
        return;
    said_t = now;
    fs_video_error(video, why, sizeof why);
    if (why[0])
        snprintf(state, sizeof state, "%s", why);
    else if (st == PLAYER_ENDED)
        snprintf(state, sizeof state, "Ended. Cross plays it again.");
    else if (!p || player_buffering(p))
        snprintf(state, sizeof state, "Loading...");
    else
        snprintf(state, sizeof state, "%s", video_playing ? "Playing" : "Paused");
    phone_text(TXT_VIDEO_STATE, state);
    clock_text(a, sizeof a, p ? player_clock(p) : 0);
    clock_text(b, sizeof b, p ? player_duration(p) : 0);
    snprintf(state, sizeof state, "%s / %s    Volume %d%%", a, b, volume);
    phone_text(TXT_VIDEO_TIME, p ? state : " ");
}

// One pad sample. Presses become clicks and commands; a held direction moves the pointer, faster the longer it's held.
void fs_app_pad(uint16_t held, uint16_t pressed, double now) {
    double dt = now - pad_t;
    pad_t = now;
    if (dt < 0 || dt > 0.1)
        dt = 0.1;
    if (video) {
        video_pad(pressed);
        return;
    }
    int dx = !!(held & PHONE_PAD_RIGHT) - !!(held & PHONE_PAD_LEFT), dy = !!(held & PHONE_PAD_DOWN) - !!(held & PHONE_PAD_UP);
    if (dx || dy) {
        if (!moving) {
            moving = 1;
            held_since = now;
            move_x = move_y = 0;
            dt = 0.05;   // a tap moves a little
        }
        double speed = 60 + (now - held_since) * 600;   // pixels a second
        if (speed > 440)
            speed = 440;
        move_x += dx * speed * dt;
        move_y += dy * speed * dt;
        int sx = (int)move_x, sy = (int)move_y;
        move_x -= sx;
        move_y -= sy;
        int nx = px + sx, ny = py + sy;
        // past the top or bottom edge the page scrolls instead
        if ((ny < 0 || ny > H - 1) && now - wheel_t >= 0.1) {
            wheel_t = now;
            fs_screen_wheel(ny < 0 ? -1 : 1);
        }
        int ox = px, oy = py;
        px = nx < 0 ? 0 : nx > W - 1 ? W - 1 : nx;
        py = ny < 0 ? 0 : ny > H - 1 ? H - 1 : ny;
        if (px != ox || py != oy) {
            fs_screen_pointer(px, py);
            force = 1;
        }
    } else
        moving = 0;
    int cross = !!(held & PHONE_PAD_CROSS) || !!(pressed & PHONE_PAD_CROSS);
    if (cross && !button_down) {
        fs_screen_pointer(px, py);
        fs_screen_button(1);
        button_down = 1;
    }
    if (button_down && !(held & PHONE_PAD_CROSS)) {
        fs_screen_button(0);
        button_down = 0;
    }
    if (pressed & PHONE_PAD_L1)
        fs_screen_command(FS_CMD_PAGE, NULL, -1);
    if (pressed & PHONE_PAD_R1)
        fs_screen_command(FS_CMD_PAGE, NULL, 1);
    if (pressed & PHONE_PAD_SQUARE)
        fs_screen_command(FS_CMD_BACK, NULL, 0);
    if ((pressed & PHONE_PAD_TRIANGLE) && !editing) {
        int caret = 0;
        fs_screen_status_get(NULL, 0, NULL, &caret);
        typing = caret;
        editing = phone_text_input(typing ? "Type" : "Address or search", "", PHONE_TEXT_MAX) == 0;
    }
}

int fs_app_video(double *clock) {
    player *p = video ? fs_video_player(video) : NULL;
    *clock = p ? player_clock(p) : 0;
    return !video ? 0 : !p || player_buffering(p) ? 1 : 2;
}

void app_event(int ev) {
    if (ev == PHONE_EV_TEXT && editing) {
        char text[PHONE_TEXT_MAX * 3 + 1], url[1100];
        editing = 0;
        if (phone_text_input_result(text, sizeof text) != PHONE_TEXT_OK)
            return;
        if (typing)
            fs_screen_command(FS_CMD_TYPE, text, 0);
        else if (!fs_url_from_input(text, url, sizeof url))
            fs_screen_command(FS_CMD_OPEN, url, 0);
    }
}

static uint64_t hash_tile(int i) {
    uint64_t h = 1469598103934665603ull;
    for (int y = 0; y < tiles[i].side; y++) {
        const uint32_t *row = (const uint32_t *)(const void *)(shot + ((size_t)(tiles[i].y + y) * W + (size_t)tiles[i].x) * 4);
        for (int x = 0; x < tiles[i].side; x++)
            h = (h ^ (row[x] & 0xffffff)) * 1099511628211ull;
    }
    return h ? h : 1;
}

// The engine's picture, with the pointer, onto the phone: only the textures whose pixels changed are sent.
static void paint(void) {
    struct fs_screen_info s;
    if (!fs_screen_get(&s) || s.width != W || s.height != H)
        return;
    for (int y = 0; y < H; y++)
        memcpy(shot + (size_t)y * W * 4, s.pixels + (size_t)y * (size_t)s.stride, W * 4);
    draw_pointer();
    for (int i = 0; i < TILES; i++) {
        uint64_t h = hash_tile(i);
        if (h == sent[i])
            continue;
        fs_bc7_pack(shot + ((size_t)tiles[i].y * W + (size_t)tiles[i].x) * 4, W * 4, tiles[i].side, packed[i]);
        if (!phone_picture(slot_of(i), packed[i], (uint32_t)(tiles[i].side * tiles[i].side)))
            sent[i] = h;
        packed_any = 1;
    }
}

int fs_app_frame(uint8_t *out) {
    size_t at = 0;
    for (int i = 0; i < TILES; i++) {
        memcpy(out + at, packed[i], (size_t)(tiles[i].side * tiles[i].side));
        at += (size_t)(tiles[i].side * tiles[i].side);
    }
    return packed_any;
}

void app_tick(double now) {
    if (!phone_live_picture_visible()) {
        if (visible) {
            if (button_down)
                fs_screen_button(0);
            button_down = 0;
            for (int i = 0; i < TILES; i++)
                phone_picture(slot_of(i), NULL, (uint32_t)(tiles[i].side * tiles[i].side));
        }
        visible = 0;
        pace_t = 0;   // (a video waits where it is)
        return;
    }
    if (!visible) {
        visible = 1;
        force = 1;
        memset(sent, 0, sizeof sent);
        moving = 0;
        video_shown = 0;
    }
    if (!editing) {
        uint16_t held = 0, pressed = 0;
        if (phone_pad_state(&held, &pressed))
            fs_app_pad(held, pressed, now);
    }
    static char url[2048], cookies[2048];
    if (fs_screen_video_take(url, sizeof url, cookies, sizeof cookies))
        video_open(url, cookies);
    if (video) {
        video_tick(now);
        return;
    }
    unsigned g = fs_screen_generation();
    if ((force || g != seen_generation) && (now - painted_t >= 0.05 || now < painted_t)) {
        painted_t = now;
        seen_generation = g;
        force = 0;
        paint();
    }
}
