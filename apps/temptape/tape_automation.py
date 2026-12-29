"""FigLib track automation and render caching for TempTape."""

# Shared source helpers are also installed under /usr/local/share/temporaman.
from pathlib import Path as _BootstrapPath
import sys as _bootstrap_sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in _BootstrapPath(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                _BootstrapPath("/usr/local/share/temporaman"))
_bootstrap_sys.path.insert(0, str(_runtime))
from temporaman_paths import configure as _configure_paths
_configure_paths(__file__, apps=())

from collections import OrderedDict
from dataclasses import asdict
import json
from functools import lru_cache
import inspect
import math
from pathlib import Path
import sys
import threading
import weakref

import numpy as np
from scipy.signal import lfilter

from tape_project import Lane, RATE


@lru_cache(maxsize=1)
def figlib():
    from figlib_runtime import figlib_source
    sys.path.insert(0, figlib_source())
    from pySynth.parameters import parameter_control_spec, parameter_range
    from pySynth.routing import EFFECT_DISPATCH
    return EFFECT_DISPATCH, parameter_control_spec, parameter_range


@lru_cache(maxsize=1)
def catalog():
    effects, control, parameter_range = figlib()
    found = {}
    for name, effect in effects.items():
        if name in ("pure_data", "keyed_sidechain"):
            continue
        parameters = {}
        for parameter in inspect.signature(effect).parameters.values():
            key, initial = parameter.name, parameter.default
            if key == "sample_rate" or type(initial) not in (int, float):
                continue
            low, high, scale = parameter_range(key, initial)
            spec = control(key, initial, effect)
            low, high = spec.get("low", low), spec.get("high", high)
            if low == 0 and initial > 0 and (key in ("rate", "size", "factor") or
                    any(word in key for word in ("window", "grain_size", "duration", "period"))):
                low = 1 if spec.get("integer") else min(.001, initial)
            if name == "delay" and key == "feedback":
                high = .95
            low, high = min(low, initial), max(high, initial)
            if low < high:
                label = getattr(effect, "parameter_specs", {}).get(key, {}).get("label", key.replace("_", " "))
                parameters[key] = (label, low, high, initial, type(initial) is int,
                                   low > 0 and spec.get("scale", scale) == "log")
        if parameters:
            found[name] = (getattr(effect, "display_name", name.replace("_", " ")), parameters)
    return found


def new_lane(effect, parameter, smooth):
    _, low, high, initial, integer, logarithmic = catalog()[effect][1][parameter]
    return Lane(effect, parameter, low, high, initial, integer, logarithmic, smooth)


def from_fraction(lane, fraction):
    fraction = max(0., min(1., fraction))
    value = (lane.low * (lane.high / lane.low) ** fraction if lane.logarithmic
             else lane.low + (lane.high - lane.low) * fraction)
    return round(value) if lane.integer else value


def to_fraction(lane, value):
    if lane.logarithmic:
        return math.log(value / lane.low) / math.log(lane.high / lane.low)
    return (value - lane.low) / (lane.high - lane.low)


def fixed_delay(dry, config):
    """Evaluate FigLib's default comb along independent delay-length columns."""
    delay = min(int(config.get("time", .3) * RATE), len(dry) - 1)
    if delay < 1:
        return dry
    feedback = max(0., min(.95, config.get("feedback", .5)))
    mix = config.get("mix", .5)
    pad = -len(dry) % delay
    lines = np.pad(dry, ((0, pad), (0, 0))).reshape(-1, delay, 2)
    wet = lfilter([1.], [1., -feedback], lines, axis=0).reshape(-1, 2)[:len(dry)]
    return np.asarray((1. - mix) * dry + mix * wet, dtype=np.float32)


def apply_lane(tape, dry, lane, seed):
    effect = figlib()[0].get(lane.effect)
    if effect is None or lane.parameter not in catalog().get(lane.effect, ("", {}))[1]:
        raise ValueError(f"FigLib control unavailable: {lane.effect} / {lane.parameter}")
    if not np.any(dry):
        return dry

    frames = len(dry)
    points = {0: lane.initial}
    points.update(lane.points)
    # Preserve the interpolated value when the render ends between markers.
    anchors = sorted((tape.frame(tick), value) for tick, value in points.items())
    active = [(t, v) for t, v in anchors if t < frames]
    if lane.smooth and len(active) < len(anchors):
        t0, v0 = active[-1]
        t1, v1 = anchors[len(active)]
        if frames - 1 > t0:
            active.append((frames - 1, v0 + (v1 - v0) * (frames - 1 - t0) / (t1 - t0)))

    if lane.effect == "distortion" and lane.parameter == "drive":
        times, values = zip(*active)
        positions = np.arange(frames)
        curve = (np.interp(positions, times, values) if lane.smooth else
                 np.asarray(values)[np.searchsorted(times, positions, side="right") - 1])
        return np.asarray(effect(dry, drive=curve[:, None]), dtype=np.float32)

    rendered = OrderedDict()
    render_budget = 32 * 1024 * 1024

    def render(value):
        if lane.integer:
            value = round(value)
        if value in rendered:
            rendered.move_to_end(value)
            return rendered[value]
        args = {lane.parameter: value}
        if lane.effect == "delay":
            output = fixed_delay(dry, args)
            remember(value, output)
            return output
        signature = inspect.signature(effect).parameters
        if "sample_rate" in signature or any(p.kind == p.VAR_KEYWORD for p in signature.values()):
            args["sample_rate"] = RATE
        state = np.random.get_state()
        try:
            np.random.seed(seed)
            source = np.tile(dry, (2048 // frames + 1, 1)) if lane.effect == "spectral_freeze" and frames <= 2048 else dry.copy()
            output = np.asarray(effect(source, **args), dtype=np.float32)[:frames]
        finally:
            np.random.set_state(state)
        if output.ndim == 1:
            output = np.repeat(output[:, None], 2, axis=1)
        if output.ndim != 2 or output.shape[1] != 2 or not np.isfinite(output).all():
            raise ValueError(f"{lane.effect} returned invalid audio")
        if len(output) < frames:
            output = np.pad(output, ((0, frames - len(output)), (0, 0)))
        remember(value, output)
        return output

    def remember(value, output):
        if output.nbytes <= render_budget:
            rendered[value] = output
            while sum(audio.nbytes for audio in rendered.values()) > render_budget:
                rendered.popitem(last=False)

    if len(active) == 1 or all(v == active[0][1] for _, v in active):
        return render(active[0][1])
    output = np.empty_like(dry)
    start, value = active[0]
    previous = render(value)
    for end, following in active[1:]:
        if not lane.smooth:
            output[start:end] = previous[start:end]
            previous = render(following) if following != value else previous
        else:
            segments = min(4, max(1, (end - start) // 128))
            first = start
            for segment in range(1, segments + 1):
                last = start + (end - start) * segment // segments
                step_value = value + (following - value) * segment / segments
                after = render(step_value) if following != value else previous
                # Blend FigLib outputs over the segment, keeping effect history
                # from the beginning of the track at every control value.
                blend = (np.arange(last - first, dtype=np.float32) / (last - first))[:, None]
                output[first:last] = previous[first:last] + (after[first:last] - previous[first:last]) * blend
                previous, first = after, last
        start, value = end, following
    output[start:] = previous[start:]
    return output


def lane_signature(lane):
    # Layout and visibility cannot affect rendered audio.
    document = asdict(lane)
    document.pop("collapsed", None)
    return document


class AutomationCache:
    """Bounded cache of dry mixes and effect stages, shared by play and export.

    Changing one lane reuses the unchanged stages before it. Cache keys include
    source buffer identities, so replacing audio cannot reuse stale renders.
    """
    def __init__(self, max_bytes=96 * 1024 * 1024):
        self.entries = OrderedDict()
        self.max_bytes = max_bytes
        self.bytes = 0
        self.sources = {}
        self.lock = threading.Lock()

    def _get(self, key):
        result = self.entries.get(key)
        if result is not None:
            self.entries.move_to_end(key)
        return result

    def _put(self, key, audio):
        if audio.nbytes > self.max_bytes:
            return
        previous = self.entries.pop(key, None)
        if previous is not None:
            self.bytes -= previous.nbytes
        self.entries[key] = audio
        self.bytes += audio.nbytes
        while self.bytes > self.max_bytes:
            _, expired = self.entries.popitem(last=False)
            self.bytes -= expired.nbytes

    def prepare_clips(self, tape, clips=None):
        with self.lock:
            self._sources(tape)
            self._prepare_clips(tape, clips)
        return tape

    def _sources(self, tape):
        for asset, audio in tape.audio.items():
            previous = self.sources.get(asset)
            if previous is not None and previous() is not audio:
                self.entries.clear()
                self.bytes = 0
            self.sources[asset] = weakref.ref(audio)
        self.sources = {asset: ref for asset, ref in self.sources.items() if ref() is not None}

    def _prepare_clips(self, tape, clips=None):
        tape.wet_clips.clear()
        for clip in tape.clips if clips is None else clips:
            lanes = [lane for lane in clip.lanes if lane.enabled]
            effects = [effect for effect in clip.effects if effect.enabled]
            if not lanes and not effects:
                continue
            from tape_effect_catalog import effect_signature
            from tape_effect_render import apply_effect
            processors = [(lane, lane_signature(lane), apply_lane) for lane in lanes]
            processors.extend((effect, effect_signature(effect), apply_effect) for effect in effects)
            source = json.dumps((tape.bpm, clip.asset, id(tape.audio[clip.asset]), clip.first,
                                 clip.length, tape.duration(clip), clip.fade_in, clip.fade_out,
                                 clip.fade_offset, clip.fade_length))
            keys = [("clip", source, ())]
            stages = []
            for number, (_, signature, _) in enumerate(processors):
                stages.append(json.dumps((number, signature), sort_keys=True))
                keys.append(("clip", source, tuple(stages)))
            wet = None
            for completed in range(len(processors), -1, -1):
                wet = self._get(keys[completed])
                if wet is not None:
                    break
            if wet is None:
                wet = tape.clip_audio(clip)
                self._put(keys[0], wet)
            for number in range(completed, len(processors)):
                processor, _, apply = processors[number]
                wet = apply(tape, wet, processor, number)
                self._put(keys[number + 1], wet)
            tape.wet_clips[id(clip)] = wet

    def prepare(self, tape):
        with self.lock:
            tape.wet_tracks.clear()
            self._sources(tape)
            self._prepare_clips(tape)
            for index, track in enumerate(tape.tracks):
                lanes = [lane for lane in track.lanes if lane.enabled]
                clips = [clip for clip in tape.clips if clip.track == index]
                if not lanes or not clips:
                    continue
                frames = max(tape.frame(clip.tick) + tape.duration(clip) for clip in clips)
                from tape_effect_catalog import effect_signature
                source = json.dumps((tape.bpm, [{**asdict(clip), "lanes": [lane_signature(lane) for lane in clip.lanes],
                                               "effects": [effect_signature(fx) for fx in clip.effects]} for clip in clips],
                                     [id(tape.audio[clip.asset]) for clip in clips]), sort_keys=True)
                keys = [(index, source, ())]
                stages = []
                for number, lane in enumerate(lanes):
                    stages.append(json.dumps((number, lane_signature(lane)), sort_keys=True))
                    keys.append((index, source, tuple(stages)))
                # Search backwards: a cache hit at the end needs no dry mix and
                # no traversal or allocation of the earlier stages.
                wet, completed = None, 0
                for completed in range(len(lanes), -1, -1):
                    wet = self._get(keys[completed])
                    if wet is not None:
                        break
                if wet is None:
                    wet = np.empty((frames, 2), dtype=np.float32)
                    for start in range(0, frames, 8192):
                        wet[start:start + 8192] = tape.mix(start, min(8192, frames - start), clips=clips)
                    self._put(keys[0], wet)
                for number in range(completed, len(lanes)):
                    wet = apply_lane(tape, wet, lanes[number], index * 256 + number)
                    self._put(keys[number + 1], wet)
                tape.wet_tracks[index] = wet
        return tape
