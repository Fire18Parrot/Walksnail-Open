#!/usr/bin/env python3
"""avframes.py STREAM.bin OUT_PREFIX -- split an avlive AVF0 stream, save the mean of the last frames as PNG,
and print quality metrics: frame-to-frame noise (mean |diff| of consecutive frames), horizontal gradient
(detail), and contrast (std)."""
import struct, sys
import numpy as np
from PIL import Image
d = open(sys.argv[1], 'rb').read(); fr = []; i = 0
while True:
    i = d.find(b'AVF', i)
    if i < 0 or i + 8 > len(d): break
    w, h = struct.unpack_from('<HH', d, i + 4); n = w * h
    if i + 8 + n > len(d): break
    fr.append(np.frombuffer(d, np.uint8, n, i + 8).reshape(h, w).astype(np.float32)); i += 8 + n
fr = [f for f in fr if f.shape == fr[-1].shape]
last = fr[len(fr) // 3:]                       # skip acquisition
noise = np.mean([np.abs(a - b).mean() for a, b in zip(last, last[1:])])
mean = np.mean(last, 0)
grad = np.abs(np.diff(mean, axis=1)).mean()
print(f'{sys.argv[1]}: {len(fr)} frames {fr[-1].shape[1]}x{fr[-1].shape[0]}  noise {noise:.2f}  gradient(avg img) {grad:.2f}  contrast {mean.std():.1f}')
Image.fromarray(np.clip(last[-1], 0, 255).astype(np.uint8)).resize((fr[-1].shape[1] * 960 // fr[-1].shape[1], 480), Image.NEAREST).save(sys.argv[2] + '_last.png')
Image.fromarray(np.clip(mean, 0, 255).astype(np.uint8)).resize((960, 480), Image.BILINEAR).save(sys.argv[2] + '_mean.png')
