"""A stopped output must unblock even when the sink no longer consumes audio."""
from pathlib import Path
import subprocess
import sys
import time
from unittest import TestCase, mock

_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
from tape_project import Tape, RATE
from tape_audio import Transport


class TransportStopTests(TestCase):
    def test_stop_unblocks_full_output_pipe(self):
        popen = subprocess.Popen
        processes = []
        def stalled_output(*_args, **_kwargs):
            process = popen([sys.executable, '-c', 'import time; time.sleep(60)'], stdin=subprocess.PIPE)
            processes.append(process)
            return process
        try:
            with mock.patch('tape_audio.subprocess.Popen', side_effect=stalled_output):
                transport = Transport(Tape(), 0, RATE*60, False)
                deadline = time.monotonic()+2
                while not processes and time.monotonic()<deadline:
                    time.sleep(.01)
                self.assertTrue(processes)
                time.sleep(.2)
                transport.request_stop()
                self.assertTrue(transport.done.wait(2))
                self.assertIsNone(transport.error)
                self.assertIsNotNone(processes[0].poll())
        finally:
            for process in processes:
                if process.poll() is None:
                    process.kill()
                process.wait()
