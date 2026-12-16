// The app against the real engine (PC build) and the desktop phone: start, wait for the start page, check that the
// phone got pictures, move the pointer onto a link, click it, and save what the phone shows at each step
// (build/test-N.bin: 384 x 640 of BC7 in slot order; tests/frames.py turns them into PNGs).
#include "phone_desktop.h"
#include "app_gen.h"
#include "../app/fs_app.h"
#include "../engine/fs_screen.h"
#include "../engine/fs_adblock.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static double clock_s;
static void run(int ms, uint16_t held, uint16_t pressed) {   // real time passes too: the engine is a real thread
    for (int t = 0; t < ms; t += 100) {
        usleep(100 * 1000);
        clock_s += .1;
        fs_app_pad(held, pressed, clock_s);   // the console gives a sample every tick, pressed or not
        pressed = 0;
        desktop_advance(100);
    }
}
static void save(int n) {
    static uint8_t frame[384 * 640];
    char name[64];
    assert(fs_app_frame(frame));
    snprintf(name, sizeof name, "build/test-%d.bin", n);
    FILE *f = fopen(name, "wb");
    assert(f && fwrite(frame, 1, sizeof frame, f) == sizeof frame);
    fclose(f);
}
static int wait_loaded(int ms) {
    int loading = 1;
    for (int t = 0; t < ms; t += 100) {
        run(100, 0, 0);
        fs_screen_status_get(NULL, 0, &loading, NULL);
        if (!loading && t > 500)
            return 1;
    }
    return 0;
}

static void play_until(double clock, int ms) {
    double at = 0;
    for (int t = 0; t < ms; t += 20) {   // (shorter ticks: the console's are 4 ms)
        usleep(20 * 1000);
        clock_s += .02;
        desktop_advance(20);
        if (fs_app_video(&at) == 2 && at >= clock)
            return;
    }
    printf("video: stuck at %.2f, %s\n", at, desktop_screen()->texts[TXT_VIDEO_STATE]);
    assert(0);
}
static void save_video(int n) {
    char name[64];
    snprintf(name, sizeof name, "build/video-%d.bin", n);
    FILE *f = fopen(name, "wb");
    assert(f && desktop_screen()->pictures[PIC_CANVAS].data);
    fwrite(desktop_screen()->pictures[PIC_CANVAS].data, 1, 65536, f);
    fclose(f);
}

int main(void) {
    char url[512];
    setvbuf(stdout, NULL, _IONBF, 0);
    desktop_caps(0xffffffffu);
    desktop_start();
    desktop_phone(1, 1, 1);
    desktop_event(PHONE_EV_PAGE(0));
    assert(wait_loaded(15000));
    run(500, 0, 0);
    const struct desktop_screen *s = desktop_screen();
    assert(s->pictures[PIC_CANVAS].data && s->pictures[PIC_CANVAS].size == 65536);
    assert(s->pictures[PIC_HD0 + 10].data && s->pictures[PIC_HD0 + 10].size == 16384);
    save(1);   // the start page
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    printf("start page: %s\n", url);
    assert(strstr(url, "welcome"));

    // the pointer: hold Down for a second, it moves and speeds up
    int x0, y0, x1, y1;
    fs_app_pointer(&x0, &y0);
    run(1000, PHONE_PAD_DOWN, 0);
    fs_app_pointer(&x1, &y1);
    assert(x1 == x0 && y1 > y0 + 100);
    save(2);

    // a page of our own with a link and an ad: open it, click the link, come back with Square
    FILE *f = fopen("build/t1.html", "w");
    fprintf(f, "<html><body style='margin:0'><a href='t2.html' style='display:block;height:200px;background:#2a6;font-size:40px'>"
               "GO</a><img src='https://ad.doubleclick.net/x.gif'><p>first page</p></body></html>");
    fclose(f);
    f = fopen("build/t2.html", "w");
    fprintf(f, "<html><body><h1>second page</h1><form><input type=text name=q></form></body></html>");
    fclose(f);
    char cwd[400], addr[512];
    assert(getcwd(cwd, sizeof cwd));
    snprintf(addr, sizeof addr, "file://%s/build/t1.html", cwd);
    unsigned refused = fs_adblock_count();
    fs_screen_command(FS_CMD_OPEN, addr, 0);
    assert(wait_loaded(8000));
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    assert(strstr(url, "t1.html"));
    printf("ad requests refused on the test page: %u\n", fs_adblock_count() - refused);
    assert(fs_adblock_count() == refused + 1);
    save(3);
    run(1200, PHONE_PAD_UP, 0);     // up onto the link (the page's top 200 rows, under the toolbar)
    fs_app_pointer(&x1, &y1);
    assert(y1 > 40 && y1 < 220);
    run(200, 0, PHONE_PAD_CROSS);
    run(200, 0, 0);
    assert(wait_loaded(8000));
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    printf("after the click: %s\n", url);
    assert(strstr(url, "t2.html"));
    save(4);
    run(200, 0, PHONE_PAD_SQUARE);
    assert(wait_loaded(8000));
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    assert(strstr(url, "t1.html"));

    // Triangle opens the keyboard; an address typed there is opened
    run(200, 0, PHONE_PAD_TRIANGLE);
    const struct desktop_keyboard *k = desktop_keyboard();
    assert(k && !strcmp(k->title, "Address or search"));
    snprintf(addr, sizeof addr, "file://%s/build/t2.html", cwd);
    assert(!desktop_keyboard_finish(PHONE_TEXT_OK, addr));
    assert(wait_loaded(8000));
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    assert(strstr(url, "t2.html"));

    // the network (tests/server.py): cookies across a redirect, gzip, the agent, a form post
    static const char *const steps[][2] = {
        {"http://127.0.0.1:8765/start", "/gz"}, {"http://127.0.0.1:8765/report", "/img-ok"},
        {"http://127.0.0.1:8765/agent", "/agent-ok"}, {"http://127.0.0.1:8765/form", "/form"},
    };
    for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) {
        fs_screen_command(FS_CMD_OPEN, steps[i][0], 0);
        assert(wait_loaded(8000));
        run(300, 0, 0);
        fs_screen_status_get(url, sizeof url, NULL, NULL);
        printf("%s -> %s\n", steps[i][0], url);
        assert(strlen(url) >= strlen(steps[i][1]) && !strcmp(url + strlen(url) - strlen(steps[i][1]), steps[i][1]));
    }
    save(5);
    fs_app_pointer(&x1, &y1);
    assert(y1 > 40 && y1 < 220);
    run(200, 0, PHONE_PAD_CROSS);   // the form's button fills the top of the page
    run(200, 0, 0);
    assert(wait_loaded(8000));
    run(300, 0, 0);
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    printf("form post -> %s\n", url);
    assert(strstr(url, "/post-ok"));

    // video: a page's <video> is a play card; a press on it plays the MP4 source over the page
    double t0, t1;
    fs_screen_command(FS_CMD_OPEN, "http://127.0.0.1:8765/video", 0);
    assert(wait_loaded(8000));
    run(300, 0, 0);
    save(6);
    run(200, 0, PHONE_PAD_CROSS);
    play_until(2.0, 12000);
    assert(desktop_screen()->ints[INT_VIDEO] == 1);
    save_video(1);
    run(100, 0, PHONE_PAD_CROSS);   // pause: the clock stands
    fs_app_video(&t0);
    run(600, 0, 0);
    fs_app_video(&t1);
    assert(t1 == t0);
    run(100, 0, PHONE_PAD_CROSS);
    run(100, 0, PHONE_PAD_RIGHT);   // 10 s on
    fs_app_video(&t1);
    printf("video: paused at %.2f, after Right %.2f\n", t0, t1);
    assert(t1 >= t0 + 9.5);
    play_until(t0 + 11, 12000);
    save_video(2);
    run(100, 0, PHONE_PAD_SQUARE);   // back to the page
    assert(!fs_app_video(&t0) && desktop_screen()->ints[INT_VIDEO] == 0);
    run(300, 0, 0);
    save(7);
    // straight links: an index at the end, no sound, a server without ranges, then one that can't play
    static const char *const files[] = {"tail", "silent", "norange"};
    for (int i = 0; i < 3; i++) {
        snprintf(addr, sizeof addr, "http://127.0.0.1:8765/v/%s.mp4", files[i]);
        fs_screen_command(FS_CMD_OPEN, addr, 0);
        play_until(1.5, 12000);
        printf("video: %s.mp4 plays\n", files[i]);
        save_video(3 + i);
        run(100, 0, PHONE_PAD_CIRCLE);
        assert(!fs_app_video(&t0));
    }
    fs_screen_command(FS_CMD_OPEN, "http://127.0.0.1:8765/v/x.webm", 0);
    run(2500, 0, 0);
    printf("webm: %s\n", desktop_screen()->texts[TXT_VIDEO_STATE]);
    assert(strstr(desktop_screen()->texts[TXT_VIDEO_STATE], "WebM"));
    run(100, 0, PHONE_PAD_SQUARE);
    run(300, 0, 0);
    fs_screen_status_get(url, sizeof url, NULL, NULL);
    printf("page after the videos: %s\n", url);
    assert(strstr(url, "/video"));

    // hidden: the textures go back to the layout's, and nothing is painted
    desktop_phone(1, 0, 0);
    run(300, 0, 0);
    assert(!desktop_screen()->pictures[PIC_CANVAS].data);
    desktop_stop();
    puts("app: ok");
    return 0;
}
