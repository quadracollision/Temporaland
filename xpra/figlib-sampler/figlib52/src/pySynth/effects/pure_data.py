"""Import Pure Data Vanilla audio effects into FigLib as offline processors."""

import base64
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import numpy as np
import soundfile

from ..pdgraph import PdGraph

MAX_BUNDLE_BYTES = 6 * 1024**2
MAX_FILES_BYTES = 24 * 1024**2
_FILE_TYPES = {".pd", ".wav", ".aif", ".aiff", ".aifc", ".flac", ".txt", ".csv"}
_AUDIO_IO = re.compile(r"^(#X obj -?\d+ -?\d+ )(adc~|dac~)([^;]*);\s*$")
_MODES = {"inlets", "keiko"}
# Pd's default 64-frame scheduler adds one block at each wireless bus crossing.
_KEIKO_BUS_DELAY = 128


def _unpack(payload):
    try:
        with zipfile.ZipFile(BytesIO(payload)) as archive:
            members = [entry for entry in archive.infolist() if not entry.is_dir()]
            if len(members) > 256 or sum(entry.file_size for entry in members) > MAX_FILES_BYTES:
                raise ValueError("Pure Data bundle is too large")
            files = {}
            for entry in members:
                name = entry.filename
                path = PurePosixPath(name)
                if (path.is_absolute() or ".." in path.parts or "\\" in name or
                        name != str(path) or path.suffix.lower() not in _FILE_TYPES or
                        any(ord(c) < 32 for c in name) or name in files or
                        (entry.external_attr >> 16) & 0o170000 == 0o120000):
                    raise ValueError(f"Invalid Pure Data bundle member: {name}")
                files[name] = archive.read(entry)
    except (zipfile.BadZipFile, RuntimeError) as error:
        raise ValueError("Invalid Pure Data ZIP bundle") from error
    if "main.pd" not in files or not files["main.pd"].startswith(b"#N canvas "):
        raise ValueError("A Pure Data ZIP must contain a Vanilla main.pd at its root")
    return files


def import_pd_effect(path):
    """Create the JSON-safe bundle stored as a FigLib effect's bundle parameter."""
    path = Path(path)
    if path.stat().st_size > MAX_BUNDLE_BYTES:
        raise ValueError("Pure Data bundles must be 6 MB or smaller")
    data = path.read_bytes()
    if path.suffix.lower() == ".pd":
        output = BytesIO()
        with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("main.pd", data)
        data = output.getvalue()
    elif path.suffix.lower() != ".zip":
        raise ValueError("Choose a .pd patch or a ZIP with main.pd")
    if len(data) > MAX_BUNDLE_BYTES:
        raise ValueError("Pure Data bundles must be 6 MB or smaller")
    files = _unpack(data)
    main = files["main.pd"].decode("utf-8")
    mode = "keiko" if any(_AUDIO_IO.match(line) for line in main.splitlines()) else "inlets"
    return {"name": path.name, "mode": mode, "zip": base64.b64encode(data).decode("ascii")}


def _pd_binary():
    pd = shutil.which("pd") or shutil.which("puredata")
    if not pd:
        raise RuntimeError("Pure Data Vanilla is required to render imported patches")
    return pd


def _run_pd(work, rate):
    command = [sys.executable, str(Path(__file__).with_name("pd_sandbox.py")), _pd_binary(),
               "-nogui", "-noaudio", "-stderr", "-noprefs", "-nostdpath", "-batch",
               "-r", str(rate), "-path", ".", "-open", "render.pd"]
    try:
        with tempfile.TemporaryFile() as log:
            done = subprocess.run(command, cwd=work, stdout=log, stderr=log, timeout=50)
            log.seek(0)
            detail = log.read(8192).decode("utf-8", "replace")
    except subprocess.TimeoutExpired as error:
        raise RuntimeError("Pure Data effect timed out in its isolated worker") from error
    if done.returncode or not (work / "output.wav").is_file():
        raise RuntimeError(f"Pure Data could not render the effect. {detail.strip()}")
    for line in detail.splitlines():
        if "couldn't create" in line or "connection failed" in line or line.startswith("error:"):
            raise RuntimeError(f"Pure Data effect reported: {line}")


def _adc_dac_abstraction(kind, channels):
    graph = PdGraph(460, 230)
    for i, channel in enumerate(channels):
        x = 24 + 145 * i
        if kind == "adc":
            source = graph.obj(x, 35, "r~", f"figlib-input-{channel}")
            dest = graph.obj(x, 120, "outlet~")
        else:
            source = graph.obj(x, 35, "inlet~")
            dest = graph.obj(x, 120, "throw~", f"figlib-output-{channel}")
        graph.connect(source, dest)
    return graph.text_file()


def _stage_bundle(work, files, mode):
    for name, content in files.items():
        path = work / "source" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if mode == "keiko" and path.suffix.lower() == ".pd":
            def replace(match):
                args = (match[3].split() or ["1", "2"])
                if len(args) > 2 or any(arg not in ("1", "2") for arg in args):
                    raise ValueError("FigLib supports Pd effect audio channels 1 and 2")
                kind = match[2][:-1]
                helper = f"figlib-{kind}-{''.join(args)}"
                (work / (helper + ".pd")).write_text(_adc_dac_abstraction(kind, args), encoding="utf-8")
                return match[1] + helper + ";"
            content = "\n".join(_AUDIO_IO.sub(replace, line) for line in
                                content.decode("utf-8").splitlines()).encode("utf-8")
        path.write_bytes(content)


def _runner(frames, rate, mode):
    g = PdGraph()
    captured = frames + (_KEIKO_BUS_DELAY if mode == "keiko" else 0)
    start = g.obj(18, 15, "loadbang")
    order = g.obj(18, 47, "t", "b", "b", "b", "b")
    g.connect(start, order)
    load = g.msg(590, 95, "read", "-resize", "input.wav", "figlib-in-l", "figlib-in-r")
    loader = g.obj(590, 128, "soundfiler")
    g.connect(order, load, 3)
    g.connect(load, loader)
    dsp = g._add("msg", 378, 95, r"\; pd dsp 1")
    g.connect(order, dsp, 2)
    if mode == "keiko":
        for i, (name, value) in enumerate((("keiko_rate", rate),
                ("keiko_duration", frames / rate), ("keiko_gate", 1), ("keiko_start", "bang"))):
            x = 380 + (i % 2) * 105
            y = 490 + (i // 2) * 85
            send_value = g.msg(x, y, value)
            g.connect(order, send_value, 2)
            g.connect(send_value, g.obj(x, y + 29, "send", name))
    play = [g.obj(36 + 130*i, 184, "tabplay~", f"figlib-in-{side}") for i, side in enumerate(("l", "r"))]
    record = [g.obj(36 + 130*i, 411, "tabwrite~", f"figlib-out-{side}") for i, side in enumerate(("l", "r"))]
    for i, side in enumerate(("l", "r")):
        g.obj(640, 205 + 36*i, "array", "define", f"figlib-in-{side}", frames)
        g.obj(640, 335 + 36*i, "array", "define", f"figlib-out-{side}", captured)
        g.connect(order, record[i], 1)
        g.connect(order, play[i], 1)
    effect = g.obj(43, 286, "source/main")
    for i in range(2):
        if mode == "inlets":
            g.connect(play[i], effect, inlet=i)
            g.connect(effect, record[i], outlet=i)
        else:
            g.connect(play[i], g.obj(42 + i*181, 233, "s~", f"figlib-input-{i+1}"))
            g.connect(g.obj(42 + i*181, 354, "catch~", f"figlib-output-{i+1}"), record[i])
    done = g.obj(375, 285, "delay", 1000 * (captured + 128) / rate)
    finish = g.obj(375, 325, "t", "b", "b")
    save = g.msg(443, 370, "write", "-wave", "-bytes", 4, "output.wav", "figlib-out-l", "figlib-out-r")
    quit_pd = g._add("msg", 375, 414, r"\; pd quit")
    g.connect(order, done, 0)
    g.serial(done, finish)
    g.connect(finish, save, 1)
    g.connect(save, loader)
    g.connect(finish, quit_pd, 0)
    return g.text_file()


def apply_pure_data(audio, bundle=None, mix=1.0, sample_rate=44100):
    """Render an embedded Pd effect on a mono or stereo audio buffer."""
    if not isinstance(bundle, dict) or bundle.get("mode") not in _MODES:
        raise ValueError("Import a Pure Data effect patch first")
    if not isinstance(bundle.get("zip"), str) or len(bundle["zip"]) > 4 * ((MAX_BUNDLE_BYTES + 2) // 3):
        raise ValueError("Invalid Pure Data bundle data")
    files = _unpack(base64.b64decode(bundle["zip"], validate=True))
    dry = np.asarray(audio)
    if dry.ndim not in (1, 2) or dry.ndim == 2 and dry.shape[1] not in (1, 2):
        raise ValueError("Pure Data effects require mono or stereo input")
    if len(dry) == 0 or mix <= 0:
        return dry.copy()
    pcm = dry[:, None] if dry.ndim == 1 else dry
    if pcm.shape[1] == 1:
        pcm = np.repeat(pcm, 2, axis=1)
    rate = int(sample_rate)
    if not 8000 <= rate <= 192000 or len(dry) * 8 > 80 * 1024**2:
        raise ValueError("Pure Data buffer size or sample rate is outside the supported range")
    with tempfile.TemporaryDirectory(prefix="figlib-pd-") as directory:
        work = Path(directory)
        _stage_bundle(work, files, bundle["mode"])
        (work / "render.pd").write_text(_runner(len(pcm), rate, bundle["mode"]), encoding="utf-8")
        soundfile.write(work / "input.wav", pcm, rate, subtype="FLOAT")
        _run_pd(work, rate)
        start = _KEIKO_BUS_DELAY if bundle["mode"] == "keiko" else 0
        wet, _ = soundfile.read(work / "output.wav", start=start, frames=len(pcm), always_2d=True)
    if wet.shape != pcm.shape or not np.isfinite(wet).all():
        raise ValueError("Pure Data returned invalid stereo audio")
    result = pcm * (1 - mix) + wet * mix
    if dry.ndim == 1:
        return result.mean(axis=1)
    return result if dry.shape[1] == 2 else result.mean(axis=1, keepdims=True)


apply_pure_data.display_name = "Pure Data effect"
