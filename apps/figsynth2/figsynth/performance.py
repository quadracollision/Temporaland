"""Pre-rendered keyboard sounds and a persistent, polyphonic PulseAudio player.

There is deliberately no synthesis callback in the player: a trigger only adds
an immutable buffer to the mixer. Rendering belongs to the assignment editor.
"""

from dataclasses import dataclass
import re
import string
import subprocess
import threading

import numpy as np
import soundfile as sf

from .music import note_name
from .performance_take import TakeRecorder

KEYS = string.ascii_lowercase + string.digits
MAX_BANK_BYTES = 64 * 1024 * 1024


def parse_notes(text, octave=4):
    """Accept C4 Eb4 G4, MIDI numbers, and bare names at the chosen octave."""
    notes = []
    for token in re.split(r"[\s,;]+", text.strip()):
        if not token:
            continue
        if token.isdigit():
            midi = int(token)
        else:
            match = re.fullmatch(r"([A-Ga-g])([#b♯♭]?)(-?\d+)?", token)
            if not match:
                raise ValueError(f"Unknown note {token!r}. Use names such as C4 Eb4 G4.")
            letter, accidental, register = match.groups()
            pitch = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}[letter.upper()]
            pitch += {"#": 1, "♯": 1, "b": -1, "♭": -1}.get(accidental, 0)
            midi = (int(register) + 1 if register is not None else octave + 1) * 12 + pitch
        if not 0 <= midi <= 127:
            raise ValueError("Notes must be within MIDI 0–127 (C-1–G9).")
        if midi not in notes:
            notes.append(midi)
    if not notes:
        raise ValueError("Enter at least one note, for example C4 Eb4 G4.")
    return tuple(notes)


@dataclass(frozen=True)
class Assignment:
    key: str
    notes: tuple
    source: str
    audio: np.ndarray

    @property
    def label(self):
        return " ".join(note_name(note) for note in self.notes)


class KeyboardBank:
    def __init__(self, max_bytes=MAX_BANK_BYTES):
        self.assignments = {}
        self.max_bytes = max_bytes

    @property
    def nbytes(self):
        return sum(item.audio.nbytes for item in self.assignments.values())

    def assign(self, key, notes, source, audio):
        key = key.lower()
        if len(key) != 1 or key not in KEYS:
            raise ValueError("Choose a letter or number key.")
        audio = np.array(audio, dtype=np.float32, copy=True, order="C")
        if audio.ndim == 1:
            audio = np.column_stack((audio, audio))
        if audio.ndim != 2 or audio.shape[1] != 2 or not len(audio):
            raise ValueError("The sound is empty. Set Length above 0 before rendering.")
        if not np.isfinite(audio).all():
            raise ValueError("The rendered sound contains invalid audio.")
        previous = self.assignments.get(key)
        size = self.nbytes - (previous.audio.nbytes if previous else 0) + audio.nbytes
        if size > self.max_bytes:
            raise ValueError("Keyboard sound memory is full (64 MB). Remove a sound or use a shorter Length.")
        audio.flags.writeable = False
        item = Assignment(key, tuple(notes), str(source), audio)
        self.assignments[key] = item
        return item


class VoiceMixer:
    """Mix one-shot voices without modifying their cached source buffers."""
    def __init__(self, max_voices=32):
        self.voices = []
        self.max_voices = max_voices
        self.lock = threading.Lock()

    def trigger(self, audio):
        with self.lock:
            self.voices = self.voices[-(self.max_voices - 1):] if self.max_voices > 1 else []
            self.voices.append((audio, 0))

    def stop(self):
        with self.lock:
            self.voices.clear()

    def read(self, frames):
        output = np.zeros((frames, 2), dtype=np.float32)
        with self.lock:
            remaining = []
            for audio, position in self.voices:
                end = min(len(audio), position + frames)
                output[:end - position] += audio[position:end]
                if end < len(audio):
                    remaining.append((audio, end))
            self.voices = remaining
        return np.clip(output, -1, 1)


class KeyboardPlayer:
    def __init__(self, sink, rate=44100, popen=subprocess.Popen):
        self.sink, self.rate, self.popen = sink, rate, popen
        self.mixer = VoiceMixer()
        self.process = None
        self.lock = threading.Lock()
        self.error = None
        self.recorder = TakeRecorder(rate)
        self.take_reader = None

    def start(self):
        with self.lock:
            if self.process is not None and self.process.poll() is None:
                return
            if self.process is not None:
                self.mixer.stop()
            self.error = None
            self.process = self.popen(
                ["pacat", "--playback", "--raw", "--format=s16le",
                 f"--rate={self.rate}", "--channels=2", f"--device={self.sink}",
                 "--latency-msec=25", "--process-time-msec=10"],
                stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL, bufsize=0, pipesize=4096)
            threading.Thread(target=self._write, args=(self.process,), daemon=True).start()

    def trigger(self, assignment):
        self.start()
        self.mixer.trigger(assignment.audio)

    def start_recording(self):
        self.start()
        with self.lock:
            self.stop_take()
            self.recorder.start()

    def play_take(self):
        if self.recorder.recording or self.recorder.path is None:
            return
        self.start()
        with self.lock:
            self.mixer.stop()
            self.stop_take()
            self.take_reader = sf.SoundFile(str(self.recorder.path))

    def stop_take(self):
        # Callers serialize file-reader access with the output thread.
        if self.take_reader is not None:
            self.take_reader.close()
            self.take_reader = None

    def stop(self):
        self.mixer.stop()
        with self.lock:
            self.stop_take()

    def mix_chunk(self, frames, expected_process=None):
        with self.lock:
            if expected_process is not None and expected_process is not self.process:
                return None
            audio = self.mixer.read(frames)
            if self.take_reader is not None:
                block = self.take_reader.read(frames, dtype='float32', always_2d=True)
                audio[:len(block)] += block
                if len(block) < frames:
                    self.stop_take()
            audio = np.clip(audio, -1, 1)
            self.recorder.write(audio)
            return audio

    def _write(self, process):
        try:
            while process.poll() is None:
                # PulseAudio's small output buffer paces this persistent stream,
                # including silence between presses. No per-key processes.
                audio = self.mix_chunk(256, process)
                if audio is None:
                    break
                pcm = (audio * 32767).astype("<i2").tobytes()
                remaining = memoryview(pcm)
                while remaining:
                    written = process.stdin.write(remaining)
                    if not written:
                        raise BrokenPipeError("Audio stream closed")
                    remaining = remaining[written:]
        except (OSError, ValueError) as error:
            if process is self.process:
                self.error = f"Keyboard audio stopped: {error}. Check the shared playback device."
        finally:
            if process is self.process:
                self.recorder.stop()
            try:
                process.stdin.close()
            except (OSError, ValueError):
                pass
            result = process.wait()
            if result and process is self.process:
                self.error = "Keyboard audio could not connect. Check the shared playback device."

    def close(self):
        with self.lock:
            process, self.process = self.process, None
            self.mixer.stop()
            self.stop_take()
            self.recorder.stop()
            if process is not None and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    process.kill()


class FrozenValue:
    """A Tk-free value read by the existing render methods in a worker."""
    def __init__(self, value):
        self.value = value

    def get(self):
        return self.value


def capture_sound(app):
    """Freeze all render inputs on the UI thread, including the active FX rack."""
    import copy
    snapshot = object.__new__(type(app))
    for name in ("mode", "duration", "loop", "lfo_target"):
        setattr(snapshot, name, FrozenValue(getattr(app, name).get()))
    snapshot.knobs = {name: FrozenValue(knob.get()) for name, knob in app.knobs.items()}
    snapshot.patch, snapshot.effects = copy.deepcopy((app.patch, app.effects))
    snapshot.sample = app.sample
    snapshot.sample_rate = app.sample_rate
    snapshot.start, snapshot.end = app.start, app.end
    return snapshot


def render_assignment(snapshot, notes):
    dry = snapshot.render(notes, preview=True, live=True)
    return snapshot._process_live_macros(dry)
