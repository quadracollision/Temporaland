"""Live takes preserve the mixed performance, without another synth render."""
from pathlib import Path
import tempfile
from unittest import TestCase, mock

import numpy as np
import soundfile as sf

from test_figsynth import load_entrypoint


class LiveTakeTests(TestCase):
    @classmethod
    def setUpClass(cls):
        cls.module = load_entrypoint()
        from figsynth import performance_take, performance
        cls.take = performance_take
        cls.performance = performance

    def player(self):
        player = self.performance.KeyboardPlayer('private-test-sink')
        self.addCleanup(player.recorder.close)
        return player

    def test_capture_contains_silence_timing_and_overlapping_voices(self):
        player = self.player()
        player.recorder.start()
        blocks = [player.mix_chunk(3)]
        player.mixer.trigger(np.full((8, 2), .2, dtype='float32'))
        blocks.append(player.mix_chunk(4))
        player.mixer.trigger(np.full((4, 2), .3, dtype='float32'))
        blocks.append(player.mix_chunk(5))
        path = player.recorder.stop()
        recorded, rate = sf.read(path, dtype='float32', always_2d=True)
        self.assertEqual(rate, 44100)
        self.assertEqual(len(recorded), 12)
        np.testing.assert_array_equal(recorded, np.concatenate(blocks))
        np.testing.assert_array_equal(recorded[:3], 0)
        np.testing.assert_allclose(recorded[7:11], .5)
        self.assertEqual(sf.info(path).subtype, 'FLOAT')
        before = path.read_bytes()
        player.mix_chunk(100)
        self.assertEqual(path.read_bytes(), before)
        # Replay streams the WAV in blocks; sf.read (whole-file loading) is unused.
        with mock.patch.object(player, 'start'), mock.patch.object(sf, 'read', side_effect=AssertionError('Read whole take')):
            player.play_take()
            replay = player.mix_chunk(20)
        np.testing.assert_array_equal(replay[:12], recorded)
        np.testing.assert_array_equal(replay[12:], 0)
        self.assertIsNone(player.take_reader)

    def test_empty_retry_keeps_last_take_and_stream_close_finishes_recording(self):
        player = self.player()
        player.recorder.start()
        player.mix_chunk(10)
        first = player.recorder.stop()
        player.recorder.start()
        self.assertEqual(player.recorder.stop(), first)
        self.assertTrue(first.exists())
        player.recorder.start()
        player.mix_chunk(20)
        player.close()
        self.assertFalse(player.recorder.recording)
        self.assertEqual(player.recorder.completed_frames, 20)
        self.assertEqual(len(sf.read(player.recorder.path)[0]), 20)
        self.assertFalse(first.exists())

    def test_recording_failure_keeps_audio_playing_and_reports_error(self):
        player = self.player()
        player.recorder.start()
        player.mixer.trigger(np.full((10, 2), .2, dtype='float32'))
        with mock.patch.object(player.recorder.writer, 'write', side_effect=OSError('disk full')):
            output = player.mix_chunk(5)
        np.testing.assert_allclose(output, .2)
        self.assertFalse(player.recorder.recording)
        self.assertIn('disk full', player.recorder.error)

    def test_wav_export_copies_finished_take_without_losing_float_samples(self):
        player = self.player()
        player.recorder.start()
        player.mixer.trigger(np.full((17, 2), .12345, dtype='float32'))
        player.mix_chunk(17)
        source = player.recorder.stop()
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)/'take.wav'
            self.take.export_take(source, path)
            self.assertEqual(source.read_bytes(), path.read_bytes())
            with self.assertRaises(ValueError):
                self.take.export_take(source, Path(folder)/'take.flac')
            with mock.patch.object(self.take.subprocess, 'run') as encode:
                self.take.export_take(source, Path(folder)/'take.mp3')
            self.assertEqual(encode.call_args.args[0][0], 'ffmpeg')
            self.assertIn(str(source), encode.call_args.args[0])

    def test_send_uses_the_finished_recording_for_each_destination(self):
        for target in ('tape', 'acid', 'sampler'):
            with self.subTest(target=target), mock.patch.object(self.take.subprocess, 'run') as send:
                send.return_value.returncode = 0
                self.take.send_take('/tmp/captured-take.wav', target)
                command = send.call_args.args[0]
                self.assertIn('/tmp/captured-take.wav', command)
                if target != 'tape':
                    self.assertIn('--direct', command)
                    self.assertEqual(command[command.index('--target')+1], target)
        with mock.patch.object(self.take.subprocess, 'run') as send:
            send.return_value.returncode = 1
            send.return_value.stderr = 'No empty channel'
            with self.assertRaisesRegex(RuntimeError, 'No empty channel'):
                self.take.send_take('/tmp/captured-take.wav', 'acid')

    def test_toolbar_exports_and_sends_the_take_when_keyboard_is_active(self):
        app = self.module.App.__new__(self.module.App)
        app.performance = mock.Mock()
        app.tabs = mock.Mock()
        app.tabs.select.return_value = str(app.performance)
        app.export()
        app.performance.export_take.assert_called_once()
        app.send_sample_to('sampler')
        app.send_to_tape()
        self.assertEqual(app.performance.send_take.call_args_list,
                         [mock.call('sampler'), mock.call('tape')])
