import io
import math
import os
from PIL import Image, ImageDraw

OUT_HEADER = os.path.join(os.path.dirname(__file__), "src", "assets_data.h")


def aa_canvas(w, h, scale=4):
    return Image.new("RGBA", (w * scale, h * scale), (0, 0, 0, 0)), scale


def finish(img, w, h):
    return img.resize((w, h), Image.Resampling.LANCZOS)


def make_icon_tires(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    r_out = int(34 * s)
    r_in = int(20 * s)
    w_ring = int(5.5 * s)
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # Outer tire & inner rim
    d.ellipse((c - r_out, c - r_out, c + r_out, c + r_out), outline=col, width=w_ring)
    d.ellipse((c - r_in, c - r_in, c + r_in, c + r_in), outline=acc, width=int(3.2 * s))
    d.ellipse((c - 5 * s, c - 5 * s, c + 5 * s, c + 5 * s), fill=col)

    # 5 clean Y-spokes
    for i in range(5):
        a = math.radians(-90 + i * 72)
        x1 = c + math.cos(a) * (5 * s)
        y1 = c + math.sin(a) * (5 * s)
        x2 = c + math.cos(a - 0.16) * (r_in - 1 * s)
        y2 = c + math.sin(a - 0.16) * (r_in - 1 * s)
        x3 = c + math.cos(a + 0.16) * (r_in - 1 * s)
        y3 = c + math.sin(a + 0.16) * (r_in - 1 * s)
        xm = c + math.cos(a) * (10 * s)
        ym = c + math.sin(a) * (10 * s)
        d.line((x1, y1, xm, ym), fill=col, width=int(2.6 * s))
        d.line((xm, ym, x2, y2), fill=col, width=int(2.2 * s))
        d.line((xm, ym, x3, y3), fill=col, width=int(2.2 * s))
    return finish(im, sz, sz)


def make_icon_aero(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # Wing profile + endplate
    wing = [(16 * s, 44 * s), (76 * s, 32 * s), (78 * s, 40 * s), (22 * s, 50 * s)]
    d.polygon(wing, fill=col)
    # Wing stands
    d.line((36 * s, 48 * s, 32 * s, 68 * s), fill=col, width=int(3.5 * s))
    d.line((58 * s, 43 * s, 55 * s, 68 * s), fill=col, width=int(3.5 * s))
    d.line((24 * s, 68 * s, 66 * s, 68 * s), fill=(180, 190, 210, 200), width=int(3 * s))

    # Airflow streamlines
    for dy, x0, x1 in [(18, 14, 72), (26, 10, 56), (58, 12, 46)]:
        d.line((x0 * s, dy * s, x1 * s, (dy + 4) * s), fill=acc, width=int(2.6 * s))
    return finish(im, sz, sz)


def make_icon_brakes(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (235, 240, 248, 255)
    acc = (235, 110, 85, 255)

    # Rotor
    d.ellipse((c - 32 * s, c - 32 * s, c + 32 * s, c + 32 * s), outline=col, width=int(4.5 * s))
    d.ellipse((c - 13 * s, c - 13 * s, c + 13 * s, c + 13 * s), outline=(185, 195, 215, 230), width=int(3 * s))
    # Cross-drilled dots
    for i in range(8):
        a = math.radians(i * 45 + 15)
        for rad in (20 * s, 26 * s):
            px = c + math.cos(a) * rad
            py = c + math.sin(a) * rad
            d.ellipse((px - 1.8 * s, py - 1.8 * s, px + 1.8 * s, py + 1.8 * s), fill=col)

    # Caliper arc on right side
    d.arc((c - 35 * s, c - 35 * s, c + 35 * s, c + 35 * s), start=-52, end=42, fill=acc, width=int(10 * s))
    return finish(im, sz, sz)


def make_icon_ffb(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    d.ellipse((c - 32 * s, c - 32 * s, c + 32 * s, c + 32 * s), outline=col, width=int(5.5 * s))
    # Top 12-o'clock marker
    d.rectangle((c - 2.5 * s, c - 35 * s, c + 2.5 * s, c - 26 * s), fill=acc)
    # Hub & 3 spokes
    d.ellipse((c - 9 * s, c - 9 * s, c + 9 * s, c + 9 * s), fill=col)
    d.line((c - 30 * s, c, c + 30 * s, c), fill=col, width=int(5 * s))
    d.line((c, c + 6 * s, c, c + 30 * s), fill=col, width=int(5 * s))
    return finish(im, sz, sz)


def make_icon_susp(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # Top/bottom mounts
    d.rounded_rectangle((c - 12 * s, 12 * s, c + 12 * s, 20 * s), radius=3 * s, fill=col)
    d.rounded_rectangle((c - 10 * s, 76 * s, c + 10 * s, 84 * s), radius=3 * s, fill=col)
    # Center damper shaft
    d.line((c, 18 * s, c, 78 * s), fill=(180, 190, 210, 230), width=int(5 * s))
    # Coilover spring zig-zag
    pts = []
    for k in range(7):
        y = (25 + k * 7.5) * s
        x = c + ((-16 if k % 2 == 0 else 16) * s)
        pts.append((x, y))
    d.line(pts, fill=acc, width=int(4.2 * s), joint="curve")
    return finish(im, sz, sz)


def make_icon_system(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # Gear + inner circuit/diff dot
    d.ellipse((c - 22 * s, c - 22 * s, c + 22 * s, c + 22 * s), outline=col, width=int(5 * s))
    for i in range(8):
        a = math.radians(i * 45)
        x1 = c + math.cos(a) * (20 * s)
        y1 = c + math.sin(a) * (20 * s)
        x2 = c + math.cos(a) * (31 * s)
        y2 = c + math.sin(a) * (31 * s)
        d.line((x1, y1, x2, y2), fill=col, width=int(7.5 * s))
    d.ellipse((c - 8 * s, c - 8 * s, c + 8 * s, c + 8 * s), fill=acc)
    return finish(im, sz, sz)


def make_icon_settings(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # 3 clean horizontal sliders
    sliders = [(28, 34), (48, 62), (68, 42)]
    for y, kx in sliders:
        d.line((18 * s, y * s, 78 * s, y * s), fill=(175, 185, 200, 210), width=int(3.6 * s))
        d.line((18 * s, y * s, kx * s, y * s), fill=acc, width=int(3.6 * s))
        d.ellipse(((kx - 6) * s, (y - 6) * s, (kx + 6) * s, (y + 6) * s), fill=col)
    return finish(im, sz, sz)


def make_icon_updater(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (235, 240, 248, 255)
    acc = (130, 195, 255, 255)

    # Circular refresh / sync arc + arrow
    d.arc((c - 28 * s, c - 28 * s, c + 28 * s, c + 28 * s), start=25, end=315, fill=col, width=int(4.5 * s))
    d.polygon([(c + 26 * s, c - 18 * s), (c + 34 * s, c - 6 * s), (c + 18 * s, c - 8 * s)], fill=acc)
    # Down arrow inside
    d.line((c, c - 13 * s, c, c + 12 * s), fill=acc, width=int(4 * s))
    d.polygon([(c - 10 * s, c + 4 * s), (c + 10 * s, c + 4 * s), (c, c + 16 * s)], fill=acc)
    return finish(im, sz, sz)


def make_icon_activities(sz=96):
    im, s = aa_canvas(sz, sz)
    d = ImageDraw.Draw(im)
    c = (sz * s) // 2
    col = (210, 218, 232, 235)
    d.ellipse((c - 30 * s, c - 30 * s, c + 30 * s, c + 30 * s), outline=col, width=int(4 * s))
    d.polygon([(c - 9 * s, c - 15 * s), (c - 9 * s, c + 15 * s), (c + 17 * s, c)], fill=col)
    return finish(im, sz, sz)


def make_scheme_chassis_top(w=112, h=180):
    im, s = aa_canvas(w, h)
    d = ImageDraw.Draw(im)
    cx = (w * s) // 2
    # Clean symmetric sports coupe top-down silhouette outline
    body_pts = [
        (cx - 24 * s, 20 * s),
        (cx - 12 * s, 12 * s),
        (cx + 12 * s, 12 * s),
        (cx + 24 * s, 20 * s),
        (cx + 30 * s, 46 * s),
        (cx + 30 * s, 138 * s),
        (cx + 24 * s, 162 * s),
        (cx + 14 * s, 168 * s),
        (cx - 14 * s, 168 * s),
        (cx - 24 * s, 162 * s),
        (cx - 30 * s, 138 * s),
        (cx - 30 * s, 46 * s),
    ]
    d.polygon(body_pts, fill=(255, 255, 255, 28), outline=(220, 230, 245, 165), width=int(2.2 * s))
    # Windshield & rear glass hints
    d.polygon([(cx - 20 * s, 54 * s), (cx + 20 * s, 54 * s), (cx + 16 * s, 78 * s), (cx - 16 * s, 78 * s)],
              fill=(150, 200, 255, 45))
    d.polygon([(cx - 16 * s, 118 * s), (cx + 16 * s, 118 * s), (cx + 18 * s, 142 * s), (cx - 18 * s, 142 * s)],
              fill=(150, 200, 255, 35))
    return finish(im, w, h)


def make_scheme_aero_side(w=220, h=100):
    im, s = aa_canvas(w, h)
    d = ImageDraw.Draw(im)
    col = (230, 236, 245, 220)
    # Sleek coupe side silhouette
    pts = [
        (22 * s, 68 * s), (26 * s, 54 * s), (68 * s, 46 * s), (104 * s, 28 * s),
        (146 * s, 28 * s), (184 * s, 46 * s), (198 * s, 50 * s), (196 * s, 68 * s),
        (170 * s, 68 * s), (154 * s, 68 * s), (64 * s, 68 * s)
    ]
    d.polygon(pts, fill=(255, 255, 255, 24), outline=col, width=int(2.2 * s))
    # Wheels
    for wx in (54 * s, 164 * s):
        d.ellipse((wx - 15 * s, 55 * s, wx + 15 * s, 85 * s), fill=(25, 28, 34, 240), outline=col, width=int(2.5 * s))
        d.ellipse((wx - 7 * s, 63 * s, wx + 7 * s, 77 * s), outline=(140, 195, 255, 220), width=int(1.8 * s))
    return finish(im, w, h)


def png_bytes(img):
    bio = io.BytesIO()
    img.save(bio, format="PNG", optimize=True)
    return bio.getvalue()


def main():
    assets = [
        ("asset_icon_tires", make_icon_tires(96)),
        ("asset_icon_aero", make_icon_aero(96)),
        ("asset_icon_brakes", make_icon_brakes(96)),
        ("asset_icon_ffb", make_icon_ffb(96)),
        ("asset_icon_susp", make_icon_susp(96)),
        ("asset_icon_system", make_icon_system(96)),
        ("asset_icon_settings", make_icon_settings(96)),
        ("asset_icon_updater", make_icon_updater(96)),
        ("asset_icon_activities", make_icon_activities(96)),
        ("asset_scheme_chassis_top", make_scheme_chassis_top(112, 180)),
        ("asset_scheme_aero_side", make_scheme_aero_side(220, 100)),
    ]

    lines = [
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "// Auto-generated embedded RGBA PNG assets (Method 2)",
        ""
    ]
    total_bytes = 0
    for name, img in assets:
        raw = png_bytes(img)
        total_bytes += len(raw)
        lines.append(f"inline const uint8_t {name}_png[{len(raw)}] = {{")
        for i in range(0, len(raw), 16):
            chunk = ", ".join(f"0x{b:02X}" for b in raw[i:i+16])
            lines.append(f"    {chunk},")
        lines.append("};")
        lines.append(f"inline constexpr size_t {name}_png_len = {len(raw)};")
        lines.append("")

    with open(OUT_HEADER, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print(f"Generated {OUT_HEADER} ({len(assets)} assets, {total_bytes} bytes total PNG)")


if __name__ == "__main__":
    main()
