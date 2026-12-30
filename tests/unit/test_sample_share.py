from pathlib import Path
import sys
import tempfile
from unittest import TestCase, mock
import contextlib
import io
import wave

_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
import sample_share

class SampleShareTests(TestCase):
    def test_direct_rendered_file_send_needs_no_source_app_or_gtk(self):
        for destination in ('sampler', 'acid'):
            with self.subTest(destination=destination), \
                 mock.patch.object(sample_share.sys, 'argv', ['sender', '--file', '/tmp/Hydrogen.wav',
                     '--target', destination, '--name', 'Hydrogen song', '--direct']), \
                 mock.patch.object(sample_share, 'send_file', return_value='Sent') as send, \
                 mock.patch.dict(sample_share.sys.modules, {'gi': None}), \
                 contextlib.redirect_stdout(io.StringIO()) as output:
                self.assertEqual(sample_share.main(), 0)
                send.assert_called_once_with(Path('/tmp/Hydrogen.wav'), destination, 'Hydrogen song')
                self.assertIn('Sent', output.getvalue())

    def test_direct_failure_returns_error_to_the_exporting_app(self):
        with mock.patch.object(sample_share.sys, 'argv', ['sender', '--file', '/tmp/Hydrogen.wav',
                     '--target', 'sampler', '--direct']), \
             mock.patch.object(sample_share, 'send_file', side_effect=ValueError('No empty pads')), \
             contextlib.redirect_stderr(io.StringIO()) as error:
            self.assertEqual(sample_share.main(), 1)
            self.assertIn('No empty pads', error.getvalue())

    def test_direct_send_requires_file_and_destination(self):
        for args in (['--direct'], ['--file', '/tmp/Hydrogen.wav', '--direct'],
                     ['--source', 'acid', '--target', 'sampler', '--direct']):
            with self.subTest(args=args), mock.patch.object(sample_share.sys, 'argv', ['sender', *args]), \
                 contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as failure:
                sample_share.main()
            self.assertEqual(failure.exception.code, 2)

    def test_invalid_wave_is_rejected_before_launch(self):
        with tempfile.TemporaryDirectory() as root:
            file=Path(root)/'bad.wav';file.write_bytes(b'not audio')
            with mock.patch.object(sample_share,'ensure_app') as launch:
                with self.assertRaises(wave.Error):sample_share.send_file(file,'sampler')
                launch.assert_not_called()

    def test_transfer_retains_durable_source_without_touching_original(self):
        with tempfile.TemporaryDirectory() as root:
            source=Path(root)/'sample.wav'
            with wave.open(str(source),'wb') as audio:
                audio.setnchannels(2);audio.setsampwidth(2);audio.setframerate(48000);audio.writeframes(b'\x01\x00'*200)
            original=source.read_bytes()
            with mock.patch.dict(sample_share.os.environ,{'TEMPORAMAN_MOBILE_HOME':root}), mock.patch.object(sample_share,'deliver') as deliver:
                sample_share.send_file(source,'acid','Nice sample')
                target=deliver.call_args.args[0]
                self.assertTrue(target.is_relative_to(Path(root)/'imports/shared_samples'))
                self.assertEqual(target.read_bytes(),original)
                self.assertEqual(source.read_bytes(),original)
                self.assertEqual(deliver.call_args.args[1],'acid')

    def test_occupied_receiver_error_is_not_retried_as_overwrite(self):
        with tempfile.TemporaryDirectory() as root:
            source=Path(root)/'sample.wav'
            with wave.open(str(source),'wb') as audio:
                audio.setnchannels(2);audio.setsampwidth(2);audio.setframerate(48000);audio.writeframes(b'\x01\x00'*200)
            with mock.patch.object(sample_share,'ensure_app'), mock.patch.object(sample_share,'request',side_effect=[{'busy':False},ValueError('No empty pads')]) as request:
                with self.assertRaisesRegex(ValueError,'No empty pads'):sample_share.deliver(source,'sampler')
                self.assertEqual(request.call_count,2)
                self.assertEqual(request.call_args.args[1],'import_empty')

    def test_float_stereo_transfer_keeps_source_bits(self):
        import soundfile as sf
        import numpy as np
        with tempfile.TemporaryDirectory() as root:
            source=Path(root)/'float.wav'
            data=np.random.default_rng(2).normal(0,.1,(1000,2)).astype('float32')
            sf.write(source,data,48000,subtype='FLOAT')
            with mock.patch.dict(sample_share.os.environ,{'TEMPORAMAN_MOBILE_HOME':root}), mock.patch.object(sample_share,'deliver') as deliver:
                sample_share.send_file(source,'acid')
                path=deliver.call_args.args[0]
                self.assertEqual(path.read_bytes(),source.read_bytes())
                self.assertEqual(sf.info(path).subtype,'FLOAT')
