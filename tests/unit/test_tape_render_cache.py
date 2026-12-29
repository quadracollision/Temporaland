"""Run: python3 -m unittest discover -s tests/unit -p test_tape_render_cache.py"""
import sys
from pathlib import Path
from unittest import TestCase, mock

import numpy as np


_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
import tape_automation as automation
from tape_project import Tape, Clip, RATE
from tape_lane_edit import value_at, slice_points, move_points


class RenderCacheTests(TestCase):
    def setUp(self):
        self.tape = Tape()
        self.tape.audio['test'] = np.full((RATE, 2), .1, dtype='float32')
        self.tape.clips = [Clip('test', 'Test', 0, 0, 0, RATE)]
        self.tape.tracks[0].lanes = [automation.new_lane('filter', 'cutoff', True),
                                    automation.new_lane('distortion', 'drive', True)]

    def test_stage_reuse_and_view_changes(self):
        cache = automation.AutomationCache()
        with mock.patch.object(automation, 'apply_lane', wraps=automation.apply_lane) as apply:
            cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 2)
            previous = self.tape.wet_tracks[0]
            self.tape.tracks[0].lanes[0].collapsed = True
            cache.prepare(self.tape)
            self.assertIs(self.tape.wet_tracks[0], previous)
            self.assertEqual(apply.call_count, 2)
            self.tape.tracks[0].lanes[1].initial = .8
            cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 3)
            self.assertEqual(apply.call_args.args[2].effect, 'distortion')
            # Replacing source data invalidates all stages.
            self.tape.audio['test'] = self.tape.audio['test'] * .5
            cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 5)

    def test_disable_and_budget(self):
        cache = automation.AutomationCache(max_bytes=RATE * 8)
        cache.prepare(self.tape)
        self.assertLessEqual(cache.bytes, cache.max_bytes)
        for lane in self.tape.tracks[0].lanes:
            lane.enabled = False
        cache.prepare(self.tape)
        self.assertFalse(self.tape.wet_tracks)
        np.testing.assert_allclose(self.tape.mix(0, 1), .1)

    def test_moving_smooth_and_step_ranges(self):
        lane = self.tape.tracks[0].lanes[0]
        for smooth in (True, False):
            lane.smooth = smooth
            lane.points = [(0, 100), (960, 10000), (1920, 100)]
            source = [value_at(lane, tick) for tick in (240, 500, 960)]
            before, after = value_at(lane, 100), value_at(lane, 6000)
            move_points(lane, 240, 960, 2880)
            np.testing.assert_allclose([value_at(lane, tick) for tick in (2880, 3140, 3600)], source)
            self.assertEqual(value_at(lane, 100), before)
            self.assertEqual(value_at(lane, 6000), after)
            self.assertEqual(value_at(lane, 500), lane.initial)

    def test_legacy_project_and_collapsed_roundtrip(self):
        self.tape.tracks[0].lanes[0].collapsed = True
        restored = Tape()
        restored.audio = self.tape.audio.copy()
        restored.restore(self.tape.document())
        self.assertTrue(restored.tracks[0].lanes[0].collapsed)
        restored.restore({'version': 1, 'bpm': 120, 'tracks': [{'name': 'Old'}], 'clips': []})
        self.assertFalse(restored.tracks[0].lanes)
