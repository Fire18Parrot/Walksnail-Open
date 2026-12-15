# srgif.py OUT.gif A.npz [B.npz ...]: side-by-side live | stacked GIF from srrec SAVE files (both fields interleaved)
import sys, numpy as np
from PIL import Image, ImageDraw
out, srcs = sys.argv[1], sys.argv[2:]
frames = []
for p in srcs:
    d = np.load(p); L, R = d['live'], d['rec']
    lo, hi = np.percentile(R[20:, :, 24:], 1), np.percentile(R[20:, :, 24:], 99)
    for f in range(20, len(L) - 1, 2):                     # one frame = two consecutive fields interleaved
        def il(a):
            m = np.empty((480, a.shape[2] - 24)); m[0::2] = a[f, :, 24:]; m[1::2] = a[f + 1, :, 24:]; return m
        tiles = [np.clip((il(x) - lo) / (hi - lo), 0, 1) for x in (L, R)]
        big = np.hstack([tiles[0], np.ones((480, 3)), tiles[1]])
        im = Image.fromarray((big * 255).astype(np.uint8)).resize((2 * 336 + 6, 360), Image.BICUBIC)
        dr = ImageDraw.Draw(im); dr.text((6, 4), 'live (avlive)', fill=255); dr.text((348, 4), 'keyframe stack', fill=255)
        frames.append(im.convert('P', palette=Image.ADAPTIVE, colors=64))
frames[0].save(out, save_all=True, append_images=frames[1:], duration=33, loop=0, optimize=True)
print(out, len(frames), 'frames')
