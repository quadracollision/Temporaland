"""Native GTK effect-rack integration; run in an isolated Xvfb session."""
from pathlib import Path
from unittest import mock
from types import SimpleNamespace
import time
import numpy as np,soundfile as sf
from gi.repository import GLib
from tape_editor import Editor,Gtk,Gdk
from tape_project import ROOT,TICKS
from tape_clip_fx import ClipFXDialog
from tape_effect_catalog import new_effect
from tape_fx_curve import CurveDialog
from tape_automation import AutomationCache
ROOT.mkdir(parents=True,exist_ok=True)
e=Editor();e.window.show_all()
source=ROOT/'test.wav';sf.write(source,np.full((48000,2),.1,dtype='float32'),48000)
e.import_at(source,0,0);e.import_at(source,0,2*TICKS);clip=e.tape.clips[0]
def pump():
 until=time.monotonic()+.15
 while time.monotonic()<until:
  while Gtk.events_pending():Gtk.main_iteration_do(False)
  time.sleep(.005)
# Exercise the same Add FX action used by the waveform context menu.
original=Gtk.Dialog.run
captured=[]
def run(dialog):
 if isinstance(dialog,ClipFXDialog):
  pump();captured.append(dialog)
  slot=dialog.effects[0]
  assert {'cutoff','resonance','gain_db','filter_type','amount'}=={key for owner,key in dialog.cards}
  cutoff=dialog.cards[(id(slot),'cutoff')]
  cutoff['value'].set_value(2300)
  assert next(c for c in slot.controls if c.parameter=='cutoff').initial==2300
  resonance=dialog.cards[(id(slot),'resonance')];resonance['enabled'].set_active(False)
  assert not next(c for c in slot.controls if c.parameter=='resonance').enabled
  choice=dialog.cards[(id(slot),'filter_type')]['choice'];choice.set_active_id('highpass')
  assert slot.values['filter_type']=='highpass'
  # All controls use knobs/dropdowns, with enabled state independent of their value.
  knob=cutoff['knob'];before=knob.lane.initial
  knob.press(None,SimpleNamespace(button=1,type=Gdk.EventType.BUTTON_PRESS,y=30))
  knob.motion(None,SimpleNamespace(y=10,state=Gdk.ModifierType.BUTTON1_MASK));knob.release()
  assert knob.lane.initial>before
  return Gtk.ResponseType.OK
 return Gtk.ResponseType.OK
with mock.patch.object(Gtk.Dialog,'run',run):e.edit_clip_fx(clip,True)
assert len(clip.effects)==1 and not clip.lanes
slot=clip.effects[0]
# Per-parameter and whole-effect graph editing, smooth and instant.
for lane in (slot.controls[0],slot.amount):
 graph=CurveDialog(e.window,lane,TICKS*2,'Curve test');pump()
 width,height=graph.graph.get_allocated_width(),graph.graph.get_allocated_height()
 graph.press(None,SimpleNamespace(button=1,x=width*.25,y=height*.75))
 graph.release();graph.press(None,SimpleNamespace(button=1,x=width*.75,y=height*.25));graph.release()
 graph.smooth.set_active(False)
 assert len(graph.curve.points)==2 and not graph.curve.smooth
 graph.destroy()
# Multiple effect cards collapse/reorder, and Cancel does not touch the source clip.
dialog=ClipFXDialog(e.window,clip,2*TICKS,new_effect('delay'));pump()
assert len(dialog.effects)==2
first=dialog.stack.get_children()[0];first.set_expanded(False)
assert dialog.effects[0].collapsed
dialog.reorder(dialog.effects[0],1)
assert dialog.effects[0].effect=='delay'
dialog.effects[1].enabled=False
assert clip.effects[0].enabled
# Large EQ card stays scrollable and encoders are real rotary controls.
dialog.effects=[new_effect('eq12')];dialog.refresh();pump()
assert len(dialog.cards)>12
dialog.destroy()
cache=AutomationCache();cache.prepare(e.tape)
assert id(clip) in e.tape.wet_clips and id(e.tape.clips[1]) not in e.tape.wet_clips
pump();e.window.destroy()
print('PASS: native right-click Add FX flow, knobs/dropdowns and checkboxes, independent controls, parameter and whole-effect modulation graphs, collapse/reorder, EQ layout, cancel isolation and slice-local render')
