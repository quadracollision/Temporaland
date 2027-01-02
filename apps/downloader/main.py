#!/usr/bin/env python3

# Shared source helpers are also installed under /usr/local/share/temporaman.
from pathlib import Path as _BootstrapPath
import sys as _bootstrap_sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in _BootstrapPath(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                _BootstrapPath("/usr/local/share/temporaman"))
_bootstrap_sys.path.insert(0, str(_runtime))
from temporaman_paths import configure as _configure_paths
_configure_paths(__file__, apps=('vintage-obscura',))

import ctypes
import fcntl
import json
import os
import queue
import re
import signal
import subprocess
import sys
import tempfile
import threading
import tkinter as tk
from decimal import Decimal
from pathlib import Path
from tkinter import messagebox, ttk
from urllib.parse import urlparse

APP_TITLE = "Temporaman Shrine Downloader"
IMPORTS = Path(os.environ.get("TEMPORAMAN_IMPORTS", "/srv/audacity-studio/imports"))
YTDLP = Path(os.environ.get("TEMPORAMAN_YTDLP", "/usr/local/bin/yt-dlp"))
TAPE_SEND = Path(os.environ.get("TEMPORATAPE_SEND", "/usr/local/bin/temporatape-send"))
CHROME = Path(os.environ.get("TEMPORAMAN_CHROME", "/usr/bin/google-chrome-stable"))
CHROME_PROFILE = Path(os.environ.get("TEMPORAMAN_CHROME_PROFILE", "/srv/audacity-studio/.config/temporaman-chrome"))
ALLOWED_HOSTS = {
    "youtube.com",
    "www.youtube.com",
    "m.youtube.com",
    "music.youtube.com",
    "youtu.be",
    "youtube-nocookie.com",
    "www.youtube-nocookie.com",
}
TIMESTAMP_PATTERN = re.compile(r"[0-9]+(?::[0-5]?[0-9]){0,2}(?:\.[0-9]{1,3})?")


def parse_timestamp(value: str) -> Decimal:
    if len(value) > 18 or not TIMESTAMP_PATTERN.fullmatch(value):
        raise ValueError("Use seconds, M:SS, or H:MM:SS, such as 15.5 or 1:24.")
    seconds = Decimal(0)
    for component in value.split(":"):
        seconds = seconds * 60 + Decimal(component)
    return seconds


def download_range(start: str, end: str) -> tuple[str, str] | None:
    start, end = start.strip(), end.strip()
    if not start and not end:
        return None
    start_time = parse_timestamp(start) if start else Decimal(0)
    end_time = parse_timestamp(end) if end else None
    if end_time is not None and end_time <= start_time:
        raise ValueError("End must be later than Start.")
    return format(start_time.normalize(), "f"), (
        format(end_time.normalize(), "f") if end_time is not None else "inf"
    )


def youtube_url(value: str) -> str | None:
    value = value.strip()
    try:
        parsed = urlparse(value)
        if parsed.scheme in {"http", "https"} and (parsed.hostname or "").lower() in ALLOWED_HOSTS:
            if parsed.username is None and parsed.password is None:
                return value
    except ValueError:
        pass
    return None


def youtube_cookies() -> list[str]:
    if any(CHROME_PROFILE.glob("**/Cookies")):
        return ["--cookies-from-browser", f"chrome+basictext:{CHROME_PROFILE / 'Default'}"]
    return []


def tape_open() -> bool:
    if not TAPE_SEND.is_file():
        return False
    home = Path(os.environ.get("TEMPORATAPE_HOME", Path.home() / ".local/share/temporatape"))
    try:
        with (home / "editor.lock").open("rb") as handle:
            fcntl.flock(handle, fcntl.LOCK_SH | fcntl.LOCK_NB)
    except BlockingIOError:
        return True
    except OSError:
        pass
    return False


def set_process_name(name: bytes) -> None:
    try:
        ctypes.CDLL(None).prctl(15, name, 0, 0, 0)
    except Exception:
        pass


class Downloader:
    def __init__(self, vintage: bool = False) -> None:
        set_process_name(b"temporaman-vnt" if vintage else b"temporaman-dl")
        self.browser = None
        self.download_folder = Path.home() / "vintage_obscura" if vintage else IMPORTS
        self.process: subprocess.Popen[str] | None = None
        self.running = False
        self.sending_to_tape = False
        self.youtube_signin_required = False
        self.events: queue.Queue[tuple[str, str | int]] = queue.Queue()

        self.root = tk.Tk(className="TemporamanVintage" if vintage else "TemporamanDownloader")
        self.root.title("Vintage Obscura" if vintage else APP_TITLE)
        self.root.geometry("1120x560" if vintage else "700x440")
        self.root.minsize(840 if vintage else 580, 420 if vintage else 360)
        self.root.protocol("WM_DELETE_WINDOW", self.close)

        if vintage:
            from temporaman_vintage import VintageBrowser

            panes = ttk.Panedwindow(self.root, orient="horizontal")
            panes.pack(fill="both", expand=True)
            self.browser = VintageBrowser(panes, self, YTDLP, youtube_cookies, youtube_url)
            panes.add(self.browser, weight=3)
            frame = ttk.Frame(panes, padding=14)
            panes.add(frame, weight=2)
        else:
            frame = ttk.Frame(self.root, padding=14)
            frame.pack(fill="both", expand=True)

        ttk.Label(frame, text="YouTube URL").grid(row=0, column=0, sticky="w")
        self.url = ttk.Entry(frame)
        self.url.grid(row=1, column=0, columnspan=4, sticky="ew", pady=(3, 12))

        ttk.Label(frame, text="Audio format").grid(row=2, column=0, sticky="w")
        self.format = ttk.Combobox(frame, values=("MP3", "WAV", "FLAC"), state="readonly", width=12)
        self.format.set("MP3")
        self.format.grid(row=3, column=0, sticky="w", pady=(3, 12))

        self.download = ttk.Button(frame, text="Download audio", command=self.start)
        self.download.grid(row=3, column=1, sticky="w", padx=(10, 0), pady=(3, 12))
        self.cancel = ttk.Button(frame, text="Cancel", command=self.stop, state="disabled")
        self.cancel.grid(row=3, column=2, sticky="w", padx=(8, 0), pady=(3, 12))
        self.sign_in = ttk.Button(frame, text="YouTube sign in", command=self.open_sign_in)
        self.sign_in.grid(row=3, column=3, sticky="w", padx=(8, 0), pady=(3, 12))
        self.tape_button = ttk.Button(frame, text="Send to Tape", command=lambda: self.start(to_tape=True))
        self.tape_button.grid(row=7, column=0, columnspan=4, sticky="w")

        timeframe = ttk.Frame(frame)
        timeframe.grid(row=4, column=0, columnspan=4, sticky="w", pady=(0, 12))
        ttk.Label(timeframe, text="Start").grid(row=0, column=0, sticky="w")
        self.start_time = ttk.Entry(timeframe, width=10)
        self.start_time.grid(row=0, column=1, padx=(5, 14))
        ttk.Label(timeframe, text="End").grid(row=0, column=2, sticky="w")
        self.end_time = ttk.Entry(timeframe, width=10)
        self.end_time.grid(row=0, column=3, padx=(5, 0))
        ttk.Label(timeframe, text="Seconds or M:SS. Leave both blank for the full track.").grid(
            row=1, column=0, columnspan=4, sticky="w", pady=(4, 0))

        self.status = tk.StringVar(value="Ready")
        ttk.Label(frame, textvariable=self.status).grid(row=5, column=0, columnspan=4, sticky="w")

        self.log = tk.Text(frame, height=12, wrap="word", state="disabled", background="#f4f4f4")
        self.log.grid(row=6, column=0, columnspan=4, sticky="nsew", pady=(6, 10))

        frame.columnconfigure(0, weight=1)
        frame.rowconfigure(6, weight=1)
        self.url.focus_set()
        self.events_job = self.root.after(100, self.drain_events)
        self.refresh_tape_button()
        if self.browser is not None:
            self.browser.open_feed()

    def valid_url(self) -> str | None:
        value = youtube_url(self.url.get())
        if value is None:
            messagebox.showerror(APP_TITLE, "Paste a valid YouTube or youtu.be URL.")
            return None
        return value

    def command(self, url: str, timeframe: tuple[str, str] | None = None, tape_dir: Path | None = None) -> list[str]:
        audio_format = "wav" if tape_dir else self.format.get().lower()
        filename = "%(title).180B [%(id)s]"
        section_options = []
        if timeframe is not None:
            start, end = timeframe
            section_options = ["--download-sections", f"*{start}-{end}"]
            filename += f" [{start}s-{end + 's' if end != 'inf' else 'end'}]"
        command = [
            str(YTDLP),
            "--no-playlist",
            "--no-live-from-start",
            "--max-filesize", "200M",
            "--match-filter", "!is_live & duration <= 7200",
            "--newline",
            "--no-colors",
            "--js-runtimes", "deno",
            "--extract-audio",
            "--audio-format", audio_format,
            "--audio-quality", "0",
            "--embed-metadata",
            "--output", str(tape_dir / "audio.%(ext)s" if tape_dir else self.download_folder / f"{filename}.%(ext)s"),
            *section_options,
        ]
        if tape_dir:
            command.extend(("--print", "after_move:TAPE_TITLE=%(title)j", "--no-simulate",
                            "--postprocessor-args", "ExtractAudio+ffmpeg_o:-ac 2 -c:a pcm_s16le"))
        command.extend(youtube_cookies())
        command.extend(("--", url))
        return command

    def open_sign_in(self) -> None:
        if not CHROME.is_file():
            messagebox.showerror(APP_TITLE, "The sign-in browser is not installed.")
            return
        CHROME_PROFILE.mkdir(parents=True, exist_ok=True)
        subprocess.Popen(
            [
                str(CHROME),
                f"--user-data-dir={CHROME_PROFILE}",
                "--profile-directory=Default",
                "--password-store=basic",
                "--no-first-run",
                "--no-default-browser-check",
                "--disable-background-mode",
                "--disable-extensions",
                "--disable-component-update",
                "--disable-dev-shm-usage",
                "--disable-gpu",
                "--renderer-process-limit=2",
                "--window-size=1000,700",
                "https://www.youtube.com/",
            ],
            start_new_session=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        self.status.set("Make sure YouTube shows the throwaway account, then close Chrome before downloading")

    def start(self, to_tape: bool = False, tape_track: int | None = None) -> None:
        if self.running or (to_tape and not tape_open()):
            return
        url = self.valid_url()
        if url is None:
            return
        if not YTDLP.is_file():
            messagebox.showerror(APP_TITLE, "yt-dlp is not installed.")
            return
        try:
            timeframe = download_range(self.start_time.get(), self.end_time.get())
        except ValueError as error:
            messagebox.showerror(APP_TITLE, str(error))
            return
        tape_dir = None
        try:
            if to_tape:
                tape_dir = tempfile.TemporaryDirectory(prefix="youtube-to-tape-")
            else:
                self.download_folder.mkdir(exist_ok=True)
        except OSError as error:
            messagebox.showerror(APP_TITLE, f"Could not open the download folder.\n{error}")
            return
        command = self.command(url, timeframe, Path(tape_dir.name) if tape_dir else None)

        self.sending_to_tape = to_tape
        self.set_running(True)
        self.youtube_signin_required = False
        self.status.set("Starting download…")
        self.write_log("Starting audio download\n")
        threading.Thread(target=self.run_download, args=(command, tape_dir, tape_track), daemon=True).start()

    def run_download(self, command: list[str], tape_dir=None, tape_track=None) -> None:
        code = 1
        try:
            self.process = subprocess.Popen(
                command,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                bufsize=1,
                start_new_session=True,
            )
            assert self.process.stdout is not None
            title = "YouTube audio"
            for line in self.process.stdout:
                if tape_dir and line.startswith("TAPE_TITLE="):
                    title = str(json.loads(line.removeprefix("TAPE_TITLE=")))
                else:
                    self.events.put(("line", line))
            code = self.process.wait()
            if code == 0 and tape_dir:
                audio = Path(tape_dir.name) / "audio.wav"
                if not audio.is_file():
                    raise ValueError("YouTube did not return audio for this video or time range.")
                send = [str(TAPE_SEND), "--focus-if-open", "--name", title, str(audio)]
                if tape_track is not None:
                    send += ["--track", str(tape_track)]
                result = subprocess.run(
                    send,
                    capture_output=True, text=True, check=False,
                )
                if result.returncode:
                    self.events.put(("line", result.stderr))
                    code = result.returncode
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            code = 1
            self.events.put(("line", f"Error: {error}\n"))
        finally:
            if tape_dir:
                tape_dir.cleanup()
            self.events.put(("done", code))

    def drain_events(self) -> None:
        try:
            while True:
                event, value = self.events.get_nowait()
                if event == "line":
                    line = str(value)
                    self.write_log(line)
                    if "Sign in to confirm you’re not a bot" in line or "Sign in to confirm you're not a bot" in line:
                        self.youtube_signin_required = True
                        self.status.set("YouTube requires sign-in from this server; no file was downloaded")
                    elif line.strip():
                        self.status.set(line.strip()[-100:])
                elif event == "done":
                    code = int(value)
                    self.process = None
                    self.set_running(False)
                    if code == 0:
                        if self.sending_to_tape:
                            self.status.set("Sent to TempTape" if tape_open() else "Queued for TempTape")
                        elif self.browser is not None:
                            self.status.set("Done — saved in ~/vintage_obscura")
                        else:
                            self.status.set("Done — ready to import in Audacity")
                    elif self.youtube_signin_required:
                        self.status.set("YouTube requires sign-in from this server; no file was downloaded")
                    else:
                        self.status.set("Download failed — see details above")
        except queue.Empty:
            pass
        self.events_job = self.root.after(100, self.drain_events)

    def write_log(self, text: str) -> None:
        self.log.configure(state="normal")
        self.log.insert("end", text)
        self.log.see("end")
        self.log.configure(state="disabled")

    def set_running(self, running: bool) -> None:
        self.running = running
        self.download.configure(state="disabled" if running else "normal")
        self.tape_button.configure(state="disabled" if running else "normal")
        self.cancel.configure(state="normal" if running else "disabled")
        self.sign_in.configure(state="disabled" if running else "normal")

    def refresh_tape_button(self) -> None:
        if tape_open():
            self.tape_button.grid()
        else:
            self.tape_button.grid_remove()
        self.tape_job = self.root.after(750, self.refresh_tape_button)

    def stop(self) -> None:
        if self.process is not None and self.process.poll() is None:
            os.killpg(self.process.pid, signal.SIGTERM)
            self.status.set("Cancelling…")

    def close(self) -> None:
        if self.browser is not None:
            self.browser.close()
        self.root.after_cancel(self.events_job)
        self.root.after_cancel(self.tape_job)
        self.stop()
        self.root.destroy()

    def run(self) -> None:
        self.root.mainloop()


if __name__ == "__main__":
    app = Downloader(vintage=sys.argv[1:] == ["--vintage"])
    sys.path.insert(0, os.environ.get("TEMPORAMAN_MOBILE_LIB", "/usr/local/share/temporaman"))
    try:
        from mobile.downloader import attach
        app.mobile = attach(app)
    except ImportError:
        pass
    app.run()
