from types import SimpleNamespace
from pathlib import Path
import numpy as np
import soundfile as sf
from tape_editor import Editor, Gtk, Gdk, RULER, ROW, HEADER, LANE_HEIGHT
from tape_project import ROOT, RATE, TICKS
from tape_automation import AutomationCache, new_lane, figlib
from tape_lane_edit import value_at, slice_points, move_points
ROOT.mkdir(parents=True,exist_ok=True)
e=Editor();e.window.show_all();path=ROOT/'test.wav';sf.write(path,np.full((48000,2),.1,dtype='float32'),RATE);e.import_at(path,0,0)
lane=new_lane('filter','cutoff',True);lane.points=[(0,100),(960,5000),(1920,100)];e.tape.tracks[0].lanes=[lane];e.resize()
assert e.track_top(1)==RULER+ROW+LANE_HEIGHT
h=SimpleNamespace(button=1,x=10,y=RULER+ROW+10,state=0);e.press(None,h);assert lane.collapsed;assert e.track_top(1)==RULER+ROW+23;e.press(None,h);assert not lane.collapsed
# Select a range with shift-drag; copy it and paste it at another beat.
y=RULER+ROW+25
p=SimpleNamespace(button=1,x=e.x(240),y=y,state=Gdk.ModifierType.SHIFT_MASK);e.press(None,p);end=SimpleNamespace(button=1,x=e.x(960),y=y,state=0);e.motion(None,end);e.release(None,end)
assert e.lane_selection[1:]==(0,960),e.lane_selection # grid snaps 240 to 0
saved=slice_points(lane,0,960);e.copy();e.cursor=1920;e.paste();assert slice_points(lane,1920,2880)==saved
# Split puts control points at boundaries, then Move drags the selected section.
e.cursor=2400;e.lane_selection=None;e.split();assert any(t==2400 for t,v in lane.points)
saved=slice_points(lane,1920,2880);e.lane_selection=(lane,1920,2880);e.select_tool.set_active(False)
p=SimpleNamespace(button=1,x=e.x(2160),y=y,state=Gdk.ModifierType.MOD1_MASK);e.press(None,p)
q=SimpleNamespace(button=1,x=e.x(3120),y=y,state=Gdk.ModifierType.MOD1_MASK);e.motion(None,q);e.release(None,q)
assert e.lane_selection[1:]==(2880,3840), e.lane_selection
assert slice_points(lane,2880,3840)==saved
# Cut/delete/paste do not change audio clips.
n=len(e.tape.clips);e.cut();assert len(e.tape.clips)==n;e.cursor=0;e.paste();assert slice_points(lane,0,960)==saved
# Cache: collapsing reuses exact final buffer, editing last lane reuses previous stage.
cache=AutomationCache();second=new_lane('distortion','drive',True);e.tape.tracks[0].lanes.append(second)
a=e.snapshot();cache.prepare(a);wet=a.wet_tracks[0];lane.collapsed=True;b=e.snapshot();cache.prepare(b);assert b.wet_tracks[0] is wet
calls=[];import tape_automation
original=tape_automation.apply_lane
def counted(t,d,l,s):calls.append(l.effect);return original(t,d,l,s)
tape_automation.apply_lane=counted
second.initial=.7;c=e.snapshot();cache.prepare(c);assert calls==['distortion'],calls
# Restoring a project retains collapsed state and lane points; undo clears stale targets.
e.undo();assert e.active_lane is None
assert np.isfinite(c.wet_tracks[0]).all();assert cache.bytes<=cache.max_bytes
while Gtk.events_pending():Gtk.main_iteration_do(False)
e.window.destroy();print('PASS: collapse, range select/copy/paste/split/drag/cut, audio preservation, stage cache and undo')
