#!/usr/bin/env python3
"""Draws the weather icon sets into assets/icons/<set>/<name>-<size>.png.

Three styles, all original artwork drawn from circles, rounded rectangles and lines, so they carry
no third-party licence:

  classic   soft, light palette
  flat      bold solid colours with a darker second tone
  outline   line art, no fills

The firmware only cares about the file names, which come from ws::describeCode()
(core/src/weather.cpp), so any file can be replaced with your own artwork of the same name and
size, and a new folder under icons/ becomes a new set the settings window offers.

Needs Pillow. Run from anywhere: python3 tools/gen-icons/gen_icons.py
"""
import math
import pathlib

from PIL import Image, ImageChops, ImageDraw

SIZES = (96, 48, 32)   # daily hero, hourly column, weekly row
CANVAS = 512           # drawn large, then downscaled for anti-aliasing
STROKE = 22            # outline thickness at CANVAS scale (about 1.4 px in the 32 px icons)

PALETTES = {
    "classic": dict(
        sun=(255, 201, 51), moon=(236, 232, 205), cloud=(244, 247, 250), cloud_dark=(190, 200, 212),
        cloud_storm=(140, 150, 170), rain=(92, 184, 255), snow=(255, 255, 255), bolt=(255, 214, 64),
        fog=(226, 232, 238), ice=(222, 240, 255), ice_edge=(130, 170, 215)),
    "flat": dict(
        sun=(255, 152, 0), sun_light=(255, 200, 40), moon=(255, 213, 79), moon_shade=(255, 179, 0),
        cloud=(236, 242, 248), cloud_shade=(168, 186, 206), cloud_dark=(160, 178, 194),
        cloud_dark_shade=(108, 128, 146), cloud_storm=(112, 132, 150), cloud_storm_shade=(78, 96, 112),
        rain=(79, 195, 247), snow=(255, 255, 255), bolt=(255, 235, 59), bolt_shade=(251, 192, 45),
        fog=(207, 216, 220), ice=(225, 245, 254), ice_shade=(144, 202, 249)),
    "outline": dict(
        sun=(255, 202, 40), moon=(240, 232, 180), cloud=(240, 245, 250), cloud_dark=(214, 222, 232),
        cloud_storm=(184, 194, 212), rain=(100, 190, 255), snow=(255, 255, 255), bolt=(255, 214, 64),
        fog=(230, 236, 242), ice=(205, 232, 255)),
}


# ── Shapes: a mask that can be shrunk by `inset`, which is what an outline is made from ─────────

def blank():
    return Image.new("L", (CANVAS, CANVAS), 0)


def erode(mask, radius):
    """Shrink a mask by `radius` px, like rolling a disc around inside it. Done as the inverse of
    growing the background, one pixel step at a time, alternating plus-shaped and square steps,
    which together make a near-circular reach. (Pillow's MinFilter is square-only, which would
    make diagonal strokes thicker than straight ones.) Works on a crop for speed."""
    box = mask.getbbox()
    if not box:
        return mask
    pad = radius + 2
    box = (max(0, box[0] - pad), max(0, box[1] - pad), min(CANVAS, box[2] + pad), min(CANVAS, box[3] + pad))
    bg = ImageChops.invert(mask.crop(box))
    for step in range(radius):
        grown = bg
        shifts = [(1, 0), (-1, 0), (0, 1), (0, -1)]
        if step % 2:
            shifts += [(1, 1), (-1, -1), (1, -1), (-1, 1)]
        for dx, dy in shifts:
            grown = ImageChops.lighter(grown, ImageChops.offset(bg, dx, dy))
        bg = grown
    out = blank()
    out.paste(ImageChops.invert(bg), box)
    return out


class Disc:
    def __init__(self, cx, cy, r):
        self.cx, self.cy, self.r = cx, cy, r

    def mask(self, inset=0):
        m, r = blank(), self.r - inset
        if r > 0:
            ImageDraw.Draw(m).ellipse((self.cx - r, self.cy - r, self.cx + r, self.cy + r), fill=255)
        return m


class RRect:
    def __init__(self, x0, y0, x1, y1, radius):
        self.box, self.radius = (x0, y0, x1, y1), radius

    def mask(self, inset=0):
        m = blank()
        x0, y0, x1, y1 = self.box
        x0, y0, x1, y1 = x0 + inset, y0 + inset, x1 - inset, y1 - inset
        if x1 > x0 and y1 > y0:
            ImageDraw.Draw(m).rounded_rectangle((x0, y0, x1, y1), radius=max(0, self.radius - inset), fill=255)
        return m


class Poly:
    def __init__(self, points):
        self.points = points

    def mask(self, inset=0):
        m = blank()
        ImageDraw.Draw(m).polygon(self.points, fill=255)
        return erode(m, inset) if inset > 0 else m


class Union:
    def __init__(self, *parts):
        self.parts = parts

    def mask(self, inset=0):
        out = blank()
        for p in self.parts:
            out = ImageChops.lighter(out, p.mask(0))
        # Shrink the whole silhouette, not each part: shrinking the parts separately leaves a
        # stray arc inside wherever two of them overlap.
        return erode(out, inset) if inset > 0 else out


class Diff:
    """a minus b (a crescent moon is a disc with a bite out of it)."""

    def __init__(self, a, b):
        self.a, self.b = a, b

    def mask(self, inset=0):
        out = ImageChops.subtract(self.a.mask(0), self.b.mask(0))
        return erode(out, inset) if inset > 0 else out


def below(y):
    m = blank()
    ImageDraw.Draw(m).rectangle((0, y, CANVAS, CANVAS), fill=255)
    return m


# ── An icon is a stack of layers, rendered per style ────────────────────────────────────────────

class Icon:
    def __init__(self, style):
        self.style, self.pal, self.layers = style, PALETTES[style], []

    def color(self, key):
        return self.pal[key] + (255,)

    def shape(self, shape, key, shade=None, band_y=None):
        """A filled shape. `shade` is a palette key for a darker lower part (flat style only)."""
        self.layers.append(("shape", shape, key, shade, band_y))

    def stroke(self, p0, p1, width, key):
        """A line with round ends; the same in every style, so thin things stay thin."""
        self.layers.append(("stroke", (p0, p1, width), key, None, None))

    def render(self):
        canvas = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
        clear = (0, 0, 0, 0)
        for kind, obj, key, shade, band_y in self.layers:
            color = self.color(key)
            if kind == "stroke":
                (x0, y0), (x1, y1), w = obj
                m = blank()
                d = ImageDraw.Draw(m)
                d.line((x0, y0, x1, y1), fill=255, width=int(w))
                for x, y in ((x0, y0), (x1, y1)):
                    d.ellipse((x - w / 2, y - w / 2, x + w / 2, y + w / 2), fill=255)
                canvas.paste(color, (0, 0), m)
            elif self.style == "outline":
                full = obj.mask(0)
                canvas.paste(clear, (0, 0), full)  # hide whatever is behind, so shapes overlap cleanly
                canvas.paste(color, (0, 0), ImageChops.subtract(full, obj.mask(STROKE)))
            else:
                full = obj.mask(0)
                canvas.paste(color, (0, 0), full)
                if self.style == "flat" and shade and shade in self.pal:
                    canvas.paste(self.color(shade), (0, 0), ImageChops.multiply(full, below(band_y)))
        return canvas


# ── Parts ───────────────────────────────────────────────────────────────────────────────────────

def cloud(ic, cx, cy, s, key):
    """A cloud about 2.2*s wide, centred on (cx, cy)."""
    shape = Union(Disc(cx - s * 0.55, cy + s * 0.1, s * 0.5), Disc(cx + s * 0.05, cy - s * 0.25, s * 0.68),
                  Disc(cx + s * 0.65, cy + s * 0.12, s * 0.5),
                  RRect(cx - s * 0.95, cy + s * 0.1, cx + s * 1.15, cy + s * 0.62, s * 0.26))
    ic.shape(shape, key, shade=key + "_shade", band_y=cy + s * 0.18)


def sun(ic, cx, cy, r):
    ray_w = min(r * 0.28, STROKE) if ic.style == "outline" else r * 0.28
    for i in range(8):
        a = i * math.pi / 4
        ic.stroke((cx + math.cos(a) * r * 1.4, cy + math.sin(a) * r * 1.4),
                  (cx + math.cos(a) * r * 1.8, cy + math.sin(a) * r * 1.8), ray_w, "sun")
    if ic.style == "flat":  # a lighter core inside a deeper rim
        ic.shape(Disc(cx, cy, r), "sun")
        ic.shape(Disc(cx - r * 0.08, cy - r * 0.08, r * 0.78), "sun_light")
    else:
        ic.shape(Disc(cx, cy, r), "sun")


def moon(ic, cx, cy, r):
    ic.shape(Diff(Disc(cx, cy, r), Disc(cx + r * 0.35, cy - r * 0.3, r * 0.9)), "moon", shade="moon_shade",
             band_y=cy + r * 0.25)


def drops(ic, cx, y, s, n, length):
    spacing = s * 0.6
    start = cx - spacing * (n - 1) / 2
    for i in range(n):
        x = start + i * spacing
        ic.stroke((x + length * 0.25, y), (x - length * 0.25, y + length), int(s * 0.17), "rain")


def flakes(ic, cx, y, s, n):
    spacing = s * 0.62
    start = cx - spacing * (n - 1) / 2
    for i in range(n):
        x = start + i * spacing
        yy = y + (s * 0.22 if i % 2 else 0)
        for k in range(3):
            a = k * math.pi / 3
            dx, dy = math.cos(a) * s * 0.17, math.sin(a) * s * 0.17
            ic.stroke((x - dx, yy - dy), (x + dx, yy + dy), int(s * 0.07), "snow")


def bolt(ic, cx, y, s):
    pts = [(cx + s * 0.12, y), (cx - s * 0.22, y + s * 0.5), (cx - s * 0.02, y + s * 0.5),
           (cx - s * 0.16, y + s * 1.0), (cx + s * 0.28, y + s * 0.38), (cx + s * 0.06, y + s * 0.38)]
    ic.shape(Poly(pts), "bolt", shade="bolt_shade", band_y=y + s * 0.45)


def hailstones(ic, cx, cy, s):
    """Round pellets: a pale-blue rim in classic, a shaded lower half in flat, a ring in outline."""
    for dx, dy, r in ((-0.85, 0.0, 0.2), (-0.15, 0.55, 0.22), (0.55, -0.05, 0.2), (1.1, 0.5, 0.18)):
        x, y, rr = cx + dx * s, cy + dy * s, r * s
        if ic.style == "classic":
            ic.shape(Disc(x, y, rr + 5), "ice_edge")
        ic.shape(Disc(x, y, rr), "ice", shade="ice_shade", band_y=y + rr * 0.15)


def build(name, style):
    ic = Icon(style)
    c = CANVAS / 2
    if name == "clear-day":
        sun(ic, c, c, 110)
    elif name == "clear-night":
        moon(ic, c, c, 150)
    elif name == "partly-day":
        sun(ic, c - 70, c - 60, 80)
        cloud(ic, c + 30, c + 60, 125, "cloud")
    elif name == "partly-night":
        moon(ic, c - 70, c - 60, 105)
        cloud(ic, c + 30, c + 60, 125, "cloud")
    elif name == "cloudy":
        cloud(ic, c - 60, c - 30, 90, "cloud_dark")
        cloud(ic, c + 30, c + 30, 125, "cloud")
    elif name == "fog":
        cloud(ic, c, c - 70, 110, "cloud_dark")
        for i, w in enumerate((300, 240, 280)):
            y = c + 80 + i * 50
            ic.stroke((c - w / 2 + 11, y), (c + w / 2 - 11, y), 22, "fog")
    elif name == "drizzle":
        cloud(ic, c, c - 50, 125, "cloud_dark")
        drops(ic, c, c + 105, 100, 3, 55)
    elif name == "rain":
        cloud(ic, c, c - 55, 125, "cloud_dark")
        drops(ic, c, c + 95, 100, 4, 90)
    elif name == "freezing-rain":
        # Rain that freezes on contact: drops on one side, ice crystals on the other.
        cloud(ic, c, c - 55, 125, "cloud_dark")
        drops(ic, c - 75, c + 95, 100, 2, 90)
        flakes(ic, c + 80, c + 125, 100, 2)
    elif name == "snow":
        cloud(ic, c, c - 55, 125, "cloud_dark")
        flakes(ic, c, c + 115, 100, 4)
    elif name == "thunder":
        cloud(ic, c, c - 60, 125, "cloud_storm")
        bolt(ic, c + 10, c + 40, 210)
    elif name == "hail":
        cloud(ic, c, c - 65, 125, "cloud_storm")
        bolt(ic, c - 75, c + 25, 150)
        hailstones(ic, c + 60, c + 120, 110)
    else:
        raise ValueError(name)
    return ic.render()


NAMES = ("clear-day", "clear-night", "partly-day", "partly-night", "cloudy",
         "fog", "drizzle", "rain", "freezing-rain", "snow", "thunder", "hail")


def main():
    root = pathlib.Path(__file__).resolve().parents[2] / "assets" / "icons"
    total = 0
    for style in PALETTES:
        out = root / style
        out.mkdir(parents=True, exist_ok=True)
        for name in NAMES:
            big = build(name, style)
            for size in SIZES:
                big.resize((size, size), Image.LANCZOS).save(out / f"{name}-{size}.png", optimize=True)
                total += 1
    print(f"wrote {total} icons in {len(PALETTES)} sets to {root}")


if __name__ == "__main__":
    main()
