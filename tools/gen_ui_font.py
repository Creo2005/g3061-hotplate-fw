#!/usr/bin/env python3
"""Generate src/ui_font.h: Ukrainian UI strings, fonts and icons.

Fonts:
  * text, 6x10: X11 misc-fixed 6x10 (public domain), tools/fonts/6x10.bdf
  * small, 5x8: X11 misc-fixed 5x8 (public domain), tools/fonts/5x8.bdf
  * large temperature digits: rendered from DejaVu Sans Bold (Bitstream
    Vera / DejaVu licence); pass the TTF with --ttf.
Icons are drawn below as ASCII art ('#' = lit pixel).

The generated header is committed, so the firmware build needs neither
Python nor the fonts. Bitmaps are page-major, bit 0 at the top, as
OLED_DrawBitmap expects. Strings are glyph indices ending with UI_END;
glyph indices 0..9 are always the digits in both fonts.

    python3 tools/gen_ui_font.py --ttf /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf
    make format
"""
import argparse
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

BIG_W, BIG_H = 13, 21

FIXED = "0123456789 .%°-+:…Cс"

# (name, font, text): font "t" = 6x10 text, "s" = 5x8 small.
STRINGS = [
    ("TXT_KP", "t", "Коеф. P"),
    ("TXT_KI", "t", "Коеф. I"),
    ("TXT_KD", "t", "Коеф. D"),
    ("TXT_MAX", "t", "Макс. темп."),
    ("TXT_MIN", "t", "Мін. темп."),
    ("TXT_CAL", "t", "Калібр."),
    ("TXT_CAL_TITLE", "t", "Калібрування"),
    ("TXT_OFFSET", "t", "Зсув темп."),
    ("TXT_MODE", "t", "Екран"),
    ("TXT_EXIT", "t", "Вихід"),
    ("TXT_DIGITS", "t", "Цифри"),
    ("TXT_GRAPH", "t", "Графік"),
    ("TXT_OFF", "t", "ВИМКНЕНО"),
    ("TXT_HEAT", "t", "НАГРІВ"),
    ("TXT_HOLD", "t", "ТРИМАЄ"),
    ("TXT_SAVED", "t", "Збережено"),
    ("TXT_PROFILE", "t", "Профіль"),
    ("TXT_P_NORMAL", "t", "Звичайний"),
    ("TXT_P_PB", "t", "Sn63Pb37"),
    ("TXT_P_BI", "t", "Sn42Bi58"),
    ("TXT_PARAMS", "t", "Параметри"),
    ("TXT_BACK", "t", "Назад"),
    ("TXT_PRE_T", "t", "Прогрів до"),
    ("TXT_PRE_S", "t", "Час прогріву"),
    ("TXT_SOAK_T", "t", "Витримка до"),
    ("TXT_SOAK_S", "t", "Час витримки"),
    ("TXT_PEAK_T", "t", "Пік"),
    ("TXT_PEAK_S", "t", "Час піку"),
    ("TXT_ST_PRE", "t", "ПРОГРІВ"),
    ("TXT_ST_SOAK", "t", "ВИТРИМКА"),
    ("TXT_ST_REFLOW", "t", "ОПЛАВЛ."),
    ("TXT_ST_PEAK", "t", "ПІК"),
    ("TXT_ST_COOL", "t", "ОХОЛОД."),
    ("TXT_ST_DONE", "t", "ГОТОВО"),
    ("TXT_FAULT_SENSOR", "t", "ПОМИЛКА ДАТЧИКА"),
    ("TXT_FAULT_HEAT", "t", "ПОМИЛКА НАГРІВУ"),
    ("TXT_S_TARGET", "s", "Ціль:"),
    ("TXT_S_DEGC", "s", "°C"),
    ("TXT_S_VOLT", "s", "В"),
    ("TXT_S_RANGE", "s", "Діапазон:"),
    ("TXT_S_LOWV", "s", "Мало живлення"),
    ("TXT_S_POWER_OFF", "s", "Вимкніть живлення"),
    ("TXT_S_CHECK", "s", "та перевірте датчик"),
    ("TXT_S_NO_RISE", "s", "Датчик не гріється"),
]

ICONS = {
    # 7x18 thermometer
    "thermo": """
..###..
.#...#.
.#...#.
.#...#.
.#.#.#.
.#.#.#.
.#.#.#.
.#.#.#.
.#.#.#.
.#.#.#.
.#.#.#.
#.###.#
#.###.#
#.###.#
#..#..#
.#...#.
..###..
.......
""",
    # 7x7 target
    "target": """
..###..
.#...#.
#..#..#
#.###.#
#..#..#
.#...#.
..###..
""",
    # 9x10 flame
    "flame": """
....#....
....##...
...###...
..####.#.
..#####..
.###.###.
.##...##.
.##...##.
..##.##..
...###...
""",
    # 9x10 heat waves (holding)
    "waves": """
.#..#..#.
#..#..#..
#..#..#..
.#..#..#.
..#..#..#
..#..#..#
.#..#..#.
#..#..#..
#..#..#..
.#..#..#.
""",
    # 9x10 power symbol (off)
    "power": """
....#....
.#..#..#.
#...#...#
#...#...#
#.......#
#.......#
#.......#
.#.....#.
..#####..
.........
""",
    # 4x7 menu cursor
    "cursor": """
#...
##..
###.
####
###.
##..
#...
""",
    # 4x7 left arrow
    "left": """
...#
..##
.###
####
.###
..##
...#
""",
    # 8x7 return arrow
    "enter": """
.......#
.......#
..#....#
.##....#
########
.##.....
..#.....
""",
    # 11x10 warning triangle
    "warning": """
.....#.....
....###....
....#.#....
...#.#.#...
...#.#.#...
..#..#..#..
..#..#..#..
.#.......#.
.#...#...#.
###########
""",
    # 9x9 circled profile numbers
    "circle0": """
..#####..
.#.....#.
#..###..#
#..#.#..#
#..#.#..#
#..#.#..#
#..###..#
.#.....#.
..#####..
""",
    "circle1": """
..#####..
.#.....#.
#...#...#
#..##...#
#...#...#
#...#...#
#..###..#
.#.....#.
..#####..
""",
    "circle2": """
..#####..
.#.....#.
#..##...#
#....#..#
#...#...#
#..#....#
#..###..#
.#.....#.
..#####..
""",
    # 7x7 check mark
    "check": """
......#
.....##
#...##.
##.##..
.###...
..#....
.......
""",
    # 22x18 sensor probe with a cross
    "probe": """
..###.................
.#...#................
.#...#................
.#.#.#................
.#.#.#................
.#.#.#................
.#.#.#........#...#...
.#.#.#.........#.#....
.#.#.#..........#.....
.#.#.#.........#.#....
#.###.#.......#...#...
#.###.#...............
#.###.#...............
#..#..#...............
.#...#................
..###.................
......................
......................
""",
}


def load_bdf(path):
    glyphs, cur, rows, ascent = {}, None, None, None
    with open(path, encoding="latin-1") as f:
        for line in f:
            parts = line.split()
            if not parts:
                continue
            if parts[0] == "FONTBOUNDINGBOX":
                w, h, _, yoff = (int(p) for p in parts[1:5])
                ascent = h + yoff
                cell = (w, h)
            elif parts[0] == "ENCODING":
                cur = {"code": int(parts[1])}
            elif parts[0] == "BBX" and cur is not None:
                cur["bbx"] = tuple(int(p) for p in parts[1:5])
            elif parts[0] == "BITMAP" and cur is not None:
                rows = []
            elif parts[0] == "ENDCHAR" and cur is not None:
                cur["rows"] = rows
                glyphs[cur["code"]] = cur
                cur, rows = None, None
            elif rows is not None:
                rows.append(int(parts[0], 16))
    return glyphs, cell, ascent


def cell_from_bdf(g, cell, ascent):
    cw, ch = cell
    w, h, xoff, yoff = g["bbx"]
    pixels = [[0] * cw for _ in range(ch)]
    nbytes = (w + 7) // 8
    for i, row in enumerate(g["rows"]):
        y = ascent - (yoff + h) + i
        for b in range(w):
            if row >> (nbytes * 8 - 1 - b) & 1:
                x = xoff + b
                if 0 <= x < cw and 0 <= y < ch:
                    pixels[y][x] = 1
    return pixels


def pack(pixels, w, h):
    out = []
    for page in range((h + 7) // 8):
        for x in range(w):
            v = 0
            for bit in range(8):
                y = page * 8 + bit
                if y < h and pixels[y][x]:
                    v |= 1 << bit
            out.append(v)
    return out


def big_digits(ttf):
    from PIL import Image, ImageDraw, ImageFont

    for size in range(40, 8, -1):
        font = ImageFont.truetype(ttf, size)
        box = font.getbbox("0123456789")
        widest = max(font.getbbox(d)[2] - font.getbbox(d)[0] for d in "0123456789")
        if box[3] - box[1] <= BIG_H - 1 and widest <= BIG_W - 1:
            break
    top = box[1]
    cells = []
    for d in "0123456789":
        img = Image.new("L", (BIG_W, BIG_H), 0)
        draw = ImageDraw.Draw(img)
        b = font.getbbox(d)
        draw.text(((BIG_W - (b[2] - b[0])) // 2 - b[0], -top), d, font=font, fill=255)
        cells.append([[1 if img.getpixel((x, y)) >= 128 else 0 for x in range(BIG_W)]
                      for y in range(BIG_H)])
    return cells


def icon(art):
    rows = [r for r in art.strip("\n").split("\n")]
    w = len(rows[0])
    assert all(len(r) == w for r in rows), art
    return [[1 if c == "#" else 0 for c in r] for r in rows], w, len(rows)


def c_bytes(data, indent, per_line=16):
    return "\n".join(indent + ", ".join("0x%02X" % v for v in data[i:i + per_line]) + ","
                     for i in range(0, len(data), per_line))


def font_block(o, name, chars, bdf_path):
    bdf, cell, ascent = load_bdf(bdf_path)
    missing = [c for c in chars if ord(c) not in bdf]
    assert not missing, (bdf_path, missing)
    cw, ch = cell
    pages = (ch + 7) // 8
    o.append("static const __code uint8_t %s[%d][%d] = {" % (name, len(chars), cw * pages))
    for c in chars:
        data = pack(cell_from_bdf(bdf[ord(c)], cell, ascent), cw, ch)
        o.append("    {" + ", ".join("0x%02X" % v for v in data) + "}, /* U+%04X */" % ord(c))
    o.append("};")
    return cell


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ttf", required=True, help="DejaVuSans-Bold.ttf")
    ap.add_argument("--out", default=os.path.join(ROOT, "src", "ui_font.h"))
    args = ap.parse_args()

    sets = {"t": list(FIXED), "s": list(FIXED)}
    for _, font, text in STRINGS:
        for ch in text:
            if ch not in sets[font]:
                sets[font].append(ch)
    for chars in sets.values():
        assert len(chars) < 255
    index = {k: {c: i for i, c in enumerate(v)} for k, v in sets.items()}

    o = ["/* Generated by tools/gen_ui_font.py. Do not edit. */",
         "/* Text 6x10 and small 5x8: X11 misc-fixed (public domain). Large digits:",
         " * rendered from DejaVu Sans Bold (Bitstream Vera / DejaVu licence). */",
         "#ifndef UI_FONT_INCLUDED", "#define UI_FONT_INCLUDED", "#include <stdint.h>", "",
         "#define UI_END 0xFF",
         "#define UI_BIG_W %d" % BIG_W, "#define UI_BIG_H %d" % BIG_H]
    for name, ch in (("SPACE", " "), ("DOT", "."), ("PERCENT", "%"), ("DEGREE", "°"),
                     ("MINUS", "-"), ("PLUS", "+"), ("COLON", ":"), ("ELLIPSIS", "…"),
                     ("C", "C"), ("SECONDS", "с")):
        o.append("#define UI_G_%s %d" % (name, index["t"][ch]))
    o.append("/* Fixed glyphs share indices in both fonts. */")
    o.append("")
    for i, (name, font, text) in enumerate(STRINGS):
        o.append("#define %s %d /* %s */" % (name, i, text))
    o.append("#define TXT_COUNT %d" % len(STRINGS))
    o.append("")

    cell = font_block(o, "ui_text_font", sets["t"], os.path.join(HERE, "fonts", "6x10.bdf"))
    o.insert(10, "#define UI_TEXT_W %d\n#define UI_TEXT_H %d" % cell)
    o.append("")
    cell = font_block(o, "ui_small_font", sets["s"], os.path.join(HERE, "fonts", "5x8.bdf"))
    o.insert(11, "#define UI_SMALL_W %d\n#define UI_SMALL_H %d" % cell)
    o.append("")

    o.append("static const __code uint8_t ui_big_digits[10][%d] = {" % (BIG_W * 3))
    for c in big_digits(args.ttf):
        o.append("    {")
        o.append(c_bytes(pack(c, BIG_W, BIG_H), "        ", 13))
        o.append("    },")
    o.append("};")
    o.append("")

    for name, art in ICONS.items():
        px, w, h = icon(art)
        o.append("#define UI_ICON_%s_W %d" % (name.upper(), w))
        o.append("#define UI_ICON_%s_H %d" % (name.upper(), h))
        o.append("static const __code uint8_t ui_icon_%s[%d] = {" % (name, w * ((h + 7) // 8)))
        o.append(c_bytes(pack(px, w, h), "    "))
        o.append("};")
    o.append("")

    flat, offsets, fonts = [], [], []
    for _, font, text in STRINGS:
        offsets.append(len(flat))
        fonts.append(1 if font == "s" else 0)
        flat += [index[font][ch] for ch in text] + [0xFF]
    o.append("static const __code uint8_t ui_text_data[%d] = {" % len(flat))
    o.append(c_bytes(flat, "    "))
    o.append("};")
    o.append("static const __code uint16_t ui_text_offset[TXT_COUNT] = {")
    o.append("    " + ", ".join(str(v) for v in offsets) + ",")
    o.append("};")
    o.append("/* 1 = small 5x8 font, 0 = 6x10 text font. */")
    o.append("static const __code uint8_t ui_text_small[TXT_COUNT] = {")
    o.append("    " + ", ".join(str(v) for v in fonts) + ",")
    o.append("};")
    o.append("")
    o.append("#endif")
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(o) + "\n")
    print("text glyphs", len(sets["t"]), "small glyphs", len(sets["s"]), "->", args.out)


if __name__ == "__main__":
    main()
