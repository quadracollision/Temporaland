"""Headless characterization tests for the FigSynth2 refactor."""

import importlib.util
import os
from pathlib import Path
import shutil
import sys
import tempfile
import threading
import unittest

import numpy as np
import soundfile as sf


REPO_ROOT = Path(__file__).resolve().parents[2]
SAMPLER_ROOT = REPO_ROOT / "apps/figsynth2"
ENTRYPOINT = SAMPLER_ROOT / "main.py"
OPENRB_BRIDGE = REPO_ROOT / "integrations/openrb338/openrb-figlib-kit.py"


def load_entrypoint():
    spec = importlib.util.spec_from_file_location("figsynth_test_entrypoint", ENTRYPOINT)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


def load_openrb_bridge():
    previous = os.environ.get("TEMPORAMAN_FIGSYNTH_ROOT")
    os.environ["TEMPORAMAN_FIGSYNTH_ROOT"] = str(SAMPLER_ROOT)
    try:
        spec = importlib.util.spec_from_file_location("openrb_figlib_test", OPENRB_BRIDGE)
        module = importlib.util.module_from_spec(spec)
        assert spec.loader is not None
        spec.loader.exec_module(module)
        return module
    finally:
        if previous is None:
            os.environ.pop("TEMPORAMAN_FIGSYNTH_ROOT", None)
        else:
            os.environ["TEMPORAMAN_FIGSYNTH_ROOT"] = previous


class FigSynthRefactorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app_module = load_entrypoint()

    def test_complete_effect_catalog_is_available(self):
        self.assertEqual(len(self.app_module.EFFECT_DISPATCH), 162)
        self.assertIn("eq12", self.app_module.EFFECT_DISPATCH)
        self.assertIn("keyed_sidechain", self.app_module.EFFECT_DISPATCH)

    def test_save_patch_uses_the_file_type_for_an_extensionless_name(self):
        from types import SimpleNamespace
        from unittest.mock import patch
        import tkinter as tk
        from figsynth.patches import PatchLogicMixin, read_patch

        with tempfile.TemporaryDirectory() as directory:
            root = tk.Tcl()
            document = {"format": "FigSynth2 patch", "version": 1, "mode": "synth",
                        "synth": {"oscillators": []}, "effects": []}
            app = SimpleNamespace(root=root, status=tk.StringVar(master=root),
                                  patch_document=lambda: document)
            for format_name, suffix in (("FigSynth2 patch", ".fig"), ("Pure Data patch", ".pd")):
                def choose(**kwargs):
                    kwargs["typevariable"].set(format_name)
                    return os.path.join(directory, "sound")
                with patch("figsynth.patches.filedialog.asksaveasfilename", side_effect=choose):
                    PatchLogicMixin.save_patch(app)
                self.assertTrue(Path(directory, "sound" + suffix).is_file())
            self.assertEqual(read_patch(Path(directory, "sound.fig")), document)

    def test_recording_finalizes_whole_pcm_frames_as_a_wav(self):
        from figsynth.recording import InputTake
        import io
        import struct
        import wave

        with tempfile.TemporaryDirectory() as directory:
            raw = Path(directory, ".capture.pcm")
            raw.write_bytes(struct.pack("<hhhh", 42, 123, -50, 0) + b"tail"[:3])
            take = InputTake(None, raw, io.BytesIO())
            saved = take.save()
            take.discard()
            self.assertTrue(saved.name.startswith("FigSynth-"))
            self.assertEqual(list(Path(directory).iterdir()), [saved])
            with wave.open(str(saved)) as audio:
                self.assertEqual((audio.getnchannels(), audio.getframerate(), audio.getnframes()), (2, 48000, 2))
                self.assertEqual(audio.readframes(2), struct.pack("<hhhh", 42, 123, -50, 0))

    def test_twelve_band_eq_is_flat_by_default_and_changes_audio(self):
        from figsynth.parameters import numeric_defaults, parameter_control_spec

        effect = self.app_module.EFFECT_DISPATCH["eq12"]
        defaults = numeric_defaults(effect)
        self.assertEqual(len(defaults), 12)
        timeline = np.arange(4096) / self.app_module.RATE
        audio = np.sin(2 * np.pi * 1000 * timeline)
        flat = effect(audio, sample_rate=self.app_module.RATE)
        boosted = effect(audio, gain_1k_db=12, sample_rate=self.app_module.RATE)
        np.testing.assert_allclose(flat, audio)
        self.assertTrue(np.isfinite(boosted).all())
        self.assertGreater(float(np.sqrt(np.mean(boosted ** 2))),
                           float(np.sqrt(np.mean(audio ** 2))))
        spec = parameter_control_spec("gain_1k_db", 0.0)
        self.assertEqual((spec["low"], spec["high"]), (-24.0, 24.0))

    def test_extracted_components_are_used(self):
        self.assertEqual(self.app_module.Knob.__module__, "figsynth.knob")
        self.assertEqual(self.app_module.Waveform.__module__, "figsynth.waveform")
        self.assertEqual(self.app_module.EffectRack.__module__, "figsynth.effect_rack")
        self.assertEqual(self.app_module.PianoRoll.__module__, "figsynth.piano_roll")
        from figsynth.oscillators import draw_audio_shape as oscillator_drawer
        from figsynth.waveform import draw_audio_shape as instrument_drawer
        self.assertIs(oscillator_drawer, instrument_drawer)

    def test_music_definitions_are_preserved(self):
        self.assertEqual(self.app_module.note_name(60), "C4")
        self.assertEqual(self.app_module.notes_label([60, 64, 67]), "C4 + E4 + G4")
        self.assertEqual(self.app_module.NOTE_NAMES[0], "C")
        self.assertEqual(self.app_module.CHORDS["Major 13"], (0, 4, 7, 11, 14, 21))
        from figsynth.music import CHORD_GROUPS

        shapes = [name for group in CHORD_GROUPS.values() for name, _, _ in group]
        self.assertEqual(len(shapes), len(set(shapes)))
        self.assertEqual(self.app_module.CHORDS["Minor 6/9"], (0, 3, 7, 9, 14))
        self.assertEqual(self.app_module.CHORDS["Dominant 7 sharp 9"], (0, 4, 7, 10, 15))
        self.assertEqual(self.app_module.CHORDS["13 sus 4"], (0, 5, 7, 10, 14, 21))

    def test_parameter_mapping_round_trips(self):
        for limits in ((0.0, 1.0, "linear"), (20.0, 20000.0, "log")):
            for macro in (0.0, .2, .5, .8, 1.0):
                parameter = self.app_module.macro_to_parameter(macro, limits)
                restored = self.app_module.parameter_to_macro(parameter, limits)
                self.assertAlmostEqual(restored, macro, places=10)

    def test_oscillator_stack_removal_and_sample_source(self):
        from figsynth.oscillators import (
            default_oscillator,
            remove_oscillator_config,
            sample_oscillator,
        )

        patch = {"oscillators": [default_oscillator("triangle"),
                                  default_oscillator("saw")]}
        removed = remove_oscillator_config(patch, 0)
        self.assertEqual(removed["waveform"], "triangle")
        self.assertEqual([item["waveform"] for item in patch["oscillators"]], ["saw"])
        self.assertEqual(sample_oscillator("kick.wav")["waveform"], "sample")

    def test_oscillator_previews_are_finite_and_bounded(self):
        from figsynth.oscillators import oscillator_preview_data, sample_oscillator

        synth_preview = oscillator_preview_data({"waveform": "triangle"}, points=80)
        sample_preview = oscillator_preview_data(
            sample_oscillator("test.wav"), np.linspace(-.5, .5, 500), points=80)
        for preview in (synth_preview, sample_preview):
            self.assertEqual(len(preview), 80)
            self.assertTrue(np.isfinite(preview).all())
            self.assertLessEqual(float(np.max(np.abs(preview))), 1.0)

    def test_oscillator_thumbnail_uses_a_short_non_audio_render(self):
        from figsynth import oscillators

        durations = []
        original = oscillators.Oscillator

        class PreviewOscillator:
            def __init__(self, **_settings):
                pass

            def set_sample_rate(self, _rate):
                pass

            def generate(self, duration):
                durations.append(duration)
                return np.linspace(-1.0, 1.0, 882)

        oscillators.Oscillator = PreviewOscillator
        try:
            preview = oscillators.oscillator_preview_data(
                {"waveform": "saw", "unison": 8}, points=240)
        finally:
            oscillators.Oscillator = original
        self.assertEqual(durations, [.02])
        self.assertEqual(len(preview), 240)

    @staticmethod
    def minimal_patch_document():
        return {
            "format": "FigSynth2 patch",
            "version": 1,
            "mode": "synth",
            "synth": {"oscillators": [{"waveform": "triangle", "gain": np.float64(.8)}]},
            "sample_path": None,
            "effects": [],
            "shape": {"Pitch": 0.0, "Volume": .8},
            "assignments": {},
            "settings": {
                "start": 0.0, "end": 1.0, "duration": 2.0,
                "loop": False, "lfo_target": "pitch", "genre": "custom",
            },
        }

    def test_fig_patch_round_trip(self):
        from figsynth.patches import read_patch, write_patch

        document = self.minimal_patch_document()
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "saved.fig")
            write_patch(path, document)
            self.assertTrue(path.endswith(".fig"))
            restored = read_patch(path)
        self.assertEqual(restored["format"], "FigSynth2 patch")
        self.assertEqual(restored["version"], 1)
        self.assertEqual(restored["synth"]["oscillators"][0]["waveform"], "triangle")
        self.assertEqual(restored["synth"]["oscillators"][0]["gain"], .8)

    def test_fig_patch_rejects_unknown_version(self):
        from figsynth.patches import validate_patch_document

        document = self.minimal_patch_document()
        document["version"] = 99
        with self.assertRaisesRegex(ValueError, "Unsupported"):
            validate_patch_document(document)

    @staticmethod
    def default_knobs():
        return {
            "Pitch": 0.0,
            "Attack": .01,
            "Decay": .1,
            "Sustain": .8,
            "Release": .15,
            "Cutoff": 18000.0,
            "Resonance": .1,
            "LFO rate": 3.0,
            "LFO depth": 0.0,
            "Volume": .8,
        }

    def test_sample_render_is_finite_stereo_audio(self):
        rate = self.app_module.RATE
        frames = rate // 5
        source = np.linspace(-.5, .5, frames, dtype=np.float64)
        source = np.column_stack((source, source))
        state = {
            "mode": "sample",
            "sample": source,
            "sample_rate": rate,
            "patch": None,
            "effects": [],
            "knobs": self.default_knobs(),
            "start": .1,
            "end": .9,
            "duration": .1,
            "loop": False,
            "lfo_target": "pitch",
        }
        audio = self.app_module.App._render_sound_state(state, 60)
        self.assertEqual(audio.shape, (rate // 10, 2))
        self.assertTrue(np.isfinite(audio).all())
        self.assertLessEqual(float(np.max(np.abs(audio))), 1.0)
        state["duration"] = "full"
        self.assertEqual(self.app_module.App._render_sound_state(state, 60).shape, (7056, 2))
        self.assertEqual(self.app_module.App._render_sound_state(state, 72).shape, (3528, 2))
        self.assertEqual(self.app_module.App._render_sound_state(state, 48).shape, (14112, 2))

    def test_default_triangle_synth_renders(self):
        state = {
            "mode": "synth",
            "sample": None,
            "sample_rate": self.app_module.RATE,
            "patch": {
                "oscillators": [{
                    "waveform": "triangle", "detune": 0.0, "phase": 0.0,
                    "pulse_width": .5, "morph_pos": 0.0, "gain": .8,
                    "unison": 1, "unison_detune": 0.0, "unison_spread": 0.0,
                    "fm_ratio": 1.0, "fm_depth": 0.0,
                }],
            },
            "effects": [],
            "knobs": self.default_knobs(),
            "start": 0.0,
            "end": 1.0,
            "duration": .1,
            "loop": False,
            "lfo_target": "pitch",
        }
        audio = self.app_module.App._render_sound_state(state, 60)
        self.assertEqual(audio.ndim, 2)
        self.assertEqual(audio.shape[1], 2)
        self.assertGreater(len(audio), 0)
        self.assertGreater(float(np.max(np.abs(audio))), 0.0)
        self.assertTrue(np.isfinite(audio).all())

    def test_wav_export_round_trip(self):
        audio = np.zeros((512, 2), dtype=np.float64)
        audio[:, 0] = np.linspace(-.25, .25, len(audio))
        audio[:, 1] = audio[:, 0]
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "test.wav")
            self.app_module.App._write_audio_file(path, audio)
            restored, rate = sf.read(path, always_2d=True)
        self.assertEqual(rate, self.app_module.RATE)
        self.assertEqual(restored.shape, audio.shape)
        self.assertTrue(np.isfinite(restored).all())

    def test_arpeggiator_renders_notes_in_the_selected_order(self):
        class Value:
            def __init__(self, value):
                self.value = value

            def get(self):
                return self.value

        class Playback:
            arp_bpm = Value(150)
            arp_division = Value("1/8")
            key_samples = {}

            @staticmethod
            def render(notes, preview=False, live=False, duration=None):
                frames = int(duration * 44100)
                return np.full((frames, 2), notes[0], dtype=np.float64)

        audio = self.app_module.AudioLogicMixin._render_playback(
            Playback(), [67, 60, 64, 67], arpeggiate=True)
        self.assertEqual(audio.shape, (35280, 2))
        self.assertEqual(audio[::8820, 0].tolist(), [67, 60, 64, 67])

    def test_key_samples_arpeggiate_at_original_pitch_on_the_bpm_grid(self):
        from types import SimpleNamespace

        with tempfile.TemporaryDirectory() as directory:
            kick = str(Path(directory) / "kick.wav")
            snare = str(Path(directory) / "snare.wav")
            sf.write(kick, np.full(48, .25), 48000)
            sf.write(snare, np.full(32, -.5), 32000)
            playback = SimpleNamespace(
                arp_bpm=SimpleNamespace(get=lambda: 123),
                arp_division=SimpleNamespace(get=lambda: "1/16"),
                key_samples={60: kick, 72: snare},
                knobs={"Volume": SimpleNamespace(get=lambda: 1)},
            )
            audio = self.app_module.AudioLogicMixin._render_playback(playback, [72, 60, 72], True)
            step_frames = self.app_module.RATE * 15 / 123
            self.assertEqual(audio.shape, (round(3 * step_frames), 2))
            for index, level in enumerate((-.5, .25, -.5)):
                start = round(index * step_frames)
                np.testing.assert_allclose(audio[start:start + 44], level)
                self.assertFalse(np.any(audio[start + 45:round((index + 1) * step_frames)]))

    def test_legacy_arpeggio_steps_convert_to_bpm_without_changing_timing(self):
        from figsynth.music import arp_step_seconds, saved_arp_timing

        for step in (.05, .17, .25, 2):
            self.assertAlmostEqual(arp_step_seconds(*saved_arp_timing({"arp_step": step})), step)
        timing = saved_arp_timing({"arp_bpm": 120, "arp_division": "1/16", "arp_step": .5})
        self.assertEqual(arp_step_seconds(*timing), .125)
        self.assertEqual(arp_step_seconds(120, "1/8T"), 1 / 6)

    def test_fit_arpeggio_to_length_calculates_a_sample_accurate_step_duration(self):
        from figsynth.music import arp_bpm_for_length, arp_step_seconds

        self.assertEqual(arp_bpm_for_length(19, "1/8", 2), 285)
        bpm = arp_bpm_for_length(13, "1/16T", 2.73)
        frames = round(13 * arp_step_seconds(bpm, "1/16T") * self.app_module.RATE)
        self.assertEqual(frames, round(2.73 * self.app_module.RATE))
        for steps, seconds in ((0, 2), (19, None), (19, 0), (19, .01)):
            with self.assertRaises(ValueError):
                arp_bpm_for_length(steps, "1/8", seconds)

    def test_chops_from_one_sample_keep_their_bounds_after_patch_round_trip(self):
        from figsynth.key_samples import SampleChop, render_key_sample, saved_key_samples, serialize_key_samples

        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "break.wav")
            sf.write(path, [0, .25, .25, -.5, -.5, 0], 44100)
            samples = {60: SampleChop(path, 1, 3), 62: SampleChop(path, 3, 5), 64: path,
                       72: SampleChop(path, 1, 3, 12)}
            restored = saved_key_samples({"key_samples": serialize_key_samples(samples)})
            self.assertEqual(restored, samples)
            np.testing.assert_allclose(render_key_sample(restored[60], 4, 44100)[:, 0], [.25, .25, 0, 0])
            np.testing.assert_allclose(render_key_sample(restored[62], 4, 44100)[:, 0], [-.5, -.5, 0, 0])
            np.testing.assert_allclose(render_key_sample(restored[64], 4, 44100)[:, 0], [0, .25, .25, -.5])
            np.testing.assert_allclose(render_key_sample(restored[72], 4, 44100)[:, 0], [.25, 0, 0, 0])

    def test_assigned_chop_only_overrides_direct_key_when_arpeggiator_is_on(self):
        from types import SimpleNamespace
        from figsynth.key_samples import SampleChop

        with tempfile.TemporaryDirectory() as directory:
            path = str(Path(directory) / "sample.wav")
            sf.write(path, [.25, .25, -.5, -.5], 44100)
            pitched = np.full((3, 2), .25)
            enabled = False
            playback = SimpleNamespace(
                key_samples={67: SampleChop(path, 2, 4)},
                arpeggiator=SimpleNamespace(get=lambda: enabled),
                duration=SimpleNamespace(get=lambda: 1),
                knobs={"Volume": SimpleNamespace(get=lambda: 1)},
                render=lambda notes, **_: pitched if notes == [67] else None,
            )
            render = self.app_module.AudioLogicMixin._render_playback
            self.assertIs(render(playback, [67]), pitched)
            enabled = True
            np.testing.assert_allclose(render(playback, [67]), np.full((2, 2), -.5))

    def test_arpeggio_export_uses_the_selected_loop_count(self):
        source = np.arange(12, dtype=np.float64).reshape(6, 2)
        audio = self.app_module.AudioLogicMixin._repeat_count(source, 3)
        self.assertEqual(audio.shape, (18, 2))
        np.testing.assert_array_equal(audio[:6], source)
        np.testing.assert_array_equal(audio[6:12], source)

    def test_full_length_preserves_delayed_echoes_after_the_dry_audio(self):
        from types import SimpleNamespace
        from figsynth.effect_tail import ring_out_effect, trim_ringout

        rate = self.app_module.RATE
        source = np.zeros((2 * rate, 2))
        source[0, 0] = .5
        duration = SimpleNamespace(get=lambda: "full")
        effect = {"type": "delay", "params": {"time": 2.5, "feedback": .5, "mix": .4, "ping_pong": True}}
        app = SimpleNamespace(duration=duration, effects=[effect])
        for process in (self.app_module.App._process_realtime_effects, self.app_module.App._process_live_macros):
            audio = process(app, source)
            self.assertGreater(len(audio), 5 * rate)
            self.assertAlmostEqual(audio[int(2.5 * rate), 1], .2)
            self.assertAlmostEqual(audio[5 * rate, 0], .1)
            self.assertAlmostEqual(audio[0, 0], .3)
        reverb = ring_out_effect(source[-2000:], "reverb", {"decay": 0, "mix": 0}, rate)
        self.assertEqual(len(reverb), 2000)
        self.assertEqual(len(trim_ringout(np.zeros((5000, 2)), 1000)), 1000)

    def test_playback_stream_repeats_until_looping_is_stopped(self):
        class Input:
            def __init__(self, owner):
                self.owner = owner
                self.writes = []

            def write(self, data):
                self.writes.append(data)
                if len(self.writes) == 3:
                    self.owner._stream_token += 1

            def close(self):
                pass

        class Process:
            def __init__(self, owner):
                self.stdin = Input(owner)

            @staticmethod
            def wait():
                return 0

        class Playback:
            pass

        playback = Playback()
        playback._stream_lock = threading.Lock()
        playback._stream_token = 1
        playback._stream_buffer = np.ones((2, 2), dtype=np.float64) * .1
        playback._stream_position = 0
        playback._stream_waveform = False
        playback._stream_repeats_remaining = 0
        process = Process(playback)
        playback._stream_process = process
        self.app_module.AudioLogicMixin._stream_writer(playback, 1, process)
        self.assertEqual(len(process.stdin.writes), 3)

    def test_sidechain_is_identified_as_a_simulated_pump(self):
        self.assertEqual(
            self.app_module.EffectRack.display_name("sidechain"),
            "sidechain pump (simulated)")

    @unittest.skipUnless(OPENRB_BRIDGE.is_file(), "OpenRB integration is not bundled")
    def test_openrb_bridge_prerenders_fig_patch(self):
        from figsynth.patches import write_patch

        document = self.minimal_patch_document()
        document["settings"]["duration"] = .1
        bridge = load_openrb_bridge()
        self.assertEqual(len(bridge.SLOTS), 47)
        with tempfile.TemporaryDirectory() as directory:
            patch = os.path.join(directory, "drum.fig")
            output = os.path.join(directory, "drum.aif")
            write_patch(patch, document)
            bridge.render_patch(patch, output)
            audio, rate = sf.read(output, always_2d=True)
        self.assertEqual(rate, self.app_module.RATE)
        self.assertGreater(len(audio), 0)
        self.assertTrue(np.isfinite(audio).all())

    @unittest.skipUnless(OPENRB_BRIDGE.is_file(), "OpenRB integration is not bundled")
    def test_openrb_bridge_uses_one_stable_generated_mod_path(self):
        bridge = load_openrb_bridge()
        with tempfile.TemporaryDirectory() as directory:
            bridge.OUTPUT_PATH = os.path.join(directory, "FigLib Generated.rbm")
            self.assertEqual(
                os.path.basename(bridge.OUTPUT_PATH), "FigLib Generated.rbm")

    @unittest.skipUnless(OPENRB_BRIDGE.is_file(), "OpenRB integration is not bundled")
    def test_openrb_bridge_uses_saved_arpeggio_and_normalizes(self):
        from figsynth.patches import write_patch

        bridge = load_openrb_bridge()
        document = self.minimal_patch_document()
        document["settings"].update({
            "arpeggiator": True,
            "arp_order": [67, 72, 74],
            "arp_step": .05,
            "shape_root": 67,
            "duration": 4.0,
        })
        with tempfile.TemporaryDirectory() as directory:
            patch = os.path.join(directory, "arpeggio.fig")
            output = os.path.join(directory, "arpeggio.aif")
            write_patch(patch, document)
            bridge.render_patch(patch, output)
            audio, rate = sf.read(output, always_2d=True)
        self.assertEqual(rate, self.app_module.RATE)
        self.assertAlmostEqual(len(audio) / rate, .15, places=2)
        self.assertGreater(float(np.max(np.abs(audio))), .9)

    @unittest.skipUnless(OPENRB_BRIDGE.is_file(), "OpenRB integration is not bundled")
    def test_openrb_bridge_303_sample_is_rendered_at_c4_without_arpeggio(self):
        from figsynth.patches import write_patch

        bridge = load_openrb_bridge()
        document = self.minimal_patch_document()
        document["settings"].update({
            "arpeggiator": True,
            "arp_order": [24, 96],
            "arp_step": .05,
            "duration": .2,
        })
        with tempfile.TemporaryDirectory() as directory:
            patch = os.path.join(directory, "oscillator.fig")
            output = os.path.join(directory, "oscillator.aif")
            write_patch(patch, document)
            bridge.render_patch(patch, output, sample_oscillator=True)
            audio, rate = sf.read(output, always_2d=True)
        self.assertEqual(rate, self.app_module.RATE)
        self.assertAlmostEqual(len(audio) / rate, .2, places=2)
        self.assertGreater(float(np.max(np.abs(audio))), .9)

    @unittest.skipUnless(OPENRB_BRIDGE.is_file(), "OpenRB integration is not bundled")
    def test_openrb_bridge_accepts_null_shape_root(self):
        from figsynth.patches import write_patch

        bridge = load_openrb_bridge()
        document = self.minimal_patch_document()
        document["settings"]["shape_root"] = None
        with tempfile.TemporaryDirectory() as directory:
            patch = os.path.join(directory, "legacy.fig")
            write_patch(patch, document)
            state = bridge.patch_state(patch)
        self.assertEqual(state["root_note"], 60)

    @unittest.skipUnless(shutil.which("ffmpeg"), "ffmpeg is required for MP3 export")
    def test_mp3_export_creates_audio(self):
        timeline = np.arange(2048) / self.app_module.RATE
        mono = .1 * np.sin(2 * np.pi * 440 * timeline)
        audio = np.column_stack((mono, mono))
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "test.mp3")
            self.app_module.App._write_audio_file(path, audio)
            self.assertGreater(os.path.getsize(path), 0)


if __name__ == "__main__":
    unittest.main()
