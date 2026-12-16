#include "../app/fs_url.h"
#include <assert.h>

static const char *u(const char *in) {
    static char out[256];
    return fs_url_from_input(in, out, sizeof out) ? NULL : out;
}

int main(void) {
    assert(!strcmp(u("https://example.com/a?b=1"), "https://example.com/a?b=1"));
    assert(!strcmp(u("  example.com "), "https://example.com"));
    assert(!strcmp(u("en.wikipedia.org/wiki/PlayStation_5"), "https://en.wikipedia.org/wiki/PlayStation_5"));
    assert(!strcmp(u("about:config"), "about:config"));
    assert(!strcmp(u("localhost:8080"), "https://localhost:8080"));
    assert(!strcmp(u("gta vi map"), FS_SEARCH "gta+vi+map"));
    assert(!strcmp(u("ps5"), FS_SEARCH "ps5"));
    assert(!strcmp(u("what is 2+2?"), FS_SEARCH "what+is+2%2B2%3F"));
    assert(!strcmp(u("caf\xC3\xA9"), FS_SEARCH "caf%C3%A9"));
    assert(!strcmp(u("why http://x"), FS_SEARCH "why+http%3A%2F%2Fx"));
    assert(u("") == NULL && u("   ") == NULL);
    char small[16];
    assert(fs_url_from_input("a long search that can't fit", small, sizeof small) == -1);
    puts("url: ok");
    return 0;
}
