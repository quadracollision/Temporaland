"""Real transport-socket checks; run with a private HOME, PulseAudio and Xvfb.

Optional TEMPSAMP_TEST_BINARY / TEMPORACID_TEST_BINARY exercise the C apps.
The caller must isolate TEMPORAMAN_MOBILE_RUNTIME from the shared desktop.
"""
import os
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'libs/runtime'))
from temporaman_paths import configure
configure(__file__, apps=('figsynth2', 'temptape'))
from figsynth.playback_menu import transport_command
from sample_share import request
from tape_editor import Editor, Gtk
from mobile.tape import attach
import numpy as np
import soundfile as sf

editor = Editor()
bridge = attach(editor)
processes = []
home = Path(os.environ['HOME'])
source = home/'backing-test.wav'
audio = np.zeros((44100*4, 2), dtype='float32')
audio[:128] = .01
sf.write(source, audio, 44100)
editor.import_at(source, 0, 0)

def pump():
    while Gtk.events_pending():
        Gtk.main_iteration_do(False)
    time.sleep(.005)

def call(function, *args):
    result = queue.Queue()
    def work():
        try:
            result.put((function(*args), None))
        except Exception as error:
            result.put((None, error))
    threading.Thread(target=work, daemon=True).start()
    until = time.monotonic()+15
    while result.empty():
        assert time.monotonic() < until, 'Transport timed out'
        pump()
    value, error = result.get()
    if error:
        raise error
    return value

def wait_playing(source, expected):
    until = time.monotonic()+10
    while bool(call(request, source).get('playing')) != expected:
        assert time.monotonic() < until, call(request, source)
        pump()

try:
    call(transport_command, 'tape', 'play')
    wait_playing('tape', True)
    original = editor.transport
    assert 'already playing' in call(transport_command, 'tape', 'play')
    assert editor.transport is original
    call(transport_command, 'tape', 'stop')
    wait_playing('tape', False)
    print('PASS: real TempTape playback starts at its cursor, repeated Play keeps the transport running, Stop ends it')
    for app, setting in [('acid', 'TEMPORACID_TEST_BINARY'), ('sampler', 'TEMPSAMP_TEST_BINARY')]:
        if setting not in os.environ:
            continue
        env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy',
               'SDL_RENDER_DRIVER': 'software', 'TEMPORAMAN_APP_LAUNCHER': '/bin/true'}
        log = (home/(app+'-backing.log')).open('w')
        process = subprocess.Popen([os.environ[setting]], env=env, stdout=log, stderr=log)
        processes.append(process)
        until = time.monotonic()+10
        while True:
            try:
                call(request, app)
                break
            except (FileNotFoundError, ConnectionRefusedError):
                assert time.monotonic() < until
                pump()
        call(transport_command, app, 'play')
        wait_playing(app, True)
        assert 'already playing' in call(transport_command, app, 'play')
        wait_playing(app, True)
        call(transport_command, app, 'stop')
        wait_playing(app, False)
        if app == 'acid':
            call(transport_command, app, 'play_page')
            wait_playing(app, True)
            call(transport_command, app, 'stop')
        process.terminate()
        process.wait(timeout=5)
        log.close()
        print('PASS: real '+app+' transport play/stop and repeated-Play protection')
finally:
    for process in processes:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)
    if editor.transport:
        editor.play()
    bridge.close()
    editor.window.destroy()
