import os, sys, time
from pathlib import Path
import numpy as np
from scipy import signal
root=Path(__file__).resolve().parents[2]/'libs/figlib/src';sys.path.insert(0,str(root))
from pySynth.effects import hardware, reverb
from pySynth.effects._render_fast import _library
assert _library is not None, "Build _render_kernels.so before benchmarking"
source=(root/'pySynth/effects/hardware.py').read_text()
source=source.replace('from ._render_fast import render as _fast_render', 'def _fast_render(*args): return None')
reference={};exec(compile(source,'reference','exec'),reference)
rng=np.random.default_rng(20);audio=rng.normal(0,.1,(24000,2)).astype('float32')
for name,kwargs in [('apply_moog_ladder',{}),('apply_moog_ladder',{'cutoff':11000,'drive':0.}),('apply_303_filter',{}),('apply_303_filter',{'decay':0.,'resonance':.2})]:
 t=time.perf_counter();expected=reference[name](audio,**kwargs);old=time.perf_counter()-t
 t=time.perf_counter();actual=getattr(hardware,name)(audio,**kwargs);new=time.perf_counter()-t
 print(name,kwargs,'max error',np.max(abs(actual-expected)),'seconds',old,new,'speedup',old/new,flush=True)
 np.testing.assert_allclose(actual,expected,rtol=3e-5,atol=2e-7)
for shape in [(33,), (33,2), (96000,2)]:
 audio=rng.normal(0,.1,shape).astype('float32');wet=np.zeros_like(audio);t=time.perf_counter()
 for millis in [29.7,37.1,41.1,43.7]:
  d=int(millis*48000/1000);g=10**(-3*d/48000/(.5+.5*4.5));a=np.zeros(d+1);a[0]=1;a[-1]=-g
  wet+=signal.lfilter([1.],a,audio,axis=0)
 for millis in [5,1.7]:
  d=int(millis*48000/1000);a=np.zeros(d+1);a[0]=1;a[-1]=-.7;b=np.zeros(d+1);b[0]=-.7;b[-1]=1
  wet=signal.lfilter(b,a,wet,axis=0)
 expected=.7*audio+.3*(wet*.2);old=time.perf_counter()-t;t=time.perf_counter();actual=reverb.apply_reverb(audio,sample_rate=48000);new=time.perf_counter()-t
 print('reverb',shape,'error',np.max(abs(actual-expected)),'speedup',old/new,flush=True)
 np.testing.assert_allclose(actual,expected,rtol=1e-5,atol=1e-8)
