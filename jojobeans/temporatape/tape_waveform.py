"""Cache signed sample peaks for the visible timeline pixels."""
from collections import OrderedDict

import numpy as np


class Waveforms:
    def __init__(self):
        self.cache = OrderedDict()

    def extrema(self, audio, clip, samples_per_pixel, first, last):
        key = (clip.asset, clip.first, clip.length, samples_per_pixel, first, last)
        if key in self.cache:
            self.cache.move_to_end(key)
            return self.cache[key]

        frames = np.minimum((np.arange(first, last + 1) * samples_per_pixel).astype(np.int64), clip.length)
        frames += clip.first
        start, end = frames[0], frames[-1]
        span = audio[start:max(start + 1, end)]
        starts = np.minimum(frames[:-1] - start, len(span) - 1)
        lower = np.minimum.reduceat(span, starts, axis=0).min(axis=1)
        upper = np.maximum.reduceat(span, starts, axis=0).max(axis=1)
        result = np.clip(lower, -1, 1), np.clip(upper, -1, 1)
        self.cache[key] = result
        if len(self.cache) > 160:
            self.cache.popitem(last=False)
        return result
