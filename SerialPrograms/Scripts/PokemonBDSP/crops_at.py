#!/usr/bin/env python3
"""Show the saved watcher crops around a moment, to see what a blink (or a misread) looked like.

    python crops_at.py <record folder> <label> <seconds from origin> [half window, default 0.6]

Needs the record to have been made with "Save blink watcher crops" on. Writes
<folder>/crops_<label>_<seconds>.png: every frame in the window, 4x scale, captioned with
its time and match score; frames whose depth is over the threshold are outlined red.
Seconds are on the same scale as blink_report.py's timeline and its disagreement list.
"""
import glob
import os
import sys

import cv2
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blink_common import load_summary, load_matches, depths

folder, label, at = sys.argv[1], sys.argv[2], float(sys.argv[3])
half = float(sys.argv[4]) if len(sys.argv) > 4 else 0.6

summary = load_summary(folder)
origin = summary['origin_epoch_ms']
ms, m = load_matches(folder, label)
if origin == 0 and len(ms):
    origin = int(ms[0])
d, resting = depths(m, ms)
w = summary['labels'].index(label)
threshold = summary['thresholds'][w] if w < len(summary['thresholds']) else 0.1

lo, hi = origin + int((at - half) * 1000), origin + int((at + half) * 1000)
files = []
for f in glob.glob(os.path.join(folder, 'crops', label, '*.png')):
    t = int(os.path.splitext(os.path.basename(f))[0])
    if lo <= t <= hi:
        files.append((t, f))
files.sort()
if not files:
    sys.exit('no crops in that window - was "Save blink watcher crops" on?')

tiles = []
for t, f in files:
    im = cv2.resize(cv2.imread(f), None, fx=4, fy=4, interpolation=cv2.INTER_NEAREST)
    i = int(np.argmin(np.abs(ms - t)))
    over = d[i] > threshold
    cap = np.full((30, im.shape[1], 3), 255, np.uint8)
    cv2.putText(cap, '%.2fs' % ((t - origin) / 1000), (2, 12), 0, 0.4, (0, 0, 0), 1)
    cv2.putText(cap, 'm %.3f d %.3f' % (m[i], d[i]), (2, 26), 0, 0.4, (0, 0, 200) if over else (0, 0, 0), 1)
    tile = np.vstack([im, cap])
    if over:
        cv2.rectangle(tile, (0, 0), (tile.shape[1] - 1, tile.shape[0] - 1), (0, 0, 230), 2)
    tiles.append(tile)
per_row = 8
h, wd = tiles[0].shape[:2]
while len(tiles) % per_row:
    tiles.append(np.full((h, wd, 3), 255, np.uint8))
sheet = np.vstack([np.hstack(tiles[i:i + per_row]) for i in range(0, len(tiles), per_row)])
out = os.path.join(folder, 'crops_%s_%.1f.png' % (label, at))
cv2.imwrite(out, sheet)
print('wrote', out, '(%d frames, resting %.3f, threshold %.3f)' % (len(files), resting, threshold))
