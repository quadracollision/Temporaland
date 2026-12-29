"""Whole effect controls share one DSP stage and survive slice edits."""
from dataclasses import replace
from pathlib import Path
import sys
from unittest import TestCase, mock
import numpy as np

_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
from tape_project import Tape, Clip, RATE, TICKS
from tape_effect_catalog import new_effect, effect_signature, legacy_effect
from tape_effect_render import apply_effect
from tape_automation import AutomationCache, figlib, new_lane
from tape_lane_edit import value_at


class RackTests(TestCase):
    def setUp(self):
        self.tape=Tape()
        rng=np.random.default_rng(13)
        self.dry=rng.normal(0,.04,(4800,2)).astype('float32')
        self.tape.audio['test']=self.dry
        self.clip=Clip('test','Test',0,0,0,len(self.dry))
        self.neighbor=Clip('test','Neighbor',0,TICKS,0,len(self.dry))
        self.tape.clips=[self.clip,self.neighbor]

    def test_combined_controls_one_effect_call(self):
        slot=new_effect('filter');slot.values['filter_type']='highpass'
        for control in slot.controls:
            control.initial={'cutoff':1800.,'resonance':.8,'gain_db':2.}[control.parameter]
        dispatch=figlib()[0];original=dispatch['filter']
        with mock.patch.dict(dispatch,filter=mock.Mock(wraps=original)):
            actual=apply_effect(self.tape,self.dry,slot,0)
            self.assertEqual(dispatch['filter'].call_count,1)
            self.assertEqual(dispatch['filter'].call_args.kwargs['filter_type'],'highpass')
            expected=original(self.dry.copy(),cutoff=1800.,resonance=.8,gain_db=2.,filter_type='highpass',sample_rate=RATE)
            np.testing.assert_allclose(actual,expected,atol=1e-7)

    def test_enabled_parameter_and_effect_amount(self):
        slot=new_effect('distortion');slot.controls[0].initial=.9;slot.controls[0].enabled=False
        actual=apply_effect(self.tape,self.dry,slot,0)
        np.testing.assert_allclose(actual,figlib()[0]['distortion'](self.dry.copy(),dist_type='tanh'),atol=1e-7)
        slot.amount.initial=0
        self.assertIs(apply_effect(self.tape,self.dry,slot,0),self.dry)
        slot.amount.points=[(0,0.),(self.tape.tick(len(self.dry)),1.)]
        wet=figlib()[0]['distortion'](self.dry.copy(),dist_type='tanh')
        actual=apply_effect(self.tape,self.dry,slot,0)
        np.testing.assert_allclose(actual[0],self.dry[0])
        self.assertGreater(float(np.max(abs(actual[-100:]-self.dry[-100:]))),0)
        slot.enabled=False
        self.assertIs(apply_effect(self.tape,self.dry,slot,0),self.dry)

    def test_multi_parameter_curves_and_step_jump(self):
        slot=new_effect('filter')
        cutoff,resonance,_=slot.controls
        cutoff.points=[(0,300.),(200,6000.)]
        resonance.smooth=False;resonance.points=[(0,.1),(100,.9)]
        result=apply_effect(self.tape,self.dry,slot,0)
        self.assertEqual(result.shape,self.dry.shape);self.assertTrue(np.isfinite(result).all())
        self.assertGreater(float(np.max(abs(result-self.dry))),.01)

    def test_copy_trim_persistence_and_locality(self):
        slot=new_effect('distortion');slot.controls[0].points=[(0,.1),(TICKS,.9)]
        slot.amount.points=[(0,.2),(TICKS,1.)]
        self.clip.effects=[slot]
        piece=self.tape.fragment(self.clip,20,80)
        self.assertAlmostEqual(piece.effects[0].amount.initial,value_at(slot.amount,20))
        self.assertAlmostEqual(piece.effects[0].controls[0].initial,value_at(slot.controls[0],20))
        copied=replace(self.clip,tick=400)
        copied.effects[0].controls[0].points.append((300,.3))
        self.assertEqual(len(slot.controls[0].points),2)
        restored=Tape();restored.audio=self.tape.audio.copy();restored.restore(self.tape.document())
        self.assertEqual(effect_signature(restored.clips[0].effects[0]),effect_signature(slot))
        cache=AutomationCache();cache.prepare(self.tape)
        self.assertIn(id(self.clip),self.tape.wet_clips);self.assertNotIn(id(self.neighbor),self.tape.wet_clips)
        previous=self.tape.wet_clips[id(self.clip)];slot.collapsed=True;cache.prepare(self.tape)
        self.assertIs(self.tape.wet_clips[id(self.clip)],previous)

    def test_legacy_lane_conversion_and_validation(self):
        lane=new_lane('filter','cutoff',True);lane.initial=2500.;lane.points=[(0,500.),(100,1500.)]
        slot=legacy_effect(lane)
        self.assertEqual([c.parameter for c in slot.controls if c.enabled],['cutoff'])
        self.assertEqual(next(c for c in slot.controls if c.enabled).points,lane.points)
        self.clip.effects=[slot]
        document=self.tape.document();document['clips'][0]['effects'][0]['values']['bad']=float('nan')
        with self.assertRaises(ValueError):self.tape.restore(document)
