"""Custom chords can be authored directly as an ordered arpeggio."""
from unittest import TestCase, mock
import tkinter as tk
from test_figsynth import load_entrypoint


class CustomArpeggioTests(TestCase):
    @classmethod
    def setUpClass(cls):
        cls.module = load_entrypoint()

    def setUp(self):
        root = tk.Tcl()
        app = self.module.App.__new__(self.module.App)
        app.arpeggiator = tk.BooleanVar(master=root, value=True)
        app.play_mode = tk.StringVar(master=root, value='Custom chord')
        app.keyboard_choice = tk.StringVar(master=root, value='Custom chord')
        app.status = tk.StringVar(master=root)
        app.arp_order, app.custom_notes = [], set()
        app.arp_capture, app.pending_chop = False, None
        app.current_note, app.current_notes = 60, [60]
        app.key_samples, app._live_wet_cache = {}, {}
        app.shape_root, app.shape_notes = None, set()
        app.edit_chord = tk.BooleanVar(master=root, value=False)
        app.schedule_waveform = mock.Mock()
        app.update_arp_controls = app.redraw_keyboard = app.mode_changed = lambda: None
        app.play = mock.Mock()
        self.app = app

    def test_empty_custom_chord_accepts_notes_and_repeats(self):
        app = self.app
        app.begin_arp_order()
        self.assertTrue(app.arp_capture)
        for note in (60, 64, 60, 72):
            app.trigger_key(note)
        self.assertEqual(app.arp_order, [60, 64, 60, 72])
        self.assertEqual(app.custom_notes, {60, 64, 72})
        app.begin_arp_order()
        self.assertFalse(app.arp_capture)
        app.play_arpeggio()
        app.play.assert_called_once_with([60, 64, 60, 72], arpeggiate=True)

    def test_selecting_custom_chord_or_enabling_arp_is_ready_to_capture(self):
        self.app.keyboard_choice_changed()
        self.assertTrue(self.app.arp_capture)
        self.app.arp_capture = False
        self.app.arpeggiator_changed()
        self.assertTrue(self.app.arp_capture)
        self.app.trigger_key(67)
        self.assertEqual(self.app.arp_order, [67])
        self.app.clear_arp_order()
        self.assertTrue(self.app.arp_capture)
        self.app.trigger_key(62)
        self.assertEqual(self.app.arp_order, [62])

    def test_non_arpeggiated_custom_chords_still_toggle_notes(self):
        self.app.arpeggiator.set(False)
        self.app.trigger_key(60)
        self.app.trigger_key(64)
        self.assertEqual(self.app.custom_notes, {60, 64})
        self.app.trigger_key(60)
        self.assertEqual(self.app.custom_notes, {64})

    def test_predefined_chord_still_limits_order_to_its_shape(self):
        self.app.play_mode.set('Chord shape')
        self.app.shape_notes = {60, 64, 67}
        self.app.arp_capture = True
        self.app.trigger_key(61)
        self.assertEqual(self.app.arp_order, [])
        self.app.trigger_key(64)
        self.assertEqual(self.app.arp_order, [64])

    def test_library_chord_is_seeded_and_editable_even_with_arp_enabled(self):
        app = self.app
        app.use_library_chord('Chord — Minor', 60)
        self.assertEqual(app.custom_notes, {60, 63, 67})
        self.assertEqual(app.current_notes, [60, 63, 67])
        self.assertEqual(app.play_mode.get(), 'Custom chord')
        self.assertTrue(app.edit_chord.get())
        self.assertFalse(app.arp_capture)
        app.arp_order = [63, 60, 63, 67]
        app.trigger_key(63)
        self.assertEqual(app.custom_notes, {60, 67})
        self.assertEqual(app.arp_order, [60, 67])
        app.trigger_key(65)
        self.assertEqual(app.current_notes, [60, 65, 67])
        app.play.assert_called_with([60, 65, 67])
        app.begin_arp_order()
        self.assertFalse(app.edit_chord.get())
        for note in (67, 60, 65, 67):
            app.trigger_key(note)
        self.assertEqual(app.arp_order, [67, 60, 65, 67])

    def test_library_root_and_reselection_and_empty_chord_are_preserved(self):
        app = self.app
        app.use_library_chord('Chord — Minor', 48)
        self.assertEqual(app.current_notes, [48, 51, 55])
        app.trigger_key(51)
        app.use_library_chord('Chord — Minor', 48)
        self.assertEqual(app.custom_notes, {48, 51, 55})
        app.clear_custom_notes()
        self.assertEqual(app.current_notes, [])
        self.assertFalse(app.arp_capture)
        app.trigger_key(55)
        self.assertEqual(app.current_notes, [55])
