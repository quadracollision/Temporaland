#!/usr/bin/python3
"""Forward Audacity's exported audio to the existing TempTape destination picker."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

SPOOL = Path.home() / '.local/share/temporatape/audacity-send'
PATTERN = re.compile(r'send-[0-9-]+')


def deliver(request):
    stem = request.stem
    if not PATTERN.fullmatch(stem) or request.is_symlink():
        raise ValueError('Invalid Audacity handoff')
    source = request.with_suffix('.wav')
    if source.is_symlink() or not source.is_file():
        raise ValueError('The exported audio is missing')
    claimed = request.with_suffix('.working')
    request.rename(claimed)
    try:
        with claimed.open() as marker:
            name = marker.readline(200).strip() or 'Audacity'
        with tempfile.TemporaryDirectory(prefix='audacity-tape-') as folder:
            normalized = Path(folder) / 'audio.wav'
            subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-i', str(source),
                            '-ac', '2', '-c:a', 'pcm_s24le', str(normalized)],
                           check=True, capture_output=True)
            subprocess.run([os.environ.get('TEMPORATAPE_SEND', '/usr/local/bin/temporatape-send'), str(normalized),
                            '--name', name, '--focus-if-open'], check=True)
        source.unlink()
        claimed.unlink()
    except Exception:
        claimed.rename(request.with_suffix('.failed'))
        raise


def main():
    SPOOL.mkdir(parents=True, exist_ok=True)
    for request in sorted(SPOOL.glob('*.request')):
        try:
            deliver(request)
        except (OSError, ValueError, UnicodeError, subprocess.SubprocessError) as error:
            # Remove bad request markers so a path unit cannot spin on failure.
            if request.exists():
                request.rename(request.with_suffix('.failed'))
            import gi
            gi.require_version('Gtk', '3.0')
            from gi.repository import Gtk
            dialog = Gtk.MessageDialog(text='Could not send Audacity audio to Tape',
                                       secondary_text=f'{error}\nThe exported WAV was kept in {SPOOL}.',
                                       buttons=Gtk.ButtonsType.CLOSE)
            dialog.run()
            dialog.destroy()


if __name__ == '__main__':
    main()
