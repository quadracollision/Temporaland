"""Record a PulseAudio input into a reusable FigSynth2 sample."""

from dataclasses import dataclass
import json
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import time
import tkinter as tk
from typing import BinaryIO
import wave

RATE = 48000
CHANNELS = 2
FRAME_BYTES = CHANNELS * 2
MAX_BYTES = RATE * FRAME_BYTES * 120


def recording_sources():
    result = subprocess.run(["pactl", "--format=json", "list", "sources"],
                            check=True, text=True, capture_output=True, timeout=2)
    sources = []
    for item in json.loads(result.stdout):
        name = item["name"]
        monitor = item.get("monitor_of_sink")
        if name.endswith(".monitor") or monitor not in (None, "n/a", 4294967295, "4294967295"):
            continue
        sources.append((name, item.get("description") or name))
    return sorted(sources, key=lambda source: source[1].casefold())


def default_source(sources):
    try:
        result = subprocess.run(["pactl", "get-default-source"], check=True, text=True,
                                capture_output=True, timeout=1)
        preferred = result.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        preferred = ""
    return next((source for source in sources if source[0] == preferred),
                sources[0] if len(sources) == 1 else None)


@dataclass
class InputTake:
    process: subprocess.Popen
    raw_path: Path
    diagnostics: BinaryIO

    @classmethod
    def begin(cls, directory, source):
        directory = Path(directory)
        directory.mkdir(parents=True, exist_ok=True)
        diagnostics = tempfile.TemporaryFile()
        raw = None
        try:
            with tempfile.NamedTemporaryFile(prefix=".figsynth-input-", suffix=".pcm",
                                            dir=directory, delete=False) as output:
                raw = Path(output.name)
                process = subprocess.Popen(
                    ["parec", "--raw", "--format=s16le", f"--rate={RATE}",
                     f"--channels={CHANNELS}", "--latency-msec=25", f"--device={source}"],
                    stdin=subprocess.DEVNULL, stdout=output, stderr=diagnostics)
        except BaseException:
            diagnostics.close()
            if raw is not None:
                raw.unlink(missing_ok=True)
            raise
        return cls(process, raw, diagnostics)

    def save(self):
        count = min(self.raw_path.stat().st_size, MAX_BYTES)
        count -= count % FRAME_BYTES
        if not count:
            self.diagnostics.seek(0)
            detail = self.diagnostics.read(2000).decode(errors="replace").strip()
            raise ValueError(detail or "No audio was captured from the selected input.")
        stamp = time.strftime("%Y%m%d-%H%M%S")
        descriptor, filename = tempfile.mkstemp(prefix=f".FigSynth-{stamp}-", suffix=".wav.tmp",
                                                dir=self.raw_path.parent)
        pending = Path(filename)
        path = pending.with_name(pending.name[1:-4])
        try:
            with os.fdopen(descriptor, "wb") as target, wave.open(target, "wb") as wav:
                wav.setparams((CHANNELS, 2, RATE, count // FRAME_BYTES, "NONE", "not compressed"))
                with self.raw_path.open("rb") as source:
                    while count:
                        block = source.read(min(count, 262144))
                        if not block:
                            raise ValueError("Audio capture ended before the take could be saved.")
                        wav.writeframesraw(block)
                        count -= len(block)
            os.replace(pending, path)
        except BaseException:
            pending.unlink(missing_ok=True)
            raise
        return path

    def discard(self):
        self.raw_path.unlink(missing_ok=True)
        self.diagnostics.close()


class RecordingMixin:
    def init_recording(self):
        self.input_source = None
        self.input_take = None
        self.input_stop_deadline = None
        self.input_after = None
        self.input_menu = None
        self.root.protocol("WM_DELETE_WINDOW", self.close_figsynth)

    def list_recording_inputs(self):
        try:
            sources = recording_sources()
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            self.status.set(f"Could not list audio inputs. {error}")
            return []
        if not sources:
            self.status.set("Connect a recording device using Input in the Temporaman toolbar.")
        return sources

    def choose_recording_input(self, button):
        if self.input_take is None:
            self._show_recording_inputs(button, self.list_recording_inputs(), start=False)

    def _show_recording_inputs(self, button, sources, start):
        if not sources:
            return
        if self.input_menu is None:
            self.input_menu = tk.Menu(self.root, tearoff=False)
        menu = self.input_menu
        menu.delete(0, "end")
        for name, description in sources:
            label = f"✓ {description}" if self.input_source == name else description
            menu.add_command(label=label,
                             command=lambda n=name, d=description: self._select_recording_input(n, d, start))
        try:
            menu.tk_popup(button.winfo_rootx(), button.winfo_rooty() + button.winfo_height())
        finally:
            menu.grab_release()

    def _select_recording_input(self, name, description, start):
        self.input_source = name
        if start:
            self._start_recording(name, description)
        else:
            self.status.set(f"Recording input: {description}")

    def toggle_recording(self):
        if self.input_take is not None:
            self._request_recording_stop()
            return
        sources = self.list_recording_inputs()
        if not sources:
            return
        source = next((item for item in sources if item[0] == self.input_source), None) or default_source(sources)
        if source is None:
            self._show_recording_inputs(self.record_button, sources, start=True)
        else:
            self._select_recording_input(*source, start=True)

    def _start_recording(self, name, description):
        self.stop_audio()
        try:
            self.input_take = InputTake.begin(self.recording_directory, name)
        except OSError as error:
            self.status.set(f"Could not record from {description}. {error}")
            return
        self.record_button.configure(text="Stop Rec")
        self.status.set(f"Recording {description}. Press Stop Rec to load the take.")
        self.input_after = self.root.after(100, self._poll_recording)

    def _request_recording_stop(self):
        if self.input_stop_deadline is not None:
            return
        self.record_button.configure(text="Saving…", state="disabled")
        self.input_stop_deadline = time.monotonic() + 1.5
        if self.input_take.process.poll() is None:
            self.input_take.process.send_signal(signal.SIGINT)

    def _poll_recording(self):
        take = self.input_take
        self.input_after = None
        if take.process.poll() is None:
            if self.input_stop_deadline is not None:
                if time.monotonic() >= self.input_stop_deadline:
                    take.process.kill()
            elif take.raw_path.stat().st_size >= MAX_BYTES:
                self._request_recording_stop()
            self.input_after = self.root.after(100, self._poll_recording)
            return
        self.input_take = self.input_stop_deadline = None
        self.record_button.configure(text="Record In", state="normal")
        try:
            requested = take.save()
            self.load_sample_file(requested)
            self.status.set(f"Recorded and loaded {requested.name}.")
        except Exception as error:
            self.status.set(f"Recording could not be loaded. {error}")
        finally:
            take.discard()

    def close_figsynth(self):
        if self.input_after is not None:
            self.root.after_cancel(self.input_after)
        if self.input_take is not None:
            take = self.input_take
            if take.process.poll() is None:
                take.process.kill()
                take.process.wait()
            take.discard()
        self.stop_audio()
        self.root.destroy()
