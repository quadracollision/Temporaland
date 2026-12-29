"""Slice FX isolation, cache reuse, edit persistence and project compatibility."""
from dataclasses import replace
import json
from pathlib import Path
import sys
from unittest import TestCase, mock

import numpy as np

_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
from tape_project import Tape, Clip, RATE, TICKS
import tape_automation as automation
from tape_lane_edit import value_at


class ClipFXTests(TestCase):
    def setUp(self):
        self.tape = Tape()
        self.tape.audio['test'] = np.full((RATE, 2), .1, dtype='float32')
        self.first = Clip('test', 'First', 0, 0, 0, RATE)
        self.second = Clip('test', 'Second', 0, 2*TICKS, 0, RATE)
        self.tape.clips = [self.first, self.second]
        lane = automation.new_lane('distortion', 'drive', True)
        lane.initial = .8
        self.first.lanes = [lane]
        self.cache = automation.AutomationCache()

    def test_only_the_chosen_clip_changes(self):
        self.cache.prepare(self.tape)
        actual = self.tape.mix(0, RATE*2)
        self.assertGreater(float(np.max(np.abs(actual[:RATE] - .1))), .01)
        np.testing.assert_allclose(actual[RATE:], .1)
        self.first.lanes[0].enabled = False
        self.cache.prepare(self.tape)
        np.testing.assert_allclose(self.tape.mix(0, RATE*2), .1)

    def test_local_clock_move_and_cache_reuse(self):
        lane = self.first.lanes[0]
        lane.points = [(0, 0.), (TICKS, .8)]
        with mock.patch.object(automation, 'apply_lane', wraps=automation.apply_lane) as apply:
            self.cache.prepare(self.tape)
            first = self.tape.wet_clips[id(self.first)]
            self.first.tick = 4*TICKS
            self.cache.prepare(self.tape)
            self.assertIs(self.tape.wet_clips[id(self.first)], first)
            self.assertEqual(apply.call_count, 1)
            np.testing.assert_allclose(self.tape.mix(self.tape.frame(self.first.tick), RATE), first)
            self.first.lanes[0].collapsed = True
            self.cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 1)
            self.first.lanes[0].initial = .2
            self.cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 2)

    def test_copy_split_and_trim_have_independent_local_curves(self):
        lane = self.first.lanes[0]
        lane.points = [(0, 0.), (TICKS, .8), (2*TICKS, .2)]
        copied = replace(self.first, tick=4*TICKS)
        copied.lanes[0].points.append((3000, .4))
        self.assertEqual(len(lane.points), 3)
        for smooth in (True, False):
            lane.smooth = smooth
            right = self.tape.fragment(self.first, TICKS, 2*TICKS)
            self.assertAlmostEqual(right.lanes[0].initial, value_at(lane, TICKS))
            for point in (0, 400, TICKS):
                self.assertAlmostEqual(value_at(right.lanes[0], point), value_at(lane, TICKS+point))
            right.lanes[0].initial = .1
            self.assertEqual(lane.initial, .8)

    def test_roundtrip_and_legacy_documents(self):
        self.first.lanes[0].points = [(TICKS, .4)]
        restored = Tape()
        restored.audio = self.tape.audio.copy()
        restored.restore(json.loads(json.dumps(self.tape.document())))
        self.assertEqual(restored.clips[0].lanes[0].points, [(TICKS, .4)])
        self.assertFalse(restored.clips[1].lanes)
        legacy = self.tape.document()
        for clip in legacy['clips']:
            clip.pop('lanes')
        restored.restore(legacy)
        self.assertFalse(any(clip.lanes for clip in restored.clips))
        bad = self.tape.document()
        bad['clips'][0]['lanes'][0]['points'] = [(-1, .5)]
        with self.assertRaises(ValueError):
            restored.restore(bad)

    def test_clip_then_track_fx_and_partial_stage_reuse(self):
        self.tape.tracks[0].lanes = [automation.new_lane('distortion', 'drive', False)]
        self.cache.prepare(self.tape)
        dry = self.tape.mix(0, RATE*2, clips=self.tape.clips)
        expected = automation.apply_lane(self.tape, dry, self.tape.tracks[0].lanes[0], 0)
        np.testing.assert_allclose(self.tape.wet_tracks[0], expected)
        with mock.patch.object(automation, 'apply_lane', wraps=automation.apply_lane) as apply:
            self.tape.tracks[0].lanes[0].initial = .9
            self.cache.prepare(self.tape)
            self.assertEqual(apply.call_count, 1)
        self.assertLessEqual(self.cache.bytes, self.cache.max_bytes)

    def test_fragment_baking_uses_clip_fx(self):
        self.tape.prepare_clip_fx([self.first])
        baked = self.tape.mix(0, RATE, clips=[self.first])
        self.assertGreater(float(np.max(np.abs(baked-.1))), .01)
        self.first.lanes.clear()
        self.tape.prepare_clip_fx([self.first])
        np.testing.assert_allclose(self.tape.mix(0, RATE, clips=[self.first]), .1)
