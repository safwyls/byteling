"""Crops a GPT background to the scene strip (horizon found from the moss line) and maps it to the
160x58 grid, written at 320x116.  Usage: import_background.py src.png out.png [--stars]  (--stars for night)"""
import sys, numpy as np
from scipy import ndimage
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
im = Image.open(src).convert('RGB'); a = np.array(im).astype(int)
# horizon = the bright moss line: the row with the most mint pixels
mint = (a[..., 1] > 180) & (a[..., 0] < 140) & (a[..., 2] > 120) & (a[..., 2] < 220)
hz = int(np.argmax(mint.sum(1))) if len(sys.argv) < 4 or not sys.argv[3].isdigit() else int(sys.argv[3])
k = im.width / 320
top = round(hz - 84 * k)
strip = im.crop((0, top, im.width, top + round(116 * k)))
small = strip.resize((160, 58), Image.BOX)
# the moss line and sprouts are thinner than one game pixel; keep them where they cover enough
sa = np.array(strip).astype(int)
sm = (sa[..., 1] > 180) & (sa[..., 0] < 140) & (sa[..., 2] > 120) & (sa[..., 2] < 220)
cov = np.array(Image.fromarray((sm * 255).astype(np.uint8)).resize((160, 58), Image.BOX)) / 255
mc = np.median(sa[sm], 0).astype(np.uint8) if sm.any() else None
sn = np.array(small)
if mc is not None: cov[:41] = 0; sn[cov >= 0.3] = mc   # horizon and ground only
# stars: tiny bright points in the sky, kept where they cover enough of a game pixel
lum = sa.sum(2) / 3
st = (lum > ndimage.median_filter(lum, size=15) + 22) & ~sm
st[int(84 * k) - 4:] = False
scov = np.array(Image.fromarray((st * 255).astype(np.uint8)).resize((160, 58), Image.BOX)) / 255
if "--stars" in sys.argv:          # night only: tiny bright points in the sky
    for (y, x) in zip(*np.nonzero(scov >= 0.15)):
        blk = sa[int(y * k * 2):int((y + 1) * k * 2), int(x * k * 2):int((x + 1) * k * 2)]
        sn[y, x] = blk.reshape(-1, 3)[blk.reshape(-1, 3).sum(1).argmax()]
small = Image.fromarray(sn)
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from import_sheet import quantize
px = np.array(small).reshape(-1, 3)
small = Image.fromarray(quantize(px, 32).reshape(58, 160, 3))
small.resize((320, 116), Image.NEAREST).save(out)
print('horizon row', hz, 'crop top', top, 'k', round(k, 2))
