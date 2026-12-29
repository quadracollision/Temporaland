"""Native X11 regression: waveform clicks keep their time and viewport.

Run with a temporary TEMPORATAPE_HOME, PYTHONPATH pointing at temporatape,
and xvfb-run. Uses real mouse events; never connects to a shared desktop.
"""
from dataclasses import replace
import subprocess
import time

import numpy as np
import soundfile as sf

from tape_editor import Editor, Gtk, RULER
from tape_project import ROOT, BAR, RATE, TICKS, Track


def pump():
    for _ in range(4):
        while Gtk.events_pending():
            Gtk.main_iteration_do(False)
        time.sleep(.025)


def xdo(*args):
    subprocess.run(['xdotool', *map(str, args)], check=True)


def point(tick, y):
    origin = editor.canvas.get_window().get_origin()
    return origin[-2] + round(editor.x(tick)), origin[-1] + round(y)


def click(tick, y):
    xdo('mousemove', *point(tick, y), 'click', 1)
    pump()


def drag(start, end, y):
    xdo('mousemove', *point(start, y), 'mousedown', 1)
    pump()
    xdo('mousemove', *point(end, y))
    pump()
    xdo('mouseup', 1)
    pump()


ROOT.mkdir(parents=True, exist_ok=True)
editor = Editor()
editor.window.show_all()
pump()
xdo('windowfocus', editor.window.get_window().get_xid())
source = ROOT / 'click-test.wav'
sf.write(source, np.full((RATE * 2, 2), .1, dtype=np.float32), RATE)
editor.import_at(source, 0, 0)
pump()
clip = editor.tape.clips[0]
original = replace(clip)
y = editor.track_top(0) + 30
# A highlighted range arms a potential move; an ordinary click must instead
# collapse it at the clicked time, including ranges that begin at zero.
for control in (editor.snap, editor.tempo, editor.select_tool):
    editor.select_tool.set_active(False)
    editor.selection = (0, BAR, 0)
    editor.cursor = 0
    control.grab_focus()
    pump()
    click(BAR // 2, y)
    assert editor.cursor == BAR // 2, editor.cursor
    assert editor.selection is None
    assert clip == original
    assert editor.window.get_focus() is editor.canvas
# New ranges and deliberate range moves retain their previous behavior.
editor.select_tool.set_active(True)
drag(TICKS, 3 * TICKS, y)
assert editor.selection == (TICKS, 3 * TICKS, 0), editor.selection
assert editor.cursor == TICKS
editor.select_tool.set_active(False)
drag(2 * TICKS, 3 * TICKS, y)
assert editor.selection == (2 * TICKS, 4 * TICKS, 0), editor.selection
assert editor.selected.tick == 2 * TICKS
# A deliberate whole-clip drag still moves audio normally.
editor.selection = None
editor.tape.clips = [original]
editor.resize()
pump()
drag(TICKS, 2 * TICKS, y)
assert original.tick == TICKS, original.tick
# Switching focus from toolbar controls cannot reset either scroll axis.
editor.tape.tracks.extend(Track(f'Track {n}') for n in range(5, 13))
original.track, original.tick = 7, 12 * BAR
editor.selection = None
editor.resize()
pump()
horizontal = editor.scroll.get_hadjustment()
vertical = editor.scroll.get_vadjustment()
for control in (editor.snap, editor.tempo, editor.select_tool):
    control.grab_focus()
    pump()
    horizontal.set_value(1000)
    vertical.set_value(editor.track_top(7) - 100)
    pump()
    before = horizontal.get_value(), vertical.get_value()
    click(original.tick + BAR // 2, editor.track_top(7) + 30)
    assert (horizontal.get_value(), vertical.get_value()) == before, (before, horizontal.get_value(), vertical.get_value())
    assert editor.cursor == original.tick + BAR // 2
    assert original.track == 7 and original.tick == 12 * BAR
# The first drag after using a toolbar control must also keep its coordinates.
editor.snap.grab_focus()
pump()
before = horizontal.get_value(), vertical.get_value()
drag(original.tick + TICKS, original.tick + 2 * TICKS, editor.track_top(7) + 30)
assert original.tick == 12 * BAR + TICKS, original.tick
assert (horizontal.get_value(), vertical.get_value()) == before
editor.window.destroy()
print('PASS: native clicks retain the playhead; range selection/moving, clip dragging and scrolled focus changes work')
