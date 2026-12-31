"""Keyboard assignments bake once; presses only mix immutable audio buffers."""
from types import SimpleNamespace
from unittest import TestCase, mock

import numpy as np

from test_figsynth import load_entrypoint


class PerformanceTests(TestCase):
    @classmethod
    def setUpClass(cls):
        cls.module = load_entrypoint()
        from figsynth import performance
        cls.performance = performance

    def test_notes_accept_chords_flats_octaves_and_separate_keys(self):
        parse = self.performance.parse_notes
        self.assertEqual(parse("C4 Eb4 G4"), (60, 63, 67))
        self.assertEqual(parse("C, Eb; G", 3), (48, 51, 55))
        self.assertEqual(parse("60 63 67 60"), (60, 63, 67))
        self.assertEqual(parse("C-1 G9 F♯4 B♭3"), (0, 127, 66, 58))
        for text in ("", "H4", "C10", "128", "C4junk"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                parse(text)

    def test_assignments_are_owned_immutable_and_transactional(self):
        bank = self.performance.KeyboardBank(max_bytes=80)
        source = np.full((5, 2), .2)
        chord = bank.assign("Q", (60, 63, 67), "first patch", source)
        source[:] = 0
        self.assertTrue(np.all(chord.audio == np.float32(.2)))
        self.assertFalse(chord.audio.flags.writeable)
        self.assertEqual(chord.audio.dtype, np.float32)
        bank.assign("w", (63,), "second patch", source)
        self.assertEqual(bank.nbytes, 80)
        with self.assertRaises(ValueError):
            bank.assign("q", (60,), "too long", np.zeros((6, 2)))
        self.assertIs(bank.assignments['q'], chord)
        for bad in (np.empty((0, 2)), np.full((1, 2), np.nan), np.zeros((2, 3))):
            with self.assertRaises(ValueError):
                bank.assign("q", (60,), "bad", bad)

    def test_polyphony_retriggers_full_sounds_and_leaves_the_cache_unchanged(self):
        mixer = self.performance.VoiceMixer()
        q = np.full((4, 2), .2, dtype=np.float32)
        w = np.full((3, 2), .3, dtype=np.float32)
        q.flags.writeable = w.flags.writeable = False
        mixer.trigger(q)
        np.testing.assert_allclose(mixer.read(2), .2)
        mixer.trigger(w)
        np.testing.assert_allclose(mixer.read(3), [[.5, .5], [.5, .5], [.3, .3]])
        np.testing.assert_array_equal(mixer.read(3), 0)
        mixer.trigger(q)
        mixer.trigger(q)
        np.testing.assert_allclose(mixer.read(4), .4)
        np.testing.assert_allclose(q, .2)
        mixer.trigger(q)
        mixer.stop()
        np.testing.assert_array_equal(mixer.read(4), 0)

    def test_one_persistent_audio_process_for_many_keypresses(self):
        process = mock.Mock()
        process.poll.return_value = None
        factory = mock.Mock(return_value=process)
        player = self.performance.KeyboardPlayer('private-test-sink', popen=factory)
        self.addCleanup(player.recorder.close)
        bank = self.performance.KeyboardBank()
        item = bank.assign('q', (60,), 'test', np.full((100, 2), .1))
        with mock.patch.object(self.performance.threading.Thread, 'start'):
            player.start()  # Warm up on entering the tab.
            for _ in range(100):
                player.trigger(item)
        factory.assert_called_once()
        self.assertEqual(factory.call_args.kwargs['pipesize'], 4096)
        self.assertIn('--device=private-test-sink', factory.call_args.args[0])
        self.assertEqual(len(player.mixer.voices), 32)
        player.close()
        process.terminate.assert_called_once()
        self.assertEqual(player.mixer.voices, [])

    def test_snapshot_bakes_fx_once_and_never_reads_live_tk_values(self):
        value = self.performance.FrozenValue
        app = self.module.App.__new__(self.module.App)
        app.mode, app.duration, app.loop = value('sample'), value(.05), value(False)
        app.lfo_target = value('pitch')
        app.start, app.end, app.sample_rate = 0, 1, 44100
        app.sample = np.full((4410, 2), .2)
        app.patch = {'oscillators': []}
        app.effects = [{'type': 'performance_test', 'params': {'gain': .5}}]
        app.knobs = {name: value(current) for name, current in {
            'Pitch': 0, 'Attack': 0, 'Decay': 0, 'Sustain': 1, 'Release': 0,
            'Cutoff': 18000, 'Resonance': .1, 'LFO depth': 0, 'LFO rate': 3, 'Volume': 1,
        }.items()}
        snapshot = self.performance.capture_sound(app)
        # A render worker must use the captured values, even if the UI changes.
        app.duration.get = mock.Mock(side_effect=AssertionError('Tk read in worker'))
        app.effects[0]['params']['gain'] = 0
        fx = mock.Mock(side_effect=lambda audio, gain, sample_rate: audio * gain)
        with mock.patch.dict(self.module.EFFECT_DISPATCH, performance_test=fx):
            baked = self.performance.render_assignment(snapshot, (60, 63, 67))
        fx.assert_called_once()
        self.assertEqual(fx.call_args.kwargs['gain'], .5)
        self.assertEqual(len(baked), 2205)
        self.assertGreater(float(np.max(abs(baked))), 0)
        bank = self.performance.KeyboardBank()
        assignment = bank.assign('q', (60, 63, 67), 'test', baked)
        mixer = self.performance.VoiceMixer()
        for _ in range(10):
            mixer.trigger(assignment.audio)
            mixer.read(64)
        fx.assert_called_once()  # No FX execution or synth rendering on a press.

    def panel(self):
        from figsynth.performance_ui import KeyboardPanel
        panel = KeyboardPanel.__new__(KeyboardPanel)
        panel.active = lambda: True
        panel.pressed, panel.releases = set(), {}
        panel.trigger, panel.stop = mock.Mock(), mock.Mock()
        panel.after_cancel = mock.Mock()
        panel.after_idle = mock.Mock(return_value='release-timer')
        return panel

    def event(self, key, widget='Treeview', state=0):
        return SimpleNamespace(keysym=key, state=state,
                               widget=SimpleNamespace(winfo_class=lambda: widget))

    def test_held_key_repeat_is_suppressed_including_x11_release_repeat(self):
        panel = self.panel()
        panel.key_press(self.event('q'))
        panel.key_press(self.event('q'))
        panel.key_release(self.event('q'))
        panel.key_press(self.event('q'))
        panel.trigger.assert_called_once_with('q')
        panel.after_cancel.assert_called_once_with('release-timer')
        panel.key_release(self.event('q'))
        panel.after_idle.call_args.args[0]()  # Genuine release; the next press retriggers.
        panel.key_press(self.event('q'))
        self.assertEqual(panel.trigger.call_count, 2)

    def test_typing_shortcuts_and_normal_keyboard_mode_are_not_hijacked(self):
        panel = self.panel()
        for widget in ('Entry', 'TEntry', 'TCombobox', 'TSpinbox', 'Text'):
            self.assertFalse(panel.key_press(self.event('q', widget)))
        for key, state in (('c', 4), ('q', 8), ('Tab', 0), ('Left', 0)):
            self.assertFalse(panel.key_press(self.event(key, state=state)))
        panel.trigger.assert_not_called()
        self.assertTrue(panel.key_press(self.event('Escape')))
        panel.stop.assert_called_once()
        panel.active = lambda: False
        self.assertFalse(panel.key_press(self.event('q')))

    def test_performance_tab_never_falls_back_to_instrument_rendering(self):
        app = self.module.App.__new__(self.module.App)
        app.performance = mock.Mock()
        app.performance.key_press.return_value = False
        app.tabs = mock.Mock()
        app.tabs.select.return_value = str(app.performance)
        app.trigger_key = mock.Mock(side_effect=AssertionError('Unexpected render'))
        self.assertIsNone(app.key_press(self.event('q')))
        app.performance.key_press.return_value = True
        self.assertEqual(app.key_press(self.event('q')), 'break')
