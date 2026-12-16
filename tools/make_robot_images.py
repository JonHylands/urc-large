#!/usr/bin/env python3
"""Crop/resize robot photos to 480x480 JPEGs for the robot chain.

Sources are in ~/Dropbox/RobotPics. Output goes
to assets/robots/, which the firmware embeds. Re-run after changing a crop:
    python3 tools/make_robot_images.py [--preview out.jpg]
Needs Pillow (system python is fine; it is not needed for the firmware build).
"""
import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageOps

HOME = Path.home()
PICS = HOME / "Dropbox" / "RobotPics"
OUT = Path(__file__).resolve().parent.parent / "assets" / "robots"
SIZE = 480

# name -> (source, square crop box (left, top, side) in source pixels or None = whole image).
# The box may extend past the photo's edges (to zoom out on a landscape shot);
# the gap is filled with a blurred stretch of the photo, feathered at the join.
ROBOTS = {
    "crawler": (PICS / "Crawler-Outside.jpg", (260, 0, 3072)),
    "pendu":   (PICS / "Pendu-01.jpg", (800, 500, 2400)),
    # Zoomed out past the photo's top/bottom so the head, tail and back legs fit.
    "roz":     (PICS / "Modern-Roz-Standing.jpg", (990 - 1075, 700 - 1075, 2150)),
    # Zoomed out past every edge; the plain backdrop hides the fill.
    "ttrobot": (PICS / "TTRobot-01.jpg", (1915 - 2000, 1400 - 2000, 4000)),
}


FEATHER = 0.03  # fraction of the crop side used to blend photo into fill


def padded_crop(im, x, y, s):
    W, H = im.size
    if x >= 0 and y >= 0 and x + s <= W and y + s <= H:
        return im.crop((x, y, x + s, y + s))
    # Fill: the photo stretched over the whole square, heavily blurred.
    canvas = im.resize((s, s), Image.LANCZOS).filter(ImageFilter.GaussianBlur(s / 30))
    # Sharp photo on top, with its edges feathered where they fall inside the square.
    f = max(1, int(s * FEATHER))
    mask = Image.new("L", (W, H), 255)
    d = ImageDraw.Draw(mask)
    for i in range(f):
        a = int(255 * i / f)
        if y < 0:      d.line([(0, i), (W, i)], fill=a)
        if y + s > H:  d.line([(0, H - 1 - i), (W, H - 1 - i)], fill=a)
        if x < 0:      d.line([(i, 0), (i, H)], fill=a)
        if x + s > W:  d.line([(W - 1 - i, 0), (W - 1 - i, H)], fill=a)
    canvas.paste(im, (-x, -y), mask)
    return canvas


def make(name, src, box):
    im = ImageOps.exif_transpose(Image.open(src)).convert("RGB")
    if box:
        im = padded_crop(im, *box)
    im = im.resize((SIZE, SIZE), Image.LANCZOS)
    dst = OUT / f"{name}.jpg"
    # Baseline (non-progressive) JPEG: the on-device decoder needs it.
    im.save(dst, quality=88, optimize=True, progressive=False, subsampling="4:2:0")
    print(f"{dst.relative_to(OUT.parent.parent)}  {dst.stat().st_size // 1024} KB")
    return im


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", help="write a sheet showing what the round panel will show")
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    images = [make(n, s, b) for n, (s, b) in ROBOTS.items()]
    if args.preview:
        sheet = Image.new("RGB", (SIZE * len(images), SIZE), "black")
        mask = Image.new("L", (SIZE, SIZE), 0)
        ImageDraw.Draw(mask).ellipse((0, 0, SIZE - 1, SIZE - 1), fill=255)
        for i, im in enumerate(images):
            sheet.paste(im, (i * SIZE, 0), mask)
        sheet.save(args.preview)


if __name__ == "__main__":
    main()
