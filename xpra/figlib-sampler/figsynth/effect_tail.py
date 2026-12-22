"""Ring out time-based effects after the last input frame."""

import math

import numpy as np
from scipy import signal
from pySynth.routing import EFFECT_DISPATCH


QUIET = .001  # -60 dBFS
MAX_TAIL_SECONDS = 30
REVERB_DECAY = {"reverb": .5, "emt_plate": 2.5, "spring": 1.5, "lexicon": 3.0, "ams_reverb": 2.0}


def _echo_length(delay, feedback, rate):
    repeats = math.ceil(math.log(QUIET) / math.log(feedback)) if feedback else 1
    return min(delay * repeats, MAX_TAIL_SECONDS * rate)


def _full_delay(audio, delay, feedback, mix, ping_pong, rate, remaining):
    if delay < 1 or not mix:
        return audio
    extra = min(remaining, _echo_length(delay, feedback, rate))
    wet = np.zeros((len(audio) + extra, audio.shape[1]), dtype=audio.dtype)
    count = max(0, min(len(audio), len(wet) - delay))
    wet[delay:delay + count] = audio[:count, ::-1] if ping_pong else audio[:count]
    if feedback and delay < 64:
        coefficients = [1, *([0] * (delay - 1)), -feedback]
        if ping_pong:
            mid = signal.lfilter([1], coefficients, wet.sum(axis=1))
            coefficients[-1] = feedback
            side = signal.lfilter([1], coefficients, wet[:, 0] - wet[:, 1])
            wet[:, 0], wet[:, 1] = (mid + side) * .5, (mid - side) * .5
        else:
            wet = signal.lfilter([1], coefficients, wet, axis=0)
    elif feedback:
        for start in range(2 * delay, len(wet), delay):
            count = min(delay, len(wet) - start)
            previous = wet[start - delay:start - delay + count]
            wet[start:start + count] += feedback * (previous[:, ::-1] if ping_pong else previous)
    wet *= mix
    wet[:len(audio)] += audio * (1 - mix)
    return wet


def _sparse_filter(audio, delay, numerator, feedback):
    if delay >= len(audio):
        return audio * numerator[0]
    padded = np.pad(audio, ((0, -len(audio) % delay), (0, 0)))
    rows = padded.reshape(-1, delay, audio.shape[1])
    filtered = signal.lfilter(numerator, [1, -feedback], rows, axis=0)
    return filtered.reshape(-1, audio.shape[1])[:len(audio)].astype(audio.dtype, copy=False)


def _full_reverb(audio, seconds, mix, rate):
    wet = np.zeros_like(audio)
    for millis in (29.7, 37.1, 41.1, 43.7):
        delay = max(1, int(millis * rate / 1000))
        gain = 10 ** (-3 * delay / (rate * seconds))
        wet += _sparse_filter(audio, delay, [1], gain)
    for millis in (5, 1.7):
        wet = _sparse_filter(wet, max(1, int(millis * rate / 1000)), [-.7, 1], .7)
    return audio * (1 - mix) + wet * (mix * .2)


def ring_out_effect(audio, name, params, rate, *, remaining=None, realtime=False):
    """Return processed audio for effects with a known tail, or None for other effects."""
    if remaining is None:
        remaining = MAX_TAIL_SECONDS * rate
    if name in ("delay", "space_echo", "tc2290"):
        default_time = .375 if name == "space_echo" else .3
        seconds = (float(params.get("time_ms", 350)) / 1000 if name == "tc2290" else
                   float(params.get("time", default_time)))
        default_feedback = {"delay": .5, "space_echo": .6, "tc2290": .4}[name]
        default_mix = {"delay": .5, "space_echo": .4, "tc2290": .35}[name]
        feedback = max(0.0, min(.95, float(params.get("feedback", default_feedback))))
        mix = max(0.0, min(1.0, float(params.get("mix", default_mix))))
        delay = max(0, int(seconds * rate))
        if name == "delay" or realtime:
            return _full_delay(audio, delay, feedback, mix, params.get("ping_pong"), rate, remaining)
        if not mix or not delay:
            return audio
        extra = _echo_length(delay, feedback, rate)
        if name == "space_echo" and float(params.get("spring_mix", .15)) > 0:
            extra += rate * 2
    elif name in REVERB_DECAY:
        if not float(params.get("mix", .3)):
            return audio
        decay = float(params.get("decay", REVERB_DECAY[name]))
        seconds = .5 + decay * 4.5 if name == "reverb" else decay
        seconds += float(params.get("pre_delay_ms", 20 if name == "emt_plate" else 0)) / 1000
        extra = math.ceil(max(.1, seconds) * rate)
    else:
        return None
    padded = np.pad(audio, ((0, min(extra, remaining)), (0, 0)))
    if name == "reverb" or (realtime and name in REVERB_DECAY):
        return _full_reverb(padded, max(.1, seconds), float(params.get("mix", .3)), rate)
    return EFFECT_DISPATCH[name](padded, **dict(params, sample_rate=rate))


def trim_ringout(audio, dry_frames):
    """Remove quiet space past the rendered phrase, retaining gaps between echoes."""
    for end in range(len(audio), dry_frames, -4096):
        start = max(dry_frames, end - 4096)
        audible = np.flatnonzero(np.any(np.abs(audio[start:end]) >= QUIET, axis=1))
        if len(audible):
            last = start + int(audible[-1]) + 1
            return audio if last == len(audio) else audio[:last].copy()
    return audio[:dry_frames].copy()
