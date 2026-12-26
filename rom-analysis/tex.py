"""Natsume tex/char images -> PNG.
usage: python -I tex.py <in.tex|in.char> <out.png>
Header: "tex\\0", u16 0, u16 fmt, u16 w, u16 h, u32 0x28, u32 palette bytes a bank, u32 banks, u32 pix_off, u32 pix_size, ...
  .tex w/h are DS texture sizes (8<<n), linear; .char w/h are pixels, stored as 8x8 tiles.
fmt = NDS texture format: 1 A3I5, 2 I2, 3 I4, 4 I8, 5 4x4 compressed, 6 A5I3."""
import sys, struct
import numpy as np
from PIL import Image

def decode(d, bank=0, clear=False):
    """clear: colour 0 becomes transparent"""
    fmt, w, h, po, nc, nb, px, ps = struct.unpack_from('<3H5I', d, 6)
    tiled = w >= 16
    if not tiled: w, h = 8 << w, 8 << h
    pal = np.frombuffer(d, '<u2', (px - po) // 2, po)[bank * nc // 2:].astype(int)
    raw = np.frombuffer(d, 'u1', ps, px)
    rgb = np.zeros((max(256, len(pal)), 4), 'u1')
    for i in range(3): rgb[:len(pal), i] = ((pal >> (5 * i)) & 31) * 255 // 31
    rgb[:, 3] = 255
    a = None
    if fmt == 2: ix = np.stack([raw >> s & 3 for s in (0, 2, 4, 6)], 1).ravel()
    elif fmt == 3: ix = np.stack([raw & 15, raw >> 4], 1).ravel()
    elif fmt == 4: ix = raw
    elif fmt == 1: ix = raw & 31; a = (raw >> 5) * 255 // 7
    elif fmt == 6: ix = raw & 7; a = (raw >> 3) * 255 // 31
    else: raise ValueError(f'format {fmt} not handled')
    im = rgb[ix].copy()
    if a is not None: im[:, 3] = a
    elif clear: im[ix[:len(im)] == 0, 3] = 0
    n = min(len(im), w * h); full = np.zeros((w * h, 4), 'u1'); full[:n] = im[:n]
    if tiled: full = full.reshape(h // 8, w // 8, 8, 8, 4).swapaxes(1, 2)
    return Image.fromarray(full.reshape(h, w, 4), 'RGBA')

if __name__ == '__main__': decode(open(sys.argv[1], 'rb').read()).save(sys.argv[2])
