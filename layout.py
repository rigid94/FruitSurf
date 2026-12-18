#!/usr/bin/env python3
"""FruitSurf: a small web browser. One page, the whole phone screen: twelve textures app.c repaints from the picture
the browser engine draws (phonekit.portrait's 384 x 640 layout). Page 0 is the live page (Makefile: PHONE_LIVE_PAGE=0)."""
import os, sys
# FruitBasket's layout tools: from the clone the Makefile names (FRUITBASKET), by default next to this folder
sys.path.insert(0, os.path.join(os.environ.get('FRUITBASKET') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'FruitBasket'), 'sdk', 'layout'))
from phonekit import App, look
from phonekit.portrait import portrait_hd
from phonekit.ui import LP, bind_alpha, bind_text, image, label, merge, panel, rect

# The home icon (our own drawing, tools/make_icon.py); glyph: until it loads.
ICON = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'icon.png')
app = App(name='FruitSurf', slug='fruitsurf', glyph='APP_ICON_AI_ASSISTANT_SMALL', icon=ICON, version='0.3.1', author='rigid94',
          description='A small web browser with ad block and MP4 video', header=False, **look.app_args())
app.circle_int()   # INT_CIRCLE_APP: 1 while a video is up, when Circle closes the video instead of the app
VIDEO, STATE, TIME = app.int('video', max=1), app.text('video_state'), app.text('video_time')
W, H = 864, 1536
BOX = W * 9 // 16


@app.screen
def browser():
    """The page (twelve textures), and over it, while INT_VIDEO is 1, a black sheet with the video: slot 0's 256 square
    stretched over a 16:9 box. Shown by alpha: an image in a panel that starts hidden stays blank when it is shown."""
    import pathlib
    from PIL import Image
    blank = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'build') / 'blank.png'
    blank.parent.mkdir(exist_ok=True, parents=True)
    if not blank.exists():
        Image.new('RGB', (256, 256), '#14101c').save(blank)
    page = portrait_hd(app, blank)
    up = lambda: bind_alpha(VIDEO, {1: 100}, default=0)
    top = (H - BOX) // 2 - 120
    line = lambda name, y, size, color, raw=' ', path=None, h=60: label(
        name, raw, 'WIDGET_SUBHEADER_TEXT', LP(W - 80, h, ha='HALIGN_LEFT', m=(40, y, 0, 0)), color=color, size=size,
        binding=merge(bind_text(path), up()) if path else up(), halign='CENTER', wrap=True)
    sheet = rect('RECT_Video', 'COLOR_BLACK', lp=LP(W, H, ha='HALIGN_LEFT'), binding=up())
    picture = image('IMG_Video', app.picture(str(blank.resolve()), 256, slot='canvas'),
                    LP(W, BOX, ha='HALIGN_LEFT', m=(0, top, 0, 0)), fill=True, binding=up())
    under = top + BOX
    return panel('PANEL_Browser', [
        page, sheet, picture,
        line('TXT_State', under + 40, 38, 'COLOR_WHITE', path=STATE, h=150),
        line('TXT_Time', under + 200, 34, 'COLOR_WHITE', path=TIME),
        line('TXT_Keys', under + 300, 28, 'COLOR_GRAY', 'Cross: play or pause    Left / Right: 10 seconds~n~Up / Down: volume    Circle: back to the page', h=120),
    ], LP(W, H, ha='HALIGN_CENTER'))


app.main()
