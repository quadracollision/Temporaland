#!/usr/bin/python3
"""Authenticated mobile control proxy to the shared native applications."""

# Shared source helpers are also installed under /usr/local/share/temporaman.
from pathlib import Path as _BootstrapPath
import sys as _bootstrap_sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in _BootstrapPath(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                _BootstrapPath("/usr/local/share/temporaman"))
_bootstrap_sys.path.insert(0, str(_runtime))
from temporaman_paths import configure as _configure_paths
_configure_paths(__file__, apps=())

import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse


APPS = {"acid": "acid", "sampler": "jojobeans", "figsynth": "figlib",
        "tape": "tape", "vintage": "vintage", "downloader": "downloader", "speech": "speech"}
RUNTIME = Path(os.environ.get("TEMPORAMAN_MOBILE_RUNTIME", "/run/audacity-studio/temporaman-mobile"))
FILES = Path(os.environ.get("TEMPORAMAN_MOBILE_HOME", "/srv/audacity-studio"))
OPEN_APP = "/usr/local/libexec/audacity-studio-open-app"
speech = None
speech_lock = threading.Lock()


def older_app_running(app):
    names = {
        "acid": ("-x", "temporaman-acid"), "sampler": ("-x", "jojobeans"),
        "downloader": ("-x", "temporaman-dl"), "vintage": ("-x", "temporaman-vnt"),
        "figsynth": ("-f", "/usr/local/share/temporaman/figlib-sampler/figlib-sampler.py"),
        "tape": ("-f", "/usr/local/share/temporaman/temporatape/tape_editor.py"),
    }
    mode, name = names[app]
    result = subprocess.run(["pgrep", "-u", str(os.getuid()), mode, name],
                            capture_output=True, timeout=1, check=False)
    return result.returncode == 0


def speech_app():
    global speech
    with speech_lock:
        if speech is None:
            sys.path.insert(0, os.environ.get("TEMPORAMAN_MOBILE_LIB", "/usr/local/share/temporaman"))
            from mobile.speech import Speech
            speech = Speech()
        return speech


def request_app(app, action="state", args=()):
    if app not in APPS:
        raise ValueError("Unknown application.")
    if app == "speech":
        return speech_app().state() if action == "state" else speech_app().command(action, args)
    values = [action, *[str(int(value)) if isinstance(value, bool) or
                       (isinstance(value, float) and value.is_integer()) else str(value) for value in args]]
    if any(len(value) > 4096 or any(char in value for char in "\t\r\n\0") for value in values):
        raise ValueError("Invalid command.")
    with socket.socket(socket.AF_UNIX) as client:
        client.settimeout(2)
        try:
            client.connect(str(RUNTIME / (app + ".sock")))
        except (FileNotFoundError, ConnectionRefusedError):
            return {"running": False, "needsRestart": older_app_running(app)}
        client.sendall(("\t".join(values) + "\n").encode())
        output = bytearray()
        while b"\n" not in output:
            block = client.recv(65536)
            if not block:
                raise OSError("The application closed the connection.")
            output.extend(block)
            if len(output) > 1024 * 1024:
                raise ValueError("Application state is too large.")
    return json.loads(output)


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, value):
        data = json.dumps(value).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        query = parse_qs(url.query, keep_blank_values=True)
        try:
            if url.path == "/state":
                self.reply(200, request_app(query.get("app", [""])[0]))
            elif url.path == "/layout":
                self.reply(200, request_app(query.get("app", [""])[0], "layout"))
            elif url.path == "/files":
                # The picker only lists studio files. Commands validate the selected path again.
                folder = (FILES / query.get("folder", ["imports"])[0]).resolve()
                if not folder.is_relative_to(FILES.resolve()) or any(part.startswith(".") for part in folder.relative_to(FILES.resolve()).parts):
                    raise ValueError("Choose a studio folder.")
                entries = [{"name": path.name, "directory": path.is_dir(),
                            "path": str(path.relative_to(FILES))}
                           for path in folder.iterdir() if not path.name.startswith(".")]
                self.reply(200, {"files": sorted(entries, key=lambda item:(not item["directory"], item["name"].lower()))[:2000]})
            else:
                self.reply(404, {"error": "Not found."})
        except (OSError, ValueError, TimeoutError) as error:
            self.reply(400, {"error": str(error)})

    def do_POST(self):
        try:
            if self.headers.get("Content-Type", "").split(";", 1)[0] != "application/json":
                raise ValueError("Send a JSON command.")
            origin = self.headers.get("Origin")
            if origin and urlparse(origin).netloc != self.headers.get("Host"):
                raise ValueError("Use the studio page to send commands.")
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= 16384:
                raise ValueError("Invalid command size.")
            body = json.loads(self.rfile.read(length))
            app, action = body["app"], body["action"]
            if app not in APPS:
                raise ValueError("Unknown application.")
            if self.path == "/launch":
                result = subprocess.run([OPEN_APP, APPS[app]], capture_output=True,
                                        text=True, timeout=12, check=True)
                self.reply(200, {"starting": result.stdout.strip() == "started"})
            elif self.path == "/command":
                args = body.get("args", [])
                if app in ("acid", "sampler", "figsynth", "tape") and action in ("import", "open", "save", "export", "fig", "import_kit"):
                    path = (FILES / args[0]).resolve()
                    if (not path.is_relative_to(FILES.resolve()) or
                            any(part.startswith(".") for part in path.relative_to(FILES.resolve()).parts)):
                        raise ValueError("Choose a studio file.")
                    args = [str(path), *args[1:]]
                    if action in ("save", "export") and path.exists() and body.get("replace") is not True:
                        self.reply(409, {"exists": True, "error": path.name + " already exists."})
                        return
                self.reply(200, request_app(app, action, args))
            else:
                self.reply(404, {"error": "Not found."})
        except (OSError, ValueError, KeyError, IndexError, TypeError, subprocess.SubprocessError) as error:
            self.reply(400, {"error": str(error)})

    def log_message(self, *_):
        pass


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(os.environ.get("TEMPORAMAN_MOBILE_PORT", "14507"))), Handler).serve_forever()
