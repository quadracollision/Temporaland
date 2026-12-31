"""Backing-app Play commands must not toggle existing playback off."""
import queue
import sys
import threading
from types import SimpleNamespace
from unittest import TestCase, mock

from test_figsynth import load_entrypoint


class BackingPlaybackTests(TestCase):
    @classmethod
    def setUpClass(cls):
        load_entrypoint()
        from figsynth import playback_menu
        cls.playback = playback_menu

    def client(self, state=None):
        client = SimpleNamespace(ensure_app=mock.Mock(return_value=state or {}),
                                 request=mock.Mock(return_value=state or {}))
        return client

    def test_each_play_mode_uses_the_existing_native_transport(self):
        for source, _, actions in self.playback.SOURCES:
            for _, action in actions:
                if action == 'stop':
                    continue
                with self.subTest(source=source, action=action):
                    client = self.client()
                    with mock.patch.dict(sys.modules, sample_share=client):
                        result = self.playback.transport_command(source, action)
                    client.ensure_app.assert_called_once_with(source)
                    client.request.assert_called_once_with(source, action)
                    self.assertIn('Started', result)

    def test_an_already_playing_source_is_left_running(self):
        for source, _, _ in self.playback.SOURCES:
            with self.subTest(source=source):
                client = self.client({'playing': True})
                with mock.patch.dict(sys.modules, sample_share=client):
                    result = self.playback.transport_command(source, 'play')
                client.request.assert_not_called()
                self.assertIn('already playing', result)

    def test_stop_never_opens_an_app_and_cancels_pending_playback(self):
        client = self.client()
        with mock.patch.dict(sys.modules, sample_share=client):
            self.playback.transport_command('tape', 'stop')
        client.ensure_app.assert_not_called()
        self.assertEqual(client.request.call_args_list, [mock.call('tape'), mock.call('tape', 'stop')])
        client.request.side_effect = FileNotFoundError()
        with mock.patch.dict(sys.modules, sample_share=client):
            self.assertIn('not open', self.playback.transport_command('tape', 'stop'))
        client.ensure_app.assert_not_called()

    def test_busy_and_unknown_commands_do_not_change_playback(self):
        client = self.client({'busy': True, 'status': 'Rendering'})
        with mock.patch.dict(sys.modules, sample_share=client):
            with self.assertRaisesRegex(ValueError, 'Rendering'):
                self.playback.transport_command('acid', 'play')
            for source, action in [('figsynth', 'play'), ('tape', 'record'), ('acid', 'delete')]:
                with self.assertRaises(ValueError):
                    self.playback.transport_command(source, action)
        client.request.assert_not_called()

    def test_socket_commands_are_serialized_and_errors_reach_tk_via_queue(self):
        entered, release = threading.Event(), threading.Event()
        actions = []
        def sender(source, action):
            actions.append((source, action))
            if action == 'play':
                entered.set()
                self.assertTrue(release.wait(2))
                return 'Playing Tape'
            raise OSError('source disconnected')
        root, status = mock.Mock(), mock.Mock()
        menu = self.playback.PlaybackMenu(root, status, sender=sender)
        try:
            menu.send('tape', 'play')
            self.assertTrue(entered.wait(2))
            menu.send('tape', 'stop')
            self.assertEqual(actions, [('tape', 'play')])
            release.set()
            first = menu.results.get(timeout=2)
            second = menu.results.get(timeout=2)
            self.assertEqual(first, 'Playing Tape')
            self.assertIn('source disconnected', second)
            self.assertEqual(actions, [('tape', 'play'), ('tape', 'stop')])
            menu.results.put(second)
            menu.poll()
            status.set.assert_called_with(second)
        finally:
            release.set()
            menu.close()
            menu.worker.join(2)
        self.assertFalse(menu.worker.is_alive())
