"""Generates assets/icon.png: a 32x32 pixel-art icon scaled to 512x512 (needs Pillow)."""
import os

from PIL import Image

N = 32
BG = (24, 26, 31, 255)
FRAME = (58, 62, 71, 255)
FILL = (74, 222, 128, 255)
FILL_HI = (134, 239, 172, 255)
WHITE = (240, 242, 245, 255)
CLEAR = (0, 0, 0, 0)

im = Image.new("RGBA", (N, N), BG)
px = im.load()

# Rounded corners: cut 3 pixels at each corner.
for cx, cy, dx, dy in [(0, 0, 1, 1), (N - 1, 0, -1, 1), (0, N - 1, 1, -1), (N - 1, N - 1, -1, -1)]:
    for x, y in [(0, 0), (1, 0), (0, 1)]:
        px[cx + dx * x, cy + dy * y] = CLEAR


def chevron(x0):
    """One '>' with a 3-pixel stroke, rows 6..14."""
    for i in range(5):
        for t in range(3):
            px[x0 + i + t, 6 + i] = WHITE
            px[x0 + i + t, 14 - i] = WHITE


# Double chevron, centred horizontally.
chevron(9)
chevron(16)

# Progress bar frame: columns 5..26, rows 19..25.
for x in range(5, 27):
    px[x, 19] = FRAME
    px[x, 25] = FRAME
for y in range(19, 26):
    px[5, y] = FRAME
    px[26, y] = FRAME

# Four filled segments, 3 wide with 2-pixel gaps; top row lighter.
for x in range(7, 25):
    if (x - 7) % 5 >= 3:
        continue
    for y in range(21, 24):
        px[x, y] = FILL_HI if y == 21 else FILL

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "icon.png")
im.resize((512, 512), Image.NEAREST).save(out, optimize=True)
print(os.path.normpath(out))
