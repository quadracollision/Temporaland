"""Exercise the real Tk assignment editor in a private desktop session.

Set FIGSYNTH_REAL_AUDIO_TEST=1 with a private PulseAudio null sink to also
capture the player's output. CI checks the UI without needing an audio daemon.
"""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import time
import tkinter as tk
from unittest import mock

import numpy as np

root_path = Path(__file__).resolve().parents[2]
entrypoint = os.environ.get('FIGSYNTH_TEST_ENTRYPOINT', root_path/'apps/figsynth2/main.py')
spec = importlib.util.spec_from_file_location('figkeys_entry', entrypoint)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
root = tk.Tk()
root.report_callback_exception = lambda *args: errors.append(args)
errors = []
new_sound = module.App.new_sound
def init_sound(app):
    app.genre.set(module.INIT_PRESET)
    new_sound(app)
with mock.patch.object(module.App, 'new_sound', init_sound), mock.patch.object(module.App, '_fit_desktop'):
    app = module.App(root)
panel = app.performance
real_audio = os.environ.get('FIGSYNTH_REAL_AUDIO_TEST') == '1'
if not real_audio:
    panel.player.start = mock.Mock()

def pump(seconds=.1):
    until = time.monotonic()+seconds
    while time.monotonic() < until:
        root.update()
        time.sleep(.005)

def wait(test):
    until = time.monotonic()+15
    while not test():
        assert time.monotonic() < until, app.status.get()
        pump(.02)

recording = None
try:
    app.duration.set('.3')
    app.tabs.select(panel)
    pump()
    for key, notes in [('q', 'C4 Eb4 G4'), ('w', 'Eb4'), ('e', 'G4')]:
        panel.key.set(key)
        panel.notes.set(notes)
        panel.assign()
        wait(lambda: not panel.busy)
        assert key in panel.bank.assignments, app.status.get()
    assert panel.bank.assignments['q'].notes == (60, 63, 67)
    assert panel.table.get_children() == ('q', 'w', 'e')
    if real_audio:
        recording = tempfile.TemporaryFile()
        monitor = subprocess.Popen(['parec', '--raw', '--format=float32le', '--rate=44100',
                                    '--channels=2', '--device='+os.environ['PULSE_SINK']+'.monitor'],
                                   stdout=recording, stderr=subprocess.DEVNULL)
        pump(.15)
    root.focus_force()
    panel.table.focus_set()
    pump()
    with mock.patch.object(app, 'render', side_effect=AssertionError('Rendered on key press')), \
         mock.patch.object(app, 'play', side_effect=AssertionError('Used live render path')), \
         mock.patch.object(panel.player, 'trigger', wraps=panel.player.trigger) as trigger:
        for key in ('q', 'q', 'w', 'e'):
            root.event_generate('<KeyPress-'+key+'>')
        pump(.03)
        assert trigger.call_count == 3, trigger.call_count
        # Releasing/repressing Q is a new voice; OS key repeat is not.
        root.event_generate('<KeyRelease-q>')
        pump(.02)
        root.event_generate('<KeyPress-q>')
        pump(.03)
        assert trigger.call_count == 4
        if not real_audio:
            assert len(panel.player.mixer.voices) == 4
        pump(.4)
        assert not panel.player.error, panel.player.error
        # Text fields and Ctrl shortcuts never trigger sound.
        entry = next(w for w in panel.winfo_children() if isinstance(w, tk.LabelFrame))
        entry = next(w for w in entry.winfo_children() if w.winfo_class() == 'TEntry')
        entry.focus_set()
        pump()
        entry.event_generate('<KeyPress-q>')
        root.event_generate('<Control-KeyPress-c>')
        pump()
        assert trigger.call_count == 4
    if real_audio:
        monitor.terminate()
        monitor.wait(timeout=3)
        recording.seek(0)
        pcm = np.frombuffer(recording.read(), dtype='<f4')
        assert len(pcm) and float(np.max(np.abs(pcm))) > .01, 'No audio reached the private sink'
        assert panel.player.process.poll() is None
        print('PASS: persistent PulseAudio output captured from the private sink monitor')
    panel.key.set('q')
    panel.notes.set('C4')
    app.duration.set('0')
    original = panel.bank.assignments['q']
    panel.assign()
    wait(lambda: not panel.busy)
    assert panel.bank.assignments['q'] is original, 'Failed assignment replaced the working sound'
    app.tabs.select(0)
    pump()
    assert panel.player.process is None
    assert not panel.pressed
    app.tabs.select(panel)
    pump()
    assert len(panel.bank.assignments) == 3
    panel.table.selection_set('w')
    panel.remove()
    assert set(panel.bank.assignments) == {'q', 'e'}
    assert not errors, errors
    print('PASS: Tk chord/single-note assignments, cached polyphonic keyboard playback, repeat suppression, typing, failed-replacement recovery, tab switches and removal')
finally:
    if recording:
        if monitor.poll() is None:
            monitor.terminate()
            monitor.wait(timeout=3)
        recording.close()
    app.close_figsynth()
