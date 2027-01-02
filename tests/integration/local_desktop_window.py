"""Nested-desktop smoke test: run under an authenticated private parent Xvfb.

All test applications and data live in a disposable profile. No hosted studio
is accessed. The parent must provide PulseAudio (a private null sink is fine).
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time
import json

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'libs/runtime'))
from local_workspace import Workspace, alive
from local_desktop_ui import startup
import gi
gi.require_version('Gtk', '3.0')
from gi.repository import GLib, Gtk
from unittest import mock

qa = Path(tempfile.mkdtemp(prefix='temporaland-window-'))
workspace = Workspace(qa/'profile')
def descendants(widget):
    for child in widget.get_children() if isinstance(widget, Gtk.Container) else ():
        yield child
        yield from descendants(child)

def choose_startup(mode):
    errors = []
    def choose():
        window = next(window for window in Gtk.Window.list_toplevels() if window.get_title() == 'Temporaland')
        try:
            widgets = list(descendants(window))
            if mode == 'desktop':
                next(w for w in widgets if isinstance(w, Gtk.Button) and w.get_label() == 'Open local desktop').clicked()
            else:
                next(w for w in widgets if isinstance(w, Gtk.Entry)).set_text('https://workspace.example/temporaman/')
                next(w for w in widgets if isinstance(w, Gtk.Button) and w.get_label() == 'Connect').clicked()
        except Exception as error:
            errors.append(error)
            window.destroy()
        return False
    GLib.timeout_add(100, choose)
    with mock.patch.object(workspace, 'connect', return_value=123) as connect:
        selection = startup(workspace)
        assert not errors, errors
        if mode == 'desktop':
            assert selection == ('desktop', None)
            connect.assert_not_called()
        else:
            assert selection == ('connected', 'https://workspace.example/temporaman/')
            connect.assert_called_once()
choose_startup('desktop')
choose_startup('connect')
log = (qa/'test.log').open('w')
command = [str(ROOT/'temporaland'), '--data-dir', str(workspace.data), 'desktop']
for app in ('figsynth2', 'tempsamp', 'temporacid', 'temptape'):
    command += ['--app', app]
process = subprocess.Popen(command, stdout=log, stderr=log, env={**os.environ, 'TEMPORALAND_ERROR_DIALOG': '0'})

def wait(test, message, timeout=30):
    until = time.monotonic()+timeout
    while not test():
        desktop_log = workspace.logs/'desktop.log'
        assert process.poll() is None, (qa/'test.log').read_text()+'\n'+(desktop_log.read_text() if desktop_log.exists() else '')
        if time.monotonic() >= until:
            if workspace.session():
                diagnostic_env = workspace.environment(workspace.session())
                subprocess.run(['xdotool','search','--onlyvisible','--name','.','getwindowname','%@'], env=diagnostic_env)
                from PIL import ImageGrab
                ImageGrab.grab(xdisplay=workspace.session()['DISPLAY']).save(qa/'failure.png')
            raise AssertionError(message+'; logs: '+str(workspace.logs))
        time.sleep(.1)

try:
    wait(lambda: workspace.session() is not None, 'Session did not start')
    state = workspace.session()
    env = workspace.environment(state)
    for app in ('figsynth2','tempsamp','temporacid','temptape'):
        path = workspace.runtime/(app+'.json')
        wait(lambda p=path: p.exists() and alive(json.loads(p.read_text())), app+' did not start')
    def windows_ready():
        result = subprocess.run(['xdotool','search','--onlyvisible','--name','FigSynth2|TempTape|TemporAcid|TempSamp'],
                                env=env, text=True, capture_output=True)
        return len(result.stdout.splitlines()) >= 4
    wait(windows_ready, 'The application windows did not map')
    parent_windows = subprocess.run(['xdotool','search','--pid',str(state['pid'])],
                                    capture_output=True, text=True)
    if parent_windows.returncode == 0 and parent_windows.stdout.strip():
        subprocess.run(['xdotool','windowsize',parent_windows.stdout.splitlines()[0],'1100','760'], check=True)
        wait(lambda: '1100x760' in subprocess.check_output(['xdpyinfo'], env=env, text=True), 'Nested display did not resize')
    sys.path.insert(0, str(ROOT/'libs/sample-transfer'))
    import sample_share
    original = os.environ.copy()
    os.environ.update(env)
    try:
        wait(lambda: (workspace.runtime/'ipc/sampler.sock').exists() and (workspace.runtime/'ipc/acid.sock').exists()
             and (workspace.runtime/'ipc/tape.sock').exists(), 'Local transport sockets did not appear')
        for app in ('acid','sampler','tape'):
            sample_share.request(app)
        import numpy as np, soundfile as sf
        audio = np.zeros((48000,2), dtype='float32')
        audio[:128] = .02
        source = qa/'test.wav'
        sf.write(source, audio, 48000)
        for target in ('sampler','acid'):
            result = subprocess.run([str(workspace.bin/'temporaman-send-sample'), '--file', str(source),
                                     '--target', target, '--direct'], env=env, text=True, capture_output=True, timeout=30)
            assert result.returncode == 0, result.stderr
            assert sample_share.request(target)['sample']['frames'] > 0
        subprocess.run([str(workspace.bin/'temporatape-send'), str(source), '--queue-only'], env=env, check=True, timeout=30)
        wait(lambda: bool(sample_share.request('tape')['clips']), 'Tape did not receive local audio')
        if os.environ.get('TEMPORALAND_TEST_FULL_CATALOG') == '1':
            for app, title in [('applications', 'applications'), ('files', 'home'),
                               ('notepad', 'Mousepad'), ('archive', 'Xarchiver'),
                               ('hydrogen', 'Hydrogen'), ('pd', 'Pd'), ('sunvox', 'SunVox'),
                               ('openrb', 'OpenRB'), ('speech', 'Speech'), ('shuriken', 'Shuriken')]:
                if app == 'shuriken' and not any(os.access(device, os.R_OK | os.W_OK) for device in Path('/dev/snd').glob('pcm*')):
                    print('SKIP: Shuriken hardware audio initialization (this test UID has no ALSA PCM device)')
                    continue
                if app == 'hydrogen':
                    prior_command = workspace.command
                    def verbose_command(name, environment):
                        key, command = prior_command(name, environment)
                        return key, command+(['--verbose','Info'] if key == 'hydrogen' else [])
                    workspace.command = verbose_command
                workspace.launch(app)
                def mapped(pattern=title):
                    result = subprocess.run(['xdotool','search','--onlyvisible','--name',pattern], env=env, text=True, capture_output=True)
                    if result.stdout.strip():
                        return True
                    result = subprocess.run(['xdotool','search','--onlyvisible','--class',pattern], env=env, text=True, capture_output=True)
                    return bool(result.stdout.strip())
                wait(mapped, app+' did not show a window', timeout=25)
                print('PASS: '+app+' native window')
        from PIL import ImageGrab
        ImageGrab.grab(xdisplay=state['DISPLAY']).save(qa/'desktop.png')
        again = subprocess.run([str(ROOT/'temporaland'), '--data-dir', str(workspace.data)],
                               env=env, capture_output=True, text=True, timeout=5)
        assert again.returncode == 0, again.stderr
        assert workspace.session()['pid'] == state['pid']
        print('PASS: nested desktop, four native apps, local audio/sample handoff and Tape inbox, with no remote server')
    finally:
        os.environ.clear()
        os.environ.update(original)
finally:
    subprocess.run([str(ROOT/'temporaland'), '--data-dir', str(workspace.data), 'stop'], stdout=log, stderr=log)
    try:
        process.wait(timeout=12)
    except subprocess.TimeoutExpired:
        process.kill()
        raise
    log.close()
    assert workspace.session() is None
    print('Desktop test files:', qa)
