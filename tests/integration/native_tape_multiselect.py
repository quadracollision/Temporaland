"""Native GTK integration: track groups, aligned edits and visible overflow bars.

Run in an isolated HOME/TEMPORATAPE_HOME on an Xvfb display.
"""
from types import SimpleNamespace
from dataclasses import replace
import time
import numpy as np
import soundfile as sf
from tape_editor import Editor, Gtk, Gdk, HEADER, ROW
from tape_project import ROOT, TICKS, Track
from tape_automation import new_lane

ROOT.mkdir(parents=True, exist_ok=True)
e = Editor()
e.window.show_all()
e.tape.tracks = [Track(f'Track {i+1}') for i in range(20)]
source = ROOT / 'source.wav'
sf.write(source, np.zeros((48000, 2), dtype='float32'), 48000)
for track, tick in ((0, 2*TICKS), (2, 4*TICKS), (1, 3*TICKS), (0, 6*TICKS)):
    e.import_at(source, track, tick)
a, b, untouched, tail = e.tape.clips
a.lanes = [new_lane('distortion', 'drive', True)]
a.lanes[0].points = [(0, .1), (TICKS, .8)]
e.resize()
def pump():
    until = time.monotonic()+.2
    while time.monotonic() < until:
        while Gtk.events_pending(): Gtk.main_iteration_do(False)
        time.sleep(.005)
def event(x, y, state=0):
    return SimpleNamespace(button=1, x=x, y=y, state=state, type=Gdk.EventType.BUTTON_PRESS)
def header(track, state=0):
    e.press(None, event(10, e.track_top(track)+12, state))
pump()
bar = e.scroll.get_vscrollbar()
assert not e.scroll.get_overlay_scrolling()
assert bar.get_mapped() and bar.get_allocated_width() > 0
adjustment = e.scroll.get_vadjustment()
assert adjustment.get_upper() > adjustment.get_page_size()
adjustment.set_value(adjustment.get_upper()-adjustment.get_page_size())
pump()
assert e.track_top(19) >= adjustment.get_value()
assert e.track_top(20) <= adjustment.get_value()+adjustment.get_page_size()+1
adjustment.set_value(0)
header(0); header(2, Gdk.ModifierType.CONTROL_MASK)
assert e.selected_tracks == {0, 2}
assert {id(c) for c in e.selected_audio()} == {id(a), id(b), id(tail)}
e.copy(); assert sorted((c.track,c.tick) for c in e.clipboard) == [(0,0),(0,4*TICKS),(2,2*TICKS)]
e.track, e.cursor = 18, 12*TICKS
e.paste(); pasted = e.tape.clips[-3:]
assert sorted((c.track,c.tick) for c in pasted) == [(18,12*TICKS),(18,16*TICKS),(20,14*TICKS)]
assert len(e.tape.tracks) == 21
pasted_a = next(c for c in pasted if c.lanes)
pasted_a.lanes[0].points.append((2*TICKS,.3))
assert len(a.lanes[0].points) == 2
assert any(c is untouched for c in e.tape.clips)
e.undo(); a,b,untouched,tail=e.tape.clips
header(0);header(2,Gdk.ModifierType.CONTROL_MASK)
before=e.tape.document(); origin=event(e.x(3*TICKS),e.track_top(0)+30)
e.press(None,origin)
assert e.group_drag
move=event(origin.x+e.scale*TICKS,e.track_top(1)+30)
e.motion(None,move);e.release(None,move)
assert [(c.track,c.tick) for c in e.tape.clips] == [(1,3*TICKS),(3,5*TICKS),(1,3*TICKS),(1,7*TICKS)]
assert e.selected_tracks == {1,3}
e.undo(); assert e.tape.document()==before
# Clip groups also work without selecting entire tracks.
a,b,untouched,tail=e.tape.clips
click=event(e.x(3*TICKS),e.track_top(0)+30)
e.press(None,click);e.release(None,click)
e.press(None,event(e.x(5*TICKS),e.track_top(2)+30,Gdk.ModifierType.CONTROL_MASK))
assert {id(c) for c in e.selected_audio()} == {id(a),id(b)}
e.cut();assert len(e.tape.clips)==2 and any(c is untouched for c in e.tape.clips)
e.undo();assert len(e.tape.clips)==4
header(0);header(2,Gdk.ModifierType.SHIFT_MASK)
assert e.selected_tracks == {0,1,2} and len(e.selected_audio())==4
header(2,Gdk.ModifierType.CONTROL_MASK);assert e.selected_tracks=={0,1}
e.duplicate();assert len(e.selected_audio())==3 and len(e.tape.clips)==7
e.delete();assert len(e.tape.clips)==4
# Ordinary single-clip copy/paste still uses the chosen destination track.
e.clear_group();e.selected=e.tape.clips[0];e.copy();e.track=7;e.cursor=0;e.paste()
assert e.tape.clips[-1].track==7 and e.tape.clips[-1].tick==0
pump();e.window.destroy()
print('PASS: 20-track visible scrollbar, bottom track reachable; Ctrl/Shift track and clip groups; aligned multi-track copy/paste/move/cut/duplicate/delete/undo; clip FX isolation; single-clip paste unchanged')
