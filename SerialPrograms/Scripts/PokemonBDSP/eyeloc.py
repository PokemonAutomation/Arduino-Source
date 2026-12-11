#!/usr/bin/env python3
"""Python port of PokemonBDSP_EyeLocator.cpp, for replaying recorded video offline.

Mirrors the C++ step for step: medoid reference, core-inset alignment, per-pixel
median + MAD threshold, 2x2 opening, connected components, event grouping, place
clustering. Frames are fed at the C++ cadence (every 33 ms -> every 2nd frame at 60 fps).
"""
import sys
import cv2
import numpy as np

W, H = 1920, 1080


class Config:
    reference_ms = 3000
    frame_ms = 33
    timeout_s = 60
    core_inset = 0.15
    minimum_alignment = 0.50
    noise_sigmas = 4.0
    minimum_difference = 20.0
    minimum_component_area = 10
    maximum_changed_fraction = 0.30
    event_gap_ms = 250
    maximum_event_ms = 700
    required_blinks = 2
    agreement_overlap = 0.30
    padding = 2
    minimum_eye_side = 5
    exclude_border = True
    minimum_event_side = 0
    minimum_template_side = 20
    minimum_slide = 2


def unite(a, b):
    if a is None or a[2] * a[3] <= 0:
        return b
    if b is None or b[2] * b[3] <= 0:
        return a
    x0, y0 = min(a[0], b[0]), min(a[1], b[1])
    x1, y1 = max(a[0] + a[2], b[0] + b[2]), max(a[1] + a[3], b[1] + b[3])
    return (x0, y0, x1 - x0, y1 - y0)


def intersect_area(a, b):
    x0, y0 = max(a[0], b[0]), max(a[1], b[1])
    x1, y1 = min(a[0] + a[2], b[0] + b[2]), min(a[1] + a[3], b[1] + b[3])
    return max(0, x1 - x0) * max(0, y1 - y0)


def ncc_same(a, b):
    return float(cv2.matchTemplate(a, b, cv2.TM_CCOEFF_NORMED).max())


class EyeLocator:
    def __init__(self, cfg):
        self.cfg = cfg
        self.refs = []
        self.events = []        # (start_ms, end_ms, rect, valid, too_long)
        self.places = []        # [rect, blinks]
        self.open = False
        self.located = None
        self.used = self.skipped = 0

    def add_reference(self, grey):
        if grey.std() <= 0:
            return
        self.refs.append(grey)

    def finish_reference(self):
        n = len(self.refs)
        if n < 10:
            return "too few frames"
        best, best_score = 0, -2
        for a in range(n):
            s = sorted(ncc_same(self.refs[a], self.refs[b]) for b in range(n) if b != a)
            m = s[len(s) // 2]
            if m > best_score:
                best, best_score = a, m
        self.reference = self.refs[best]
        h, w = self.reference.shape
        #  Rounds halves up, like std::lround in the C++ (Python's round() rounds 4.5 to 4).
        ix, iy = int(w * self.cfg.core_inset + 0.5), int(h * self.cfg.core_inset + 0.5)
        self.inset = (ix, iy)
        self.core_tpl = self.reference[iy:h - iy, ix:w - ix].copy()
        cores = [c for c in (self.align(f) for f in self.refs) if c is not None]
        if len(cores) < 10:
            return "did not line up"
        stack = np.stack(cores).astype(np.int16)
        # Exactly as the C++: the upper median (nth_element at n/2) of the values, then of
        # the absolute deviations. np.median would average the two middles on an even count,
        # which shifts marginal pixels across the threshold.
        n = stack.shape[0]
        self.median = np.sort(stack, axis=0)[n // 2].astype(np.uint8)
        mad = np.sort(np.abs(stack - self.median.astype(np.int16)), axis=0)[n // 2]
        sigma = np.maximum(1.4826 * mad, 2.0)
        self.threshold = np.maximum(self.cfg.minimum_difference, self.cfg.noise_sigmas * sigma).astype(np.float32)
        self.refs = []
        return None

    def align(self, grey):
        """Sub-pixel, as the C++: refine the match peak with a parabola per axis and shift
        by the fraction with bilinear interpolation."""
        if grey.shape != self.reference.shape:
            return None
        r = cv2.matchTemplate(grey, self.core_tpl, cv2.TM_CCOEFF_NORMED)
        _, best, _, (x, y) = cv2.minMaxLoc(r)
        if not best >= self.cfg.minimum_alignment:
            return None

        def vertex(before, at, after):
            curvature = before - 2 * at + after
            return 0.0 if curvature == 0 else 0.5 * float(before - after) / float(curvature)
        dx = vertex(r[y, x - 1], r[y, x], r[y, x + 1]) if 0 < x < r.shape[1] - 1 else 0.0
        dy = vertex(r[y - 1, x], r[y, x], r[y + 1, x]) if 0 < y < r.shape[0] - 1 else 0.0
        h, w = self.core_tpl.shape
        M = np.float64([[1, 0, -(x + dx)], [0, 1, -(y + dy)]])
        return cv2.warpAffine(grey, M, (w, h), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)

    def add_frame(self, grey, t_ms):
        if self.located is not None:
            return True
        if self.open and t_ms - self.last > self.cfg.event_gap_ms:
            self.close()
            if self.located is not None:
                return True
        core = self.align(grey)
        if core is None:
            self.skipped += 1
            return False
        self.used += 1
        diff = cv2.absdiff(core, self.median).astype(np.float32)
        mask = (diff > self.threshold).astype(np.uint8) * 255
        mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, np.ones((2, 2), np.uint8))
        n, _, stats, _ = cv2.connectedComponentsWithStats(mask, connectivity=8)
        changed, area = None, 0
        for c in range(1, n):
            a = stats[c, cv2.CC_STAT_AREA]
            if a < self.cfg.minimum_component_area:
                continue
            x, y, w, h = (int(v) for v in stats[c, :4])
            ch, cw = core.shape
            if self.cfg.exclude_border and (x == 0 or y == 0 or x + w == cw or y + h == ch):
                continue
            changed = unite(changed, tuple(int(v) for v in stats[c, :4]))
            area += a
        if area == 0:
            return False
        if not self.open:
            self.open, self.valid, self.start, self.rect = True, True, t_ms, None
        self.last = t_ms
        self.rect = unite(self.rect, changed)
        if area > self.cfg.maximum_changed_fraction * core.size:
            self.valid = False
        return False

    def close(self):
        self.open = False
        too_long = self.last - self.start > self.cfg.maximum_event_ms
        self.events.append((self.start, self.last, self.rect, self.valid, too_long))
        if not self.valid or too_long:
            return
        if self.rect is None or min(self.rect[2], self.rect[3]) < self.cfg.minimum_event_side:
            return
        for p in self.places:
            smaller = min(p[0][2] * p[0][3], self.rect[2] * self.rect[3])
            if smaller > 0 and intersect_area(p[0], self.rect) >= self.cfg.agreement_overlap * smaller:
                p[0] = unite(p[0], self.rect)
                p[1] += 1
                break
        else:
            p = [self.rect, 1]
            self.places.append(p)
        if p[1] >= self.cfg.required_blinks:
            pad = self.cfg.padding
            ch, cw = self.median.shape
            x0, y0 = max(0, p[0][0] - pad), max(0, p[0][1] - pad)
            x1 = min(cw, p[0][0] + p[0][2] + pad)
            y1 = min(ch, p[0][1] + p[0][3] + pad)
            self.blink = (x0 + self.inset[0], y0 + self.inset[1], x1 - x0, y1 - y0)
            H_, W_ = self.reference.shape
            def grow(start, length, limit):
                target = max(length, self.cfg.minimum_template_side)
                target = min(target, max(length, limit - 2 * self.cfg.minimum_slide))
                frm = start + length // 2 - target // 2
                frm = max(0, min(frm, limit - target))
                return frm, target
            gx = grow(self.blink[0], self.blink[2], W_); gy = grow(self.blink[1], self.blink[3], H_)
            self.located = (gx[0], gy[0], gx[1], gy[1])


def crop(frame, box):
    x, y, w, h = box
    X, Y = int(x * W), int(y * H)
    return cv2.cvtColor(frame[Y:Y + int(h * H), X:X + int(w * W)], cv2.COLOR_BGR2GRAY)


def run(cap, start_frame, boxes, cfg, fps=60.0):
    """Locate every box from start_frame, at the C++ cadence. Returns locators and seconds."""
    cap.set(cv2.CAP_PROP_POS_FRAMES, start_frame)
    step = max(1, round(cfg.frame_ms / 1000 * fps))
    locs = [EyeLocator(cfg) for _ in boxes]
    f = 0
    ref_frames = int(cfg.reference_ms / 1000 * fps)
    limit = ref_frames + int(cfg.timeout_s * fps)
    finished = False
    while f < limit:
        ok, im = cap.read()
        if not ok:
            break
        if f % step == 0:
            t = f / fps * 1000
            if f < ref_frames:
                for l, b in zip(locs, boxes):
                    l.add_reference(crop(im, b))
            else:
                if not finished:
                    for l in locs:
                        err = l.finish_reference()
                        if err:
                            l.error = err
                    finished = True
                done = True
                for l, b in zip(locs, boxes):
                    if getattr(l, 'error', None):
                        continue
                    if not l.add_frame(crop(im, b), t):
                        done = False
                if done:
                    break
        f += 1
    return locs, f / fps
