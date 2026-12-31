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
import soundfile as sf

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
with mock.patch.object(module.App, 'new_sound', init_sound), mock.patch.object(module.App, '_fit_desktop'), \
     mock.patch.object(module.App, '_update_synth_preview'), mock.patch.object(module.App, 'schedule_waveform'):
    app = module.App(root)
app.schedule_waveform = mock.Mock()  # This test drives Tk with update(), not its threaded mainloop.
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
    app.arpeggiator.set(True)
    app.show_chord_library()
    pump()
    library = next(w for w in root.winfo_children() if isinstance(w, tk.Toplevel) and w.title() == 'Chord Library')
    def descendants(widget):
        for child in widget.winfo_children():
            yield child
            yield from descendants(child)
    children = list(descendants(library))
    root_picker = next(w for w in children if w.winfo_class() == 'TCombobox')
    root_picker.set('C4')
    root_picker.event_generate('<<ComboboxSelected>>')
    tree = next(w for w in children if w.winfo_class() == 'Treeview')
    rows = [item for group in tree.get_children() for item in tree.get_children(group)]
    minor = next(item for item in rows if tree.item(item, 'text') == 'Minor')
    tree.selection_set(minor)
    pump()
    next(w for w in children if w.winfo_class() == 'TButton' and w.cget('text') == 'Use chord').invoke()
    pump()
    assert app.custom_notes == {60, 63, 67} and app.edit_chord.get()
    with mock.patch.object(app, 'play'):
        app.trigger_key(63)
        app.trigger_key(65)
    assert app.current_notes == [60, 65, 67]
    panel.use_current()
    assert panel.notes.get() == 'C4 F4 G4'
    app.arpeggiator.set(False)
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
    backing = []
    app.playback_menu.sender = lambda source, action: backing.append((source, action)) or 'Backing playback started'
    for button in (panel.assigned_keys_button, panel.selected_play_button, panel.take_play_button, app.arp_play_button):
        before = len(backing)
        button.event_generate('<Button-3>', rootx=100, rooty=100)
        pump(.02)
        menu = app.playback_menu.menu
        assert menu is not None
        assert [menu.entrycget(index, 'label') for index in (2, 3, 4)] == ['TempTape', 'TemporAcid', 'TempSamp']
        tape_menu = menu.nametowidget(menu.entrycget(2, 'menu'))
        tape_menu.invoke(0)
        wait(lambda: len(backing) > before)
        assert backing[-1] == ('tape', 'play')
        menu.unpost()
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
        panel.toggle_take()
        assert panel.player.recorder.recording
        if real_audio:
            wait(lambda: panel.player.recorder.frames > 0)
        else:
            panel.player.mix_chunk(1)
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
            panel.player.mix_chunk(512)
        pump(.4)
        assert panel.player.recorder.recording, (panel.player.recorder.frames, panel.player.error,
                                                panel.player.recorder.error, app.status.get())
        panel.toggle_take()
        take = panel.player.recorder.path
        assert take is not None and not panel.player.recorder.recording, (panel.player.recorder.frames,
            panel.player.error, panel.player.recorder.error, app.status.get())
        take_audio, rate = sf.read(take, always_2d=True)
        assert len(take_audio) and np.max(np.abs(take_audio)) > .0001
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
        from figsynth import performance_ui
        with tempfile.TemporaryDirectory() as output:
            export = Path(output)/'live.wav'
            with mock.patch.object(performance_ui, 'EXPORTS', output), \
                 mock.patch.object(performance_ui.filedialog, 'asksaveasfilename', return_value=str(export)):
                app.export()  # Toolbar export must export the take, not another note.
                wait(lambda: not panel.take_busy)
            assert export.read_bytes() == take.read_bytes()
            with mock.patch.object(performance_ui, 'send_take_file') as send:
                app.send_sample_to('sampler')
                wait(lambda: not panel.take_busy)
                send.assert_called_once_with(take, 'sampler')
        panel.play_take()
        if not real_audio:
            replay = panel.player.mix_chunk(len(take_audio)+256)
            np.testing.assert_allclose(replay[:len(take_audio)], take_audio, atol=1e-7)
        pump(.1)
        panel.stop()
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
    print('PASS: editable chords, cached keys, live takes, backing-app right-click playback menus, typing and tab switches')
finally:
    if recording:
        if monitor.poll() is None:
            monitor.terminate()
            monitor.wait(timeout=3)
        recording.close()
    app.close_figsynth()
