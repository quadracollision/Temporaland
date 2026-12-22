"""Optional compiled offline kernels; original Python remains the fallback.

Only float32 mono/stereo inputs use these kernels. Double precision and other
layouts retain the reference implementation, including its dtype semantics.
"""
import ctypes
from pathlib import Path

import numpy as np

try:
    _library = ctypes.CDLL(str(Path(__file__).with_name('_render_kernels.so')))
except OSError:
    _library = None

if _library:
    _pointer = ctypes.POINTER(ctypes.c_float)
    for _name, _parameters in (('fig_ladder', 4), ('fig_303', 6)):
        _function = getattr(_library, _name)
        _function.restype = None
        _function.argtypes = [_pointer, _pointer, ctypes.c_size_t, ctypes.c_int] + [ctypes.c_double] * _parameters


def render(name, audio, *parameters):
    if (_library is None or audio.dtype != np.float32 or audio.ndim not in (1, 2)
            or (audio.ndim == 2 and audio.shape[1] not in (1, 2))):
        return None
    source = np.ascontiguousarray(audio)
    output = np.empty_like(source)
    getattr(_library, name)(source.ctypes.data_as(_pointer), output.ctypes.data_as(_pointer),
                          len(source), source.shape[1] if source.ndim == 2 else 1, *parameters)
    return output
