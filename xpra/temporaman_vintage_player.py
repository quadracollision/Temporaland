"""Play and seek YouTube audio through the shared studio sink."""

import json
import math
import os
import queue
import re
import signal
import struct
import subprocess
import tempfile
import threading
import time
import tkinter as tk
from dataclasses import dataclass, field
from datetime import datetime
from pathlib import Path
from tkinter import messagebox, ttk
from typing import BinaryIO
from urllib.parse import parse_qs, urlsplit


RECORD_RATE = 48000
RECORD_CHANNELS = 2
WAV_HEADER_SIZE = 44


@dataclass(frozen=True)
class Media:
    page: str
    url: str
    title: str
    duration: float
    headers: str
    expires_at: int = 0


@dataclass
class Playback:
    decoder: subprocess.Popen
    diagnostics: BinaryIO
    offset: float
    extractor: subprocess.Popen | None = None
    progress: queue.SimpleQueue = field(default_factory=queue.SimpleQueue)


@dataclass
class Recording:
    process: subprocess.Popen
    path: Path
    title: str
    diagnostics: BinaryIO

    @classmethod
    def start(cls, decoder_pid, directory, title):
        inputs = json.loads(subprocess.check_output(
            ["pactl", "--format=json", "list", "sink-inputs"], text=True,
            stderr=subprocess.PIPE, timeout=.5))
        stream = next((item["index"] for item in inputs
                       if item.get("properties", {}).get("application.process.id") == str(decoder_pid)), None)
        if stream is None:
            return None
        directory.mkdir(parents=True, exist_ok=True)
        fd, name = tempfile.mkstemp(prefix=".vintage-recording-", dir=directory)
        path = Path(name)
        diagnostics = tempfile.TemporaryFile()
        try:
            with os.fdopen(fd, "wb") as output:
                output.write(bytes(WAV_HEADER_SIZE))
                output.flush()
                process = subprocess.Popen([
                    "parec", "--raw", "--format=s16le", f"--rate={RECORD_RATE}",
                    f"--channels={RECORD_CHANNELS}", "--latency-msec=25",
                    f"--device={os.environ.get('PULSE_SINK', 'studio')}.monitor", f"--monitor-stream={stream}",
                ], stdin=subprocess.DEVNULL, stdout=output, stderr=diagnostics)
        except OSError:
            diagnostics.close()
            path.unlink(missing_ok=True)
            raise
        return cls(process, path, title, diagnostics)

    def finish(self):
        try:
            if self.process.poll() is None:
                self.process.send_signal(signal.SIGINT)
            try:
                self.process.wait(timeout=1)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
            frame_size = RECORD_CHANNELS * 2
            data_size = (self.path.stat().st_size - WAV_HEADER_SIZE) // frame_size * frame_size
            if data_size <= 0:
                self.diagnostics.seek(0)
                return None, self.diagnostics.read(4000).decode(errors="replace")
            with self.path.open("r+b") as output:
                output.truncate(WAV_HEADER_SIZE + data_size)
                output.write(struct.pack(
                    "<4sI4s4sIHHIIHH4sI", b"RIFF", data_size + 36, b"WAVE", b"fmt ", 16,
                    1, RECORD_CHANNELS, RECORD_RATE, RECORD_RATE * frame_size, frame_size, 16, b"data", data_size))
            title = re.sub(r'[^\w .-]+', "_", self.title).strip(" ._")[:60] or "Vintage Obscura"
            stem = f"{datetime.now():%Y%m%d-%H%M%S} {title}"
            take = 1
            while True:
                suffix = f" ({take})" if take > 1 else ""
                final_path = self.path.with_name(f"{stem}{suffix}.wav")
                try:
                    os.link(self.path, final_path)
                except FileExistsError:
                    take += 1
                else:
                    return final_path, ""
        finally:
            self.diagnostics.close()
            self.path.unlink(missing_ok=True)


def clock_label(seconds):
    minutes, seconds = divmod(max(0, int(seconds)), 60)
    hours, minutes = divmod(minutes, 60)
    return f"{hours}:{minutes:02d}:{seconds:02d}" if hours else f"{minutes}:{seconds:02d}"


def playback_error(detail):
    text = detail.casefold()
    if unavailable_video(detail):
        return "This video is unavailable on YouTube. Try another track."
    if "sign in" in text or "cookies" in text:
        return "YouTube needs you to sign in. Use YouTube sign in, then try again."
    if "timed out" in text or "timeout" in text:
        return "YouTube took too long to respond. Try Play track again."
    return "Could not play this track. See the downloader log for details."


def unavailable_video(detail):
    return any(reason in detail.casefold() for reason in
               ("private video", "has been removed", "video unavailable"))


class VintagePlayer(ttk.Frame):
    def __init__(self, parent, downloader, ytdlp, cookies, play_requested, track_ended):
        super().__init__(parent)
        self.downloader = downloader
        self.ytdlp = ytdlp
        self.cookies = cookies
        self.track_ended = track_ended
        self.media_events = queue.SimpleQueue()
        self.resolver = None
        self.media = None
        self.job = None
        self.record_armed = False
        self.recording = None
        self.next_record_check = 0.0
        self.dragging = False
        self.preview_status = tk.StringVar(value="Track audio plays through Listen.")
        self.record_status = tk.StringVar()
        self.position = tk.DoubleVar(value=0)
        self.time_text = tk.StringVar(value="0:00 / –:––")

        self.controls = ttk.Frame(self)
        self.controls.pack(fill="x", pady=(8, 4))
        ttk.Button(self.controls, text="Play track", command=play_requested).pack(side="left")
        self.stop_button = ttk.Button(self.controls, text="Stop", command=self.stop_preview, state="disabled")
        self.stop_button.pack(side="left", padx=6)
        recording_controls = ttk.Frame(self)
        recording_controls.pack(fill="x", pady=(0, 3))
        self.record_button = ttk.Button(recording_controls, text="Record WAV", command=self.toggle_record)
        self.record_button.pack(side="left")
        ttk.Label(recording_controls, textvariable=self.record_status, wraplength=335).pack(side="left", padx=6)
        timeline = ttk.Frame(self)
        timeline.pack(fill="x", pady=(2, 6))
        self.scrubber = ttk.Scale(timeline, from_=0, to=1, variable=self.position, command=self.position_changed)
        self.scrubber.state(["disabled"])
        self.scrubber.pack(side="left", fill="x", expand=True)
        ttk.Label(timeline, textvariable=self.time_text, width=17, anchor="e").pack(side="right", padx=(4, 0))
        self.scrubber.bind("<ButtonPress-1>", self.drag_start)
        self.scrubber.bind("<ButtonRelease-1>", self.drag_end)
        self.scrubber.bind("<KeyRelease-Left>", self.drag_end)
        self.scrubber.bind("<KeyRelease-Right>", self.drag_end)
        ttk.Label(self, textvariable=self.preview_status, wraplength=430).pack(anchor="w", pady=(3, 0))

    @staticmethod
    def terminate(process):
        if process is not None and process.poll() is None:
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass

    def extraction_command(self):
        return [
            str(self.ytdlp), "--no-playlist", "--no-live-from-start", "--socket-timeout", "10",
            "--retries", "1", "--quiet", "--js-runtimes", "deno", "--match-filter",
            "!is_live & duration <= 7200", "-f", "bestaudio/best", *self.cookies(),
        ]

    def preview(self):
        url = self.downloader.valid_url()
        if not url:
            return
        self.resolve_media(url, 0)

    def resolve_media(self, url, offset):
        self.stop_preview(keep_armed=self.recording is None and self.record_armed)
        self.media = None
        self.scrubber.state(["disabled"])
        self.position.set(0)
        self.position_changed()
        try:
            resolver = subprocess.Popen([*self.extraction_command(), "--dump-single-json", "--", url],
                                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, start_new_session=True)
        except OSError as error:
            messagebox.showerror("Playback unavailable", str(error), parent=self)
            self.finish_recording()
            return
        self.resolver = resolver
        self.preview_status.set("Loading track…")
        self.stop_button.state(["!disabled"])

        def resolve():
            try:
                output, errors = resolver.communicate(timeout=35)
                if resolver.returncode:
                    raise ValueError(errors.decode(errors="replace").strip())
                row = json.loads(output)
                duration = float(row["duration"])
                if not math.isfinite(duration) or not 0 < duration <= 7200:
                    raise ValueError("Track duration is unavailable.")
                stream_url = row.get("url") or ""
                if urlsplit(stream_url).scheme not in ("http", "https"):
                    stream_url = ""
                expiry = parse_qs(urlsplit(stream_url).query).get("expire", [""])[0]
                expires_at = int(expiry) if expiry.isascii() and expiry.isdecimal() else 0
                headers = "".join(f"{key}: {value}\r\n" for key, value in row.get("http_headers", {}).items()
                                  if isinstance(value, str) and "\r" not in value and "\n" not in value
                                  and re.fullmatch(r"[A-Za-z0-9-]+", key))
                media = Media(url, stream_url, row.get("title") or "YouTube track", duration, headers, expires_at)
                self.media_events.put((resolver, media, offset, ""))
            except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as error:
                self.terminate(resolver)
                resolver.wait()
                detail = "Track lookup timed out." if isinstance(error, subprocess.TimeoutExpired) else str(error)
                self.media_events.put((resolver, None, offset, detail))

        threading.Thread(target=resolve, daemon=True).start()

    def start_playback(self, offset, *, fallback=False):
        if self.media is None:
            return
        if not fallback and self.media.expires_at and self.media.expires_at <= time.time() + 30:
            self.resolve_media(self.media.page, offset)
            return
        self.stop_player()
        self.position.set(offset)
        self.position_changed()
        if self.media.duration - offset < .05:
            self.preview_status.set("End of track.")
            self.stop_button.state(["disabled"])
            return
        diagnostics = tempfile.TemporaryFile()
        extractor = None
        stream = None
        try:
            timing = ["-ss", f"{offset:.3f}"] if offset else []
            if fallback or not self.media.url:
                extractor = subprocess.Popen([
                    *self.extraction_command(), "-o", "-", "--", self.media.page,
                ], stdout=subprocess.PIPE, stderr=diagnostics, start_new_session=True)
                stream = extractor.stdout
                input_args = ["-i", "pipe:0", *timing]
            else:
                input_args = ["-rw_timeout", "12000000", *timing]
                if self.media.headers:
                    input_args.extend(("-headers", self.media.headers))
                input_args.extend(("-i", self.media.url))
            decoder = subprocess.Popen([
                "ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-nostats",
                "-stats_period", "0.25", "-progress", "pipe:1", *input_args,
                "-vn", "-ac", "2", "-ar", "48000", "-f", "pulse",
                "-device", os.environ.get("PULSE_SINK", "studio"),
                "-stream_name", "Vintage Obscura track", "Temporaman",
            ], stdin=stream or subprocess.DEVNULL, stdout=subprocess.PIPE, text=True,
                stderr=diagnostics, start_new_session=True)
        except OSError as error:
            self.terminate(extractor)
            diagnostics.close()
            self.preview_status.set(f"Playback unavailable. {error}")
            self.stop_button.state(["disabled"])
            self.finish_recording()
            return
        finally:
            if stream is not None:
                stream.close()
        job = Playback(decoder, diagnostics, offset, extractor)
        self.job = job
        self.preview_status.set("Loading track…" if not offset else f"Seeking to {clock_label(offset)}…")
        self.stop_button.state(["!disabled"])

        def read_progress():
            with decoder.stdout as lines:
                for line in lines:
                    key, _, value = line.strip().partition("=")
                    if key == "out_time_us" and value.lstrip("-").isdigit():
                        job.progress.put(offset + max(0, int(value)) / 1_000_000)

        threading.Thread(target=read_progress, daemon=True).start()

    def position_changed(self, *_):
        duration = clock_label(self.media.duration) if self.media else "–:––"
        self.time_text.set(f"{clock_label(self.position.get())} / {duration}")

    def drag_start(self, event):
        if self.media is None:
            return
        self.dragging = True
        if "slider" not in self.scrubber.identify(event.x, event.y):
            left, _ = self.scrubber.coords(0)
            right, _ = self.scrubber.coords(self.media.duration)
            if right > left:
                fraction = max(0, min(1, (event.x - left) / (right - left)))
                self.scrubber.set(fraction * self.media.duration)
            return "break"

    def drag_end(self, _event):
        self.dragging = False
        if self.media is not None:
            self.start_playback(self.position.get())

    def stop_player(self):
        if self.job is not None:
            if self.recording is not None:
                self.finish_recording()
            self.terminate(self.job.extractor)
            self.terminate(self.job.decoder)
            self.job.diagnostics.close()
            self.job = None

    def stop_preview(self, *, keep_armed=False):
        self.terminate(self.resolver)
        self.resolver = None
        self.stop_player()
        if not keep_armed:
            self.finish_recording()
        self.preview_status.set("Playback stopped.")
        self.stop_button.state(["disabled"])

    def toggle_record(self):
        if self.record_armed:
            self.finish_recording()
        else:
            self.record_armed = True
            self.next_record_check = 0.0
            self.record_button.configure(text="Stop recording")
            self.record_status.set("Waiting for playback…")

    def poll_recording(self, job):
        if self.recording is not None:
            if self.recording.process.poll() is not None:
                self.finish_recording()
            return
        now = time.monotonic()
        if not self.record_armed or now < self.next_record_check:
            return
        self.next_record_check = now + .25
        try:
            self.recording = Recording.start(job.decoder.pid, self.downloader.download_folder, self.media.title)
        except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
            self.finish_recording("Could not start recording.")
            self.downloader.write_log(f"Recording error: {error}\n")
        except subprocess.TimeoutExpired:
            return
        if self.recording is not None:
            self.record_status.set("Recording this track…")

    def finish_recording(self, empty_status="No audio recorded."):
        if not self.record_armed and self.recording is None:
            return
        self.record_armed = False
        self.record_button.configure(text="Record WAV")
        recording, self.recording = self.recording, None
        try:
            saved, detail = recording.finish() if recording is not None else (None, "")
        except OSError as error:
            saved, detail = None, str(error)
            empty_status = "Could not save recording."
        if detail:
            self.downloader.write_log(f"Recording: {detail}\n")
        self.record_status.set(f"Saved {saved.name}" if saved else empty_status)

    def poll(self):
        try:
            resolver, media, offset, detail = self.media_events.get_nowait()
        except queue.Empty:
            pass
        else:
            if self.resolver is resolver:
                self.resolver = None
                if media is None:
                    self.preview_status.set(playback_error(detail))
                    self.stop_button.state(["disabled"])
                    self.finish_recording()
                    if detail:
                        self.downloader.write_log(detail + "\n")
                    if unavailable_video(detail) and not offset:
                        # The resolver owns this particular URL even if the selection changed.
                        self.track_ended(resolver.args[-1])
                else:
                    self.media = media
                    self.scrubber.configure(to=media.duration)
                    self.scrubber.state(["!disabled"])
                    self.start_playback(offset)

        job = self.job
        if job is None:
            return
        latest = None
        try:
            while True:
                latest = job.progress.get_nowait()
        except queue.Empty:
            pass
        if latest is not None and not self.dragging:
            self.position.set(min(self.media.duration, max(self.position.get(), latest)))
            self.position_changed()
            self.preview_status.set(f"Playing {self.media.title} through Listen.")
        code = job.decoder.poll()
        if code is None:
            self.poll_recording(job)
            return
        if code != 0 and job.extractor is None:
            self.start_playback(self.position.get(), fallback=True)
            return
        self.terminate(job.extractor)
        self.finish_recording()
        self.job = None
        self.stop_button.state(["disabled"])
        detail = ""
        if code == 0:
            self.position.set(self.media.duration)
            self.position_changed()
            self.preview_status.set("End of track.")
        else:
            job.diagnostics.seek(0)
            detail = job.diagnostics.read(12000).decode(errors="replace")
            self.preview_status.set(playback_error(detail))
            if detail:
                self.downloader.write_log(detail)
        job.diagnostics.close()
        if not self.dragging and (code == 0 or (not job.offset and unavailable_video(detail))):
            self.track_ended(self.media.page)
