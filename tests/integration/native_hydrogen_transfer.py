"""Manual native Hydrogen export regression, run under a private Xvfb display.

Requires HYDROGEN_TEST_BINARY and HYDROGEN_TEST_SENDER. Optional native
TempSamp/TemporAcid binaries additionally exercise the real receiver sockets.
Only a generated impulse and an original one-hit test pattern are used.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET
from unittest import mock

import numpy as np
import soundfile as sf

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'libs/sample-transfer')]
import sample_share

binary = os.environ['HYDROGEN_TEST_BINARY']
sender = os.environ['HYDROGEN_TEST_SENDER']
qa = Path(tempfile.mkdtemp(prefix='hydrogen-transfer-'))
processes = []

def wait(test, timeout=30):
    until = time.monotonic()+timeout
    while not test():
        if time.monotonic() > until:
            try:
                from PIL import ImageGrab
                ImageGrab.grab().save(qa/'timeout.png')
            except Exception:
                pass
            raise AssertionError('Timed out; Hydrogen log:\n'+(qa/'hydrogen.log').read_text())
        time.sleep(.1)

def element(parent, tag, value=None):
    item = ET.SubElement(parent, tag)
    if value is not None:
        item.text = str(value)
    return item

def fields(parent, **values):
    for key, value in values.items():
        element(parent, key, value)

try:
    home = qa/'home'
    home.mkdir()
    (home/'.hydrogen').mkdir()
    (qa/'tmp').mkdir()
    (qa/'qt-runtime').mkdir(mode=0o700)
    (qa/'asoundrc').write_text('pcm.!default { type null }\n')
    impulse = np.zeros(4410, dtype=np.float32)
    impulse[:128] = np.hanning(256)[128:] * .4
    sf.write(qa/'impulse.wav', impulse, 44100)
    song = ET.Element('song')
    fields(song, version='1.2.0', bpm=120, volume=.5, name='Transfer test', author='Test',
           mode='song', loopEnabled='false', humanize_time=0, humanize_velocity=0, swing_factor=0)
    component = element(element(song, 'componentList'), 'drumkitComponent')
    fields(component, id=0, name='Main', volume=1)
    instrument = element(element(song, 'instrumentList'), 'instrument')
    fields(instrument, id=0, name='Test impulse', drumkit='', volume=1, gain=1, pan=0,
           isMuted='false', isSoloed='false', applyVelocity='true', filterActive='false',
           Attack=0, Decay=0, Sustain=1, Release=1000, pitchOffset=0)
    component = element(instrument, 'instrumentComponent')
    fields(component, component_id=0, gain=1)
    layer = element(component, 'layer')
    fields(layer, filename=str(qa/'impulse.wav'), min=0, max=1, gain=1, pitch=0)
    pattern = element(element(song, 'patternList'), 'pattern')
    fields(pattern, name='One hit', size=192, denominator=4)
    note = element(element(pattern, 'noteList'), 'note')
    fields(note, position=0, velocity=1, pan=0, pitch=0, key='C0', length=-1,
           instrument=0, note_off='false', probability=1, leadlag=0)
    element(element(element(song, 'patternSequence'), 'group'), 'patternID', 'One hit')
    element(song, 'virtualPatternList')
    ET.ElementTree(song).write(qa/'test.h2song', encoding='utf-8', xml_declaration=True)

    # The fake sender snapshots the rendered file before acknowledging it, just
    # like the real durable-transfer helper. It does not touch the shared studio.
    helper = qa/'capture.py'
    helper.write_text('''#!/usr/bin/python3
import json,sys,shutil,os
from pathlib import Path
args=sys.argv[1:];root=Path(os.environ['HYDROGEN_CAPTURE'])
target=args[args.index('--target')+1];source=Path(args[args.index('--file')+1])
assert '--direct' in args
shutil.copyfile(source,root/(target+'.wav'))
(root/(target+'.json')).write_text(json.dumps({'args':args,'temporary':str(source)}))
''')
    helper.chmod(0o755)
    env = {**os.environ, 'HOME': str(home), 'XDG_CONFIG_HOME': str(home/'config'),
           'XDG_DATA_HOME': str(home/'data'), 'ALSA_CONFIG_PATH': str(qa/'asoundrc'),
           'TMPDIR': str(qa/'tmp'), 'XDG_RUNTIME_DIR': str(qa/'qt-runtime'),
           'TEMP_SUITE_SEND': str(helper), 'HYDROGEN_CAPTURE': str(qa),
           'QT_X11_NO_MITSHM': '1'}
    log = (qa/'hydrogen.log').open('w')
    manager = subprocess.Popen(['openbox'], env=env, stdout=log, stderr=log)
    processes.append(manager)
    hydrogen = subprocess.Popen([binary, '--child', '--nosplash', '--driver', 'alsa', '--song', str(qa/'test.h2song')],
                                env=env, stdout=log, stderr=log)
    processes.append(hydrogen)
    time.sleep(2)
    assert hydrogen.poll() is None, (qa/'hydrogen.log').read_text()
    main_window = None
    for _ in range(40):
        windows = subprocess.run(['xdotool', 'search', '--all', '--onlyvisible', '--pid',
                                  str(hydrogen.pid), '--name', '^Hydrogen 1'], text=True, capture_output=True)
        if windows.returncode == 0 and windows.stdout.strip():
            main_window = windows.stdout.splitlines()[0]
            break
        # A first-run notice can precede the main window. Acknowledge only
        # while the main window is absent, rather than sending Return to it.
        subprocess.run(['xdotool', 'key', 'Return'], check=True)
        time.sleep(.3)
    assert main_window is not None, (qa/'hydrogen.log').read_text()
    subprocess.run(['xdotool', 'windowactivate', '--sync', main_window], check=True)
    for target, choice in [('sampler', []), ('acid', ['Down'])]:
        # Last Project entries: Quit, LilyPond, then the Send Song to submenu.
        subprocess.run(['xdotool', 'mousemove', '--window', main_window, '30', '10', 'click', '1'], check=True)
        time.sleep(.2)
        from PIL import ImageGrab
        ImageGrab.grab().save(qa/(target+'-project.png'))
        subprocess.run(['xdotool', 'key', '--clearmodifiers', '--delay', '180',
                        'Up', 'Up', 'Up'], check=True)
        ImageGrab.grab().save(qa/(target+'-selected.png'))
        subprocess.run(['xdotool', 'key', 'Right'], check=True)
        time.sleep(.2)
        from PIL import ImageGrab
        ImageGrab.grab().save(qa/(target+'-menu.png'))
        subprocess.run(['xdotool', 'key', '--clearmodifiers', '--delay', '180', *choice, 'Return'], check=True)
        def sent():
            if (qa/(target+'.json')).exists():
                return True
            warning = subprocess.run(['xdotool', 'search', '--all', '--onlyvisible', '--pid',
                                      str(hydrogen.pid), '--name', '^License Warning$'],
                                     text=True, capture_output=True)
            if warning.returncode == 0 and warning.stdout.strip():
                # The fixture is our generated impulse, not third-party audio.
                subprocess.run(['xdotool', 'windowactivate', '--sync', warning.stdout.splitlines()[0]], check=True)
                subprocess.run(['xdotool', 'key', 'alt+o'], check=True)
            return False
        wait(sent)
        result = json.loads((qa/(target+'.json')).read_text())
        data, rate = sf.read(qa/(target+'.wav'), always_2d=True)
        assert rate == 48000 and data.shape[1] == 2
        assert len(data) and np.max(np.abs(data)) > .001, 'Export is silent'
        wait(lambda: not Path(result['temporary']).exists())
    print('PASS: real Hydrogen Project menu renders and sends stereo audio to both destinations; temporary files survive until the sender finishes')
    hydrogen.terminate()
    hydrogen.wait(timeout=5)

    # Optionally check real receivers, with private homes and SDL dummy devices.
    runtime = qa/'runtime'
    runtime.mkdir()
    for target, option in [('sampler', 'TEMPSAMP_TEST_BINARY'), ('acid', 'TEMPORACID_TEST_BINARY')]:
        if option not in os.environ:
            continue
        env = {**os.environ, 'HOME': str(home), 'XDG_DATA_HOME': str(home/'data'),
               'TEMPORAMAN_MOBILE_HOME': str(qa), 'TEMPORAMAN_MOBILE_RUNTIME': str(runtime),
               'TEMPORAMAN_APP_LAUNCHER': '/bin/true', 'SDL_VIDEODRIVER': 'dummy',
               'SDL_AUDIODRIVER': 'dummy', 'SDL_RENDER_DRIVER': 'software'}
        receiver_log = (qa/(target+'.log')).open('w')
        receiver = subprocess.Popen([os.environ[option]], env=env, stdout=receiver_log, stderr=receiver_log)
        processes.append(receiver)
        with mock.patch.dict(os.environ, env):
            def running():
                try:
                    sample_share.request(target)
                    return True
                except OSError:
                    return False
            wait(running)
            if target == 'acid':
                for channel in range(2):
                    sample_share.request('acid', 'channel', channel)
                    sample_share.request('acid', 'oscillator', 0, 0)
                    sample_share.request('acid', 'oscillator', 1, 0)
            for index in range(2):
                result = subprocess.run([sys.executable, sender, '--file', str(qa/(target+'.wav')),
                                         '--target', target, '--direct'], env=env, text=True, capture_output=True)
                assert result.returncode == 0, result.stderr
                state = sample_share.request(target)
                assert state['sample']['frames'] > 0, state
                if target == 'sampler':
                    assert state['pad'] == index
                    assert all(p['loaded'] for p in state['pads'][:index+1])
                else:
                    assert state['channel'] == index
            if target == 'acid':
                result = subprocess.run([sys.executable, sender, '--file', str(qa/'acid.wav'),
                                         '--target', 'acid', '--direct'], env=env, text=True, capture_output=True)
                assert result.returncode != 0 and 'empty' in result.stderr.lower(), result.stderr
        receiver.terminate()
        receiver.wait(timeout=5)
        receiver_log.close()
        print('PASS: direct CLI imported Hydrogen renders into empty '+target+' slots without overwriting')
    log.close()
finally:
    for process in processes:
        if process.poll() is None:
            process.kill()
            process.wait()
    if os.environ.get('KEEP_HYDROGEN_QA'):
        print('QA files:', qa)
    else:
        shutil.rmtree(qa)
