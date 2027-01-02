"""Run the existing music desktop in one local Xephyr window.

No remote login, VNC, web server or TCP listener is needed for this mode.
The native applications share the host's audio devices and private local IPC.
"""
import argparse
from contextlib import contextmanager
import fcntl
import hashlib
import json
import os
from pathlib import Path
import secrets
import shlex
import shutil
import signal
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from urllib.parse import urlparse

ROOT = Path(__file__).resolve().parents[2]
ALIASES = {'figlib': 'figsynth2', 'jojobeans': 'tempsamp', 'acid': 'temporacid',
           'tape': 'temptape', 'vintage': 'vintage-obscura', 'puredata': 'pd'}
APPS = {
    'audacity': ('Audacity', 'temporaman-audacity.svg', 'audacity'),
    'figsynth2': ('FigSynth2', 'temporaman-figlib.png', None),
    'tempsamp': ('TempSamp', 'temporaman-jojobeans.svg', None),
    'temporacid': ('TemporAcid', 'temporacid.png', None),
    'temptape': ('TempTape', 'temporaman-tape.png', None),
    'fm338': ('FM338', 'temporaman-fm338.png', None),
    'hydrogen': ('Hydrogen', 'temporaman-hydrogen.svg', 'hydrogen'),
    'pd': ('Pure Data', 'puredata', 'pd'),
    'downloader': ('YouTube downloader', 'temporaman-downloader.svg', None),
    'vintage-obscura': ('Vintage Obscura', 'audio-x-generic', None),
    'speech': ('Speech', 'temporaman-speech.svg', 'xterm'),
    'files': ('Files', 'folder', 'pcmanfm'),
    'notepad': ('Notepad', 'accessories-text-editor', 'mousepad'),
    'archive': ('Archives', 'xarchiver', 'xarchiver'),
    'upload': ('Import files', 'temporaman-upload.svg', 'pcmanfm'),
    'download': ('Export files', 'temporaman-download-files.svg', 'pcmanfm'),
    'applications': ('Applications', 'temporaman-applications.svg', 'pcmanfm'),
    'sunvox': ('SunVox', 'temporaman-sunvox.png', 'sunvox'),
    'shuriken': ('Shuriken', 'temporaman-shuriken.png', 'shuriken'),
    'openrb-kit': ('OpenRB FigLib Kit', 'temporaman-openrb.svg', None),
    'openrb': ('OpenRB-338', 'temporaman-openrb.svg', 'OpenRB-338'),
    'drumgpt': ('DrumGPT', 'audio-x-generic', None),
    'synthgpt': ('SynthGPT', 'audio-x-generic', None),
}
REQUIRED = ('Xephyr', 'openbox', 'tint2', 'pcmanfm', 'xauth', 'xdpyinfo', 'dbus-daemon')


def process_stamp(pid):
    try:
        fields = Path(f'/proc/{int(pid)}/stat').read_text().rpartition(')')[2].split()
        return fields[19] if fields[0] != 'Z' else None
    except (OSError, ValueError, TypeError, IndexError):
        return None


def alive(record):
    return bool(isinstance(record, dict) and record.get('stamp') and process_stamp(record.get('pid')) == record['stamp'])


def write_json(path, document):
    temp = path.with_suffix('.new')
    temp.write_text(json.dumps(document))
    temp.chmod(0o600)
    temp.replace(path)


@contextmanager
def locked(path, nonblocking=False):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with path.open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | (fcntl.LOCK_NB if nonblocking else 0))
        yield


class Workspace:
    def __init__(self, data=None, root=ROOT):
        self.root = Path(root).resolve()
        self.computer_home = Path.home()
        xdg = Path(os.environ.get('XDG_DATA_HOME', self.computer_home/'.local/share'))
        self.data = Path(data or os.environ.get('TEMPORALAND_HOME', xdg/'temporaland')).expanduser().resolve()
        self.home = self.data/'home'
        self.bin = self.data/'bin'
        self.config = self.data/'desktop'
        self.logs = self.data/'logs'
        digest = hashlib.sha256(os.fsencode(self.data)).hexdigest()[:12]
        runtime = Path(os.environ.get('XDG_RUNTIME_DIR', '/tmp'))
        if not runtime.is_dir() or not os.access(runtime, os.W_OK) or runtime.stat().st_uid != os.getuid():
            runtime = Path('/tmp')
        self.runtime = runtime/f'temporaland-{os.getuid()}-{digest}'
        if len(os.fsencode(self.runtime/'ipc/sampler.sock')) > 100:
            self.runtime = Path('/tmp')/f'temporaland-{os.getuid()}-{digest}'
        self.session_file = self.runtime/'session.json'

    def prepare(self):
        self.runtime.mkdir(mode=0o700, parents=True, exist_ok=True)
        if self.runtime.stat().st_uid != os.getuid() or self.runtime.is_symlink():
            raise RuntimeError('The workspace runtime directory is not owned by this user')
        self.runtime.chmod(0o700)
        for folder in (self.data, self.home, self.bin, self.config, self.logs, self.runtime,
                       self.runtime/'ipc', self.runtime/'tmp', self.runtime/'processes', self.data/'imports', self.data/'exports', self.data/'projects',
                       self.home/'.config', self.home/'.hydrogen', self.home/'.local/share'):
            folder.mkdir(mode=0o700, parents=True, exist_ok=True)
        alsa = self.home/'.asoundrc'
        if not alsa.exists():
            alsa.write_text('pcm.!default { type pulse }\nctl.!default { type pulse }\n')
        for plugins in (self.home/'.audacity-files/plug-ins', self.home/'.local/share/audacity/Plug-Ins'):
            plugins.mkdir(parents=True, exist_ok=True)
            for source in (self.root/'integrations/audacity/plugins').glob('*.ny'):
                shutil.copy2(source, plugins/source.name)
        (self.home/'.local/share/temporatape/audacity-send').mkdir(parents=True, exist_ok=True)
        for name, target in {'Imports': self.data/'imports', 'Exports': self.data/'exports',
                             'Projects': self.data/'projects', 'Computer': Path(os.environ.get('TEMPORALAND_COMPUTER_HOME', self.computer_home))}.items():
            path = self.home/name
            if not path.exists() and not path.is_symlink():
                path.symlink_to(target, target_is_directory=True)
        base = [str(self.root/'temporaland'), '--data-dir', str(self.data)]
        wrappers = {'temporaland-open': ['launch'], 'temporatape-send': ['_helper', 'tape'],
                    'temporaman-send-sample': ['_helper', 'sample'],
                    'temporaman-fm338-tape': ['_helper', 'fm338']}
        for name, command in wrappers.items():
            path = self.bin/name
            path.write_text('#!/bin/sh\nexec '+shlex.join(base+command)+' "$@"\n')
            path.chmod(0o700)
        self.write_desktop(base)

    def environment(self, session=None):
        env = os.environ.copy()
        deps = self.root/'build/local-deps/usr'
        env['PATH'] = os.pathsep.join([str(self.bin), str(deps/'bin'), env.get('PATH', '')])
        lib = deps/'lib/x86_64-linux-gnu'
        if lib.is_dir():
            env['LD_LIBRARY_PATH'] = os.pathsep.join(filter(None, (str(lib), env.get('LD_LIBRARY_PATH'))))
            env['XDG_DATA_DIRS'] = os.pathsep.join([str(deps/'share'), env.get('XDG_DATA_DIRS', '/usr/local/share:/usr/share')])
        env.update({
            'TEMPORALAND_HOME': str(self.data), 'TEMPORALAND_LOCAL': '1',
            'TEMPORALAND_COMPUTER_HOME': os.environ.get('TEMPORALAND_COMPUTER_HOME', str(self.computer_home)),
            'HOME': str(self.home), 'TMPDIR': str(self.runtime/'tmp'), 'XDG_CONFIG_HOME': str(self.home/'.config'),
            'XDG_DATA_HOME': str(self.home/'.local/share'), 'XDG_CACHE_HOME': str(self.data/'cache'),
            'XDG_CURRENT_DESKTOP': 'Openbox', 'XDG_SESSION_TYPE': 'x11', 'GDK_BACKEND': 'x11',
            'GTK_USE_PORTAL': '0', 'QT_X11_NO_MITSHM': '1', 'QT_QPA_PLATFORM': 'xcb',
            'TEMPORAMAN_MOBILE_HOME': str(self.data), 'TEMPORAMAN_MOBILE_RUNTIME': str(self.runtime/'ipc'),
            'TEMPORAMAN_MOBILE_LIB': str(self.root/'services/mobile'),
            'TEMPORAMAN_IMPORTS': str(self.data/'imports'), 'TEMPORAMAN_EXPORTS': str(self.data/'exports'),
            'TEMPORAMAN_PATCHES': str(self.data/'projects'), 'TEMPORATAPE_HOME': str(self.data/'projects/TempTape'),
            'TEMPORATAPE_MODULE_DIR': str(self.root/'apps/temptape'),
            'JOJOBEANS_AUDIO_DIR': str(self.data/'imports'), 'JOJOBEANS_PROJECT_DIR': str(self.data/'projects/TempSamp'),
            'ACID_IMPORT_DIR': str(self.data/'imports'), 'ACID_EXPORT_DIR': str(self.data/'exports'),
            'ACID_PROJECT_DIR': str(self.data/'projects/TemporAcid'),
            'TEMPORAMAN_FIGSYNTH_ROOT': str(self.root/'apps/figsynth2'),
            'TEMPORAMAN_FIGLIB_ROOT': str(self.root/'libs/figlib'),
            'TEMPORAMAN_FIGLIB_SRC': str(self.root/'libs/figlib/src'),
            'TEMPORAMAN_ACID_OSCILLATORS': str(self.root/'build/temporacid/acid-oscillators.bin'),
            'TEMPORAMAN_ICON_DIR': str(self.root/'deploy/desktop/icons'),
            'TEMPORAMAN_FILE_PICKER': str(self.root/'libs/native-common/file_picker.py'),
            'TEMPORAMAN_HYDROGEN_KIT': str(self.root/'apps/tempsamp/hydrogen_kit.py'),
            'TEMPORAMAN_APP_LAUNCHER': str(self.bin/'temporaland-open'),
            'TEMPORAMAN_OPEN_APP': str(self.bin/'temporaland-open'),
            'TEMPORATAPE_LAUNCHER': str(self.bin/'temporaland-open'),
            'TEMPORATAPE_SEND': str(self.bin/'temporatape-send'),
            'TEMP_SUITE_SEND': str(self.bin/'temporaman-send-sample'),
            'FM338_TAPE_HELPER': str(self.bin/'temporaman-fm338-tape'),
            'FIGLIB_SAMPLER_ROOT': str(self.root/'apps/figsynth2'),
            'FIGLIB_PD_RENDERER': str(self.root/'integrations/puredata/figlib-pd-render'),
            'FIGLIB_PD_EXTERNAL_DIR': str(self.root/'integrations/puredata'),
            'GSETTINGS_SCHEMA_DIR': str(deps/'share/glib-2.0/schemas') if (deps/'share/glib-2.0/schemas/gschemas.compiled').is_file() else env.get('GSETTINGS_SCHEMA_DIR', '/usr/share/glib-2.0/schemas'),
            'H2_SYS_PATH': str(deps/'share/hydrogen/data') if (deps/'share/hydrogen/data').is_dir() else '/usr/share/hydrogen/data',
            'TEMPORAMAN_ESPEAK': str(deps/'bin/espeak-ng') if (deps/'bin/espeak-ng').is_file() else '/usr/bin/espeak-ng',
            'ESPEAK_DATA_PATH': str(deps/'lib/x86_64-linux-gnu/espeak-ng-data') if (deps/'lib/x86_64-linux-gnu/espeak-ng-data').is_dir() else '/usr/lib/x86_64-linux-gnu/espeak-ng-data',
            'TEMPORAMAN_PIPER': str(self.root/'build/local-deps/piper-1.8.0/bin/python') if (self.root/'build/local-deps/piper-1.8.0/bin/python').is_file() else '/opt/temporaman-piper-1.8.0/bin/python',
            'TEMPORAMAN_SPEECH_MODEL': str(deps/'share/temporaman/speech/en_US-libritts_r-medium.onnx') if (deps/'share/temporaman/speech/en_US-libritts_r-medium.onnx').is_file() else '/usr/local/share/temporaman/speech/en_US-libritts_r-medium.onnx',
            'ORB_MOD_DIR': str(self.data/'projects/OpenRB-338/Mods'),
            'WGPU_BACKEND': 'gl',
            'TEMPORAMAN_OPENRB_PROJECTS': str(self.data/'projects/OpenRB-338'),
            'TEMPORAMAN_OPENRB_TEMPLATE': str(deps/'share/openrb-338/standard-template'),
            'TEMPORAMAN_ORB': str(deps/'bin/orb'),
            'TEMPORAMAN_CHROME_PROFILE': str(self.home/'.config/temporaman-chrome'),
            'SDL_RENDER_DRIVER': env.get('SDL_RENDER_DRIVER', 'software'),
        })
        for key in ('WAYLAND_DISPLAY', 'JOJOBEANS_BROWSER_INPUTS', 'ACID_BROWSER_INPUT'):
            env.pop(key, None)
        paths = [self.root/'libs/runtime', self.root/'libs/sample-transfer', self.root/'libs/figlib',
                 self.root/'libs/figlib/src', self.root/'services/mobile', self.root/'apps/temptape']
        # Preserve the real user's installed Python dependencies when HOME is isolated.
        user_site = Path(env['TEMPORALAND_COMPUTER_HOME'])/'.local/lib'/f'python{sys.version_info.major}.{sys.version_info.minor}'/'site-packages'
        paths.append(user_site)
        env['PYTHONPATH'] = os.pathsep.join(map(str, paths))
        env['TEMPORAMAN_YTDLP'] = shutil.which('yt-dlp', path=env['PATH']) or '/usr/bin/yt-dlp'
        for browser in ('google-chrome-stable', 'google-chrome', 'chromium', 'chromium-browser'):
            executable = shutil.which(browser, path=env['PATH'])
            if executable:
                env['TEMPORAMAN_CHROME'] = executable
                break
        if session:
            env.update({key: session[key] for key in ('DISPLAY', 'XAUTHORITY', 'DBUS_SESSION_BUS_ADDRESS', 'PULSE_SINK', 'TEMPORALAND_SESSION')})
        return env

    def session(self):
        try:
            state = json.loads(self.session_file.read_text())
            keys = ('DISPLAY', 'XAUTHORITY', 'DBUS_SESSION_BUS_ADDRESS', 'PULSE_SINK', 'TEMPORALAND_SESSION')
            return state if alive(state) and all(isinstance(state.get(key), str) for key in keys) else None
        except (OSError, ValueError):
            return None

    def command(self, name, env):
        name = ALIASES.get(name, name)
        python = env.get('TEMPORALAND_PYTHON', '/usr/bin/python3')
        programs = {
            'figsynth2': [python, str(self.root/'apps/figsynth2/main.py')],
            'temptape': [python, str(self.root/'apps/temptape/main.py')],
            'tempsamp': [str(self.root/'build/tempsamp/tempsamp')],
            'temporacid': [str(self.root/'build/temporacid/temporacid')],
            'fm338': [str(self.root/'apps/fm338/build/fm338/desktop/fm338'), '--project', str(self.data/'projects/FM338/project.bin'), '--keymap', str(self.data/'projects/FM338/keymap.bin')],
            'downloader': [python, str(self.root/'apps/downloader/main.py')],
            'vintage-obscura': [python, str(self.root/'apps/vintage-obscura/main.py')],
            'upload': [python, str(self.root/'scripts/local-workspace.py'), '--data-dir', str(self.data), '_transfer', 'upload'],
            'download': [python, str(self.root/'scripts/local-workspace.py'), '--data-dir', str(self.data), '_transfer', 'download'],
            'openrb-kit': [python, str(self.root/'integrations/openrb338/openrb-figlib-kit.py')],
            'applications': ['pcmanfm', '--profile=temporaland', '--new-win', str(self.config/'applications')],
            'drumgpt': [env.get('TEMPORAMAN_CHROME', 'google-chrome'), '--user-data-dir='+str(self.home/'.config/temporaman-chrome'), '--app=https://fadr.com/drumgpt'],
            'synthgpt': [env.get('TEMPORAMAN_CHROME', 'google-chrome'), '--user-data-dir='+str(self.home/'.config/temporaman-chrome'), '--app=https://fadr.com/siren'],
            'speech': ['xterm', '-T', 'Speech', '-e', python, str(self.root/'apps/speech/main.py')],
            'files': ['pcmanfm', '--profile=temporaland', '--new-win', str(self.home)],
            'pd': [str(self.root/'build/local-deps/usr/lib/puredata/bin/pd') if (self.root/'build/local-deps/usr/lib/puredata/bin/pd').is_file() else 'pd', '-path', str(self.root/'integrations/puredata')],
            'hydrogen': ['hydrogen', '-d', 'alsa', '-n', '--layout', 'tabbed', '--data', env['H2_SYS_PATH'].rstrip('/')+'/'],
        }
        if name not in APPS:
            raise ValueError('Unknown application: '+name)
        return name, programs.get(name, [APPS[name][2]])

    def available(self, name, env=None):
        env = env or self.environment()
        name, command = self.command(name, env)
        if name in ('downloader', 'vintage-obscura') and not shutil.which(env.get('TEMPORAMAN_YTDLP', 'yt-dlp'), path=env['PATH']):
            return False
        if name == 'speech' and not shutil.which('espeak-ng', path=env['PATH']):
            return False
        executable = shutil.which(command[0], path=env['PATH'])
        if not executable:
            return False
        if len(command) > 1 and command[1].endswith('.py'):
            return Path(command[1]).is_file()
        return True

    def launch(self, name, arguments=()):
        state = self.session()
        if not state:
            raise RuntimeError('Start the local desktop with ./temporaland first')
        env = self.environment(state)
        name, command = self.command(name, env)
        if not self.available(name, env):
            raise RuntimeError(f'{APPS[name][0]} is not installed/built. See ./temporaland doctor.')
        if arguments and name != 'files':
            raise ValueError('Extra paths are supported only for Files')
        if arguments:
            command[-1] = str(Path(arguments[0]).expanduser())
        with locked(self.runtime/(name+'.lock')):
            registry = self.runtime/(name+'.json')
            try:
                prior = json.loads(registry.read_text())
            except (OSError, ValueError):
                prior = None
            if not arguments and alive(prior):
                self.focus(prior['pid'], env)
                return prior['pid']
            for folder in (self.data/'projects/FM338', self.data/'projects/TempSamp', self.data/'projects/TemporAcid', self.data/'projects/OpenRB-338/Mods'):
                folder.mkdir(parents=True, exist_ok=True)
            with (self.logs/(name+'.log')).open('ab') as log:
                child = subprocess.Popen(command, env=env, cwd=self.home, stdout=log, stderr=log, start_new_session=True)
            try:
                status = child.wait(timeout=.3)
            except subprocess.TimeoutExpired:
                status = None
            if status not in (None, 0):
                details = (self.logs/(name+'.log')).read_text(errors='replace')[-1200:]
                raise RuntimeError(APPS[name][0]+' could not start.\n'+details)
            write_json(registry, {'pid': child.pid, 'stamp': process_stamp(child.pid)})
            write_json(self.runtime/'processes'/f'{child.pid}.json', {'pid': child.pid, 'stamp': process_stamp(child.pid)})
            return child.pid

    @staticmethod
    def focus(pid, env):
        tool = shutil.which('xdotool', path=env['PATH'])
        if not tool:
            return
        result = subprocess.run([tool, 'search', '--pid', str(pid)], env=env,
                                capture_output=True, text=True, timeout=2)
        if result.returncode == 0 and result.stdout.strip():
            subprocess.run([tool, 'windowmap', result.stdout.splitlines()[0]], env=env, capture_output=True)
            subprocess.run([tool, 'windowactivate', result.stdout.splitlines()[0]], env=env, capture_output=True)

    def write_desktop(self, base):
        launchers = self.config/'launchers'
        places = self.config/'applications'
        places.mkdir(exist_ok=True)
        launchers.mkdir(exist_ok=True)
        aliases = {'figsynth2':'figlib', 'tempsamp':'jojobeans', 'temporacid':'acid',
                   'temptape':'tape', 'pd':'puredata', 'vintage-obscura':'vintage', 'download':'download-files'}
        for key, (label, icon, _) in APPS.items():
            original = self.root/'deploy/desktop/launchers'/('temporaman-'+aliases.get(key,key)+'.desktop')
            if original.is_file():
                fields = dict(line.split('=',1) for line in original.read_text().splitlines() if '=' in line)
                label = fields.get('Name',label)
                original_icon = fields.get('Icon',icon)
                icon = Path(original_icon).name if original_icon.startswith('/usr/local/share/icons/') else original_icon
            icon_file = self.root/'deploy/desktop/icons'/icon
            icon = str(icon_file) if icon_file.is_file() else icon
            command = base+['launch', key]
            # Desktop-entry Exec syntax uses double quotes, not shell quoting.
            quoted = ' '.join('"'+arg.replace('\\', '\\\\').replace('"', '\\"').replace('`', '\\`').replace('$', '\\$').replace('%', '%%')+'"' for arg in command)
            (launchers/(key+'.desktop')).write_text(f'[Desktop Entry]\nType=Application\nName={label}\nExec={quoted}\nIcon={icon}\nTerminal=false\n')
            (launchers/(key+'.desktop')).chmod(0o755)
            place = places/(key+'.desktop')
            if key not in ('applications','upload','download','openrb-kit'):
                if place.exists() and not place.is_symlink():
                    place.unlink()
                if not place.exists():
                    place.symlink_to(launchers/(key+'.desktop'))
            elif place.exists() or place.is_symlink():
                place.unlink()
        bookmarks = self.home/'.config/gtk-3.0/bookmarks'
        bookmarks.parent.mkdir(parents=True, exist_ok=True)
        current = bookmarks.read_text() if bookmarks.exists() else ''
        if places.as_uri() not in current:
            bookmarks.write_text(current.rstrip()+'\n'+places.as_uri()+' Applications\n')
        # Use the same native icon-folder presentation as the hosted desktop.
        profile = self.home/'.config/pcmanfm/temporaland'
        profile.mkdir(parents=True, exist_ok=True)
        settings = profile/'pcmanfm.conf'
        if not settings.exists():
            settings.write_text('[config]\nbm_open_method=0\n\n[ui]\nview_mode=icon\nshow_hidden=0\nsort=name;ascending;\n')
        panel = (self.root/'deploy/desktop/tint2rc').read_text().splitlines()
        panel = [line for line in panel if not line.startswith('launcher_item_app =')]
        position = panel.index('launcher_background_id = 0')
        panel[position:position] = ['launcher_item_app = '+str(launchers/(key+'.desktop')) for key in ('audacity','applications','files','downloader','upload','download')]
        (self.config/'tint2rc').write_text('\n'.join(panel)+'\n')
        menu = ET.Element('openbox_menu', xmlns='http://openbox.org/3.4/menu')
        top = ET.SubElement(menu, 'menu', id='root-menu', label='Temporaland')
        for key, (label, _, _) in APPS.items():
            item = ET.SubElement(top, 'item', label=label)
            action = ET.SubElement(item, 'action', name='Execute')
            ET.SubElement(action, 'command').text = shlex.join(base+['launch', key])
        ET.SubElement(top, 'separator')
        item = ET.SubElement(top, 'item', label='Close workspace')
        action = ET.SubElement(item, 'action', name='Execute')
        ET.SubElement(action, 'command').text = shlex.join(base+['stop'])
        ET.ElementTree(menu).write(self.config/'menu.xml', encoding='utf-8', xml_declaration=True)
        config = ET.Element('openbox_config', xmlns='http://openbox.org/3.4/rc')
        theme = ET.SubElement(config, 'theme')
        ET.SubElement(theme, 'name').text = 'Clearlooks'
        ET.SubElement(theme, 'titleLayout').text = 'NLIMC'
        applications = ET.SubElement(config, 'applications')
        application = ET.SubElement(applications, 'application', **{'class': '*'} )
        ET.SubElement(application, 'decor').text = 'yes'
        menu_node = ET.SubElement(config, 'menu')
        ET.SubElement(menu_node, 'file').text = str(self.config/'menu.xml')
        mouse = ET.SubElement(config, 'mouse')
        context = ET.SubElement(mouse, 'context', name='Root')
        binding = ET.SubElement(context, 'mousebind', button='Right', action='Press')
        action = ET.SubElement(binding, 'action', name='ShowMenu')
        ET.SubElement(action, 'menu').text = 'root-menu'
        for context_name, bindings in {
            'Titlebar': [('Left', 'Drag', 'Move'), ('Left', 'DoubleClick', 'ToggleMaximize'), ('Left', 'Press', 'Raise')],
            'Close': [('Left', 'Click', 'Close')],
            'Iconify': [('Left', 'Click', 'Iconify')],
            'Maximize': [('Left', 'Click', 'ToggleMaximize')],
            'Frame': [('A-Left', 'Drag', 'Move'), ('A-Right', 'Drag', 'Resize')],
        }.items():
            context = ET.SubElement(mouse, 'context', name=context_name)
            for button, event, command in bindings:
                binding = ET.SubElement(context, 'mousebind', button=button, action=event)
                ET.SubElement(binding, 'action', name=command)
        keyboard = ET.SubElement(config, 'keyboard')
        for key, command in (('A-Tab', 'NextWindow'), ('A-F4', 'Close')):
            binding = ET.SubElement(keyboard, 'keybind', key=key)
            ET.SubElement(binding, 'action', name=command)
        ET.ElementTree(config).write(self.config/'rc.xml', encoding='utf-8', xml_declaration=True)
        # Keep the distribution's full move/resize/focus bindings when present.
        # Only the menu file changes; the host user's Openbox settings are untouched.
        candidates = (Path('/etc/xdg/openbox/rc.xml'), self.root/'build/local-deps/etc/xdg/openbox/rc.xml')
        for template in candidates:
            if not template.is_file():
                continue
            configured = ET.parse(template)
            namespace = {'o': 'http://openbox.org/3.4/rc'}
            menu_section = configured.getroot().find('o:menu', namespace)
            if menu_section is not None:
                for file in list(menu_section):
                    if file.tag.endswith('}file'):
                        menu_section.remove(file)
                ET.SubElement(menu_section, '{http://openbox.org/3.4/rc}file').text = str(self.config/'menu.xml')
            configured.write(self.config/'rc.xml', encoding='utf-8', xml_declaration=True)
            break

    def doctor(self):
        env = self.environment()
        missing = [name for name in REQUIRED if not shutil.which(name, path=env['PATH'])]
        for name in REQUIRED:
            print(('MISSING ' if name in missing else 'OK      ')+name)
        for key, (label, _, _) in APPS.items():
            print(('READY   ' if self.available(key, env) else 'OPTIONAL/MISSING ')+label)
        python = env.get('TEMPORALAND_PYTHON', '/usr/bin/python3')
        dependencies = subprocess.run([python, '-c', 'import numpy, scipy, soundfile, tkinter, PIL, gi'], env=env, text=True, capture_output=True)
        if dependencies.returncode:
            missing.append('Python audio/UI modules')
            print('MISSING Python audio/UI modules: '+dependencies.stderr.strip().splitlines()[-1])
        else:
            print('OK      Python audio/UI modules (private workspace HOME)')
        print('Workspace files: '+str(self.data))
        print('Hosting is optional: ./temporaland host --help')
        return 1 if missing else 0

    def connect(self, url):
        parsed = urlparse(url)
        if parsed.scheme not in ('https', 'http') or not parsed.hostname or parsed.username or parsed.password or any(c.isspace() for c in url):
            raise ValueError('Enter an HTTP or HTTPS workspace URL, without a username or password in the URL')
        env = os.environ.copy()
        browser = next((shutil.which(name) for name in ('google-chrome-stable','google-chrome','chromium','chromium-browser')
                        if shutil.which(name)), None)
        if not browser:
            raise RuntimeError('Install Chrome or Chromium to open a workspace in its own application window')
        connections = self.data/'connections'
        connections.mkdir(mode=0o700, parents=True, exist_ok=True)
        profile = connections/hashlib.sha256(url.encode()).hexdigest()[:16]
        profile.mkdir(mode=0o700, exist_ok=True)
        write_json(connections/'last.json', {'url': url})
        with (connections/'browser.log').open('ab') as log:
            child = subprocess.Popen([browser, '--app='+url, '--user-data-dir='+str(profile),
                                      '--no-first-run', '--no-default-browser-check', '--class=Temporaland'],
                                     env=env, stdout=log, stderr=log, start_new_session=True)
        state = self.session()
        if state and env.get('TEMPORALAND_SESSION') == state['TEMPORALAND_SESSION']:
            write_json(self.runtime/'processes'/f'{child.pid}.json', {'pid': child.pid, 'stamp': process_stamp(child.pid)})
        return child.pid

    def desktop(self, size, apps):
        prior = self.session()
        if prior:
            parent = self.environment()
            parent['HOME'] = os.environ.get('TEMPORALAND_COMPUTER_HOME', os.environ.get('HOME', str(self.computer_home)))
            parent['DISPLAY'] = prior.get('PARENT_DISPLAY', os.environ.get('DISPLAY', ''))
            if prior.get('PARENT_XAUTHORITY'):
                parent['XAUTHORITY'] = prior['PARENT_XAUTHORITY']
            else:
                parent.pop('XAUTHORITY', None)
            self.focus(prior['pid'], parent)
            return 0
        self.prepare()
        if not os.environ.get('DISPLAY'):
            raise RuntimeError('Open Temporaland from your Linux graphical desktop (DISPLAY is missing).')
        env = self.environment()
        missing = [name for name in REQUIRED if not shutil.which(name, path=env['PATH'])]
        if missing:
            raise RuntimeError('Missing desktop dependencies: '+', '.join(missing)+'. Run ./deploy/install-local.sh --dependencies')
        with locked(self.runtime/'desktop.lock', nonblocking=True):
            prior = self.session()
            if prior:
                self.focus(prior['pid'], os.environ.copy())
                return 0
            display = next((f':{n}' for n in range(80, 200) if not Path(f'/tmp/.X{n}-lock').exists() and not Path(f'/tmp/.X11-unix/X{n}').exists()), None)
            if display is None:
                raise RuntimeError('No free nested display number')
            auth = self.runtime/'Xauthority'
            auth.touch(mode=0o600)
            auth.chmod(0o600)
            subprocess.run(['xauth', '-f', str(auth), 'add', display, '.', secrets.token_hex(16)], env=env, check=True, capture_output=True)
            children = []
            watcher = None
            session = None
            with (self.logs/'desktop.log').open('ab') as log:
                try:
                    # Xephyr connects to the real host display; its clients get
                    # only the inner display and its private authority file.
                    parent = {**env, 'HOME': os.environ.get('HOME', str(self.computer_home))}
                    server = subprocess.Popen(['Xephyr', display, '-auth', str(auth), '-nolisten', 'tcp',
                                               '-screen', size, '-resizeable', '-title', 'Temporaland'],
                                              env=parent, stdout=log, stderr=log, start_new_session=True)
                    children.append(server)
                    env.update(DISPLAY=display, XAUTHORITY=str(auth))
                    until = time.monotonic()+10
                    while subprocess.run(['xdpyinfo'], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
                        if server.poll() is not None or time.monotonic() > until:
                            raise RuntimeError('The local desktop could not start; see '+str(self.logs/'desktop.log'))
                        time.sleep(.1)
                    bus = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address=1'], env=env,
                                           stdout=subprocess.PIPE, stderr=log, text=True, start_new_session=True)
                    children.append(bus)
                    address = bus.stdout.readline().strip()
                    if not address:
                        raise RuntimeError('Could not start the private desktop session bus')
                    try:
                        sink = subprocess.check_output(['pactl', 'get-default-sink'], env=os.environ.copy(), text=True, stderr=subprocess.DEVNULL, timeout=2).strip()
                    except (OSError, subprocess.SubprocessError):
                        sink = '@DEFAULT_SINK@'
                    session = {'pid': server.pid, 'stamp': process_stamp(server.pid), 'DISPLAY': display,
                               'XAUTHORITY': str(auth), 'DBUS_SESSION_BUS_ADDRESS': address,
                               'PULSE_SINK': sink, 'TEMPORALAND_SESSION': secrets.token_hex(16),
                               'PARENT_DISPLAY': os.environ['DISPLAY'],
                               'PARENT_XAUTHORITY': os.environ.get('XAUTHORITY', '')}
                    write_json(self.session_file, session)
                    env = self.environment(session)
                    for command in (['openbox', '--sm-disable', '--config-file', str(self.config/'rc.xml')],
                                    ['tint2', '-c', str(self.config/'tint2rc')]):
                        children.append(subprocess.Popen(command, env=env, stdout=log, stderr=log, start_new_session=True))
                    if shutil.which('xsetroot', path=env['PATH']):
                        subprocess.run(['xsetroot', '-solid', '#252b30'], env=env, stdout=log, stderr=log)
                    for app in apps or ['applications']:
                        self.launch(app)
                    while server.poll() is None:
                        if any(child.poll() is not None for child in children[1:4]):
                            try:
                                server.wait(timeout=.5)
                                break
                            except subprocess.TimeoutExpired:
                                pass
                            try:
                                requested = json.loads((self.runtime/'stopping.json').read_text())
                            except (OSError, ValueError):
                                requested = {}
                            if requested.get('session') == session['TEMPORALAND_SESSION']:
                                break
                            raise RuntimeError('A desktop component exited; see '+str(self.logs/'desktop.log'))
                        spool = self.home/'.local/share/temporatape/audacity-send'
                        if (watcher is None or watcher.poll() is not None) and any(spool.glob('*.request')):
                            watcher = subprocess.Popen(['/usr/bin/python3', str(self.root/'integrations/audacity/temporaman-audacity-tape.py')],
                                env=env, stdout=log, stderr=log, start_new_session=True)
                        time.sleep(.2)
                finally:
                    self.session_file.unlink(missing_ok=True)
                    # Only terminate this profile's recorded process groups.
                    stopping = []
                    for path in (self.runtime/'processes').glob('*.json'):
                        try:
                            record = json.loads(path.read_text())
                            if alive(record):
                                os.killpg(record['pid'], signal.SIGTERM)
                                stopping.append(record)
                        except (OSError, ValueError, KeyError):
                            pass
                        path.unlink(missing_ok=True)
                    until = time.monotonic()+1
                    while any(alive(record) for record in stopping) and time.monotonic() < until:
                        time.sleep(.05)
                    for record in stopping:
                        if alive(record):
                            try:
                                os.killpg(record['pid'], signal.SIGKILL)
                            except ProcessLookupError:
                                pass
                    for path in self.runtime.glob('*.json'):
                        path.unlink(missing_ok=True)
                    if watcher is not None and watcher.poll() is None:
                        watcher.terminate()
                    for child in reversed(children):
                        if child.poll() is None:
                            child.terminate()
                    for child in reversed(children):
                        try:
                            child.wait(timeout=2)
                        except subprocess.TimeoutExpired:
                            child.kill()
            return 0


def helper(workspace, name, args):
    scripts = {'sample': ROOT/'libs/sample-transfer/sample_share.py',
               'tape': ROOT/'apps/temptape/tape_send.py', 'fm338': ROOT/'apps/fm338/desktop/tape_export.py'}
    if name not in scripts:
        raise ValueError('Unknown helper')
    state = workspace.session()
    if not state:
        raise RuntimeError('The local desktop is not running')
    os.execve('/usr/bin/python3', ['/usr/bin/python3', str(scripts[name]), *args], workspace.environment(state))


def transfer(workspace, mode):
    sys.path.insert(0, str(workspace.root/'libs/native-common'))
    from file_picker import choose
    computer = Path(os.environ.get('TEMPORALAND_COMPUTER_HOME', workspace.computer_home))
    if mode == 'upload':
        selected = choose('Upload File', computer, ('*',), multiple=True)
        for item in selected:
            source = Path(item)
            destination = workspace.data/'imports'/source.name
            if destination.resolve() == source.resolve():
                continue
            number = 2
            while destination.exists():
                destination = workspace.data/'imports'/f'{source.stem}_{number}{source.suffix}'
                number += 1
            shutil.copy2(source, destination)
    else:
        selected = choose('Save File to Computer', workspace.data/'exports', ('*',))
        if selected:
            source = Path(selected)
            folder = computer/'Downloads' if (computer/'Downloads').is_dir() else computer
            destination = choose('Save File to Computer', folder, ('*',), name=source.name)
            if destination and Path(destination).resolve() != source.resolve():
                shutil.copy2(source, destination)


def main(argv=None):
    parser = argparse.ArgumentParser(description='Temporaland: a complete local music desktop in one window')
    parser.add_argument('--data-dir', type=Path, help='Keep workspace files in this folder')
    sub = parser.add_subparsers(dest='action')
    desktop = sub.add_parser('desktop', help='Open the local desktop window (default)')
    desktop.add_argument('--size', default='1280x800')
    desktop.add_argument('--app', action='append', choices=APPS)
    sub.add_parser('doctor', help='Check local desktop and application dependencies')
    sub.add_parser('applications', help='Open the Applications window inside the desktop')
    launch = sub.add_parser('launch', help='Launch/focus an app inside the desktop')
    launch.add_argument('app', choices=(*APPS, *ALIASES))
    launch.add_argument('paths', nargs='*')
    sub.add_parser('stop', help='Close this local desktop')
    sub.add_parser('where', help='Show this workspace file directory')
    connect = sub.add_parser('connect', help='Open an existing hosted workspace in an application window')
    connect.add_argument('url')
    host = sub.add_parser('host', help='Install the optional hosted web workspace on Ubuntu 24.04 (requires root)')
    host.add_argument('--url', required=True, help='Public HTTPS URL ending in /temporaman/')
    files = sub.add_parser('_transfer', help=argparse.SUPPRESS)
    files.add_argument('mode', choices=('upload','download'))
    internal = sub.add_parser('_helper', help=argparse.SUPPRESS)
    internal.add_argument('name')
    internal.add_argument('args', nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    workspace = Workspace(args.data_dir)
    try:
        if args.action is None and workspace.session() is None:
            from local_desktop_ui import startup
            selection = startup(workspace)
            if selection is None:
                return 0
            mode, value = selection
            if mode == 'connect':
                workspace.connect(value)
                return 0
            if mode == 'connected':
                return 0
        if args.action in (None, 'desktop'):
            size = getattr(args, 'size', '1280x800')
            import re
            if not re.fullmatch(r'[1-9][0-9]{2,3}x[1-9][0-9]{2,3}', size):
                raise ValueError('Use a size such as 1280x800')
            return workspace.desktop(size, getattr(args, 'app', None))
        if args.action == 'doctor':
            return workspace.doctor()
        if args.action == 'where':
            print(workspace.data)
            return 0
        if args.action == 'connect':
            workspace.connect(args.url)
            return 0
        if args.action == 'launch':
            workspace.launch(args.app, args.paths)
        elif args.action == 'applications':
            workspace.launch('applications')
        elif args.action == '_transfer':
            transfer(workspace, args.mode)
        elif args.action == '_helper':
            helper(workspace, args.name, args.args)
        elif args.action == 'stop':
            state = workspace.session()
            if state:
                write_json(workspace.runtime/'stopping.json', {'session': state['TEMPORALAND_SESSION']})
                os.kill(state['pid'], signal.SIGTERM)
        elif args.action == 'host':
            if os.geteuid() != 0:
                raise RuntimeError('Hosting installation requires root: sudo ./temporaland host --url '+shlex.quote(args.url))
            env = {**os.environ, 'STUDIO_URL': args.url}
            return subprocess.call([str(ROOT/'deploy/install.sh')], env=env)
        return 0
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print('Temporaland: '+str(error), file=sys.stderr)
        if os.environ.get('TEMPORALAND_ERROR_DIALOG', '1') != '0' and os.environ.get('DISPLAY') and (args.action in (None, 'desktop') or (args.action in ('launch', '_transfer') and os.environ.get('TEMPORALAND_LOCAL') == '1')):
            try:
                from local_desktop_ui import launch_error
                launch_error(error)
            except (ImportError, RuntimeError):
                pass
        return 1
    except KeyboardInterrupt:
        return 130
