#!/usr/bin/env python3
"""make_icon.py [icon.png]: FruitSurf's home icon, an original drawing: an orange with a leaf riding a breaking wave."""
import math, os, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter
S = 1024
lerp = lambda a, b, t: tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))
clear = lambda: Image.new('RGBA', (S, S), (0, 0, 0, 0))


def gradient(top, bottom, y0=0, y1=S):
    g = Image.new('RGB', (1, S))
    for y in range(S):
        g.putpixel((0, y), lerp(top, bottom, min(1, max(0, (y - y0) / (y1 - y0)))))
    return g.resize((S, S)).convert('RGBA')


def curve(*segments, n=40):
    """Points along cubic Bezier segments: the first has four points, the next ones three (they start at the last end)."""
    pts, start = [], None
    for s in segments:
        p = s if start is None else (start,) + s
        for i in range(n + 1):
            t = i / n; u = 1 - t
            pts.append(tuple(u**3 * p[0][k] + 3 * u*u*t * p[1][k] + 3 * u*t*t * p[2][k] + t**3 * p[3][k] for k in (0, 1)))
        start = p[3]
    return pts


def shape(points, fill):
    m = Image.new('L', (S, S), 0); ImageDraw.Draw(m).polygon(points, fill=255)
    out = clear(); out.paste(fill, (0, 0), m)
    return out


img = gradient((20, 44, 92), (34, 132, 176))
CX, CY, R = 590, 452, 250
glow = clear(); ImageDraw.Draw(glow).ellipse((CX - R - 60, CY - R - 60, CX + R + 60, CY + R + 60), fill=(255, 176, 84, 120))
img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(70)))

# the orange, lit from the top left
small = Image.new('RGB', (256, 256)); px = small.load()
light, mid, dark = (255, 204, 96), (255, 142, 44), (216, 76, 36)
for y in range(256):
    for x in range(256):
        t = min(1, math.hypot(x * 4 - (CX - 100), y * 4 - (CY - 115)) / (R * 1.75))
        px[x, y] = lerp(light, mid, t * 2) if t < .5 else lerp(mid, dark, t * 2 - 1)
mask = Image.new('L', (S, S), 0); ImageDraw.Draw(mask).ellipse((CX - R, CY - R, CX + R, CY + R), fill=255)
img.paste(small.resize((S, S), Image.BICUBIC), (0, 0), mask)
shine = clear(); ImageDraw.Draw(shine).ellipse((CX - 175, CY - 200, CX - 45, CY - 112), fill=(255, 255, 255, 95))
shine = shine.filter(ImageFilter.GaussianBlur(20)); shine.putalpha(ImageChops.multiply(shine.getchannel('A'), mask))
img.alpha_composite(shine)
d = ImageDraw.Draw(img)
d.line([(CX - 2, CY - R + 22), (CX + 12, CY - R - 50)], fill=(104, 70, 44, 255), width=26)
leaf = Image.new('RGBA', (360, 180), (0, 0, 0, 0)); ld = ImageDraw.Draw(leaf)
ld.ellipse((14, 24, 346, 156), fill=(104, 208, 100, 255)); ld.pieslice((14, 24, 346, 156), 0, 180, fill=(66, 168, 78, 255))
ld.line([(34, 90), (326, 90)], fill=(40, 120, 58, 255), width=9)
img.alpha_composite(leaf.rotate(24, resample=Image.BICUBIC, expand=True), (CX + 2, CY - R - 160))

# the wave: it rises on the left, curls over toward the orange, and runs under it to the right
wave = curve(((-20, 700), (40, 430), (150, 210), (372, 214)), ((470, 218), (528, 286), (520, 372)),
             ((484, 312), (420, 300), (374, 340)), ((290, 420), (352, 610), (520, 664)),
             ((700, 720), (880, 690), (1044, 600))) + [(1044, 1044), (-20, 1044)]
foam = curve(((-20, 700), (40, 430), (150, 210), (372, 214)), ((470, 218), (528, 286), (520, 372)),
             ((484, 312), (420, 300), (374, 340)), ((290, 420), (352, 610), (520, 664)), ((700, 720), (880, 690), (1044, 600)))
shadow = shape(wave, Image.new('RGBA', (S, S), (6, 30, 70, 170))).filter(ImageFilter.GaussianBlur(22))
img.alpha_composite(shadow)
img.alpha_composite(shape(wave, gradient((58, 206, 222), (12, 84, 156), 220, 1000)))
d = ImageDraw.Draw(img)
white = (245, 253, 255, 255)


def stroke(points, color, w):
    """A round-ended line: dots close together (PIL's own thick lines leave nicks at the bends)."""
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        n = max(1, int(math.hypot(x1 - x0, y1 - y0) / 2))
        for i in range(n + 1):
            x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n
            d.ellipse((x - w / 2, y - w / 2, x + w / 2, y + w / 2), fill=color)


stroke(foam, white, 40)
for x, y, r in ((520, 372, 34), (468, 330, 30), (410, 318, 26)):        # drops at the lip
    d.ellipse((x - r, y - r, x + r, y + r), fill=white)
for c, w in ((curve(((70, 760), (120, 560), (170, 420), (268, 350))), 22),
             (curve(((190, 850), (200, 700), (230, 600), (262, 520))), 18),
             (curve(((420, 800), (580, 870), (800, 850), (960, 760))), 20)):  # lines of light in the water
    stroke(c, (150, 236, 240, 255), w)

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'icon.png')
img.resize((256, 256), Image.LANCZOS).convert('RGB').save(out)
print('wrote', out)
