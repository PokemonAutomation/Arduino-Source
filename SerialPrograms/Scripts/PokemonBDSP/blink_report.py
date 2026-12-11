#!/usr/bin/env python3
"""Draw a blink recovery record as a timeline, and list where the state and blinks disagree.

    python blink_report.py <BlinkRecovery record folder> [seconds per row]

Writes <folder>/report.png and prints a disagreement list. Per watcher, each row shows:
    grey curve      blink depth per frame (how far the match fell below resting)
    orange line     the threshold the program read blinks with
    green ticks     blinks the program extracted (tall = Double)
    blue ticks      blinks the saved state predicts (only if the record has a state)
    red             a disagreement: predicted but not seen, seen but not predicted,
                    or the wrong single/double
Read a red mark against the grey curve: a missing dip means the eye really did not
blink visibly; a shallow dip under the orange line means the threshold missed it; a dip
with no prediction means an invented blink.
"""
import os
import sys

import cv2
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blink_common import load_summary, load_matches, load_streams, depths, tick_layout, predict

folder = sys.argv[1]
row_seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0
PX_PER_S = 20
STRIP = 110
GAP = 18

summary = load_summary(folder)
labels = summary['labels']
period = summary['period_seconds']
origin_ms = summary['origin_epoch_ms']
streams = load_streams(folder, labels)

series = []
for label in labels:
    ms, m = load_matches(folder, label)
    if origin_ms == 0 and len(ms):
        origin_ms = int(ms[0])
    d, resting = depths(m, ms)
    series.append(((ms - origin_ms) / 1000.0, d, resting))

earliest, phases, ticks = tick_layout(streams, period)
last_tick = max([max(t) for t in ticks if t] + [0]) + 3

predicted = None
if summary['state'] and summary['slots'] and len(summary['slots']) == len(labels) and period > 0:
    predicted = predict(summary['state'], summary['slots'], summary['humanoids'], last_tick)

# Disagreements, in the solver's own tick numbering.
print('outcome:', summary.get('outcome'), '|', summary.get('reason'))
print('state (%s):' % summary.get('state_kind'), summary.get('state'), 'slots', summary['slots'],
      'humanoids', summary['humanoids'], 'period %.4f' % period)
for w, label in enumerate(labels):
    th = summary['thresholds'][w] if w < len(summary['thresholds']) else float('nan')
    print('%s: resting %.4f, threshold %.4f, %d blinks read' % (label, series[w][2], th, len(streams[w])))
marks = [[] for _ in labels]     # (seconds, kind) per watcher
if predicted is not None:
    for w, label in enumerate(labels):
        seen = {t: typ for t, (_, typ) in zip(ticks[w], streams[w])}
        want = predicted[summary['slots'][w]]
        lo = min(ticks[w]) if ticks[w] else 0
        hi = max(ticks[w]) if ticks[w] else -1
        for tick in range(0, last_tick + 1):
            if tick > hi + 1:
                break
            t = earliest + (tick + phases[w]) * period
            s, p = seen.get(tick), want.get(tick)
            if s is None and p is None:
                continue
            if s is not None and p is not None and s == p:
                continue
            if s is None:
                what = 'predicted %s, saw none' % p
            elif p is None:
                what = 'saw %s, predicted none' % s
            else:
                what = 'saw %s, predicted %s' % (s, p)
            # depth at that moment, to tell a shallow miss from no dip at all
            secs, d, _ = series[w]
            near = (secs > t - 0.5) & (secs < t + 0.5)
            if not near.any():
                continue    # nothing was recorded there (before trimming, or after the end)
            peak = float(d[near].max())
            print('  %s tick %d (~%.1fs): %s   [deepest dip within 0.5s: %.3f]' % (label, tick, t, what, peak))
            marks[w].append((t, what))

# Draw.
end = max([s[0][-1] for s in series if len(s[0])] + [1.0])
rows = int(np.ceil(end / row_seconds))
width = int(row_seconds * PX_PER_S) + 60
block = len(labels) * STRIP + GAP
img = np.full((rows * block + 10, width, 3), 255, np.uint8)
for r in range(rows):
    t0 = r * row_seconds
    for w, label in enumerate(labels):
        top = r * block + w * STRIP
        secs, d, _ = series[w]
        th = summary['thresholds'][w] if w < len(summary['thresholds']) else 0.1
        scale = max(0.3, th * 3)
        def X(t): return 50 + int((t - t0) * PX_PER_S)
        def Y(v): return top + STRIP - 8 - int(min(v, scale) / scale * (STRIP - 30))
        cv2.putText(img, label[:6], (2, top + 14), 0, 0.4, (0, 0, 0), 1)
        cv2.putText(img, '%ds' % t0, (2, top + 30), 0, 0.35, (120, 120, 120), 1)
        for s in range(int(row_seconds) + 1):
            if s % 10 == 0:
                cv2.line(img, (X(t0 + s), top + 18), (X(t0 + s), top + STRIP - 8), (235, 235, 235), 1)
        sel = (secs >= t0) & (secs < t0 + row_seconds)
        pts = np.array([[X(t), Y(v)] for t, v in zip(secs[sel], d[sel])], np.int32)
        if len(pts) > 1:
            cv2.polylines(img, [pts], False, (140, 140, 140), 1)
        cv2.line(img, (50, Y(th)), (width - 10, Y(th)), (0, 140, 255), 1)
        for (t, typ) in streams[w]:
            if t0 <= t < t0 + row_seconds:
                cv2.line(img, (X(t), top + 18), (X(t), top + (34 if typ == 'Double' else 26)), (0, 160, 0), 2)
        if predicted is not None:
            for tick, typ in predicted[summary['slots'][w]].items():
                t = earliest + (tick + phases[w]) * period
                if t0 <= t < t0 + row_seconds:
                    cv2.line(img, (X(t), top + 36), (X(t), top + (52 if typ == 'Double' else 44)), (200, 80, 0), 2)
        for t, what in marks[w]:
            if t0 <= t < t0 + row_seconds:
                cv2.rectangle(img, (X(t) - 4, top + 14), (X(t) + 4, top + STRIP - 6), (0, 0, 230), 1)
out = os.path.join(folder, 'report.png')
cv2.imwrite(out, img)
print('wrote', out)
