# cython: language_level=3

import inspect
import numpy as np

from pySynth.routing import EFFECT_DISPATCH
from pySynth.effects.creative import keyed_sidechain_gain
from figsynth.parameters import ENUM_OPTIONS, numeric_defaults, parameter_range, parameter_control_spec

cdef extern from "figlib_fx.h":
    enum:
        FX_CATALOG_LIMIT
        FX_PARAM_LIMIT
        FX_LABEL_SIZE
        FX_OPTION_LIMIT
        FX_OPTION_SIZE
        FX_OVERRIDE_LIMIT
        JB_FX_NAME
        JB_FX_TIME

    ctypedef struct FxParameter:
        char name[JB_FX_NAME]
        char label[FX_LABEL_SIZE]
        float low
        float high
        float initial
        int integer
        int logarithmic
        int option_count
        char options[FX_OPTION_LIMIT][FX_OPTION_SIZE]

    ctypedef struct FxDefinition:
        char name[JB_FX_NAME]
        char label[FX_LABEL_SIZE]
        int count
        int controls
        FxParameter parameters[FX_PARAM_LIMIT]

    ctypedef union FxValue:
        float number
        char option[FX_OPTION_SIZE]

    ctypedef struct FxOverride:
        char parameter[JB_FX_NAME]
        FxValue value
        bint enabled
        bint choice

    ctypedef struct FxOverrides:
        char name[JB_FX_NAME]
        unsigned int count
        FxOverride values[FX_OVERRIDE_LIMIT]

    ctypedef struct FxCatalog:
        int count
        FxDefinition effects[FX_CATALOG_LIMIT]

    ctypedef struct FxPoint:
        unsigned short time
        float value

from libc.string cimport memcpy
from libc.math cimport floor


cdef void copy_name(char *target, bytes name):
    memcpy(target, <const char *>name, len(name) + 1)


def _parameters(name, effect):
    for param in inspect.signature(effect).parameters.values():
        initial = param.default
        if param.name in ("audio", "sample_rate") or type(initial) not in (int, float):
            continue
        spec = parameter_control_spec(param.name, initial, effect)
        low, high, scale = parameter_range(param.name, initial)
        low, high = spec.get("low", low), spec.get("high", high)
        # Keep multiplicative time, rate, and size settings away from zero.
        if low == 0 and initial > 0 and (
            param.name in ("rate", "size", "factor") or
            any(s in param.name for s in ("window", "grain_size", "duration", "period"))
        ):
            low = 1 if spec.get("integer") else min(.001, initial)
        if name == "delay" and param.name == "feedback":
            high = .95
        if name == "delay" and param.name == "time":
            high = 8.0
        yield (param.name, min(low, initial), max(high, initial), initial, type(initial) is int,
               spec.get("scale", scale) == "log" and low > 0)


def _options(name, key, default):
    if type(default) is bool:
        return ("false", "true")
    return ENUM_OPTIONS.get((name, key), ())


cdef public int figlib_catalog(FxCatalog *catalog, int acid) except -1:
    cdef FxDefinition *definition
    cdef FxParameter *parameter
    for name, effect in sorted(EFFECT_DISPATCH.items()):
        if name == "pure_data":
            continue  # Pd bundles are imported in FigSynth's rack.
        encoded = name.encode("ascii")
        if len(encoded) >= JB_FX_NAME or catalog.count == FX_CATALOG_LIMIT:
            continue
        definition = &catalog.effects[catalog.count]
        copy_name(definition.name, encoded)
        label = getattr(effect, "display_name", name).encode("ascii", "replace")
        copy_name(definition.label, label[:FX_LABEL_SIZE - 1])
        metadata = getattr(effect, "parameter_specs", {})
        catalog.count += 1
        if name == "keyed_sidechain":
            parameter = &definition.parameters[0]
            copy_name(parameter.name, b"source")
            copy_name(parameter.label, b"Trigger (1=A, 2=B)" if acid else b"Trigger pad")
            parameter.low = 1
            parameter.high = 2 if acid else 32
            parameter.initial = 1
            parameter.integer = 1
            definition.count = definition.controls = 1
            if not acid:
                continue
        for key, low, high, initial, integer, logarithmic in _parameters(name, effect):
            encoded = key.encode("ascii")
            if len(encoded) >= JB_FX_NAME or definition.count == FX_PARAM_LIMIT:
                continue
            parameter = &definition.parameters[definition.count]
            copy_name(parameter.name, encoded)
            label = metadata.get(key, {}).get("label", key).encode("ascii", "replace")
            copy_name(parameter.label, label[:FX_LABEL_SIZE - 1])
            parameter.low = low
            parameter.high = high
            parameter.initial = initial
            parameter.integer = integer
            parameter.logarithmic = logarithmic
            definition.count += 1
        definition.controls = definition.count
        for key, default in numeric_defaults(effect).items():
            choices = _options(name, key, default)
            if not choices or definition.controls >= FX_PARAM_LIMIT:
                continue
            parameter = &definition.parameters[definition.controls]
            copy_name(parameter.name, key.encode("ascii")[:JB_FX_NAME - 1])
            label = metadata.get(key, {}).get("label", key).encode("ascii", "replace")
            copy_name(parameter.label, label[:FX_LABEL_SIZE - 1])
            parameter.option_count = min(len(choices), FX_OPTION_LIMIT)
            parameter.initial = choices.index(str(default).lower())
            for i in range(parameter.option_count):
                copy_name(parameter.options[i], choices[i].encode("ascii")[:FX_OPTION_SIZE - 1])
            definition.controls += 1
    return 0


def _fit(result, frames):
    audio = np.asarray(result, dtype=np.float32)
    if audio.ndim == 1:
        audio = np.column_stack((audio, audio))
    if audio.ndim != 2 or audio.shape[1] != 2 or not np.isfinite(audio).all():
        raise ValueError("effect returned invalid stereo audio")
    if len(audio) < frames:
        audio = np.pad(audio, ((0, frames - len(audio)), (0, 0)))
    return audio[:frames]


def _render_settings(effect, params, dry, rate, seed):
    # FigLib effects that use numpy randomness get the same texture at each
    # automation value, so a knob move does not also crossfade between noises.
    state = np.random.get_state()
    try:
        np.random.seed(seed)
        signature = inspect.signature(effect).parameters
        if "sample_rate" in signature or any(p.kind == p.VAR_KEYWORD for p in signature.values()):
            params["sample_rate"] = rate
        frames = len(dry)
        # Spectral Freeze needs enough input for its 2048-frame analysis window.
        if effect is EFFECT_DISPATCH.get("spectral_freeze") and frames <= 2048:
            source = np.tile(dry, (2048 // frames + 1, 1))
        else:
            source = dry.copy()
        return _fit(effect(source, **params), frames)
    finally:
        np.random.set_state(state)


def _render_constant(effect, key, value, dry, rate, seed):
    return _render_settings(effect, {key: value} if key else {}, dry, rate, seed)


cdef void delay_settings(float[:, ::1] dry, float[:, ::1] wet, int delay,
                         double feedback, double mix, bint ping_pong):
    cdef Py_ssize_t frame, channel, frames = dry.shape[0]
    cdef double echo
    cdef float[:, ::1] history = np.zeros_like(np.asarray(dry))
    for frame in range(frames):
        for channel in range(2):
            echo = history[frame - delay, 1 - channel if ping_pong else channel] if frame >= delay else 0
            history[frame, channel] = dry[frame, channel] + feedback * echo
            if ping_pong:
                wet[frame, channel] = (1 - mix) * dry[frame, channel] + mix * echo
            else:
                wet[frame, channel] = dry[frame, channel] + mix * feedback * echo


cdef public int figlib_process_overrides(const FxOverrides *settings, float *samples,
                                         const float *key_audio, int frames, int rate) except -1:
    cdef float[::1] pcm = <float[:frames * 2]>samples
    cdef const FxOverride *override
    dry = np.asarray(pcm).reshape(frames, 2)
    name = (<const char *>settings.name).decode("ascii")
    effect = EFFECT_DISPATCH[name]
    defaults = numeric_defaults(effect)
    numbers = {p[0]: p[1:] for p in _parameters(name, effect)}
    params = {}
    for i in range(settings.count):
        override = &settings.values[i]
        if not override.enabled:
            continue
        key = (<const char *>override.parameter).decode("ascii")
        if name == "keyed_sidechain" and key == "source":
            continue
        if override.choice:
            option = (<const char *>override.value.option).decode("ascii")
            if option not in _options(name, key, defaults.get(key)):
                raise ValueError("unknown option for " + key)
            params[key] = option == "true" if type(defaults[key]) is bool else option
        else:
            low, high, _, integer, _ = numbers[key]
            value = float(override.value.number)
            if not low - 1e-5 <= value <= high + 1e-5:
                raise ValueError("value outside the range for " + key)
            params[key] = int(round(value)) if integer else value
    if not np.any(dry):
        return 0
    if name == "keyed_sidechain":
        if key_audio != NULL:
            params["key_audio"] = np.asarray(<const float[:frames]>key_audio)
            dry[:] = effect(dry, sample_rate=rate, **params)
    elif name == "delay":
        delay = min(frames - 1, int(params.get("time", .3) * rate))
        if delay > 0:
            wet = np.empty_like(dry)
            delay_settings(dry, wet, delay, params.get("feedback", .5),
                           params.get("mix", .5), params.get("ping_pong", False))
            dry[:] = wet
    else:
        dry[:] = _render_settings(effect, params, dry, rate, 0)
    return 0


cdef public int figlib_make_sidechain_gain(float *samples, size_t frames, int rate) except -1:
    key = np.asarray(<float[:frames]>samples)
    keyed_sidechain_gain(key, sample_rate=rate, out=key)
    return 0


cdef void delay_curve(float[:, ::1] dry, float[:, ::1] wet, double[::1] values,
                      str key, int rate):
    """Variable read head for FigLib's default feedback delay topology."""
    cdef Py_ssize_t frame, before, after, channel, frames = dry.shape[0]
    cdef double feedback, mix, distance, read, fraction, echo
    cdef float[:, ::1] history = np.zeros_like(np.asarray(dry))
    cdef bint vary_time = key == "time"
    cdef bint vary_feedback = key == "feedback"
    cdef bint vary_mix = key == "mix"
    for frame in range(frames):
        feedback = min(.95, max(0.0, values[frame])) if vary_feedback else .5
        mix = values[frame] if vary_mix else .5
        distance = values[frame] * rate if vary_time else min(.3 * rate, frames - 1)
        read = frame - max(1.0, distance)
        before = <Py_ssize_t>floor(read)
        after = before + 1
        fraction = read - before
        for channel in range(2):
            echo = 0.0
            if distance >= 1:
                if before >= 0:
                    echo += history[before, channel] * (1 - fraction)
                if after >= 0 and after < frame:
                    echo += history[after, channel] * fraction
            history[frame, channel] = dry[frame, channel] + feedback * echo
            wet[frame, channel] = dry[frame, channel] + mix * feedback * echo


cdef public int figlib_process(const char *effect_name, const char *parameter_name,
                               const FxPoint *points, const double *timeline, int count, int smooth,
                               float *samples, int frames, int rate, unsigned int seed) except -1:
    cdef float[::1] pcm = <float[:frames * 2]>samples
    dry = np.asarray(pcm).reshape(frames, 2)
    name = effect_name.decode("ascii")
    key = parameter_name.decode("ascii")
    effect = EFFECT_DISPATCH[name]
    values = [float(points[i].value) for i in range(count)]
    integer = False
    if key:
        info = next((p for p in _parameters(name, effect) if p[0] == key), None)
        if info is None:
            raise ValueError("unknown numeric parameter " + key)
        _, low, high, _, integer, _ = info
        if any(value < low - 1e-5 or value > high + 1e-5 for value in values):
            raise ValueError("marker value outside the range for " + key)
    if not np.any(dry):
        return 0

    if count == 1 or all(value == values[0] for value in values):
        if timeline != NULL and name == "delay" and key in ("", "time", "feedback", "mix"):
            # The default scalar implementation uses a dense comb denominator.
            # The same feedback recurrence is linear in frames on long lanes.
            value = values[0]
            if key == "time":
                value = min(frames - 1, int(value * rate)) / rate
            wet = np.empty_like(dry)
            delay_curve(dry, wet, np.full(frames, value, dtype=np.float64), key, rate)
            dry[:] = wet
        else:
            dry[:] = _render_constant(effect, key, int(round(values[0])) if integer else values[0], dry, rate, seed)
        return 0

    if timeline != NULL:
        times = np.asarray([timeline[i] for i in range(count)], dtype=np.float64)
    else:
        times = np.asarray([points[i].time for i in range(count)], dtype=np.float64)
        times *= (frames - 1) / JB_FX_TIME
    positions = np.arange(frames)
    if smooth:
        curve = np.interp(positions, times, values)
    else:
        curve = np.asarray(values)[np.searchsorted(times, positions, side="right") - 1]

    # These FigLib controls accept a per-sample value directly. For delay,
    # retain feedback history while the automated read position moves.
    if (name, key) == ("distortion", "drive"):
        dry[:] = _fit(effect(dry, drive=curve[:, None]), frames)
        return 0
    if name == "delay" and key in ("time", "feedback", "mix"):
        wet = np.empty_like(dry)
        delay_curve(dry, wet, curve, key, rate)
        dry[:] = wet
        return 0

    wet = np.empty_like(dry)
    boundaries = np.ceil(times).astype(int)
    if not smooth or (integer and max(values) - min(values) <= 7):
        # Discrete controls retain their discrete values in Smooth mode.
        if smooth:
            rounded = np.rint(curve).astype(int)
            for value in np.unique(rounded):
                chosen = rounded == value
                wet[chosen] = _render_constant(effect, key, int(value), dry, rate, seed)[chosen]
        else:
            for i, value in enumerate(values):
                start = boundaries[i]
                end = boundaries[i + 1] if i + 1 < count else frames
                if start < end:
                    rendered = _render_constant(effect, key, int(round(value)) if integer else value, dry, rate, seed)
                    wet[start:end] = rendered[start:end]
    else:
        # Scalar-only FigLib effects receive several actual parameter values
        # along the ramp. Render from the step start to retain their history.
        previous = _render_constant(effect, key, int(round(values[0])) if integer else values[0], dry, rate, seed)
        for i in range(1, count):
            subdivisions = min(4, max(1, (boundaries[i] - boundaries[i - 1]) // 128))
            old_time = times[i - 1]
            for part in range(1, subdivisions + 1):
                fraction = part / subdivisions
                time = times[i - 1] + (times[i] - times[i - 1]) * fraction
                value = values[i - 1] + (values[i] - values[i - 1]) * fraction
                following = _render_constant(effect, key, int(round(value)) if integer else value, dry, rate, seed)
                start, end = int(np.ceil(old_time)), int(np.ceil(time))
                blend = ((positions[start:end] - old_time) / (time - old_time))[:, None]
                wet[start:end] = previous[start:end] * (1 - blend) + following[start:end] * blend
                previous, old_time = following, time
        wet[boundaries[-1]:] = previous[boundaries[-1]:]
    dry[:] = wet
    return 0
