#!/usr/bin/python3
"""Private sample handoff between the native Temp Suite applications."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import sys
import time
import uuid
import wave
import soundfile as sf
import numpy as np

APPS = {'acid': ('TemporAcid', 'acid'), 'sampler': ('TempSamp', 'jojobeans'),
        'figsynth': ('FigSynth2', 'figlib'), 'tape': ('TempTape', 'tape')}


def studio_home():
    return Path(os.environ.get('TEMPORAMAN_MOBILE_HOME', '/srv/audacity-studio'))


def request(app, action='state', *args):
    runtime = Path(os.environ.get('TEMPORAMAN_MOBILE_RUNTIME',
                                 os.environ.get('XDG_RUNTIME_DIR', '/run/audacity-studio') + '/temporaman-mobile'))
    values = [action, *map(str, args)]
    if any(any(char in value for char in '\t\r\n\0') for value in values):
        raise ValueError('Invalid sample filename')
    with socket.socket(socket.AF_UNIX) as client:
        client.settimeout(4)
        client.connect(str(runtime / (app + '.sock')))
        client.sendall(('\t'.join(values) + '\n').encode())
        output = bytearray()
        while b'\n' not in output:
            block = client.recv(65536)
            if not block:
                raise OSError('The application closed the connection')
            output.extend(block)
            if len(output) > 2*1024*1024:
                raise ValueError('Application response is too large')
    result = json.loads(output)
    if result.get('error'):
        raise ValueError(result['error'])
    return result.get('state', result)


def ensure_app(app):
    try:
        return request(app)
    except (FileNotFoundError, ConnectionRefusedError):
        launcher = os.environ.get('TEMPORAMAN_APP_LAUNCHER', '/usr/local/libexec/audacity-studio-open-app')
        subprocess.run([launcher, APPS[app][1]], check=True, capture_output=True, timeout=10)
        for _ in range(150):
            try:
                return request(app)
            except (FileNotFoundError, ConnectionRefusedError):
                time.sleep(.1)
        raise RuntimeError(f'{APPS[app][0]} did not open')


def wait_idle(app, timeout=180):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        state = request(app)
        if not state.get('busy'):
            return state
        time.sleep(.1)
    raise TimeoutError(f'{APPS[app][0]} is still busy')


def asset_path(name):
    root = studio_home() / 'imports/shared_samples'
    root.mkdir(parents=True, exist_ok=True)
    label = re.sub(r'[^\w. -]', '_', name or 'sample')[:55].strip(' .') or 'sample'
    return root / f'{label}-{uuid.uuid4().hex[:12]}.wav'


def validate_wave(path):
    try:
        source = sf.SoundFile(str(path))
    except RuntimeError as error:
        raise wave.Error(str(error)) from error
    with source as audio:
        if audio.format not in ('WAV','WAVEX') or audio.channels not in (1, 2) or not len(audio):
            raise ValueError('The rendered sample contains no audio')
        expected = len(audio)
        received = 0
        while received < expected:
            block = audio.read(min(65536, expected-received),dtype='float32',always_2d=True)
            if not len(block) or not np.isfinite(block).all():
                raise ValueError('The sample has not finished rendering')
            received += len(block)


def send_file(source, target, name=None):
    if target not in APPS:
        raise ValueError('Unknown destination')
    source = Path(source)
    validate_wave(source)
    path = asset_path(name or source.stem)
    shutil.copyfile(source, path)
    return deliver(path, target)


def deliver(path, target):
    validate_wave(path)
    if target == 'tape':
        helper = os.environ.get('TEMPORATAPE_SEND', '/usr/local/bin/temporatape-send')
        subprocess.run([helper, str(path), '--name', path.stem], check=True, capture_output=True, text=True)
        return 'Sent to TempTape'
    ensure_app(target)
    state = request(target)
    if state.get('busy'):
        raise ValueError(f'{APPS[target][0]} is busy; finish the current operation first')
    state = request(target, 'import_shared' if target == 'figsynth' else 'import_empty', path)
    if state.get('busy'):
        state = wait_idle(target)
    if target == 'sampler' and not state.get('pads', [{}])[state.get('pad', 0)].get('loaded'):
        raise ValueError(state.get('status', 'Could not load the sample'))
    if target == 'acid' and not state.get('sample', {}).get('frames'):
        raise ValueError(state.get('status', 'Could not load the sample'))
    launcher = os.environ.get('TEMPORAMAN_APP_LAUNCHER', '/usr/local/libexec/audacity-studio-open-app')
    subprocess.Popen([launcher, APPS[target][1]], stdin=subprocess.DEVNULL,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    return state.get('status') or f'Sent to {APPS[target][0]}'


def export_source(source, mode='sample'):
    state = ensure_app(source)
    if state.get('busy'):
        raise ValueError(f'{APPS[source][0]} is busy')
    name = (state.get('pads', [{}])[state.get('pad', 0)].get('name') if source == 'sampler' else
            state.get('sample', {}).get('name') if source == 'acid' else state.get('preset'))
    path = asset_path(name or APPS[source][0])
    request(source, 'share_export', path, mode)
    state = wait_idle(source)
    try:
        validate_wave(path)
    except (OSError, EOFError, wave.Error, ValueError) as error:
        raise ValueError(state.get('status') or str(error)) from error
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', choices=APPS)
    parser.add_argument('--target', choices=APPS)
    parser.add_argument('--file', type=Path)
    parser.add_argument('--name')
    parser.add_argument('--direct', action='store_true',
                        help='Send an already-rendered file without another dialog')
    args = parser.parse_args()
    if not args.source and not args.file:
        parser.error('Supply --source or an already-rendered --file')
    if args.direct:
        if not args.file or not args.target:
            parser.error('--direct requires --file and --target')
        try:
            print(send_file(args.file, args.target, args.name))
            return 0
        except Exception as error:
            print(str(error), file=sys.stderr)
            return 1
    import gi
    gi.require_version('Gtk', '3.0')
    from gi.repository import Gtk, GLib
    import threading
    dialog = Gtk.Dialog(title='Send sample', modal=True)
    dialog.add_buttons('Cancel', Gtk.ResponseType.CANCEL, 'Send', Gtk.ResponseType.OK)
    grid = Gtk.Grid(column_spacing=12, row_spacing=10, margin=16)
    destination = Gtk.ComboBoxText()
    for key, (label, _) in APPS.items():
        if key != args.source:
            destination.append(key, label)
    destination.set_active_id(args.target)
    if destination.get_active_id() is None:
        destination.set_active(0)
    grid.attach(Gtk.Label(label='Send to', xalign=0), 0, 0, 1, 1)
    grid.attach(destination, 1, 0, 1, 1)
    mode = Gtk.ComboBoxText()
    mode.append('sample', 'Current slice / sample')
    if args.source == 'acid':
        mode.append('page', 'Current page, rendered')
        mode.append('sequence', 'All pages, rendered')
    mode.set_active_id('sample')
    if not args.file:
        grid.attach(Gtk.Label(label='Audio', xalign=0), 0, 1, 1, 1)
        grid.attach(mode, 1, 1, 1, 1)
    status = Gtk.Label(label='Uses an empty pad or channel. Existing sounds stay in place.', wrap=True, xalign=0)
    grid.attach(status, 0, 2, 2, 1)
    dialog.get_content_area().add(grid)
    dialog.show_all()
    active = False
    def complete(error=None):
        nonlocal active
        active = False
        if error:
            status.set_text(str(error))
            dialog.set_response_sensitive(Gtk.ResponseType.OK, True)
            dialog.set_response_sensitive(Gtk.ResponseType.CANCEL, True)
            destination.set_sensitive(True)
            mode.set_sensitive(True)
        else:
            dialog.destroy()
            Gtk.main_quit()
    def respond(_, response):
        nonlocal active
        if active:
            return
        if response != Gtk.ResponseType.OK:
            dialog.destroy();Gtk.main_quit();return
        active = True
        target, selected_mode = destination.get_active_id(), mode.get_active_id()
        dialog.set_response_sensitive(Gtk.ResponseType.OK, False)
        dialog.set_response_sensitive(Gtk.ResponseType.CANCEL, False)
        destination.set_sensitive(False);mode.set_sensitive(False)
        status.set_text('Rendering and sending…')
        def work():
            try:
                if args.file:
                    send_file(args.file, target, args.name)
                else:
                    deliver(export_source(args.source, selected_mode), target)
                GLib.idle_add(complete)
            except Exception as error:
                GLib.idle_add(complete, str(error))
        threading.Thread(target=work, daemon=True).start()
    dialog.connect('response', respond)
    dialog.connect('delete-event', lambda *_: True if active else (respond(dialog, Gtk.ResponseType.CANCEL) or True))
    Gtk.main()


if __name__ == '__main__':
    raise SystemExit(main())
