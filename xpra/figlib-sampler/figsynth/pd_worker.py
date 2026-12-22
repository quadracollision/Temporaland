"""Headless audio worker for the editable FigLib Pure Data objects."""

import argparse
import inspect
from pathlib import Path
import sys

from .figlib_runtime import figlib_source

sys.path.insert(0, figlib_source(Path(__file__).resolve().parent.parent))

import numpy as np
import soundfile as sf
from pySynth.modulation import Envelope
from pySynth.routing import EFFECT_DISPATCH
from pySynth.synth import FiggyGenSynth

from .key_samples import render_sample_voice
from .length import parse_length
from .patches import read_patch

MAX_FRAMES = 6_000_000


def source_audio(document, directory, note, rate):
    shape = document["shape"] if "shape" in document else {}
    settings = document.get("settings", {})
    duration = parse_length(settings.get("duration", 2.0))
    pitch = note + float(shape.get("Pitch", 0))
    mode = document["mode"]
    if duration is not None and not 0 < duration * rate <= MAX_FRAMES:
        raise ValueError("This patch needs a positive render length within the buffer limit")

    env = Envelope(attack=float(shape.get("Attack", .01)), decay=float(shape.get("Decay", .1)),
                   sustain_level=float(shape.get("Sustain", .8)), release=float(shape.get("Release", .15)))
    env.sample_rate = rate
    start, end = float(settings.get("start", 0)), float(settings.get("end", 1))
    if not 0 <= start <= 1 or not 0 <= end <= 1:
        raise ValueError("The patch has an invalid sample range")
    if mode == "sample":
        source = Path(document.get("sample_path") or "")
        source = source if source.is_absolute() else directory / source
        audio, source_rate = sf.read(source, always_2d=True)
        start_frame = min(len(audio) - 1, int(start * len(audio)))
        ratio = 2 ** ((pitch - 60) / 12) * source_rate / rate
        audio = render_sample_voice(audio[start_frame:max(start_frame + 1, int(end * len(audio)))],
                                    ratio, rate, duration, bool(settings.get("loop")))
        audio *= env.get_envelope(len(audio))[:, None]
    else:
        synth = FiggyGenSynth(rate)
        synth.envelope = env
        for oscillator in document["synth"].get("oscillators", []):
            synth.add_oscillator(**oscillator)
        audio = synth.render(2.0 if duration is None else duration, [440 * 2 ** ((pitch - 69) / 12)])
        lo = min(len(audio) - 1, int(start * len(audio)))
        audio = audio[lo:max(lo + 1, int(end * len(audio)))]

    cutoff, resonance = float(shape.get("Cutoff", 18000)), float(shape.get("Resonance", .1))
    if cutoff < 17950:
        audio = EFFECT_DISPATCH["filter"](audio, cutoff=cutoff, resonance=resonance, sample_rate=rate)
    depth, speed = float(shape.get("LFO depth", 0)), float(shape.get("LFO rate", 3))
    if depth > .001:
        target = settings.get("lfo_target", "pitch")
        if target in ("pitch", "volume"):
            key = "vibrato" if target == "pitch" else "tremolo"
            audio = EFFECT_DISPATCH[key](audio, rate=speed, depth=depth * (.008 if target == "pitch" else 1),
                                         sample_rate=rate)
        else:
            lfo = .5 + .5 * np.sin(2 * np.pi * speed * np.arange(len(audio)) / rate)
            wet = EFFECT_DISPATCH["filter"](audio, cutoff=max(80, cutoff * .25), resonance=resonance,
                                            sample_rate=rate)
            audio = audio * (1 - lfo[:, None] * depth) + wet * lfo[:, None] * depth
    return audio


def process_effect(audio, document, index, key, overrides, rate):
    effect = document.get("effects", [])[index]
    function = EFFECT_DISPATCH[key]
    settings = dict(effect.get("params", {})) if effect.get("type") == key else {}
    signature = inspect.signature(function).parameters
    for name, value in overrides.items():
        param = signature.get(name)
        if param is None or param.default is inspect.Parameter.empty or name == "sample_rate":
            raise ValueError(f"Unknown control {name} for {key}")
        default = param.default
        if isinstance(default, bool):
            if value not in ("0", "1", "false", "true"):
                raise ValueError(f"{name} expects an on or off value")
            value = value in ("1", "true")
        elif isinstance(default, (int, float)):
            value = float(value)
            if isinstance(default, int):
                value = round(value)
        elif not isinstance(default, str):
            raise ValueError(f"{name} is loaded from the .fig asset")
        settings[name] = value
    settings["sample_rate"] = rate
    if not any(p.kind == p.VAR_KEYWORD for p in signature.values()):
        settings = {k: v for k, v in settings.items() if k in signature}
    return function(audio, **settings)


def stereo_buffer(audio):
    result = np.asarray(audio, dtype="<f4")
    if result.ndim == 1:
        result = np.column_stack((result, result))
    if result.ndim == 2 and result.shape[1] == 1:
        result = np.repeat(result, 2, axis=1)
    if (result.ndim != 2 or result.shape[1] != 2 or not (0 < len(result) <= MAX_FRAMES)
            or not np.isfinite(result).all()):
        raise ValueError("FigLib returned an unusable audio buffer")
    return np.ascontiguousarray(result)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=("source", "effect", "level"))
    parser.add_argument("patch", type=Path)
    parser.add_argument("rate", type=int)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("arguments", nargs="*")
    args = parser.parse_args(argv)
    if not 8000 <= args.rate <= 192000:
        raise ValueError("Invalid audio sample rate")
    patch = read_patch(args.patch)
    if args.operation == "source":
        audio = source_audio(patch, args.patch.parent, float(args.arguments[0]), args.rate)
    else:
        if args.input.stat().st_size > MAX_FRAMES * 8 or args.input.stat().st_size % 8:
            raise ValueError("Invalid Pd audio buffer size")
        audio = np.fromfile(args.input, dtype="<f4").reshape(-1, 2)
        if args.operation == "effect":
            index, key, *settings = args.arguments
            if len(settings) % 2:
                raise ValueError("An effect control needs a name and value")
            audio = process_effect(audio, patch, int(index), key, dict(zip(settings[::2], settings[1::2])), args.rate)
        else:
            volume = float(args.arguments[0]) if args.arguments else patch.get("shape", {}).get("Volume", .8)
            audio *= volume
            peak = float(np.max(np.abs(audio))) if len(audio) else 0
            if peak > .99:
                audio *= .99 / peak
    stereo_buffer(audio).tofile(args.output)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError, KeyError, IndexError) as error:
        sys.exit(f"FigLib Pd processor: {error}")
