from pathlib import Path
import struct
import io
import numpy as np
from PIL import Image

SRC = Path(r"E:\Downloads\yusif-alomeri-dota-emoticons-icon-circle.jpg")
OUT_ICO = Path(r"e:\cv\Map Drawer\assets\app_icon.ico")
PREVIEW = Path(r"C:\Users\PC\.gemini\antigravity\brain\cd1dbaf5-5431-43c1-a61c-501aaee6ca41\scratch\icon_preview.png")

if not SRC.exists():
    raise FileNotFoundError(f"Source icon image not found: {SRC}")

im = Image.open(SRC).convert("RGB")
arr = np.array(im, dtype=np.float64)
h, w, _ = arr.shape

# Identify foreground vs white background using luminance and saturation
# The artwork is strictly dark red / charcoal inside a crisp circle on pure white.
min_ch = arr.min(axis=2)
max_ch = arr.max(axis=2)
fg_mask = (max_ch < 235) | ((max_ch - min_ch) > 25)

ys, xs = np.where(fg_mask)
x0, x1 = int(xs.min()), int(xs.max())
y0, y1 = int(ys.min()), int(ys.max())

# Fit exact ellipse parameters to the foreground bounding box
cx = (x0 + x1) / 2.0
cy = (y0 + y1) / 2.0
rx = (x1 - x0 + 1) / 2.0
ry = (y1 - y0 + 1) / 2.0

# Crop slightly around circle and normalize into a clean square with 1.5% transparent pad
side = int(round(max(rx, ry) * 2.0))
pad = max(2, int(round(side * 0.015)))
canvas_sz = side + 2 * pad

# Compute elliptical normalized distance in source space
yy, xx = np.mgrid[0:h, 0:w]
# Shrink radius by 0.6 px to cleanly clip any JPEG white compression fringe
ell_r = np.sqrt(((xx - cx) / (rx - 0.35))**2 + ((yy - cy) / (ry - 0.35))**2)

# Smooth 1.5-pixel anti-aliased alpha ramp right on the boundary
pixel_step = 1.0 / min(rx, ry)
alpha = np.clip((1.0 + 0.5 * pixel_step - ell_r) / (1.5 * pixel_step), 0.0, 1.0)

# Also remove any white background bleed on partial edge pixels:
# Pixel = a * FG + (1 - a) * 255  =>  FG = clamp((Pixel - (1 - a)*255) / max(a, 0.15))
rgb = arr.copy()
edge = (alpha > 0.0) & (alpha < 0.999)
a3 = np.maximum(alpha[edge, None], 0.25)
rgb[edge] = np.clip((rgb[edge] - (1.0 - alpha[edge, None]) * 255.0) / a3, 0.0, 255.0)

rgba = np.zeros((h, w, 4), dtype=np.uint8)
rgba[:, :, :3] = np.round(rgb).astype(np.uint8)
rgba[:, :, 3] = np.round(alpha * 255.0).astype(np.uint8)

# Crop exact artwork circle region and place centered into square RGBA image
crop_x0 = max(0, int(np.floor(cx - rx)))
crop_y0 = max(0, int(np.floor(cy - ry)))
crop_x1 = min(w, int(np.ceil(cx + rx)) + 1)
crop_y1 = min(h, int(np.ceil(cy + ry)) + 1)

cropped = Image.fromarray(rgba[crop_y0:crop_y1, crop_x0:crop_x1], mode="RGBA")
cw, ch = cropped.size
sq_side = max(cw, ch) + 2 * pad
square = Image.new("RGBA", (sq_side, sq_side), (0, 0, 0, 0))
square.paste(cropped, ((sq_side - cw) // 2, (sq_side - ch) // 2), cropped)

# Build multi-resolution ICO:
# Classic Windows BMP/DIB (32bpp BGRA + 1bpp AND mask) for sizes <= 128 for universal Win32 compatibility,
# and PNG payload for 256x256 (standard Vista+ icon format).
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]

def make_bmp_entry(img: Image.Image) -> bytes:
    sw, sh = img.size
    data = np.array(img, dtype=np.uint8)
    # BMP stores bottom-up BGRA
    bgra = data[::-1, :, [2, 1, 0, 3]].tobytes()
    # 1bpp AND mask, rows padded to 32-bit DWORD boundary
    row_bytes = ((sw + 31) // 32) * 4
    and_mask = bytearray(row_bytes * sh)
    alpha_flipped = data[::-1, :, 3]
    for row in range(sh):
        for col in range(sw):
            if alpha_flipped[row, col] == 0:
                and_mask[row * row_bytes + (col >> 3)] |= (0x80 >> (col & 7))
    # BITMAPINFOHEADER (40 bytes), height is doubled (XOR + AND)
    bih = struct.pack("<IIIHHIIIIII", 40, sw, sh * 2, 1, 32, 0, len(bgra) + len(and_mask), 0, 0, 0, 0)
    return bih + bgra + bytes(and_mask)

entries = []
for sz in sizes:
    resized = square.resize((sz, sz), Image.Resampling.LANCZOS)
    if sz >= 64:
        buf = io.BytesIO()
        resized.save(buf, format="PNG")
        payload = buf.getvalue()
    else:
        payload = make_bmp_entry(resized)
    entries.append((sz, payload))

header = struct.pack("<HHH", 0, 1, len(entries))
dir_entries = bytearray()
offset = 6 + 16 * len(entries)
for sz, payload in entries:
    bw = 0 if sz >= 256 else sz
    bh = 0 if sz >= 256 else sz
    dir_entries += struct.pack("<BBBBHHII", bw, bh, 0, 0, 1, 32, len(payload), offset)
    offset += len(payload)

OUT_ICO.write_bytes(header + bytes(dir_entries) + b"".join(p for _, p in entries))

# Save visual verification sheet on dark, mid, and white backgrounds
sheet = Image.new("RGBA", (620, 220), (30, 30, 30, 255))
# Left: dark bg, Mid: checkerboard, Right: white bg
for x in range(200, 420):
    for y in range(220):
        c = 180 if ((x // 10) + (y // 10)) % 2 == 0 else 120
        sheet.putpixel((x, y), (c, c, c, 255))
for x in range(420, 620):
    for y in range(220):
        sheet.putpixel((x, y), (245, 245, 245, 255))

for idx, bx in enumerate([20, 230, 440]):
    p128 = square.resize((128, 128), Image.Resampling.LANCZOS)
    p32 = square.resize((32, 32), Image.Resampling.LANCZOS)
    p16 = square.resize((16, 16), Image.Resampling.LANCZOS)
    sheet.alpha_composite(p128, (bx, 20))
    sheet.alpha_composite(p32, (bx + 135, 20))
    sheet.alpha_composite(p16, (bx + 135, 65))

sheet.save(PREVIEW)
print(f"Generated {OUT_ICO} ({OUT_ICO.stat().st_size} bytes) with sizes {sizes}")
