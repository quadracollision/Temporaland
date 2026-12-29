"""Complete effect cards built from the same metadata as FigSynth/TemporAcid."""
from copy import deepcopy
from functools import lru_cache
import inspect

from tape_automation import catalog, figlib, new_lane
from tape_project import ClipEffect, Lane


@lru_cache(maxsize=1)
def effect_catalog():
    dispatch, control, ranges = figlib()
    from figsynth.parameters import ENUM_OPTIONS
    found = {}
    for key, func in dispatch.items():
        if key in ('pure_data', 'keyed_sidechain'):
            continue
        controls = {}
        for parameter in inspect.signature(func).parameters.values():
            name, default = parameter.name, parameter.default
            if name == 'sample_rate' or type(default) not in (str, bool, int, float):
                continue
            spec = dict(control(name, default, func))
            spec['default'] = default
            spec['label'] = getattr(func, 'parameter_specs', {}).get(name, {}).get('label', name.replace('_', ' '))
            if type(default) is str:
                spec.update(kind='choice', choices=ENUM_OPTIONS.get((key, name), (default,)))
            elif type(default) is not bool:
                if name not in catalog().get(key, ('', {}))[1]:
                    continue
                _, low, high, _, integer, logarithmic = catalog()[key][1][name]
                spec.update(low=low, high=high, integer=integer, logarithmic=logarithmic)
            controls[name] = spec
        if controls:
            found[key] = (getattr(func, 'display_name', key.replace('_', ' ')), controls)
    return found


def new_effect(key):
    _, specs = effect_catalog()[key]
    effect = ClipEffect(key)
    for name, spec in specs.items():
        if spec['kind'] in ('choice', 'bool'):
            effect.values[name] = spec['default']
        else:
            effect.controls.append(new_lane(key, name, True))
    return effect


def legacy_effect(lane):
    effect = new_effect(lane.effect)
    effect.enabled = lane.enabled
    effect.disabled = list(effect.values)
    for index, control in enumerate(effect.controls):
        if control.parameter == lane.parameter:
            effect.controls[index] = deepcopy(lane)
            effect.controls[index].enabled = True
        else:
            control.enabled = False
    return effect


def effect_signature(effect):
    from dataclasses import asdict
    from tape_automation import lane_signature
    saved = asdict(effect)
    saved.pop('collapsed', None)
    saved['controls'] = [lane_signature(lane) for lane in effect.controls if lane.enabled]
    saved['values'] = {key: value for key, value in effect.values.items() if key not in effect.disabled}
    saved.pop('disabled', None)
    saved['amount'] = lane_signature(effect.amount)
    return saved
