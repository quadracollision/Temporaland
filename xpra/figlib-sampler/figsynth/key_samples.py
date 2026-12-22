"""Assignment and playback of sample hits on individual keys."""

from dataclasses import asdict, dataclass
import math

import numpy as np
import soundfile as sf


def render_sample_voice(source, ratio, rate, duration, loop):
    full = duration is None
    frames = math.ceil(len(source) / ratio) if full else int(duration * rate)
    if full and frames > 120 * rate:
        raise ValueError("The pitched slice is longer than 120 seconds. Trim it or set a shorter Length.")
    output = np.zeros((frames, source.shape[1]), dtype=np.float64)
    for start in range(0, frames, 65536):
        block = output[start:start + 65536]
        positions = np.arange(start, start + len(block), dtype=np.float64) * ratio
        if loop and not full:
            positions %= max(1, len(source) - 1)
        valid = positions < len(source) - (0 if full else 1)
        points = positions[valid]
        left = points.astype(np.int64)
        fraction = (points - left)[:, None]
        block[valid] = (source[left] * (1 - fraction)
                        + source[np.minimum(left + 1, len(source) - 1)] * fraction)
    return output


@dataclass(frozen=True)
class SampleChop:
    path: str
    first: int
    end: int
    semitones: float = 0.0

    def pitch_ratio(self):
        return 2 ** (self.semitones / 12)


def serialize_key_samples(samples):
    return {str(note): asdict(sample) if isinstance(sample, SampleChop) else sample
            for note, sample in samples.items()}


def saved_key_samples(settings):
    paths = settings.get("key_samples", {})
    if not isinstance(paths, dict):
        raise ValueError("Key sample assignments must be an object")
    samples = {}
    for key, path in paths.items():
        if not isinstance(key, str) or not key.isascii() or not key.isdecimal() or len(key) > 3:
            raise ValueError("Invalid key sample note")
        note = int(key)
        if not 0 <= note <= 127:
            raise ValueError("Invalid key sample assignment")
        if isinstance(path, str) and path:
            samples[note] = path
        elif (isinstance(path, dict) and isinstance(path.get("path"), str) and path["path"]
              and type(path.get("first")) is int and type(path.get("end")) is int
              and 0 <= path["first"] < path["end"]):
            pitch = path.get("semitones", 0.0)
            if not isinstance(pitch, (int, float)) or not -24 <= pitch <= 24:
                raise ValueError("Invalid key sample pitch")
            samples[note] = SampleChop(path["path"], path["first"], path["end"], pitch)
        else:
            raise ValueError("Invalid key sample assignment")
    return samples


def render_key_sample(sample, frames, rate, *, pad=True):
    chop = sample if isinstance(sample, SampleChop) else None
    with sf.SoundFile(chop.path if chop else sample) as source:
        first, end = (chop.first, chop.end) if chop else (0, len(source))
        if end > len(source):
            raise ValueError(f"Sample is shorter than the saved chop: {chop.path}")
        ratio = source.samplerate / rate * (chop.pitch_ratio() if chop else 1.0)
        available = math.ceil((end - first) / ratio)
        if frames is None:
            if available > 120 * rate:
                raise ValueError("The assigned sample is longer than 120 seconds. Set a shorter Length.")
            frames = available
        count = min(frames, available)
        output = np.zeros((frames if pad else count, 2), dtype=np.float64)
        if not count:
            return output
        positions = np.arange(count) * ratio
        source.seek(first)
        samples = source.read(min(end - first, int(positions[-1]) + 2), always_2d=True)
        for channel in range(2):
            output[:count, channel] = np.interp(
                positions, np.arange(len(samples)), samples[:, min(channel, source.channels - 1)])
        return output
