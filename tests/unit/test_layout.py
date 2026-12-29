"""Source boundaries and installed-path compatibility for the workspace layout."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest import TestCase

ROOT=Path(__file__).resolve().parents[2]


class LayoutTests(TestCase):
    def test_app_and_library_ownership(self):
        for app in ('tempsamp','temporacid','temptape','figsynth2','fm338','speech','downloader','vintage-obscura'):
            self.assertTrue((ROOT/'apps'/app).is_dir(),app)
        for old in ('xpra','jojobeans','fm338-desktop'):
            self.assertFalse((ROOT/old).exists(),old)
        self.assertTrue((ROOT/'libs/figlib/src/pySynth/routing.py').is_file())
        self.assertFalse((ROOT/'libs/figlib').is_symlink())
        self.assertNotIn('#include "acid.h"',(ROOT/'libs/native-common/files.c').read_text())
        self.assertTrue((ROOT/'apps/temporacid/project.c').is_file())
        self.assertNotIn('from figsynth.parameters',(ROOT/'libs/native-common/figlib_bridge.pyx').read_text())

    def test_staged_python_apps_find_the_installed_engine(self):
        spec=importlib.util.spec_from_file_location('stage_assets',ROOT/'deploy/stage-assets.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory() as folder:
            stage=Path(folder)
            self.assertGreater(module.materialize(stage),100)
            shared=stage/'usr/local/share/temporaman'
            alias=shared/'figlib-sampler/figlib-sampler.py'
            self.assertTrue(alias.is_symlink())
            script='''import importlib.util,sys
from pathlib import Path
root=Path(sys.argv[1])
from temporaman_paths import configure
assert configure(root/'figlib-sampler/main.py') is None
from figlib_runtime import figlib_source
assert Path(figlib_source(root/'figlib-sampler')).is_relative_to(root)
spec=importlib.util.spec_from_file_location('installed_figsynth',root/'figlib-sampler/figlib-sampler.py')
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
assert Path(module.FIGLIB_SOURCE).is_relative_to(root)
assert hasattr(module,'App')
sys.path.insert(0,str(root/'temporatape'))
from tape_effect_catalog import new_effect
assert new_effect('filter').controls
import sample_share
'''
            env={**os.environ,'PYTHONPATH':str(shared)}
            for key in ('TEMPORAMAN_FIGLIB_SRC','JOJOBEANS_FIGLIB_SRC','TEMPORAMAN_FIGLIB_ROOT'):
                env.pop(key,None)
            result=subprocess.run([sys.executable,'-c',script,str(shared)],env=env,capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
