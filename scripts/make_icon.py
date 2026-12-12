"""Generates assets/icon.png (needs Pillow).

A 64x64 pixel-art icon scaled to 512x512: a loading bar in the style of the game's own
loading screen (white frame, gap, white fill), with speed lines trailing behind it.
"""
import os

from PIL import Image

N = 64
BG = (31, 31, 31, 255)
WHITE = (255, 255, 255, 255)
LIGHT = (176, 176, 176, 255)
DARK = (105, 105, 105, 255)
CLEAR = (0, 0, 0, 0)


def rect(px, x0, y0, x1, y1, color):
    for x in range(x0, x1 + 1):
        for y in range(y0, y1 + 1):
            px[x, y] = color


im = Image.new("RGBA", (N, N), BG)
px = im.load()

# Rounded corners.
corner = [(0, 0), (1, 0), (2, 0), (3, 0), (0, 1), (1, 1), (0, 2), (0, 3)]
for cx, cy, dx, dy in [(0, 0, 1, 1), (N - 1, 0, -1, 1), (0, N - 1, 1, -1), (N - 1, N - 1, -1, -1)]:
    for x, y in corner:
        px[cx + dx * x, cy + dy * y] = CLEAR

# Loading bar: 2px white frame, 2px gap, full white fill. Columns 23..58, rows 26..37.
x0, x1, y0, y1 = 23, 58, 26, 37
rect(px, x0, y0, x1, y0 + 1, WHITE)
rect(px, x0, y1 - 1, x1, y1, WHITE)
rect(px, x0, y0, x0 + 1, y1, WHITE)
rect(px, x1 - 1, y0, x1, y1, WHITE)
rect(px, x0 + 4, y0 + 4, x1 - 4, y1 - 4, WHITE)

# Speed lines ending 3px before the frame; together with the bar they span columns 5..58.
for (top, bottom), start, color in [((27, 28), 11, DARK), ((31, 32), 5, LIGHT), ((35, 36), 13, DARK)]:
    rect(px, start, top, 19, bottom, color)

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "icon.png")
im.resize((512, 512), Image.NEAREST).save(out, optimize=True)
print(os.path.normpath(out))
