"""Render a complete slice effect with simultaneous parameter modulation."""
from collections import OrderedDict
import inspect
import json
import numpy as np

from tape_automation import figlib, fixed_delay
from tape_effect_catalog import effect_catalog
from tape_project import RATE


def curve_frames(tape, lane):
    return sorted((tape.frame(tick), value) for tick, value in {0: lane.initial, **dict(lane.points)}.items())


def control_value(anchors, frame, lane):
    times, values = zip(*anchors)
    value = (float(np.interp(frame, times, values)) if lane.smooth else
             values[max(0, np.searchsorted(times, frame, side='right')-1)])
    return round(value) if lane.integer else value


def curve_array(tape, lane, frames):
    times, values = zip(*curve_frames(tape, lane))
    positions = np.arange(frames)
    curve = (np.interp(positions, times, values) if lane.smooth else
             np.asarray(values)[np.searchsorted(times, positions, side='right')-1])
    return np.rint(curve) if lane.integer else curve


def apply_effect(tape, dry, slot, seed):
    if not slot.enabled or not len(dry) or not np.any(dry):
        return dry
    frames = len(dry)
    amount = curve_array(tape, slot.amount, frames) if slot.amount.enabled else np.ones(frames)
    if not np.any(amount):
        return dry
    dispatch = figlib()[0]
    if slot.effect not in effect_catalog():
        raise ValueError(f'Effect unavailable: {slot.effect}')
    func, specs = dispatch[slot.effect], effect_catalog()[slot.effect][1]
    config = {}
    for key, value in slot.values.items():
        if key in slot.disabled:
            continue
        spec = specs.get(key)
        if spec is None or spec['kind'] not in ('choice', 'bool'):
            raise ValueError(f'Unknown effect option: {slot.effect} / {key}')
        if spec['kind']=='choice' and value not in spec['choices'] or spec['kind']=='bool' and type(value) is not bool:
            raise ValueError(f'Invalid effect option: {slot.effect} / {key}')
        config[key] = value
    controls = [lane for lane in slot.controls if lane.enabled]
    for lane in controls:
        if lane.parameter not in specs or specs[lane.parameter]['kind'] in ('choice', 'bool'):
            raise ValueError(f'Unknown effect control: {slot.effect} / {lane.parameter}')
    anchors = {lane.parameter: curve_frames(tape, lane) for lane in controls}
    # FigLib supports a drive array directly: one exact pass, even with many points.
    varying = [lane for lane in controls if any(value != lane.initial for _, value in lane.points)]
    if slot.effect == 'distortion' and all(lane.parameter=='drive' for lane in varying):
        args = {**config, **{lane.parameter: control_value(anchors[lane.parameter], 0, lane) for lane in controls}}
        drive = next((lane for lane in controls if lane.parameter=='drive'), None)
        if drive is not None:
            args['drive'] = curve_array(tape, drive, frames)[:, None]
        wet = np.asarray(func(dry.copy(), **args), dtype=np.float32)
        return np.asarray(dry+(wet-dry)*amount[:, None], dtype=np.float32)

    rendered = OrderedDict()
    def render(at):
        args = {**config, **{lane.parameter: control_value(anchors[lane.parameter], at, lane) for lane in controls}}
        key = json.dumps(args, sort_keys=True)
        if key in rendered:
            rendered.move_to_end(key)
            return rendered[key]
        if slot.effect=='delay' and not args.get('ping_pong', False) and set(args)<= {'time','feedback','mix','ping_pong'}:
            output = fixed_delay(dry, args)
        else:
            signature = inspect.signature(func).parameters
            if 'sample_rate' in signature or any(p.kind==p.VAR_KEYWORD for p in signature.values()):
                args['sample_rate'] = RATE
            state = np.random.get_state()
            try:
                np.random.seed(seed)
                source = np.tile(dry, (2048//frames+1, 1)) if slot.effect=='spectral_freeze' and frames<=2048 else dry.copy()
                output = np.asarray(func(source, **args), dtype=np.float32)[:frames]
            finally:
                np.random.set_state(state)
        if output.ndim==1:
            output = np.repeat(output[:, None], 2, axis=1)
        if output.ndim!=2 or output.shape[1]!=2 or not np.isfinite(output).all():
            raise ValueError(f'{slot.effect} returned invalid audio')
        if len(output)<frames:
            output = np.pad(output, ((0, frames-len(output)), (0,0)))
        if output.nbytes<=32*1024*1024:
            rendered[key] = output
            while sum(value.nbytes for value in rendered.values())>32*1024*1024:
                rendered.popitem(last=False)
        return output

    boundaries = sorted({0, frames, *(frame for lane in controls for frame, _ in anchors[lane.parameter] if 0<frame<frames)})
    wet = np.empty_like(dry)
    for start, end in zip(boundaries, boundaries[1:]):
        # Smooth controls interpolate together. Stepped controls stay fixed until
        # their marker; a different control's smooth curve must not blur that jump.
        smooth = any(lane.smooth and control_value(anchors[lane.parameter], start, lane)!=
                     control_value(anchors[lane.parameter], end-1, lane) for lane in controls)
        segments = min(4, max(1,(end-start)//128)) if smooth else 1
        first = start
        previous = render(start)
        for segment in range(1,segments+1):
            last = start+(end-start)*segment//segments
            if smooth:
                after = render(last-1)
                blend = np.linspace(0,1,last-first,dtype=np.float32)[:,None]
                wet[first:last] = previous[first:last]+(after[first:last]-previous[first:last])*blend
                previous = after
            else:
                wet[first:last] = previous[first:last]
            first = last
    return np.asarray(dry+(wet-dry)*amount[:, None],dtype=np.float32)
