"""PulseAudio streaming for desktop playback and recording."""
import contextlib
import os
import threading
import subprocess
import time

import numpy as np
import soundfile as sf

from tape_project import RATE, TICKS

BLOCK = 480


class Transport:
    def __init__(self, tape, start, end, click, count_in=0, input_name=None, recording=None):
        self.tape = tape
        self.start = start
        self.end = end
        self.click = click
        self.count_in = count_in
        self.input_name = input_name
        self.recording = recording
        self.stop = threading.Event()
        self._process_lock = threading.Lock()
        self._output = self._input = None
        self.done = threading.Event()
        self.frame = start - count_in
        self.error = None
        self.captured_frames = 0
        threading.Thread(target=self._run, daemon=True).start()

    def request_stop(self):
        self.stop.set()
        # Wake a blocked pipe write/read as well as the pacing timer.
        with self._process_lock:
            for process in (self._output, self._input):
                if process is not None and process.poll() is None:
                    with contextlib.suppress(ProcessLookupError):
                        process.terminate()

    def _register_process(self, process, recording=False):
        with self._process_lock:
            if recording:
                self._input = process
            else:
                self._output = process
            if self.stop.is_set() and process.poll() is None:
                with contextlib.suppress(ProcessLookupError):
                    process.terminate()

    def _capture(self, process):
        try:
            with sf.SoundFile(self.recording, "w", RATE, 2, "PCM_16", format="WAV") as output:
                while True:
                    block = process.stdout.read(BLOCK * 8)
                    if not block:
                        break
                    samples = np.frombuffer(block[:len(block) // 8 * 8], dtype="<f4").reshape(-1, 2)
                    output.write(samples)
                    self.captured_frames += len(samples)
        except (OSError, RuntimeError) as error:
            self.error = error
            self.stop.set()

    def _run(self):
        capture = reader = output = None
        try:
            options = ["--raw", "--rate=48000", "--channels=2", "--format=float32le", "--latency-msec=25"]
            if self.recording:
                capture = subprocess.Popen(["parec", *options, "--device", self.input_name],
                                           stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
                self._register_process(capture, recording=True)
                reader = threading.Thread(target=self._capture, args=(capture,), daemon=True)
                reader.start()
            sink = os.environ.get("PULSE_SINK")
            output = subprocess.Popen(["pacat", *options, *(["--device", sink] if sink else [])],
                                      stdin=subprocess.PIPE, stderr=subprocess.DEVNULL)
            self._register_process(output)
            cursor = self.frame
            started = time.monotonic()
            while not self.stop.is_set() and (self.end is None or cursor < self.end):
                if capture and capture.poll() is not None:
                    raise OSError("The recording input disconnected")
                count = BLOCK if self.end is None else min(BLOCK, self.end - cursor)
                audio = np.zeros((count, 2), np.float32)
                skip = max(0, min(count, self.start - cursor))
                if skip < count:
                    audio[skip:] = self.tape.mix(cursor + skip, count - skip)
                self._metronome(audio, cursor)
                output.stdin.write(np.clip(audio, -1., 1.).astype("<f4", copy=False).tobytes())
                output.stdin.flush()
                cursor += count
                self.frame = cursor
                remaining = started + (cursor - self.start + self.count_in) / RATE - time.monotonic()
                if remaining > 0:
                    self.stop.wait(remaining)
        except (OSError, RuntimeError, ValueError) as error:
            if not self.stop.is_set():
                self.error = error
        finally:
            if capture:
                if capture.poll() is None:
                    capture.terminate()
                if reader:
                    reader.join()
                capture.stdout.close()
                capture.wait()
            try:
                if output:
                    if self.stop.is_set() and output.poll() is None:
                        output.terminate()
                    with contextlib.suppress(BrokenPipeError):
                        output.stdin.close()
                    if output.wait() and not self.stop.is_set() and self.error is None:
                        self.error = OSError("Could not play through the studio audio output")
            finally:
                self.done.set()

    def _metronome(self, audio, cursor):
        if not self.click and cursor >= self.start:
            return
        first = self.tape.tick(cursor - 1000) // TICKS
        last = self.tape.tick(cursor + len(audio)) // TICKS + 1
        for beat in range(first, last + 1):
            frame = self.tape.frame(beat * TICKS)
            if frame >= self.start and not self.click:
                continue
            a, b = max(frame, cursor), min(frame + 900, cursor + len(audio))
            if a < b:
                t = np.arange(a - frame, b - frame) / RATE
                freq = 1550 if beat % 4 == 0 else 1050
                audio[a - cursor:b - cursor] += (.22 * np.sin(2 * np.pi * freq * t) *
                                                  np.exp(-210 * t))[:, None]
