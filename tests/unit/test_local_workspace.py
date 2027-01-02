"""The local desktop uses private profiles and local helpers, not hosted paths."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'libs/runtime'))
from local_workspace import Workspace, alive, process_stamp, write_json, transfer


class LocalWorkspaceTests(unittest.TestCase):
    def workspace(self, directory):
        workspace = Workspace(Path(directory)/'workspace with spaces')
        workspace.runtime = Path(directory)/'runtime'
        workspace.session_file = workspace.runtime/'session.json'
        return workspace

    def test_profile_helpers_desktop_and_plugins_are_local(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            workspace.prepare()
            env = workspace.environment()
            self.assertEqual(env['HOME'], str(workspace.home))
            self.assertNotEqual(env['HOME'], os.environ['HOME'])
            for field in ('TEMPORAMAN_IMPORTS', 'TEMPORAMAN_EXPORTS', 'TEMPORAMAN_PATCHES', 'TEMPORATAPE_HOME'):
                self.assertTrue(Path(env[field]).is_relative_to(workspace.data), field)
                self.assertNotIn('/srv/', env[field])
            self.assertEqual(env['TEMPORAMAN_MOBILE_RUNTIME'], str(workspace.runtime/'ipc'))
            self.assertEqual(env['TEMPORAMAN_APP_LAUNCHER'], str(workspace.bin/'temporaland-open'))
            self.assertNotIn('JOJOBEANS_BROWSER_INPUTS', env)
            self.assertNotIn('WAYLAND_DISPLAY', env)
            self.assertTrue((workspace.home/'Computer').is_symlink())
            self.assertTrue((workspace.home/'.audacity-files/plug-ins/peteshift.ny').is_file())
            wrapper = workspace.bin/'temporaman-send-sample'
            self.assertTrue(os.access(wrapper, os.X_OK))
            subprocess.run(['sh', '-n', str(wrapper)], check=True)
            menu = ET.parse(workspace.config/'menu.xml')
            self.assertEqual(menu.getroot().tag, '{http://openbox.org/3.4/menu}openbox_menu')
            tint = (workspace.config/'tint2rc').read_text()
            self.assertNotIn('/usr/local/share/applications/', tint)
            self.assertIn(str(workspace.config/'launchers/upload.desktop'), tint)
            self.assertIn(str(workspace.config/'launchers/download.desktop'), tint)
            self.assertNotIn(str(workspace.config/'launchers/figsynth2.desktop'), tint)
            self.assertIn('pcmanfm', workspace.command('applications', env)[1][0])
            self.assertIn(str(workspace.config/'applications'), workspace.command('applications', env)[1])

    def test_user_python_dependencies_survive_the_private_home(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            workspace.prepare()
            computer = Path(directory)/'computer'
            modules = computer/'.local/lib'/f'python{sys.version_info.major}.{sys.version_info.minor}'/'site-packages'
            modules.mkdir(parents=True)
            (modules/'temporaland_dependency_probe.py').write_text('value = 42')
            with mock.patch.dict(os.environ, {'TEMPORALAND_COMPUTER_HOME': str(computer)}):
                env = workspace.environment()
            result = subprocess.run([sys.executable, '-c', 'import temporaland_dependency_probe as p; assert p.value == 42'], env=env, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_original_arrow_actions_transfer_files_without_overwriting(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            workspace.prepare()
            computer = Path(directory)/'computer'
            computer.mkdir()
            source = computer/'sample.txt'
            source.write_text('new import')
            (workspace.data/'imports/sample.txt').write_text('existing import')
            sys.path.insert(0, str(ROOT/'libs/native-common'))
            import file_picker
            with mock.patch.object(file_picker, 'choose', return_value=[str(source)]):
                transfer(workspace, 'upload')
            self.assertEqual((workspace.data/'imports/sample.txt').read_text(), 'existing import')
            self.assertEqual((workspace.data/'imports/sample_2.txt').read_text(), 'new import')
            exported = workspace.data/'exports/export.txt'
            exported.write_text('exported audio placeholder')
            destination = computer/'saved.txt'
            with mock.patch.object(file_picker, 'choose', side_effect=[str(exported),str(destination)]):
                transfer(workspace, 'download')
            self.assertEqual(destination.read_text(), exported.read_text())

    def test_session_has_to_match_a_live_process_and_complete_fields(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            workspace.prepare()
            pid = os.getpid()
            self.assertTrue(alive({'pid': pid, 'stamp': process_stamp(pid)}))
            self.assertFalse(alive({'pid': pid, 'stamp': 'stale'}))
            self.assertFalse(alive(['bad record']))
            write_json(workspace.session_file, {'pid': pid, 'stamp': process_stamp(pid)})
            self.assertIsNone(workspace.session())
            state = {'pid': pid, 'stamp': process_stamp(pid), 'DISPLAY': ':88',
                     'XAUTHORITY': str(workspace.runtime/'Xauthority'),
                     'DBUS_SESSION_BUS_ADDRESS': 'unix:path=/tmp/test', 'PULSE_SINK': 'test-local-device',
                     'TEMPORALAND_SESSION': 'test-session'}
            write_json(workspace.session_file, state)
            self.assertEqual(workspace.session(), state)
            env = workspace.environment(state)
            self.assertEqual(env['DISPLAY'], ':88')
            self.assertEqual(env['PULSE_SINK'], 'test-local-device')
            self.assertEqual(env['XAUTHORITY'], state['XAUTHORITY'])
            self.assertEqual(workspace.session_file.stat().st_mode & 0o777, 0o600)

    def test_legacy_app_ids_resolve_to_the_same_local_programs(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            env = workspace.environment()
            for alias, canonical in [('acid','temporacid'), ('tape','temptape'), ('figlib','figsynth2'), ('jojobeans','tempsamp')]:
                self.assertEqual(workspace.command(alias, env), workspace.command(canonical, env))
            self.assertTrue(workspace.command('temporacid', env)[1][0].startswith(str(ROOT/'build')))
            with self.assertRaises(ValueError):
                workspace.command('arbitrary command', env)
            with self.assertRaisesRegex(RuntimeError, 'Start the local desktop'):
                workspace.launch('figlib')

    def test_existing_app_is_focused_without_spawning_another(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            workspace.prepare()
            record = {'pid': os.getpid(), 'stamp': process_stamp(os.getpid())}
            write_json(workspace.runtime/'figsynth2.json', record)
            state = {key: '' for key in ('DISPLAY','XAUTHORITY','DBUS_SESSION_BUS_ADDRESS','PULSE_SINK','TEMPORALAND_SESSION')}
            with mock.patch.object(workspace, 'session', return_value=state), \
                 mock.patch.object(workspace, 'focus') as focus, \
                 mock.patch('local_workspace.subprocess.Popen') as launch:
                self.assertEqual(workspace.launch('figlib'), os.getpid())
                launch.assert_not_called()
                focus.assert_called_once()

    def test_remote_client_uses_an_app_window_and_a_private_persistent_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            workspace = self.workspace(directory)
            with mock.patch('local_workspace.shutil.which', return_value='/usr/bin/chromium'), \
                 mock.patch('local_workspace.subprocess.Popen') as browser:
                browser.return_value.pid = 456
                self.assertEqual(workspace.connect('https://workspace.example/temporaman/'), 456)
                command = browser.call_args.args[0]
                self.assertIn('--app=https://workspace.example/temporaman/', command)
                profile = next(value.split('=',1)[1] for value in command if value.startswith('--user-data-dir='))
                self.assertTrue(Path(profile).is_relative_to(workspace.data/'connections'))
                workspace.connect('https://workspace.example/temporaman/')
                self.assertIn('--user-data-dir='+profile, browser.call_args.args[0])
            for url in ('file:///etc/passwd','javascript:alert(1)','https://user:password@example.com/','not a URL'):
                with self.subTest(url=url), self.assertRaises(ValueError):
                    workspace.connect(url)
