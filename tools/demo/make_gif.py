#!/usr/bin/env python3
"""Turn the frames recorded by demo.cpp into an animated GIF that looks like the OLED.

usage: make_gif.py <dir with frames.bin + captions.tsv> <out.gif>
Needs Pillow (pip install pillow).
"""
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

W, H = 128, 64
SCALE = 4             # each OLED pixel becomes a 4x4 dot (3x3 lit + 1 px gap)
STEP_MS = 50          # sample the recording at up to 20 frames per second
PAD = 14              # bezel around the screen
CAPTION_H = 30

BEZEL = (24, 26, 30)
SCREEN_OFF = (6, 8, 12)
PIXEL_ON = (170, 225, 255)    # pale blue, like an SH1106 "white/blue" module
PIXEL_DIM = (20, 30, 40)       # unlit dots, faintly visible
TEXT = (200, 205, 215)


def read_frames(path):
    data = open(path, "rb").read()
    rec = 4 + 1024
    out = []
    for i in range(0, len(data) - rec + 1, rec):
        (ms,) = struct.unpack_from("<I", data, i)
        out.append((ms, data[i + 4:i + rec]))
    return out


def read_captions(path):
    caps = []
    for line in open(path, encoding="utf-8"):
        ms, _, text = line.rstrip("\n").partition("\t")
        caps.append((int(ms), text))
    return caps


def caption_at(caps, ms):
    text = ""
    for t, c in caps:
        if t <= ms:
            text = c
        else:
            break
    return text


def font(size):
    for name in ("DejaVuSans.ttf", "Arial.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf",
                 "/System/Library/Fonts/Helvetica.ttc"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size=size)


def main():
    src, out = sys.argv[1], sys.argv[2]
    frames = read_frames(src + "/frames.bin")
    caps = read_captions(src + "/captions.tsv")
    if not frames:
        sys.exit("no frames recorded")

    # Fixed-rate sampling: the newest frame at each step; merge repeats into one longer frame.
    seq = []  # [buffer, caption, duration]
    fi = 0
    end = frames[-1][0] + 600
    for t in range(frames[0][0], end, STEP_MS):
        while fi + 1 < len(frames) and frames[fi + 1][0] <= t:
            fi += 1
        buf, cap = frames[fi][1], caption_at(caps, t)
        if seq and seq[-1][0] == buf and seq[-1][1] == cap:
            seq[-1][2] += STEP_MS
        else:
            seq.append([buf, cap, STEP_MS])

    sw, sh = W * SCALE, H * SCALE
    iw, ih = sw + 2 * PAD, sh + 2 * PAD + CAPTION_H
    f = font(15)
    palette = [BEZEL, SCREEN_OFF, PIXEL_DIM, PIXEL_ON, TEXT]
    flat = [c for rgb in palette for c in rgb] + [0] * (768 - 3 * len(palette))

    images, durations = [], []
    for buf, cap, dur in seq:
        img = Image.new("P", (iw, ih), 0)
        img.putpalette(flat)
        d = ImageDraw.Draw(img)
        d.rounded_rectangle([PAD - 4, PAD - 4, PAD + sw + 3, PAD + sh + 3], radius=6, fill=1)
        for y in range(H):
            row = (y // 8) * W
            bit = 1 << (y % 8)
            for x in range(W):
                on = buf[row + x] & bit
                x0, y0 = PAD + x * SCALE, PAD + y * SCALE
                d.rectangle([x0, y0, x0 + SCALE - 2, y0 + SCALE - 2], fill=3 if on else 2)
        if cap:
            d.text((iw // 2, PAD + sh + PAD // 2 + CAPTION_H // 2), cap, fill=4, font=f, anchor="mm")
        images.append(img)
        durations.append(dur)

    images[0].save(out, save_all=True, append_images=images[1:], duration=durations, loop=0,
                   optimize=False, disposal=1)
    total = sum(durations) / 1000
    print("%s: %d frames, %.1f s" % (out, len(images), total))


if __name__ == "__main__":
    main()
