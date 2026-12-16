#!/usr/bin/env python3
"""Draw the top-down Roz used on the run screen's radar page, and write it as an LVGL image.

    python3 tools/make_roz_topdown.py          # writes main/ui/images/roz_topdown.{c,h}
    python3 tools/make_roz_topdown.py --png    # also writes assets/roz_topdown.png to look at

The drawing is an SVG built from Roz's real geometry (python/roz/robot.py in the Roz repo):
hips at (+-84, +-49) mm, neutral feet at (+-124, +-149) mm. The body is the new body from
the Dec 2026 CAD render; the head is the three-lobed plate with all five range sensors in
its nose. Google Chrome (headless) renders it, Pillow converts it to ARGB8888.

The header also gives where each range sensor sits relative to the image's anchor (the
front of the head), so the radar's cones start on the drawing's sensors.
"""
import argparse
import math
import os
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, 'main', 'ui', 'images')

S = 0.2            # screen px per mm
HEAD_X = 335       # mm: front of the head, ahead of the body centre
W, H = 72, 150     # image size, px
PAD_TOP = 4        # px above the head's front edge
SUPERSAMPLE = 3    # render bigger, then shrink, for smoother edges

ACCENT = '#2196F3'  # Roz's colour in the robot chain


def head_mm(u, v):
    """Head outline points were traced from the CAD render in pixels (u right, v down,
    front edge at v=35); 0.25 mm per pixel. Returns body-frame mm (x forward, y right)."""
    return (HEAD_X - (v - 35) * 0.25, (u - 362) * 0.25)


HEAD_Q = [((258, 50), (362, 14), (468, 50)),     # front edge of the nose
          ((468, 50), (490, 330), (656, 388)),   # right concave side
          ((656, 388), (630, 470), (583, 532)),  # end of the rear-right lobe
          ((583, 532), (362, 390), (143, 532)),  # concave back edge, the neck in the middle
          ((143, 532), (95, 470), (68, 388)),    # end of the rear-left lobe
          ((68, 388), (234, 330), (258, 50))]    # left concave side
NECK = [(288, 470), (436, 470), (422, 630), (303, 630)]

# The five range sensors, all in the nose, 45 degrees apart (0 = forward, + = right).
SENSORS = [('F', head_mm(362, 40), 0), ('FL', head_mm(274, 60), -45), ('FR', head_mm(450, 60), 45),
           ('L', head_mm(262, 118), -90), ('R', head_mm(462, 118), 90)]


def P(x, y):
    """Body-frame mm -> image px (before supersampling)."""
    return (W / 2 + y * S, PAD_TOP + (HEAD_X - x) * S)


def f(p):
    return f'{p[0]:.2f} {p[1]:.2f}'


def svg():
    SERVO, EDGE, BRACKET = '#2B3238', '#8FA3AD', '#C9D2D7'
    SHELL, SHELL_EDGE, PLATE, DARK = '#A3AEB5', '#5B6870', '#7D8A92', '#3A4248'

    def seg(a, b, w, fill, edge=None):
        (x1, y1), (x2, y2) = P(*a), P(*b)
        o = ''
        if edge:
            o += (f'<line x1="{x1:.2f}" y1="{y1:.2f}" x2="{x2:.2f}" y2="{y2:.2f}" stroke="{edge}" '
                  f'stroke-width="{w * S + 2:.2f}" stroke-linecap="round"/>')
        return o + (f'<line x1="{x1:.2f}" y1="{y1:.2f}" x2="{x2:.2f}" y2="{y2:.2f}" stroke="{fill}" '
                    f'stroke-width="{w * S:.2f}" stroke-linecap="round"/>')

    def poly(pts, fill, edge, w=1.2):
        return (f'<path d="M {" L ".join(f(P(*q)) for q in pts)} Z" fill="{fill}" stroke="{edge}" '
                f'stroke-width="{w}" stroke-linejoin="round"/>')

    def lerp(a, b, t):
        return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)

    out = []
    # legs: coxa servo angled out at 45 degrees, bracket, femur/tibia straight out to the foot
    for xs in (1, -1):
        for ys in (1, -1):
            hip = (84 * xs, 49 * ys)
            knee = (hip[0] + 36.8 * xs, hip[1] + 36.8 * ys)
            foot = (124 * xs, 149 * ys)
            out.append(seg(hip, knee, 30, SERVO, EDGE))
            out.append(seg(lerp(hip, knee, 0.85), lerp(knee, foot, 0.12), 30, BRACKET))
            out.append(seg(lerp(knee, foot, 0.15), foot, 30, SERVO, EDGE))
            out.append(seg(lerp(knee, foot, 0.92), lerp(knee, foot, 1.04), 28, BRACKET))
    # tail: two servos with brackets, the end plate, the rod and its ball
    out.append(seg((-96, 0), (-215, 0), 32, SERVO, EDGE))
    for x in (-128, -160, -192):
        out.append(seg((x, 0), (x - 6, 0), 34, BRACKET))
    out.append(seg((-215, 0), (-262, 0), 26, PLATE, EDGE))
    out.append(seg((-262, 0), (-350, 0), 11, PLATE, EDGE))
    bx, by = P(-356, 0)
    out.append(f'<circle cx="{bx:.2f}" cy="{by:.2f}" r="{13 * S + 0.8:.2f}" fill="{SHELL}" '
               f'stroke="{SHELL_EDGE}" stroke-width="1"/>')
    # neck servo and bracket
    out.append(seg((96, 0), (190, 0), 44, SERVO, EDGE))
    out.append(seg((150, 0), (160, 0), 46, BRACKET))
    # chassis plates where the hips mount
    out.append(poly([(102, -30), (102, 30), (86, 58), (40, 48), (40, -48), (86, -58)], PLATE, SHELL_EDGE))
    out.append(poly([(-40, -48), (-40, 48), (-86, 58), (-102, 28), (-102, -28), (-86, -58)], PLATE, SHELL_EDGE))
    # the capsule across the middle, with its round dark window
    (x0, y0), (x1, y1) = P(35, -104), P(-40, 104)
    out.append(f'<rect x="{x0:.2f}" y="{y0:.2f}" width="{x1 - x0:.2f}" height="{y1 - y0:.2f}" '
               f'rx="{37 * S:.2f}" fill="{SHELL}" stroke="{SHELL_EDGE}" stroke-width="1.2"/>')
    for y in (-42, 42):
        a, b = P(30, y), P(-35, y)
        out.append(f'<line x1="{a[0]:.2f}" y1="{a[1]:.2f}" x2="{b[0]:.2f}" y2="{b[1]:.2f}" '
                   f'stroke="{SHELL_EDGE}" stroke-width="0.8"/>')
    # the dark spine housing in front of the capsule
    out.append(poly([(100, -22), (100, 22), (88, 32), (30, 38), (30, -38), (88, -32)], DARK, '#1E2428'))
    wx, wy = P(84, -7)
    out.append(f'<rect x="{wx:.2f}" y="{wy:.2f}" width="{14 * S:.2f}" height="{10 * S:.2f}" rx="1" fill="#5B6870"/>')
    dx, dy = P(-8, 0)
    out.append(f'<circle cx="{dx:.2f}" cy="{dy:.2f}" r="{34 * S:.2f}" fill="{DARK}"/>'
               f'<circle cx="{dx:.2f}" cy="{dy:.2f}" r="{29 * S:.2f}" fill="#1B2024"/>')
    # the head: neck tab, then the three-lobed plate
    out.append(f'<path d="M {" L ".join(f(P(*head_mm(*q))) for q in NECK)} Z" fill="#2E3A40" '
               f'stroke="{EDGE}" stroke-width="1.2" stroke-linejoin="round"/>')
    d = 'M ' + f(P(*head_mm(*HEAD_Q[0][0]))) + ' ' + ' '.join(
        f'Q {f(P(*head_mm(*c)))} {f(P(*head_mm(*e)))}' for _, c, e in HEAD_Q) + ' Z'
    out.append(f'<path d="{d}" fill="#2E3A40" stroke="{ACCENT}" stroke-width="2" stroke-linejoin="round"/>')
    for _, q, _ in SENSORS:
        x, y = P(*q)
        out.append(f'<circle cx="{x:.2f}" cy="{y:.2f}" r="2.2" fill="{ACCENT}"/>')
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">'
            + ''.join(out) + '</svg>')


def render(svg_text):
    with tempfile.TemporaryDirectory() as tmp:
        html = os.path.join(tmp, 'roz.html')
        png = os.path.join(tmp, 'roz.png')
        with open(html, 'w') as fh:
            fh.write('<html><body style="margin:0;background:transparent">' + svg_text + '</body></html>')
        subprocess.run(['google-chrome', '--headless=new', '--disable-gpu', '--no-sandbox', '--hide-scrollbars',
                        f'--force-device-scale-factor={SUPERSAMPLE}', '--default-background-color=00000000',
                        f'--window-size={W},{H}', f'--screenshot={png}', 'file://' + html],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        im = Image.open(png).convert('RGBA')
    im = im.crop((0, 0, W * SUPERSAMPLE, H * SUPERSAMPLE)).resize((W, H), Image.LANCZOS)
    if im.getpixel((0, 0))[3] != 0:
        sys.exit('render has no transparency (Chrome ignored --default-background-color?)')
    return im


def write_c(im):
    rgba = im.tobytes()
    data = bytearray(len(rgba))
    for i in range(0, len(rgba), 4):  # LVGL ARGB8888 is B, G, R, A in memory
        data[i], data[i + 1], data[i + 2], data[i + 3] = rgba[i + 2], rgba[i + 1], rgba[i], rgba[i + 3]
    lines = []
    for i in range(0, len(data), 24):
        lines.append('    ' + ', '.join(f'0x{x:02x}' for x in data[i:i + 24]) + ',')
    with open(os.path.join(OUT_DIR, 'roz_topdown.c'), 'w') as fh:
        fh.write('// Generated by tools/make_roz_topdown.py: do not edit.\n'
                 '#include "lvgl.h"\n\n'
                 f'static const uint8_t roz_topdown_map[{len(data)}] = {{\n' + '\n'.join(lines) + '\n};\n\n'
                 'const lv_image_dsc_t roz_topdown = {\n'
                 f'    .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, .flags = 0,\n'
                 f'               .w = {W}, .h = {H}, .stride = {W * 4}}},\n'
                 f'    .data_size = {len(data)},\n'
                 '    .data = roz_topdown_map,\n'
                 '};\n')
    ax, ay = P(HEAD_X, 0)
    sensors = '\n'.join(
        f'    {{"{n}", {P(*q)[0] - ax:.1f}f, {P(*q)[1] - ay:.1f}f, {a}}},' for n, q, a in SENSORS)
    with open(os.path.join(OUT_DIR, 'roz_topdown.h'), 'w') as fh:
        fh.write('// Generated by tools/make_roz_topdown.py: do not edit.\n'
                 '// Top-down Roz for the radar page, ARGB8888.\n'
                 '#pragma once\n\n'
                 '#include "lvgl.h"\n\n'
                 '#ifdef __cplusplus\nextern "C" {\n#endif\n'
                 'extern const lv_image_dsc_t roz_topdown;\n'
                 '#ifdef __cplusplus\n}\n#endif\n\n'
                 'namespace roz_topdown_geom {\n\n'
                 f'constexpr float kPxPerMm = {S}f;\n'
                 '// The anchor is the front of the head: place the image so it lands where the cones start.\n'
                 f'constexpr int kAnchorX = {round(ax)};\n'
                 f'constexpr int kAnchorY = {round(ay)};\n\n'
                 'struct Sensor {\n    const char* name;\n    float dx, dy;  // px from the anchor\n'
                 '    int angle;      // degrees, 0 = forward, + = right\n};\n\n'
                 '// In the order Roz sends them in "rng": F, FL, FR, L, R.\n'
                 f'constexpr Sensor kSensors[5] = {{\n{sensors}\n}};\n\n'
                 '}  // namespace roz_topdown_geom\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--png', action='store_true', help='also write assets/roz_topdown.png')
    args = ap.parse_args()
    im = render(svg())
    os.makedirs(OUT_DIR, exist_ok=True)
    write_c(im)
    if args.png:
        im.save(os.path.join(ROOT, 'assets', 'roz_topdown.png'))
    print(f'wrote main/ui/images/roz_topdown.c/.h ({W}x{H})')


if __name__ == '__main__':
    main()
