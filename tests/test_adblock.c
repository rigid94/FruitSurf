#include "../engine/fs_adblock.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const char *list = "# comment\n"
                       "doubleclick.net\r\n"
                       "0.0.0.0 ads.example.com\n"
                       "127.0.0.1 localhost\n"
                       "  Tracker.Example.ORG.  \n"
                       "com\n"
                       "doubleclick.net\n"
                       "! another comment\n"
                       "last.example.net";
    assert(fs_adblock_add(list, strlen(list)) == 4);
    assert(fs_adblock_hosts() == 4);
    assert(fs_adblock_blocked("doubleclick.net"));
    assert(fs_adblock_blocked("ad.doubleclick.net"));
    assert(fs_adblock_blocked("A.B.DoubleClick.NET."));
    assert(!fs_adblock_blocked("notdoubleclick.net"));
    assert(fs_adblock_blocked("ads.example.com"));
    assert(!fs_adblock_blocked("example.com"));
    assert(!fs_adblock_blocked("www.example.com"));
    assert(fs_adblock_blocked("tracker.example.org"));
    assert(fs_adblock_blocked("last.example.net"));
    assert(!fs_adblock_blocked("localhost"));
    assert(!fs_adblock_blocked("com"));
    assert(!fs_adblock_blocked(""));
    assert(!fs_adblock_blocked(NULL));
    fs_adblock_enable(0);
    assert(!fs_adblock_blocked("doubleclick.net"));
    fs_adblock_enable(1);
    // growth: many names, all found, none lost
    char name[64];
    static char big[400000];
    size_t at = 0;
    for (int i = 0; i < 20000; i++)
        at += (size_t)sprintf(big + at, "h%d.ads%d.test\n", i, i % 97);
    assert(fs_adblock_add(big, at) == 20000);
    for (int i = 0; i < 20000; i += 37) {
        sprintf(name, "x.h%d.ads%d.test", i, i % 97);
        assert(fs_adblock_blocked(name));
    }
    assert(!fs_adblock_blocked("h20000.ads1.test"));
    assert(fs_adblock_blocked("doubleclick.net"));
    fs_adblock_clear();
    assert(!fs_adblock_blocked("doubleclick.net") && fs_adblock_hosts() == 0);
    puts("adblock: ok");
    return 0;
}
