#!/usr/bin/env python3
"""Shared helpers for reading the BDSP blink recovery records the program writes in
developer mode (Game Settings -> RNG Debugging -> Save blink recovery records).

A record folder holds:
    summary.txt     key=value: outcome, reason, humanoids, period_seconds, origin_epoch_ms,
                    labels, search_boxes, thresholds, slots, state_kind, state
    <label>.csv     epoch_ms,match       every frame the watcher measured
    streams.csv     stream,label,seconds,type   blinks as the solver last saw them,
                    seconds from origin_epoch_ms
    scene.png       one full frame when recovery started
    crops/<label>/<epoch_ms>.png   optional, every frame's search box at 1080p scale
"""
import csv
import os

import numpy as np

MASK = 0xFFFFFFFF


def load_summary(folder):
    out = {}
    with open(os.path.join(folder, 'summary.txt'), encoding='utf-8') as f:
        for line in f:
            if '=' in line:
                k, v = line.rstrip('\n').split('=', 1)
                out[k] = v
    out['humanoids'] = int(out.get('humanoids', '1') or 1)
    out['period_seconds'] = float(out.get('period_seconds', '0') or 0)
    out['origin_epoch_ms'] = int(out.get('origin_epoch_ms', '0') or 0)
    out['labels'] = [x for x in out.get('labels', '').split(',') if x]
    out['thresholds'] = [float(x) for x in out.get('thresholds', '').split(',') if x]
    out['slots'] = [int(x) for x in out.get('slots', '').split(',') if x]
    state = [x for x in out.get('state', '').split(',') if x]
    out['state'] = tuple(int(x, 16) for x in state) if len(state) == 4 else None
    if out['state'] == (0, 0, 0, 0):
        out['state'] = None
    return out


def load_matches(folder, label):
    """(epoch_ms array, match array) for one watcher."""
    ms, m = [], []
    with open(os.path.join(folder, label + '.csv'), encoding='utf-8') as f:
        for row in csv.DictReader(f):
            ms.append(int(row['epoch_ms']))
            m.append(float(row['match']))
    return np.array(ms, dtype=np.int64), np.array(m)


def load_streams(folder, labels):
    """Per watcher, a list of (seconds from origin, 'Single'|'Double')."""
    streams = [[] for _ in labels]
    path = os.path.join(folder, 'streams.csv')
    if not os.path.exists(path):
        return streams
    with open(path, encoding='utf-8') as f:
        for row in csv.DictReader(f):
            s = int(row['stream'])
            if s < len(streams):
                streams[s].append((float(row['seconds']), row['type']))
    return streams


RESTING_BLOCK_SECONDS = 10.0


def depths(match, ms=None):
    """The program's normalization: (resting - match) / resting.

    With timestamps (ms), resting is local like the program's: the median of each ~10 s
    block, interpolated between block centres, so slow lighting drift is not read as the
    eye closing. Without, one median over everything. Returns (depths, overall median)."""
    match = np.asarray(match, float)
    overall = float(np.median(match)) if len(match) else 0.0
    if overall <= 0:
        return np.zeros_like(match), overall
    resting = np.full(len(match), overall)
    if ms is not None and len(match) > 1:
        t = (np.asarray(ms, float) - float(ms[0])) / 1000.0
        blocks = int(t[-1] / RESTING_BLOCK_SECONDS)
        if blocks >= 2:
            size = t[-1] / blocks
            centres, medians = [], []
            idx = np.minimum((t / size).astype(int), blocks - 1)
            for b in range(blocks):
                v = np.sort(match[idx == b])
                if len(v):
                    centres.append((b + 0.5) * size)
                    medians.append(v[len(v) // 2])
            resting = np.interp(t, centres, medians)
    return np.clip((resting - match) / resting, 0, 1), overall

def blink_threshold(depth, ms):
    """The program's threshold rule: half the median peak of the dips found with a low cut
    (4x the 90th percentile of depth, at least 0.04), dips starting under 0.15 s apart
    counted once. None until 5 dips have been seen."""
    depth = np.asarray(depth, float)
    t = (np.asarray(ms, float) - float(ms[0])) / 1000.0
    cut = max(4.0 * float(np.percentile(depth, 90)), 0.04)
    peaks, last_start, shut = [], None, False
    for i, d in enumerate(depth):
        if d <= cut:
            shut = False
            continue
        if not shut:
            shut = True
            if not peaks or t[i] - last_start >= 0.15:
                last_start = t[i]
                peaks.append(d)
                continue
        peaks[-1] = max(peaks[-1], d)
    if len(peaks) < 5:
        return None
    return 0.5 * float(sorted(peaks)[len(peaks) // 2])


class Xorshift128:
    def __init__(self, state):
        self.s = list(state)

    def next(self):
        s0, s1, s2, s3 = self.s
        t = (s0 ^ (s0 << 11)) & MASK
        s3n = (t ^ (t >> 8) ^ s3 ^ (s3 >> 19)) & MASK
        self.s = [s1, s2, s3, s3n]
        return s3n


def humanoid_blinks(roll):
    return (roll & 0x0E) == 0


def humanoid_blink_type(roll):
    return 'Double' if roll & 1 else 'Single'


def tick_layout(streams, period):
    """Mirror of build_samples(): one shared origin (earliest blink), one median phase per
    stream. Returns (earliest, phases, ticks per stream)."""
    firsts = [s[0][0] for s in streams if s]
    earliest = min(firsts) if firsts else 0.0
    phases, ticks = [], []
    for stream in streams:
        if not stream or period <= 0:
            phases.append(0.0)
            ticks.append([])
            continue
        pos = np.array([(t - earliest) / period for t, _ in stream])
        phase = float(np.sort(pos - np.round(pos))[len(pos) // 2])
        phases.append(phase)
        ticks.append([max(0, int(round(p - phase))) for p in pos])
    return earliest, phases, ticks


def predict(state, slots, humanoids, last_tick):
    """Per slot, {tick: type} for every tick the state says that slot blinks on."""
    lowest = min(slots)
    rolls_needed = (last_tick + 1) * humanoids
    rng = Xorshift128(state)
    rolls = [rng.next() for _ in range(rolls_needed + 1)]
    out = {}
    for slot in slots:
        blinks = {}
        for tick in range(last_tick + 1):
            advance = tick * humanoids + slot - lowest
            if 0 <= advance < len(rolls) and humanoid_blinks(rolls[advance]):
                blinks[tick] = humanoid_blink_type(rolls[advance])
        out[slot] = blinks
    return out
