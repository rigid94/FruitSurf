#!/usr/bin/env python3
"""Applies FruitSurf's changes to a NetSurf 3.11 tree. Arguments: the netsurf-all-3.11 folder, then pc or ps5
(which network transport the tree gets; pc when left out). Safe to run twice."""
import pathlib, shutil, sys

root = pathlib.Path(sys.argv[1])
here = pathlib.Path(__file__).resolve().parent.parent
ns = root / 'netsurf'
target = sys.argv[2] if len(sys.argv) > 2 else 'pc'


def edit(path, old, new, mark):
    text = path.read_text()
    if mark in text:
        return
    if old not in text:
        sys.exit('patch-netsurf: %s no longer has the expected text for %r' % (path, mark))
    path.write_text(text.replace(old, new, 1))


# 1. ad block: the host set is built in, and a request that is not the page itself is refused when its host is listed
for name in ('fs_adblock.c', 'fs_adblock.h'):
    shutil.copyfile(here / 'engine' / name, ns / 'content' / name)
edit(ns / 'content' / 'Makefile', 'S_CONTENT :=\t\t\t\\\n', 'S_CONTENT := fs_adblock.c \\\n', 'fs_adblock.c')
fetch = ns / 'content' / 'fetch.c'
edit(fetch, '#include "content/fetch.h"', '#include "content/fetch.h"\n#include "content/fs_adblock.h"', 'fs_adblock.h')
edit(fetch,
     '\tfetch = calloc(1, sizeof (*fetch));\n\tif (fetch == NULL) {\n\t\treturn NSERROR_NOMEM;\n\t}\n\n\t/* The URL we\'re fetching must have a scheme */',
     '\t/* FruitSurf: pictures, scripts and frames from listed ad hosts never leave the console.\n'
     '\t * The page the player asked for (verifiable) always loads. */\n'
     '\tif (!verifiable && nsurl_has_component(url, NSURL_HOST)) {\n'
     '\t\tlwc_string *fs_host = nsurl_get_component(url, NSURL_HOST);\n'
     '\t\tbool fs_no = fs_adblock_blocked(lwc_string_data(fs_host));\n'
     '\t\tlwc_string_unref(fs_host);\n'
     '\t\tif (fs_no) {\n'
     '\t\t\tfs_adblock_refused();\n'
     '\t\t\treturn NSERROR_PERMISSION;\n'
     '\t\t}\n'
     '\t}\n\n'
     '\tfetch = calloc(1, sizeof (*fetch));\n\tif (fetch == NULL) {\n\t\treturn NSERROR_NOMEM;\n\t}\n\n\t/* The URL we\'re fetching must have a scheme */',
     'FruitSurf: pictures')

# 1b. builds without libcurl (the PS5 build has its own fetcher): the header was included unconditionally
edit(fetch, '#include "content/fetchers/curl.h"\n', '#ifdef WITH_CURL /* FruitSurf */\n#include "content/fetchers/curl.h"\n#endif\n',
     '#ifdef WITH_CURL /* FruitSurf */')

# 1c. the PS5's C library has strcasestr: don't build a second one
edit(ns / 'utils' / 'config.h', '      defined(__OpenBSD__)) &&\t\t\t\\\n     !defined(__serenity__))\n#define HAVE_STRCASESTR',
     '      defined(__OpenBSD__) || defined(__PROSPERO__)) && \\\n     !defined(__serenity__))\n#define HAVE_STRCASESTR', '__PROSPERO__')

# 1d. ... and no strptime: use NetSurf's own date reading, as the other small systems do
edit(ns / 'utils' / 'config.h', '     defined(__MINT__))\n#undef HAVE_STRPTIME', '     defined(__MINT__) || defined(__SCE__))\n#undef HAVE_STRPTIME', '__SCE__')

# 2. the client's name: what it is, plus "Mobile" so sites send their narrow pages
# (the build passes the format in from Makefile.defaults; the copy in useragent.c is only its fallback)
edit(ns / 'Makefile.defaults', 'NETSURF_UA_FORMAT_STRING := "Mozilla/5.0 (%s) NetSurf/%d.%d"',
     'NETSURF_UA_FORMAT_STRING := "Mozilla/5.0 (%s; Mobile) NetSurf/%d.%d FruitSurf/0.1"', 'FruitSurf/0.1')
edit(ns / 'utils' / 'useragent.c', '"Mozilla/5.0 (%s) NetSurf/%d.%d"',
     '"Mozilla/5.0 (%s; Mobile) NetSurf/%d.%d FruitSurf/0.1"', 'FruitSurf/0.1')

# 3. PC test front end: load the host list named by $FS_HOSTS and say how many requests were refused
gui = ns / 'frontends' / 'framebuffer' / 'gui.c'
edit(gui, '#include "framebuffer/gui.h"', '#include "framebuffer/gui.h"\n#include "content/fs_adblock.h"', 'fs_adblock.h')
edit(gui, '\tret = netsurf_init(NULL);',
     '\tif (getenv("FS_HOSTS") != NULL) {\n'
     '\t\tfprintf(stderr, "adblock: %d hosts\\n", fs_adblock_load(getenv("FS_HOSTS")));\n'
     '\t\tnsoption_set_bool(block_advertisements, true);\n'
     '\t}\n\n'
     '\tret = netsurf_init(NULL);', 'FS_HOSTS')
edit(gui, '\tnetsurf_exit();', '\tfprintf(stderr, "adblock: %u requests refused\\n", fs_adblock_count());\n\tnetsurf_exit();',
     'requests refused')
# 4. the phone: FruitSurf's surface in place of libnsfb's memory surface, and the app's commands in the front end
shutil.copyfile(here / 'surface' / 'fs_phone.c', root / 'libnsfb' / 'src' / 'surface' / 'ram.c')
shutil.copyfile(here / 'engine' / 'fs_screen.h', root / 'libnsfb' / 'src' / 'surface' / 'fs_screen.h')
shutil.copyfile(here / 'engine' / 'fs_screen.h', ns / 'frontends' / 'framebuffer' / 'fs_screen.h')
edit(gui, '#include "content/fs_adblock.h"', '#include "content/fs_adblock.h"\n#include "framebuffer/fs_screen.h"\n'
     '#include "desktop/browser_history.h"\nstatic void fs_engine_command(int what, const char *text, int value);', 'fs_engine_command(int what')
edit(gui, '\tfbtk_set_text(g->url, nsurl_access(url));\n', '\tfbtk_set_text(g->url, nsurl_access(url));\n\tfs_screen_status(nsurl_access(url), -1, -1);\n',
     'fs_screen_status(nsurl_access')
edit(gui, '\tg->throbber_index = 0;\n', '\tg->throbber_index = 0;\n\tfs_screen_status(NULL, 1, -1);\n', 'fs_screen_status(NULL, 1')
edit(gui, '\tgw->throbber_index = -1;\n', '\tgw->throbber_index = -1;\n\tfs_screen_status(NULL, 0, -1);\n', 'fs_screen_status(NULL, 0')
edit(gui, '\t} else {\n\t\tframebuffer_run();', '\t} else {\n\t\tfs_screen_on_command(fs_engine_command);\n\t\tframebuffer_run();', 'fs_screen_on_command')
edit(gui, '\t/* set new pos */\n\tfbtk_set_caret(g->browser, true, x, y, height,', '\tfs_screen_status(NULL, -1, 1);\n\t/* set new pos */\n\tfbtk_set_caret(g->browser, true, x, y, height,', 'fs_screen_status(NULL, -1, 1)')
edit(gui, '\t\tfbtk_set_caret(g->browser, false, 0, 0, 0, NULL);\n', '\t\tfbtk_set_caret(g->browser, false, 0, 0, 0, NULL);\n\t\tfs_screen_status(NULL, -1, 0);\n', 'fs_screen_status(NULL, -1, 0)')
text = gui.read_text()
if 'FruitSurf: commands' not in text:
    gui.write_text(text + r"""

/* FruitSurf: commands from the phone app (fs_screen_command), run here on the browser's own thread. */
static void fs_engine_command(int what, const char *text, int value)
{
	struct gui_window *gw = window_list;
	const unsigned char *s = (const unsigned char *)(text != NULL ? text : "");
	nsurl *url;

	if (gw == NULL) {
		return;
	}
	switch (what) {
	case FS_CMD_OPEN:
		if (text != NULL && nsurl_create(text, &url) == NSERROR_OK) {
			browser_window_navigate(gw->bw, url, NULL,
					BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
			nsurl_unref(url);
		}
		break;

	case FS_CMD_TYPE:
		/* the keyboard's text, one character at a time, into the field that has the caret */
		while (*s != 0) {
			uint32_t c = *s++;
			int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
			if (more != 0) {
				c &= 0x3f >> more;
			}
			while (more-- > 0 && (*s & 0xc0) == 0x80) {
				c = (c << 6) | (*s++ & 0x3f);
			}
			browser_window_key_press(gw->bw, c);
		}
		if (value != 0) {
			browser_window_key_press(gw->bw, NS_KEY_CR);
		}
		break;

	case FS_CMD_BACK:
		if (browser_window_history_back_available(gw->bw)) {
			browser_window_history_back(gw->bw, false);
		}
		break;

	case FS_CMD_FORWARD:
		if (browser_window_history_forward_available(gw->bw)) {
			browser_window_history_forward(gw->bw, false);
		}
		break;

	case FS_CMD_RELOAD:
		browser_window_reload(gw->bw, true);
		break;

	case FS_CMD_STOP:
		browser_window_stop(gw->bw);
		break;

	case FS_CMD_PAGE:
		widget_scroll_y(gw, value * (fbtk_get_height(gw->browser) * 3 / 4), false);
		break;
	}
}
""")
# 5. the network: FruitSurf's own http/https fetcher (engine/fs_http.c) over the target's transport, in curl's place
for name in ('fs_http.c', 'fs_http.h', 'fs_transport.h'):
    shutil.copyfile(here / 'engine' / name, ns / 'content' / 'fetchers' / name)
shutil.copyfile(here / 'engine' / target / ('fs_transport_sce.c' if target == 'ps5' else 'fs_transport_curl.c'),
                ns / 'content' / 'fetchers' / 'fs_transport.c')
edit(ns / 'content' / 'fetchers' / 'Makefile', 'S_FETCHERS_YES := data.c resource.c',
     'S_FETCHERS_YES := data.c resource.c fs_http.c fs_transport.c', 'fs_http.c')
edit(fetch, '#include "content/fs_adblock.h"', '#include "content/fs_adblock.h"\n#include "content/fetchers/fs_http.h"', 'fs_http.h')
edit(fetch, '\tret = fetch_curl_register();\n\tif (ret != NSERROR_OK) {\n\t\treturn ret;\n\t}\n#endif\n',
     '\tret = fetch_curl_register();\n\tif (ret != NSERROR_OK) {\n\t\treturn ret;\n\t}\n#else\n'
     '\tret = fs_http_register(); /* FruitSurf */\n\tif (ret != NSERROR_OK) {\n\t\treturn ret;\n\t}\n#endif\n', 'fs_http_register')
# 6. video: a <video> element becomes a play card that links to its file, and a page load that turns out to be a video
# goes to the app's player instead of a download
edit(ns / 'content' / 'fetchers' / 'resource.c', '\t"netsurf.png",\n', '\t"netsurf.png",\n\t"fs-video.png",\n', 'fs-video.png')
special = ns / 'content' / 'handlers' / 'html' / 'box_special.c'
edit(special, '/**\n * Embedded image [13.2].\n */\n', """/**
 * FruitSurf: look for source elements under a node, at any depth (the parser nests them: it doesn't know that source
 * has no end tag). found becomes the first one's address, or the first MP4 one's. True: an MP4 was found.
 */
static bool fs_find_source(dom_node *n, dom_string **found)
{
	dom_node *child = NULL, *next;
	dom_node_type nt;
	dom_html_element_type tag;
	dom_string *src, *type;
	bool mp4 = false;

	if (dom_node_get_first_child(n, &child) != DOM_NO_ERR) {
		return false;
	}
	while (child != NULL) {
		if (!mp4 && dom_node_get_node_type(child, &nt) == DOM_NO_ERR && nt == DOM_ELEMENT_NODE) {
			src = type = NULL;
			if (dom_html_element_get_tag_type(child, &tag) == DOM_NO_ERR && tag == DOM_HTML_ELEMENT_TYPE_SOURCE &&
			    dom_element_get_attribute(child, corestring_dom_src, &src) == DOM_NO_ERR && src != NULL) {
				mp4 = strstr(dom_string_data(src), ".mp4") != NULL;
				if (dom_element_get_attribute(child, corestring_dom_type, &type) == DOM_NO_ERR && type != NULL) {
					mp4 = strstr(dom_string_data(type), "mp4") != NULL;
					dom_string_unref(type);
				}
				if (*found == NULL || mp4) {
					if (*found != NULL) {
						dom_string_unref(*found);
					}
					*found = src;
				} else {
					dom_string_unref(src);
				}
			}
			if (!mp4) {
				mp4 = fs_find_source(child, found);
			}
		}
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR) {
			next = NULL;
		}
		dom_node_unref(child);
		child = next;
	}
	return mp4;
}

/**
 * FruitSurf: the address of a video element's file: its src, else its first MP4 source, else its first source.
 */
static dom_string *fs_video_src(dom_node *n)
{
	dom_string *src = NULL;

	if (dom_element_get_attribute(n, corestring_dom_src, &src) != DOM_NO_ERR || src == NULL) {
		src = NULL;
		fs_find_source(n, &src);
	}
	return src;
}

/**
 * FruitSurf: a video element is shown as a play card; a press on it opens the file, which the app plays.
 */
static bool
box_video(dom_node *n, html_content *content, struct box *box, bool *convert_children)
{
	dom_string *src;
	nsurl *url = NULL, *card;
	bool ok;

	if (box->style && ns_computed_display(box->style, box_is_root(n)) == CSS_DISPLAY_NONE) {
		return true;
	}
	src = fs_video_src(n);
	if (src == NULL) {
		return true; /* (filled in by a script, usually: what the page says instead is shown) */
	}
	ok = box_extract_link(content, src, content->base_url, &url);
	dom_string_unref(src);
	if (!ok) {
		return false;
	}
	if (url == NULL) {
		return true;
	}
	*convert_children = false;
	if (box->href != NULL) {
		nsurl_unref(box->href);
	}
	box->href = url;
	if (nsurl_create("resource:fs-video.png", &card) != NSERROR_OK) {
		return false;
	}
	box->flags |= IS_REPLACED;
	ok = html_fetch_object(content, card, box, image_types, false);
	nsurl_unref(card);
	return ok;
}


/**
 * Embedded image [13.2].
 */
""", 'fs_video_src')
edit(special, '\tcase DOM_HTML_ELEMENT_TYPE_INPUT:\n', '\tcase DOM_HTML_ELEMENT_TYPE_VIDEO:\n\t\tres = box_video(node, content, box, convert_children);\n\t\tbreak;\n\n\tcase DOM_HTML_ELEMENT_TYPE_INPUT:\n', 'res = box_video(')
win = ns / 'desktop' / 'browser_window.c'
edit(win, '#include "desktop/download.h"\n', '#include "desktop/download.h"\n#include "content/urldb.h"\n#include "framebuffer/fs_screen.h"\n', 'fs_screen.h')
edit(win, '/**\n * Transfer the loading_content to a new download window.\n */\n', """/**
 * FruitSurf: hand a video file to the app's player. False: it isn't one.
 */
static bool fs_take_video(llcache_handle *stream)
{
	static const char *const ends[] = { ".mp4", ".m4v", ".mov", ".webm", ".m3u8" };
	const char *type = llcache_handle_get_header(stream, "Content-Type");
	nsurl *url = llcache_handle_get_url(stream);
	const char *scheme = nsurl_access(url);
	bool video = false;
	char *path = NULL, *cookies;
	size_t plen = 0;
	unsigned int i;

	if (strncmp(scheme, "http:", 5) != 0 && strncmp(scheme, "https:", 6) != 0) {
		return false;
	}
	if (type != NULL && (strncasecmp(type, "video/", 6) == 0 ||
			strcasestr(type, "mpegurl") != NULL)) {
		video = true;
	} else if ((type == NULL || strcasestr(type, "octet-stream") != NULL) &&
			nsurl_get(url, NSURL_PATH, &path, &plen) == NSERROR_OK) {
		for (i = 0; i < sizeof(ends) / sizeof(ends[0]); i++) {
			size_t n = strlen(ends[i]);
			if (plen > n && strcasecmp(path + plen - n, ends[i]) == 0) {
				video = true;
			}
		}
		free(path);
	}
	if (video) {
		cookies = urldb_get_cookie(url, true);
		fs_screen_video(nsurl_access(url), cookies);
		free(cookies);
	}
	return video;
}

/**
 * Transfer the loading_content to a new download window.
 */
""", 'fs_take_video')
edit(win, '\tassert(root != NULL);\n\n\terror = download_context_create(stream, root->window);\n\tif (error != NSERROR_OK) {\n\t\tllcache_handle_abort',
     '\tassert(root != NULL);\n\n\terror = fs_take_video(stream) ? NSERROR_PERMISSION : /* (its own request: this one ends) */\n\t\tdownload_context_create(stream, root->window);\n\tif (error != NSERROR_OK) {\n\t\tllcache_handle_abort', 'fs_take_video(stream) ?')
# (when the page stays and only a video was handed over, the status line must not go on saying "Loading")
edit(win, '\tbrowser_window_stop_throbber(bw);\n}\n\n\n/**\n * scroll to a fragment if present',
     '\tbrowser_window_stop_throbber(bw);\n\tbrowser_window_set_status(bw, ""); /* FruitSurf */\n}\n\n\n/**\n * scroll to a fragment if present', 'set_status(bw, "")')
# 7. the HTML parser doesn't know <source> and <track> have no end tag: it would put the rest of the page inside them
body = root / 'libhubbub' / 'src' / 'treebuilder' / 'in_body.c'
edit(body, '\t\t\ttype == PARAM || type == SPACER || type == WBR) {\n\t\terr = reconstruct',
     '\t\t\ttype == PARAM || type == SPACER || type == WBR ||\n\t\t\tfs_void_tag(&token->data.tag)) {\n\t\terr = reconstruct', 'fs_void_tag(&token')
edit(body, '#include "utils/utils.h"\n', """#include "utils/utils.h"

/* FruitSurf: HTML5's other elements without an end tag, which the element table lacks */
static bool fs_void_tag(const hubbub_tag *tag)
{
	return (tag->name.len == 6 && strncasecmp((const char *) tag->name.ptr, "source", 6) == 0) ||
		(tag->name.len == 5 && strncasecmp((const char *) tag->name.ptr, "track", 5) == 0);
}
""", 'static bool fs_void_tag')
edit(body, '#include <string.h>\n', '#include <string.h>\n#include <strings.h>\n', '<strings.h>')
print('patch-netsurf: done (%s)' % target)
