#!/usr/bin/env python3
"""Turn build/preview/*.pbm (from `make preview`) into an enlarged PNG sheet
that looks like the blue 128x32 OLED."""
import glob
import os
import sys

from PIL import Image, ImageDraw

SCALE, GAP = 4, 24
ON, OFF, BG = (80, 190, 255), (8, 14, 24), (235, 235, 235)


def load(path):
    with open(path) as f:
        tokens = f.read().split()
    w, h = int(tokens[1]), int(tokens[2])
    bits = tokens[3:]
    img = Image.new("RGB", (w * SCALE, h * SCALE), OFF)
    d = ImageDraw.Draw(img)
    for y in range(h):
        for x in range(w):
            if bits[y * w + x] == "1":
                d.rectangle([x * SCALE, y * SCALE, x * SCALE + SCALE - 2, y * SCALE + SCALE - 2],
                            fill=ON)
    return img


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else "build/preview"
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(folder, "screens.png")
    frames = [load(p) for p in sorted(glob.glob(os.path.join(folder, "*.pbm")))]
    cols = 2
    rows = (len(frames) + cols - 1) // cols
    fw, fh = frames[0].size
    sheet = Image.new("RGB", (cols * fw + (cols + 1) * GAP, rows * fh + (rows + 1) * GAP), BG)
    for i, fr in enumerate(frames):
        sheet.paste(fr, (GAP + (i % cols) * (fw + GAP), GAP + (i // cols) * (fh + GAP)))
    sheet.save(out)
    print(out)


if __name__ == "__main__":
    main()
