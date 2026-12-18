# FruitSurf

<img src="icon.png" width="96" alt="FruitSurf icon">

A small web browser for the in-game phone in GTA VI, with an ad block and MP4 video: a
[FruitBasket](https://github.com/hadobedo/FruitBasket) app for a jailbroken PS5. Pages are drawn by
[NetSurf](https://www.netsurf-browser.org/) 3.11 on the console itself and steered with the controller.

![FruitSurf showing a CNN Lite article on the phone in GTA VI](docs/browsing.jpg)

*A screenshot from the PS5.*

Not made by or affiliated with the NetSurf project.

## What works and what doesn't

- Pages made of text, pictures, links and forms work: Wikipedia, DuckDuckGo's HTML search, Hacker News, CNN Lite, NPR Text.
- Pages that need JavaScript don't. That includes YouTube, X and the new Reddit. Scripts are off.
- Heavily styled sites load, often with a rough layout.
- Video: MP4 files with H.264 picture and AAC sound, from a direct link or a page's `<video>` tag. WebM and HLS streams
  show a message instead.
- The ad block refuses requests to about 90,000 ad and tracker hosts
  ([StevenBlack/hosts](https://github.com/StevenBlack/hosts)).

**Don't sign in to anything important.** HTTPS connections are encrypted, but the app can't check that the server is
who it says it is.

## Controls

| Button | On a page | While a video plays |
| --- | --- | --- |
| D-pad | moves the pointer, faster while held | Left / Right: 10 seconds back or on. Up / Down: volume |
| Cross | click | play or pause |
| Triangle | the keyboard: an address, a search, or text for the field you clicked | |
| L1 / R1 | page up / down | |
| Square | back | back to the page |
| Circle | leaves the app | back to the page |

A video on a page shows as a card with a play button. Click it to play.

## State

Version 0.3, the build on the releases page, runs on a PS5 with GTA VI 1.002.001: browsing over HTTPS and MP4 video
both work there. The video's sound output opens on the console; whether it is heard in the game is not confirmed yet.

## Installing

Send `install-fruitsurf.elf` from the [latest release](https://github.com/rigid94/FruitSurf/releases/latest) to the
console's ELF loader (port 9021) with FruitBasket 0.3.0 or newer running and the game closed. It takes one of
FruitBasket's app slots. See Licenses below before passing the file on.

## Building

Needs Docker and FruitBasket's source (v0.3.3) next to this folder as `..\FruitBasket`, or `FRUITBASKET` set to it.

```
.\build.ps1 setup      once: FFmpeg's libraries and the browser engine for the PS5 (fetches their sources)
.\build.ps1            build\fruitsurf.elf
.\build.ps1 release    build\install-fruitsurf.elf   (the installer: send this one)
.\build.ps1 setup-pc   once, for the tests: the same for the PC
.\build.ps1 test       the PC tests
```

The tests run the whole app on the PC against a local web server: pages, redirects, cookies, the ad block, the pointer,
and videos with seeking, with the index at the end of the file, without sound, and from a server that ignores ranges.

## What is in here

| | |
| --- | --- |
| `app.c`, `layout.py` | the phone's page, the pointer, the keyboard, the video controls |
| `app/fs_bc7.c` | turns the picture into the phone's texture format |
| `surface/fs_phone.c` | the 384 x 640 surface NetSurf draws on |
| `engine/fs_http.c`, `engine/ps5/`, `engine/pc/` | NetSurf's HTTP fetcher here, over the console's libSceHttp or curl |
| `engine/fs_adblock.c` | the host list |
| `video/` | the download window and the player around FFmpeg |
| `tools/patch-netsurf.py` | every change made to NetSurf and its libraries |
| `tools/engine.sh`, `tools/ps5-deps.sh`, `tools/ffmpeg-libs.sh` | fetch and build the libraries |

## Licenses

FruitSurf's own code is under the GNU GPL, version 2 or (at your option) any later version (see LICENSE).
This repository holds no third-party code. The build fetches it:

| | |
| --- | --- |
| NetSurf 3.11 | GPL-2.0 only; its libraries and artwork MIT |
| FruitBasket SDK, ps5-payload-sdk | GPL-3.0 |
| FFmpeg 7.1.1 (MP4 reader, H.264, AAC) | LGPL-2.1 or later |
| FreeType, libpng, zlib, libjpeg-turbo, expat | their own permissive licenses |
| DejaVu fonts, StevenBlack/hosts | their own free licenses |

A compiled FruitSurf contains both NetSurf (GPL version 2 only) and GPL-3.0 code (the two SDKs). Those licenses are not
compatible with each other for a combined program. The installer on the releases page is offered with that known and
unresolved; if you hold copyright in any of that code and object, open an issue and it comes down. Building it yourself
for your own console is always fine.
