"""FigLib adapters for the workstation Keiko DSP algorithms."""

import atexit
import inspect
import json
import math
import os
from pathlib import Path
import select
import shutil
import struct
import subprocess
import tempfile
import threading
import time

import numpy as np

_SOURCE = Path(__file__).with_name("keiko_java")
_CATALOG = json.loads((_SOURCE / "catalog.json").read_text(encoding="utf-8"))
_TIMEOUT = 90


def build_worker(destination):
    """Build just the Keiko DSP worker. The synthesizer and GUI are independent."""
    javac, jar = shutil.which("javac"), shutil.which("jar")
    if not javac or not jar:
        raise RuntimeError("Keiko effects require Java 17+ and a compiled effect worker")
    destination = Path(destination).resolve()
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="figlib-keiko-build-", dir=destination.parent) as directory:
        classes = Path(directory) / "classes"
        classes.mkdir()
        bundled = Path(directory) / destination.name
        subprocess.run([javac, "--release", "17", "-d", str(classes),
                        *map(str, sorted(_SOURCE.glob("*.java")))],
                       check=True, capture_output=True, timeout=60)
        subprocess.run([jar, "--create", "--file", str(bundled), "-C", str(classes), ".",
                        "-C", str(_SOURCE), "licenses"],
                       check=True, capture_output=True, timeout=30)
        bundled.replace(destination)
    return destination


def _position(stream, deadline, writing=False):
    remaining = max(0, deadline - time.monotonic())
    readers, writers, _ = select.select([] if writing else [stream],
                                         [stream] if writing else [], [], remaining)
    if not (readers or writers):
        raise TimeoutError("Keiko effect render timed out")
    return stream.fileno()


def _write(stream, data, deadline):
    tail = memoryview(data).cast("B")
    while tail:
        fd = _position(stream, deadline, writing=True)
        try:
            tail = tail[os.write(fd, tail):]
        except BlockingIOError:
            continue


def _read(stream, size, deadline):
    data = bytearray(size)
    rest = memoryview(data)
    while rest:
        fd = _position(stream, deadline)
        amount = os.readv(fd, [rest])
        if amount == 0:
            raise EOFError("Keiko effect worker ended during render")
        rest = rest[amount:]
    return data


class KeikoWorker:
    def __init__(self):
        self._lock = threading.Lock()
        self._process = None
        self._build = None

    def _start(self):
        java = shutil.which("java")
        if not java:
            raise RuntimeError("Keiko effects require the Java 17+ headless runtime")
        path = Path(os.environ.get("FIGLIB_KEIKO_JAR", str(_SOURCE / "keiko-effects.jar")))
        if not path.is_file():
            if self._build is None:
                directory = tempfile.TemporaryDirectory(prefix="figlib-keiko-")
                try:
                    build_worker(Path(directory.name) / "keiko-effects.jar")
                except Exception:
                    directory.cleanup()
                    raise
                self._build = directory
            path = Path(self._build.name) / "keiko-effects.jar"
        self._process = subprocess.Popen(
            [java, "-Xms8m", "-Xmx256m", "-XX:ActiveProcessorCount=1", "-cp", str(path.resolve()),
             "dev.keiko.EffectWorker"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, bufsize=0)
        os.set_blocking(self._process.stdin.fileno(), False)

    def _stop(self):
        if self._process is not None:
            if self._process.poll() is None:
                self._process.kill()
            self._process.wait()
            self._process.stdin.close()
            self._process.stdout.close()
            self._process = None

    def close(self):
        with self._lock:
            self._stop()
            if self._build is not None:
                self._build.cleanup()
                self._build = None

    def process(self, model, pcm, sample_rate, settings, mix):
        frames = len(pcm)
        channels = 1 if pcm.ndim == 1 else pcm.shape[1]
        key = model["id"].encode("ascii")
        header = struct.pack(">H", len(key)) + key + struct.pack(
            ">iiiid" + "d" * len(settings), int(sample_rate), frames, channels,
            len(settings), mix, *settings)
        with self._lock:
            if self._process is None or self._process.poll() is not None:
                self._stop()
                self._start()
            deadline = time.monotonic() + _TIMEOUT
            try:
                _write(self._process.stdin, header, deadline)
                _write(self._process.stdin, pcm, deadline)
                status, size = struct.unpack(">BI", _read(self._process.stdout, 5, deadline))
                if (status == 0 and size != pcm.nbytes) or (status != 0 and size > 4096):
                    raise RuntimeError("Invalid Keiko effect response")
                payload = _read(self._process.stdout, size, deadline)
            except (OSError, EOFError, RuntimeError):
                self._stop()
                raise
        if status != 0:
            raise ValueError(payload.decode("utf-8", errors="replace"))
        return np.frombuffer(payload, dtype="<f4").reshape(pcm.shape)


_worker = KeikoWorker()
atexit.register(_worker.close)


def _effect(model):
    mix_spec = {"name": "mix", "label": "Wet/dry mix", "unit": "", "low": 0.0, "high": 1.0,
                "initial": model["mix"], "integer": False, "log": False}
    specs = [*model["parameters"], mix_spec]
    arguments = [inspect.Parameter("audio", inspect.Parameter.POSITIONAL_OR_KEYWORD)]
    for spec in specs:
        arguments.append(inspect.Parameter(spec["name"], inspect.Parameter.KEYWORD_ONLY,
                                           default=spec["initial"]))
    arguments.append(inspect.Parameter("sample_rate", inspect.Parameter.KEYWORD_ONLY, default=44100))
    signature = inspect.Signature(arguments)

    def apply(audio, **kwargs):
        values = signature.bind(audio, **kwargs)
        values.apply_defaults()
        pcm = np.ascontiguousarray(audio, dtype="<f4")
        if pcm.ndim not in (1, 2) or (pcm.ndim == 2 and pcm.shape[1] not in (1, 2)):
            raise ValueError("Keiko effects accept mono or stereo audio")
        if not len(pcm):
            return pcm
        if len(pcm) > 6_000_000 or not np.isfinite(pcm).all():
            raise ValueError("Invalid Keiko effect audio buffer")
        rate = int(values.arguments["sample_rate"])
        if not 8000 <= rate <= 192000:
            raise ValueError("Keiko effect sample rate must be between 8000 and 192000")
        settings = []
        for spec in specs:
            value = float(values.arguments[spec["name"]])
            if not math.isfinite(value):
                raise ValueError(f"Invalid {spec['label']} value")
            value = max(spec["low"], min(spec["high"], value))
            settings.append(round(value) if spec["integer"] else value)
        mix = settings.pop()
        return _worker.process(model, pcm, rate, settings, mix) if mix else pcm.copy()

    apply.__name__ = model["name"]
    apply.__signature__ = signature
    apply.display_name = model["label"]
    apply.parameter_specs = {spec["name"]: spec for spec in specs}
    return apply


KEIKO_EFFECTS = {model["name"]: _effect(model) for model in _CATALOG}


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description="Build the Keiko DSP worker for FigLib")
    parser.add_argument("destination", type=Path)
    print(build_worker(parser.parse_args().destination))
