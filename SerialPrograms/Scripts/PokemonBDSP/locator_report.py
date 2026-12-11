#!/usr/bin/env python3
"""Replay an eye locator dump and draw what it saw.

    python locator_report.py <EyeLocator dump>/<label>

Needs "Save eye locator crops" on in Game Settings. Uses the Python port of the locator in
eyeloc.py, which must be kept in step with the C++.

Writes <folder>/locator_report.png:
    top         the reference frame (2x), its change-threshold map, and the located eye
                (green: blink area, yellow: grown template box) if one was found
    timeline    pixels over threshold per frame, with each event's span: green = counted
                as a blink, orange = too long, grey = rejected (scene change or too thin)
    bottom      for each event's strongest frame: aligned centre, its residual, the mask

and prints every event and place. A real blink that never shows in the timeline means the
change thresholds are too high for this scene; one that shows but is rejected says which
rule did it.
"""
import glob
import os
import re
import sys

import cv2
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from eyeloc import EyeLocator, Config

folder = sys.argv[1]


def load(phase):
    items = []
    for f in glob.glob(os.path.join(folder, phase + '-*.png')):
        ms = int(re.search(r'-(\d+)\.png$', f).group(1))
        items.append((ms, cv2.cvtColor(cv2.imread(f), cv2.COLOR_BGR2GRAY)))
    return sorted(items, key=lambda t: t[0])


ref, det = load('ref'), load('det')
if not ref:
    sys.exit('no ref-*.png in ' + folder)
cfg = Config()
loc = EyeLocator(cfg)
for _, g in ref:
    loc.add_reference(g)
err = loc.finish_reference()
if err:
    sys.exit('reference failed: ' + err)

flagged = []          # (ms, pixels over threshold after the component filters)
frames = {}           # ms -> (core, residual, mask)
for ms, g in det:
    core = loc.align(g)
    if core is not None:
        d = cv2.absdiff(core, loc.median).astype(np.float32)
        mask = ((d > loc.threshold).astype(np.uint8) * 255)
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, np.ones((2, 2), np.uint8))
        flagged.append((ms, int((mask > 0).sum())))
        frames[ms] = (core.copy(), d, mask)
    if loc.add_frame(g, ms):
        break
if loc.open:
    loc.close()

print('reference frames %d, detection frames %d, threshold median %.1f'
      % (len(ref), len(det), float(np.median(loc.threshold))))
for e in loc.events:
    start, end, rect, valid, too_long = e
    print('  event %6d-%6d ms  rect %s  %s' % (start, end, rect,
          'scene change' if not valid else 'too long' if too_long else 'blink'))
print('places:', loc.places)
print('located:', loc.located, 'blink area:', getattr(loc, 'blink', None))

S = 2
refimg = cv2.cvtColor(cv2.resize(loc.reference, None, fx=S * 2, fy=S * 2, interpolation=0), cv2.COLOR_GRAY2BGR)
if getattr(loc, 'blink', None):
    for r, col in ((loc.blink, (0, 200, 0)), (loc.located, (0, 220, 220))):
        cv2.rectangle(refimg, (r[0] * S * 2, r[1] * S * 2), ((r[0] + r[2]) * S * 2, (r[1] + r[3]) * S * 2), col, 1)
thr = np.clip(loc.threshold / max(1.0, float(loc.threshold.max())) * 255, 0, 255).astype(np.uint8)
thrimg = cv2.applyColorMap(cv2.resize(thr, None, fx=S * 2, fy=S * 2, interpolation=0), cv2.COLORMAP_VIRIDIS)
top = np.hstack([refimg, np.full((refimg.shape[0], 10, 3), 255, np.uint8),
                 cv2.copyMakeBorder(thrimg, 0, refimg.shape[0] - thrimg.shape[0], 0, 0, cv2.BORDER_CONSTANT, value=(255, 255, 255))])

W, H = 1200, 160
tl = np.full((H, W, 3), 255, np.uint8)
if flagged:
    t_end = max(flagged[-1][0], 1)
    peak = max(1, max(c for _, c in flagged))
    X = lambda ms: int(ms / t_end * (W - 20)) + 10
    for start, end, rect, valid, too_long in loc.events:
        col = (190, 190, 190) if not valid else (0, 150, 255) if too_long else (120, 220, 120)
        cv2.rectangle(tl, (X(start), 5), (max(X(end), X(start) + 2), H - 20), col, -1)
    pts = np.array([[X(ms), H - 20 - int(c / peak * (H - 30))] for ms, c in flagged], np.int32)
    cv2.polylines(tl, [pts], False, (60, 60, 60), 1)
    cv2.putText(tl, '0s', (10, H - 5), 0, 0.4, (0, 0, 0), 1)
    cv2.putText(tl, '%.1fs' % (t_end / 1000), (W - 60, H - 5), 0, 0.4, (0, 0, 0), 1)

tiles = []
for start, end, rect, valid, too_long in loc.events:
    cand = [(ms, frames[ms]) for ms in frames if start <= ms <= end]
    if not cand:
        continue
    ms, (core, d, mask) = max(cand, key=lambda kv: int((kv[1][2] > 0).sum()))
    z = 6
    a = cv2.cvtColor(cv2.resize(core, None, fx=z, fy=z, interpolation=0), cv2.COLOR_GRAY2BGR)
    b = cv2.applyColorMap(cv2.resize(np.clip(d * 4, 0, 255).astype(np.uint8), None, fx=z, fy=z, interpolation=0), cv2.COLORMAP_INFERNO)
    c = cv2.cvtColor(cv2.resize(mask, None, fx=z, fy=z, interpolation=0), cv2.COLOR_GRAY2BGR)
    t = np.hstack([a, b, c])
    cap = np.full((22, t.shape[1], 3), 255, np.uint8)
    cv2.putText(cap, '%d ms  %s' % (ms, 'scene' if not valid else 'long' if too_long else 'blink'), (3, 15), 0, 0.45, (0, 0, 0), 1)
    tiles.append(np.vstack([cap, t]))

parts = [top, np.full((10, top.shape[1], 3), 255, np.uint8)]
width = max(W, top.shape[1], max([t.shape[1] for t in tiles] + [0]))
def pad(im):
    return cv2.copyMakeBorder(im, 0, 0, 0, width - im.shape[1], cv2.BORDER_CONSTANT, value=(255, 255, 255))
img = np.vstack([pad(top), pad(np.full((10, 10, 3), 255, np.uint8)), pad(tl)] + [pad(t) for t in tiles])
out = os.path.join(folder, 'locator_report.png')
cv2.imwrite(out, img)
print('wrote', out)
