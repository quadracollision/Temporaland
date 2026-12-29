"""Sample-accurate project data and the TempTape file handoff."""
from __future__ import annotations

from dataclasses import asdict, dataclass, field, replace
from fractions import Fraction
from copy import deepcopy
import contextlib
import fcntl
import json
import math
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import uuid

import numpy as np
from scipy.signal import resample_poly
import soundfile as sf

RATE = 48000
TICKS = 960
BAR = TICKS * 4
ROOT = Path(os.environ.get("TEMPORATAPE_HOME", Path.home() / ".local/share/temporatape"))
AUDIO = ROOT / "audio"
INBOX = ROOT / "inbox"


def editor_is_open():
    try:
        with (ROOT / "editor.lock").open("rb") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH | fcntl.LOCK_NB)
    except BlockingIOError:
        return True
    except OSError:
        pass
    return False


def editor_cursor():
    """Read the live edit cursor; it is view state and is not in the saved project."""
    runtime = Path(os.environ.get("TEMPORAMAN_MOBILE_RUNTIME",
                                  os.environ.get("XDG_RUNTIME_DIR", "/run/audacity-studio") + "/temporaman-mobile"))
    try:
        with socket.socket(socket.AF_UNIX) as client:
            client.settimeout(2)
            client.connect(str(runtime / "tape.sock"))
            client.sendall(b"state\n")
            data = bytearray()
            while b"\n" not in data:
                block = client.recv(65536)
                if not block or len(data) > 2*1024*1024:
                    raise ValueError("Could not read the TempTape cursor")
                data.extend(block)
        reply = json.loads(data)
        state = reply.get("state", reply) if isinstance(reply, dict) else None
        tick = state.get("cursor") if isinstance(state, dict) else None
        if type(tick) is not int or not 0 <= tick <= 1_000_000_000:
            raise ValueError("Could not read the TempTape cursor")
        return tick
    except (FileNotFoundError, ConnectionRefusedError) as error:
        raise ValueError("Open TempTape to place audio at its cursor") from error


@contextlib.contextmanager
def atomic_path(destination):
    destination = Path(destination)
    fd, temp = tempfile.mkstemp(prefix=".tape-", dir=destination.parent)
    os.close(fd)
    try:
        yield Path(temp)
        os.replace(temp, destination)
    finally:
        Path(temp).unlink(missing_ok=True)


def write_json(destination, value):
    with atomic_path(destination) as stage:
        stage.write_text(json.dumps(value), encoding="utf-8")


def send_file(source, name=None, bpm=None, beats=None):
    send_files([source], name, bpm, beats, stems=False)


def send_files(sources, name=None, bpm=None, beats=None, *, stems=True, append_tracks=None, sequence_beats=None, insert_tick=None):
    """Publish finished PCM WAVs through one atomic manifest."""
    if bpm is not None and not 40 <= bpm <= 300:
        raise ValueError("BPM must be 40–300")
    if beats is not None and (bpm is None or beats <= 0 or beats > 4096):
        raise ValueError("Beat count requires a valid BPM")
    if insert_tick is not None and (type(insert_tick) is not int or not 0 <= insert_tick <= 1_000_000_000):
        raise ValueError("Invalid cursor position")
    files = [Path(source) for source in sources]
    if not files or len(files) > 32:
        raise ValueError("Send between one and 32 WAV files")
    sequence = sequence_beats is not None
    if sequence and (stems or bpm is None or len(sequence_beats) != len(files)
                     or any(value <= 0 or value > 4096 for value in sequence_beats)):
        raise ValueError("Page lengths require one positive beat count per file and a BPM")
    if append_tracks is not None:
        count = 1 if sequence else len(files)
        if (len(append_tracks) != count or len(set(append_tracks)) != count
                or any(type(index) is not int or not 0 <= index < 4096 for index in append_tracks)):
            raise ValueError("Choose a separate destination track for each stem")
    dimensions = []
    for source in files:
        try:
            info = sf.info(str(source))
        except RuntimeError as error:
            raise ValueError(f"Could not read WAV: {source.name}") from error
        frames, rate = info.frames, info.samplerate
        if info.format not in ("WAV", "WAVEX") or not frames or info.channels not in (1, 2):
            raise ValueError("Expected a mono or stereo WAV with audio")
        dimensions.append((frames, rate))
    if stems and len(set(dimensions)) != 1:
        raise ValueError("Stems must have equal lengths and sample rates")
    ident = uuid.uuid4().hex
    AUDIO.mkdir(parents=True, exist_ok=True)
    INBOX.mkdir(parents=True, exist_ok=True)
    created = []
    items = []
    try:
        for source, (frames, rate) in zip(files, dimensions):
            asset = uuid.uuid4().hex if stems or sequence else ident
            target = AUDIO / f"{asset}.wav"
            with atomic_path(target) as stage:
                shutil.copyfile(source, stage)
            created.append(target)
            items.append({"asset": asset, "name": source.stem if stems or sequence else name or source.stem,
                          "frames": frames, "rate": rate})
        if sequence:
            for item, page_beats in zip(items, sequence_beats):
                item["beats"] = str(page_beats)
        meta = {"name": name or files[0].stem, "bpm": bpm,
                "beats": str(beats) if beats is not None else None}
        meta.update({"sequence": items} if sequence else {"stems": items} if stems else items[0])
        if append_tracks is not None:
            meta["append_tracks"] = append_tracks
        if insert_tick is not None:
            meta["insert_tick"] = insert_tick
        write_json(INBOX / f"{ident}.json", meta)
    except OSError:
        for target in created:
            target.unlink(missing_ok=True)
        raise


@dataclass
class Lane:
    effect: str
    parameter: str
    low: float
    high: float
    initial: float
    integer: bool = False
    logarithmic: bool = False
    smooth: bool = True
    enabled: bool = True
    points: list = field(default_factory=list)
    collapsed: bool = False


@dataclass
class ClipEffect:
    effect: str
    enabled: bool = True
    controls: list[Lane] = field(default_factory=list)
    values: dict = field(default_factory=dict)
    disabled: list[str] = field(default_factory=list)
    amount: Lane = field(default_factory=lambda: Lane("__effect__", "amount", 0., 1., 1.))
    collapsed: bool = False

    def __post_init__(self):
        self.controls = [Lane(**deepcopy(c)) if isinstance(c, dict) else deepcopy(c) for c in self.controls]
        self.values, self.disabled = deepcopy(self.values), list(self.disabled)
        self.amount = Lane(**deepcopy(self.amount)) if isinstance(self.amount, dict) else deepcopy(self.amount)


@dataclass
class Track:
    name: str
    mute: bool = False
    solo: bool = False
    gain: float = 1.0
    lanes: list[Lane] = field(default_factory=list)


@dataclass
class Clip:
    asset: str
    name: str
    track: int
    tick: int
    first: int
    length: int
    span: int = 0  # Exact musical length for tempo-matched loops.
    fade_in: int = 0
    fade_out: int = 0
    fade_offset: int = 0
    fade_length: int = 0
    lanes: list[Lane] = field(default_factory=list)
    effects: list[ClipEffect] = field(default_factory=list)

    def __post_init__(self):
        # replace()/clipboard copies must never share editable modulation data.
        self.lanes = [Lane(**deepcopy(lane)) if isinstance(lane, dict) else deepcopy(lane) for lane in self.lanes]
        self.effects = [ClipEffect(**deepcopy(fx)) if isinstance(fx, dict) else deepcopy(fx) for fx in self.effects]


class Tape:
    def __init__(self):
        self.bpm = 120
        self.tracks = [Track(f"Track {n}") for n in range(1, 5)]
        self.clips = []
        self.received = set()
        self.audio = {}
        self.wet_tracks = {}
        self.wet_clips = {}

    def frame(self, tick):
        return round(Fraction(tick * RATE * 60, self.bpm * TICKS))

    def tick(self, frame):
        return round(Fraction(frame * self.bpm * TICKS, RATE * 60))

    def duration(self, clip):
        if clip.span:
            return self.frame(clip.tick + clip.span) - self.frame(clip.tick)
        return clip.length

    def end_tick(self, clip):
        return clip.tick + (clip.span or max(1, self.tick(clip.length)))

    def fragment(self, clip, first_tick, last_tick):
        first_tick = max(first_tick, clip.tick)
        clip_end = self.end_tick(clip)
        last_tick = min(last_tick, clip_end)
        if first_tick >= last_tick:
            return None
        origin = self.frame(clip.tick)
        offset = self.frame(first_tick) - origin
        audible = min(clip.length, self.duration(clip))
        last_frame = origin + audible if last_tick == clip_end else self.frame(last_tick)
        length = min(audible - offset, last_frame - origin - offset)
        if length <= 0:
            return None
        span = last_tick - first_tick if clip.span or last_tick != clip_end else 0
        return replace(clip, tick=first_tick, span=span, first=clip.first + offset,
                       length=length, fade_offset=clip.fade_offset + offset,
                       fade_length=clip.fade_length or audible,
                       lanes=self.trim_lanes(clip, first_tick - clip.tick, last_tick - clip.tick),
                       effects=self.trim_effects(clip, first_tick - clip.tick, last_tick - clip.tick))

    @staticmethod
    def trim_lanes(clip, start, end):
        from tape_lane_edit import slice_points
        return [replace(lane, initial=points[0][1], points=points)
                for lane in clip.lanes if (points := slice_points(lane, start, end))]

    @staticmethod
    def trim_effects(clip, start, end):
        from tape_lane_edit import slice_points
        effects = deepcopy(clip.effects)
        for effect in effects:
            for lane in [*effect.controls, effect.amount]:
                lane.points = slice_points(lane, start, end)
                lane.initial = lane.points[0][1]
        return effects

    def clip_audio(self, clip):
        length = min(clip.length, self.duration(clip))
        audio = self.audio[clip.asset][clip.first:clip.first + length].copy()
        if clip.fade_in or clip.fade_out:
            pos = np.arange(clip.fade_offset, clip.fade_offset + length)
            envelope = np.ones(length)
            if clip.fade_in:
                envelope = np.minimum(envelope, pos / clip.fade_in)
            if clip.fade_out:
                envelope = np.minimum(envelope, ((clip.fade_length or length) - 1 - pos) / clip.fade_out)
            audio *= envelope[:, None]
        return audio

    def prepare_clip_fx(self, clips):
        self.wet_clips.clear()
        if any(any(lane.enabled for lane in clip.lanes) or any(fx.enabled for fx in clip.effects) for clip in clips):
            from tape_automation import AutomationCache
            AutomationCache().prepare_clips(self, clips)

    def save_asset(self, name, track, start, end, writer):
        AUDIO.mkdir(parents=True, exist_ok=True)
        ident = uuid.uuid4().hex
        path = AUDIO / f"{ident}.wav"
        with atomic_path(path) as stage:
            writer(stage)
        try:
            frames = len(self.load_audio(ident))
        except (OSError, ValueError, RuntimeError):
            path.unlink(missing_ok=True)
            raise
        return Clip(ident, name, track, start, 0, frames, end - start)

    def join(self, clips, track, start, end):
        self.prepare_clip_fx(clips)
        first, last = self.frame(start), self.frame(end)
        def write(path):
            with sf.SoundFile(path, "w", RATE, 2, "FLOAT", format="WAV") as output:
                for frame in range(first, last, RATE):
                    output.write(self.mix(frame, min(RATE, last - frame), clips=clips))
        return self.save_asset("Joined audio", track, start, end, write)

    def peteshift(self, clip, start, end, keep_pitch):
        self.prepare_clip_fx([clip])
        frames = self.frame(end) - self.frame(start)
        old_frames = self.duration(clip)
        ratio = old_frames / frames
        if not 1 / 32 <= ratio <= 32:
            raise ValueError("Choose a duration between 1/32 and 32 times the clip length")
        def write(path):
            with tempfile.TemporaryDirectory(prefix="temporatape-shift-") as directory:
                source = Path(directory) / "source.wav"
                with sf.SoundFile(source, "w", RATE, 2, "FLOAT", format="WAV") as output:
                    origin = self.frame(clip.tick)
                    for offset in range(0, old_frames, RATE):
                        output.write(self.mix(origin + offset, min(RATE, old_frames - offset), clips=[clip]))
                if keep_pitch:
                    filters = []
                    remaining = ratio
                    while remaining > 2:
                        filters.append("atempo=2")
                        remaining /= 2
                    while remaining < .5:
                        filters.append("atempo=0.5")
                        remaining *= 2
                    filters.append(f"atempo={remaining:.12g}")
                else:
                    filters = [f"asetrate={max(1, round(RATE * ratio))}", f"aresample={RATE}"]
                filters += ["apad", f"atrim=end_sample={frames}"]
                subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-y", "-i", str(source),
                                "-af", ",".join(filters), "-c:a", "pcm_f32le", "-f", "wav", str(path)],
                               check=True, capture_output=True)
        return self.save_asset(clip.name, clip.track, start, end, write)

    def load_audio(self, ident):
        if ident not in self.audio:
            if len(ident) != 32 or any(c not in "0123456789abcdef" for c in ident):
                raise ValueError("Invalid audio reference")
            path = AUDIO / f"{ident}.wav"
            audio, rate = sf.read(path, dtype="float32", always_2d=True)
            if audio.shape[1] == 1:
                audio = np.repeat(audio, 2, axis=1)
            if audio.shape[1] != 2 or not len(audio):
                raise ValueError("Expected mono or stereo audio")
            if rate != RATE:
                ratio = Fraction(RATE, rate)
                audio = resample_poly(audio, ratio.numerator, ratio.denominator, axis=0)
            self.audio[ident] = audio
        return self.audio[ident]

    def import_audio(self, source, track, tick):
        AUDIO.mkdir(parents=True, exist_ok=True)
        ident = uuid.uuid4().hex
        audio, rate = sf.read(source, dtype="float32", always_2d=True)
        with atomic_path(AUDIO / f"{ident}.wav") as stage:
            sf.write(stage, audio, rate, format="WAV", subtype="FLOAT")
        frames = len(self.load_audio(ident))
        return Clip(ident, Path(source).stem, track, tick, 0, frames)

    def document(self):
        return {"version": 1, "bpm": self.bpm, "tracks": [asdict(t) for t in self.tracks],
                "clips": [asdict(c) for c in self.clips], "received": sorted(self.received)}

    def restore(self, document):
        if document["version"] != 1 or not 40 <= document["bpm"] <= 300:
            raise ValueError("Unsupported Tape project")
        tracks = []
        for saved in document["tracks"]:
            track = Track(**{**saved, "lanes": [Lane(**lane) for lane in saved.get("lanes", [])]})
            tracks.append(track)
        clips = [Clip(**clip) for clip in document["clips"]]
        for lanes in [*(track.lanes for track in tracks), *(clip.lanes for clip in clips),
                      *([*fx.controls, fx.amount] for clip in clips for fx in clip.effects)]:
            for lane in lanes:
                if (not all(math.isfinite(value) for value in (lane.low, lane.high, lane.initial))
                        or not lane.low <= lane.initial <= lane.high or lane.low >= lane.high
                        or (lane.logarithmic and lane.low <= 0)
                        or any(tick < 0 or int(tick) != tick or not lane.low <= value <= lane.high
                               for tick, value in lane.points)):
                    raise ValueError("Invalid automation lane")
                lane.points = sorted(dict(lane.points).items())
        for clip in clips:
            if len(clip.effects) > 64:
                raise ValueError("Too many slice effects")
            for effect in clip.effects:
                if (not isinstance(effect.effect, str) or not effect.effect or
                        effect.amount.low != 0 or effect.amount.high != 1 or
                        any(not isinstance(key, str) for key in effect.disabled) or
                        any(not isinstance(key, str) or type(value) not in (str, bool, int, float)
                            or isinstance(value, float) and not math.isfinite(value)
                            for key, value in effect.values.items()) or
                        len({lane.parameter for lane in effect.controls}) != len(effect.controls)):
                    raise ValueError("Invalid slice effect")
        if not tracks or any(c.track < 0 or c.track >= len(tracks) or
                             min(c.tick, c.first, c.span, c.fade_in, c.fade_out, c.fade_offset, c.fade_length) < 0 or c.length < 1
                             or c.first + c.length > len(self.load_audio(c.asset)) for c in clips):
            raise ValueError("Invalid Tape tracks or clips")
        self.bpm, self.tracks, self.clips = document["bpm"], tracks, clips
        self.received = set(document.get("received", []))
        self.wet_tracks.clear()
        self.wet_clips.clear()

    def mix(self, start, count, *, clips=None):
        result = np.zeros((count, 2), np.float32)
        solo = clips is None and any(t.solo for t in self.tracks)
        if clips is None:
            for index, wet in self.wet_tracks.items():
                track = self.tracks[index]
                if not track.mute and (not solo or track.solo) and start < len(wet):
                    length = min(count, len(wet) - start)
                    result[:length] += wet[start:start + length] * track.gain
        for clip in self.clips if clips is None else clips:
            if clips is None and clip.track in self.wet_tracks:
                continue
            track = self.tracks[clip.track]
            if clips is None and (track.mute or (solo and not track.solo)):
                continue
            origin = self.frame(clip.tick)
            length = min(clip.length, self.duration(clip))
            a, b = max(start, origin), min(start + count, origin + length)
            if a >= b:
                continue
            offset = a - origin
            wet = self.wet_clips.get(id(clip))
            audio = (wet[offset:offset + b - a] if wet is not None else
                     self.audio[clip.asset][clip.first + offset:clip.first + offset + b - a])
            gain = track.gain if clips is None else 1.0
            if wet is None and (clip.fade_in or clip.fade_out):
                pos = np.arange(offset + clip.fade_offset, offset + clip.fade_offset + b - a)
                fade_length = clip.fade_length or length
                envelope = np.ones(len(pos))
                if clip.fade_in:
                    envelope = np.minimum(envelope, pos / clip.fade_in)
                if clip.fade_out:
                    envelope = np.minimum(envelope, (fade_length - 1 - pos) / clip.fade_out)
                gain = envelope[:, None] * gain
            result[a - start:b - start] += audio * gain
        return np.clip(result, -1., 1.) if clips is None else result
