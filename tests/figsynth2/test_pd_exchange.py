"""Cover the new Keiko catalog and Pd graph/payload round trips."""

from pathlib import Path
import shutil
import sys
import tempfile
import unittest
import zipfile

import numpy as np

REPO_ROOT = Path(__file__).resolve().parents[2]
ROOT = REPO_ROOT / "apps/figsynth2"
sys.path[:0] = [str(ROOT), str(REPO_ROOT / "libs/figlib/src")]

from figsynth.patches import read_patch
from figsynth.pd_export import export_pd
from figsynth.pd_worker import process_effect, source_audio
from pySynth.effects.keiko import KEIKO_EFFECTS
from pySynth.effects.pure_data import import_pd_effect
from pySynth.routing import EFFECT_DISPATCH


class PureDataExchangeTests(unittest.TestCase):
    def test_import_stores_a_portable_pd_bundle_and_checks_zip_members(self):
        with tempfile.TemporaryDirectory() as directory:
            patch = Path(directory) / "input.pd"
            patch.write_text("#N canvas 0 0 200 100 12;\n#X obj 12 12 adc~ 1 2;\n")
            bundle = import_pd_effect(patch)
            self.assertEqual(bundle["mode"], "keiko")
            unsafe = Path(directory) / "unsafe.zip"
            with zipfile.ZipFile(unsafe, "w") as files:
                files.write(patch, "main.pd")
                files.writestr("../escape.pd", patch.read_text())
            with self.assertRaisesRegex(ValueError, "Invalid Pure Data bundle member"):
                import_pd_effect(unsafe)

    @unittest.skipUnless(shutil.which("java") and shutil.which("javac"),
                         "Keiko DSP smoke test requires a Java toolchain")
    def test_remaining_effects_render_through_figlib(self):
        phase = np.arange(4608)
        dry = .12 * np.column_stack((np.sin(phase * .094), np.cos(phase * .061)))
        self.assertEqual(len(KEIKO_EFFECTS), 68)
        for name, effect in KEIKO_EFFECTS.items():
            with self.subTest(effect=name):
                self.assertIs(EFFECT_DISPATCH[name], effect)
                wet = effect(dry, sample_rate=48000)
                self.assertEqual(wet.shape, dry.shape)
                self.assertTrue(np.isfinite(wet).all())

    def test_export_includes_all_rack_models_as_editable_pd_objects(self):
        document = {"format": "FigSynth2 patch", "version": 1, "mode": "synth",
                    "synth": {"oscillators": [{"waveform": "fm_op", "fm_ratio": 2, "fm_depth": .2}]},
                    "shape": {}, "settings": {"duration": .1},
                    "effects": [{"type": key, "params": {}} for key in EFFECT_DISPATCH]}
        with tempfile.TemporaryDirectory() as directory:
            path = export_pd(document, Path(directory) / "export.pd")
            graph = path.read_text()
            self.assertIn("#X declare", graph)
            self.assertIn("figlib_source", graph)
            self.assertEqual(graph.count("figlib_fx "), len(EFFECT_DISPATCH))
            asset = next(Path(directory).glob("*-figlib-*/source.fig"))
            self.assertEqual(read_patch(asset), document)
            dry = source_audio(document, Path(directory), 60, 48000)
            tremolo = next(i for i, item in enumerate(document["effects"]) if item["type"] == "tremolo")
            reference = EFFECT_DISPATCH["tremolo"](dry, rate=7, sample_rate=48000)
            np.testing.assert_allclose(process_effect(dry, document, tremolo, "tremolo", {"rate": "7"}, 48000), reference)


if __name__ == "__main__":
    unittest.main()
