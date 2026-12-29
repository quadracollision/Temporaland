"""Touch speech controls using the terminal program's existing renderers."""
import importlib.util
from importlib.machinery import SourceFileLoader
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading

from .values import number

DEFAULTS = {"text": "", "engine": "espeak", "voice": "plain", "speed": 1.0, "pitch": 50}


def read_settings():
    home = Path(os.environ.get("TEMPORAMAN_MOBILE_HOME", Path.home()))
    try:
        return {**DEFAULTS, **json.loads((home / ".config/temporaman/speech.json").read_text())}
    except (OSError, ValueError, TypeError):
        return dict(DEFAULTS)


def write_settings(settings):
    home = Path(os.environ.get("TEMPORAMAN_MOBILE_HOME", Path.home()))
    folder = home / ".config/temporaman"
    folder.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=folder, prefix=".speech-", mode="w", delete=False) as output:
        temporary = Path(output.name)
        try:
            json.dump(settings, output)
            output.flush()
            os.replace(temporary, folder / "speech.json")
        finally:
            temporary.unlink(missing_ok=True)


class Speech:
    def __init__(self):
        source = os.environ.get("TEMPORAMAN_SPEECH_SOURCE", "/usr/local/libexec/temporaman-speech")
        spec = importlib.util.spec_from_file_location("studio_speech", source,
                 loader=SourceFileLoader("studio_speech", source))
        self.engine = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.engine)
        self.lock = threading.Lock()
        self.settings = read_settings()
        self.voices = self.engine.piper_speakers()
        self.busy = False
        self.status = "Ready"

    def state(self):
        with self.lock:
            self.settings = read_settings()
            return {"running": True, "state": {
                **self.settings, "piperVoices": self.voices, "espeakVoices": list(self.engine.SYNTHETIC_VOICES),
                "busy": self.busy, "status": self.status,
            }}

    def command(self, action, args):
        with self.lock:
            self.settings = read_settings()
            if action in ("preview", "save", "tape"):
                if self.busy:
                    raise ValueError("Wait for speech rendering to finish.")
                if action != "preview" and not self.settings["text"].strip():
                    raise ValueError("Enter text first.")
                track = number(args[0], 1, 4096, True) if action == "tape" else None
                snapshot = dict(self.settings)
                self.busy = True
                self.status = "Rendering…"
                threading.Thread(target=self.render, args=(snapshot, action, track), daemon=True).start()
            elif action == "text":
                self.settings["text"] = str(args[0])[:1500]
            elif action == "engine":
                if args[0] not in ("espeak", "piper") or (args[0] == "piper" and not self.voices):
                    raise ValueError("Choose an available speech engine.")
                self.settings["engine"] = args[0]
                self.settings["voice"] = "0" if args[0] == "piper" else "plain"
            elif action == "voice":
                if self.settings["engine"] == "piper":
                    voice = str(number(args[0], 0, self.voices - 1, True))
                elif args[0] in self.engine.SYNTHETIC_VOICES:
                    voice = args[0]
                else:
                    raise ValueError("Choose a listed voice.")
                self.settings["voice"] = voice
            elif action in ("speed", "pitch"):
                self.settings[action] = number(args[0], .5 if action == "speed" else 0,
                                               2 if action == "speed" else 99, action == "pitch")
            else:
                raise ValueError("Unknown speech control.")
            write_settings(self.settings)
        return self.state()

    def render(self, settings, action, track):
        try:
            with tempfile.TemporaryDirectory(prefix="temporaman-speech-touch-") as folder:
                output = Path(folder) / "speech.wav"
                self.engine.synthesize(settings["text"] or self.engine.DEMO_TEXT,
                                       settings["engine"], settings["voice"],
                                       settings["speed"], settings["pitch"], output)
                if action == "preview":
                    subprocess.run([str(self.engine.PAPLAY), "--device=studio",
                                    f"--volume={self.engine.PREVIEW_VOLUME}", str(output)],
                                   check=True, timeout=90)
                    status = "Preview finished."
                elif action == "save":
                    path = self.engine.save_audio(output, settings["engine"], settings["voice"])
                    status = "Saved " + path.name + " in imports."
                else:
                    subprocess.run(["/usr/local/bin/temporatape-send", str(output), "--name",
                                             "Speech", "--track", str(track), "--focus-if-open"],
                                            capture_output=True, text=True, check=True)
                    status = "Sent to TempTape."
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            status = str(error)
        with self.lock:
            self.busy = False
            self.status = status
