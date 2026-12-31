"""Disk-backed capture of the keyboard mixer, without recording desktop audio."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading

import soundfile as sf


class TakeRecorder:
    def __init__(self, rate=44100):
        self.rate = rate
        self.directory = tempfile.TemporaryDirectory(prefix="figsynth-takes-")
        self.lock = threading.RLock()
        self.writer = None
        self.pending_path = None
        self.path = None
        self.frames = 0
        self.completed_frames = 0
        self.error = None

    @property
    def recording(self):
        with self.lock:
            return self.writer is not None

    def start(self):
        with self.lock:
            if self.writer is not None:
                return
            descriptor, name = tempfile.mkstemp(suffix=".wav", dir=self.directory.name)
            os.close(descriptor)
            self.pending_path = Path(name)
            self.writer = sf.SoundFile(name, mode="w", samplerate=self.rate, channels=2,
                                       format="WAV", subtype="FLOAT")
            self.frames = 0
            self.error = None

    def write(self, audio):
        with self.lock:
            if self.writer is None:
                return
            try:
                self.writer.write(audio)
                self.frames += len(audio)
            except (OSError, RuntimeError) as error:
                self.error = f"Take recording stopped: {error}"
                self.stop()

    def stop(self):
        with self.lock:
            if self.writer is None:
                return self.path
            writer, self.writer = self.writer, None
            try:
                writer.close()
                if self.frames:
                    previous, self.path = self.path, self.pending_path
                    self.completed_frames = self.frames
                    if previous is not None:
                        previous.unlink(missing_ok=True)
                else:
                    self.pending_path.unlink(missing_ok=True)
            except (OSError, RuntimeError) as error:
                self.error = f"Could not finish the take: {error}"
            self.pending_path = None
            return self.path

    def close(self):
        self.stop()
        self.directory.cleanup()


def export_take(source, destination):
    """Copy the finished float WAV or encode MP3 without loading it into RAM."""
    destination = Path(destination)
    if destination.suffix.lower() == ".wav":
        shutil.copyfile(source, destination)
    elif destination.suffix.lower() == ".mp3":
        subprocess.run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                        "-i", str(source), "-codec:a", "libmp3lame", "-q:a", "2", str(destination)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    else:
        raise ValueError("Choose a .wav or .mp3 filename")


def send_take(source, target):
    if target == "tape":
        helper = os.environ.get("TEMPORATAPE_SEND", "/usr/local/bin/temporatape-send")
        command = [helper, str(source), "--name", "FigSynth live take", "--focus-if-open"]
    elif target in ("acid", "sampler"):
        helper = os.environ.get("TEMP_SUITE_SEND", "/usr/local/libexec/temporaman-send-sample")
        command = [helper, "--source", "figsynth", "--file", str(source), "--target", target,
                   "--name", "FigSynth live take", "--direct"]
    else:
        raise ValueError("Unknown take destination")
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr.strip() or "Could not send the take")
