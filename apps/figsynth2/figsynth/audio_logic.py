"""Rendering, realtime playback, and file export behavior for FigSynth2."""

import copy
import fcntl
import inspect
import math
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time
from tkinter import messagebox
from . import file_picker as filedialog

import numpy as np
import soundfile as sf
from pySynth.modulation import Envelope
from pySynth.routing import EFFECT_DISPATCH
from pySynth.synth import FiggyGenSynth

from .key_samples import SampleChop, render_key_sample, render_sample_voice
from .length import parse_length
from .music import arp_step_seconds, note_name, notes_label
from .tape_export import TapeExportDialog

RATE = 44100
EXPORTS = os.environ.get("TEMPORAMAN_EXPORTS", "/srv/audacity-studio/exports")
PULSE_SINK = os.environ.get("PULSE_SINK", "studio")
PLAYBACK_LATENCY_MS = 25
WET_CACHE_BYTES = 16 * 1024 * 1024


def keyboard_panel(app):
    panel = getattr(app, "performance", None)
    return panel if panel is not None and app.tabs.select() == str(panel) else None


def tape_is_open():
    root = Path(os.environ.get("TEMPORATAPE_HOME", Path.home() / ".local/share/temporatape"))
    try:
        with (root / "editor.lock").open("rb") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH | fcntl.LOCK_NB)
    except BlockingIOError:
        return True
    except OSError:
        pass
    return False


class AudioLogicMixin:
    """Render notes, stream them to PulseAudio, and export WAV or MP3 files."""

    def _sampler_voice(self, midi, duration=None):
        if self.sample is None:
            raise ValueError("Load a sample first")
        lo, hi = int(self.start * len(self.sample)), int(self.end * len(self.sample))
        source = self.sample[lo:max(lo + 1, hi)]
        semitones = midi - 60 + self.knobs["Pitch"].get()
        ratio = 2 ** (semitones / 12.0) * self.sample_rate / RATE
        duration = parse_length(self.duration.get()) if duration is None else duration
        return render_sample_voice(source, ratio, RATE, duration, self.loop.get())

    def _sampler_audio(self, notes, duration=None):
        mixed = None
        for note in sorted(notes):
            voice = self._sampler_voice(note, duration)
            if mixed is None:
                mixed = voice
            else:
                mixed[:len(voice)] += voice
        return mixed / math.sqrt(len(notes))

    def _synth_audio(self, notes, duration=None):
        if not self.patch:
            raise ValueError("Make a sound first")
        synth = FiggyGenSynth(RATE)
        for osc in self.patch.get("oscillators", []):
            synth.add_oscillator(**osc)
        synth.set_effects([])
        synth.envelope = Envelope(attack=self.knobs["Attack"].get(),
                                  decay=self.knobs["Decay"].get(),
                                  sustain_level=self.knobs["Sustain"].get(),
                                  release=self.knobs["Release"].get())
        transpose = self.knobs["Pitch"].get()
        frequencies = [440 * 2 ** ((note + transpose - 69) / 12) for note in notes]
        render_duration = parse_length(self.duration.get()) if duration is None else duration
        render_duration = 2.0 if render_duration is None else render_duration
        if not render_duration:
            return np.zeros((0, 2))
        return synth.render(render_duration, frequencies)

    def _cached_synth_audio(self, notes):
        source = self.live_effect_source if self.live_effect_source is not None else self.live_source
        if source is None or not len(source):
            return self._synth_audio(notes, .25)
        length = parse_length(self.duration.get())
        wanted = int((2.0 if length is None else length) * RATE)
        voices = []
        loop_start = min(self.live_loop_start, max(0, len(source) - 2))
        loop_span = max(1, len(source) - loop_start)
        for note in notes:
            semitones = note - 60 + self.knobs["Pitch"].get()
            ratio = 2 ** (semitones / 12.0)
            positions = loop_start + (
                np.arange(wanted, dtype=np.float64) * ratio
            ) % loop_span
            left = positions.astype(np.int64)
            frac = (positions - left)[:, None]
            voice = source[left] * (1.0 - frac) + source[np.minimum(left + 1, len(source) - 1)] * frac
            voices.append(voice)
        return sum(voices) / math.sqrt(len(voices))

    def render(self, notes, preview=False, live=False, duration=None):
        notes = [notes] if np.isscalar(notes) else list(notes)
        preview_duration = duration
        if preview_duration is None and preview and not live:
            configured = parse_length(self.duration.get())
            preview_duration = .25 if configured is None else min(.25, configured)
        if self.mode.get() == "sample":
            audio = self._sampler_audio(notes, preview_duration)
        elif live:
            audio = self._synth_audio(notes, duration)
        else:
            audio = self._synth_audio(notes, preview_duration)
        if audio.ndim == 1:
            audio = np.column_stack((audio, audio))
        if not len(audio):
            return audio
        if self.mode.get() == "synth" and (self.start > 0.0 or self.end < 1.0):
            lo = max(0, min(len(audio) - 1, int(self.start * len(audio))))
            hi = max(lo + 1, min(len(audio), int(self.end * len(audio))))
            audio = audio[lo:hi]
        env = Envelope(attack=self.knobs["Attack"].get(), decay=self.knobs["Decay"].get(),
                       sustain_level=self.knobs["Sustain"].get(),
                       release=self.knobs["Release"].get())
        if self.mode.get() == "sample":
            audio *= env.get_envelope(len(audio))[:, None]
        cutoff = self.knobs["Cutoff"].get()
        resonance = self.knobs["Resonance"].get()
        if cutoff < 17950:
            audio = EFFECT_DISPATCH["filter"](audio, cutoff=cutoff, resonance=resonance,
                                               sample_rate=RATE)
        depth = self.knobs["LFO depth"].get()
        if depth > .001:
            target, rate = self.lfo_target.get(), self.knobs["LFO rate"].get()
            if target == "pitch":
                audio = EFFECT_DISPATCH["vibrato"](audio, rate=rate, depth=.008 * depth,
                                                    sample_rate=RATE)
            elif target == "volume":
                audio = EFFECT_DISPATCH["tremolo"](audio, rate=rate, depth=depth,
                                                    sample_rate=RATE)
            else:
                t = np.arange(len(audio)) / RATE
                lfo = .5 + .5 * np.sin(2 * np.pi * rate * t)
                wet = EFFECT_DISPATCH["filter"](audio, cutoff=max(80, cutoff * .25),
                                                resonance=resonance, sample_rate=RATE)
                audio = audio * (1 - lfo[:, None] * depth) + wet * lfo[:, None] * depth
        if not preview and not live:
            for fx in self.effects:
                if not fx.get("enabled", True):
                    continue
                func = EFFECT_DISPATCH.get(fx["type"])
                if not func:
                    continue
                params = dict(fx.get("params", {}))
                params["sample_rate"] = RATE
                sig = inspect.signature(func)
                if not any(p.kind == p.VAR_KEYWORD for p in sig.parameters.values()):
                    params = {k: v for k, v in params.items() if k in sig.parameters}
                audio = func(audio, **params)
                if audio is None:
                    raise RuntimeError(f"{fx['type']} returned no audio")
        audio = np.nan_to_num(audio) * self.knobs["Volume"].get()
        peak = float(np.max(np.abs(audio))) if len(audio) else 0
        if peak > .99:
            audio *= .99 / peak
        return np.clip(audio, -1, 1)

    def _render_playback(self, notes, arpeggiate=False, *, waveform=None, duration=None, bpm=None):
        def mark(sample, offset, frames):
            if waveform is None:
                return
            source_path, source_frames, source_rate, regions = waveform
            path = sample.path if isinstance(sample, SampleChop) else sample
            if path != source_path:
                return
            first, end = (sample.first, sample.end) if isinstance(sample, SampleChop) else (0, source_frames)
            ratio = source_rate / RATE * (sample.pitch_ratio() if isinstance(sample, SampleChop) else 1.0)
            audible = min(frames, math.ceil((end - first) / ratio))
            regions.append((offset, offset + audible, first / source_frames, end / source_frames,
                            ratio / source_frames))

        paths = self.key_samples.copy()
        if not arpeggiate:
            if len(notes) == 1 and self.arpeggiator.get() and notes[0] in paths:
                duration = parse_length(self.duration.get()) if duration is None else duration
                frames = int(duration * RATE) if duration is not None else None
                sample = paths[notes[0]]
                audio = render_key_sample(sample, frames, RATE, pad=False)
                mark(sample, 0, len(audio))
                return audio * self.knobs["Volume"].get()
            return self.render(notes, preview=True, live=True, duration=duration)
        if not notes:
            raise ValueError("Set an arpeggio note order first")
        step = arp_step_seconds(self.arp_bpm.get() if bpm is None else bpm, self.arp_division.get())
        output = np.zeros((round(len(notes) * step * RATE), 2), dtype=np.float64)
        samples = {}
        start = 0
        for index, note in enumerate(notes, start=1):
            end = round(index * step * RATE)
            frames = end - start
            path = paths.get(note)
            if path:
                key = (path, frames)
                if key not in samples:
                    samples[key] = render_key_sample(path, frames, RATE) * self.knobs["Volume"].get()
                audio = samples[key]
                mark(path, start, frames)
            else:
                audio = self.render([note], preview=True, live=True, duration=(frames + .25) / RATE)
            count = min(len(audio), frames)
            output[start:start + count] = audio[:count]
            start = end
        return output

    @staticmethod
    def _repeat_count(audio, count):
        count = max(1, int(count))
        return np.tile(audio, (count, 1)) if len(audio) else audio

    def play(self, notes, arpeggiate=False):
        try:
            length = parse_length(self.duration.get())
        except ValueError as error:
            self.status.set(str(error))
            return
        if length == 0 and not arpeggiate:
            self.stop_audio()
            self.status.set("Length is 0 seconds.")
            return
        notes = [int(notes)] if np.isscalar(notes) else [int(n) for n in notes]
        self.current_note = notes[0]
        if not arpeggiate:
            self.current_notes = notes
        label = notes_label(notes)
        cache_key = self._live_playback_key(notes, arpeggiate)
        self.status.set(f"Playing {'arpeggio ' if arpeggiate else ''}{label}…")
        self._play_request += 1
        threading.Thread(target=self._play_worker,
                         args=(notes, cache_key, arpeggiate, self._play_request), daemon=True).start()

    def _live_playback_key(self, notes, arpeggiate=False):
        return (
            tuple(notes), self.mode.get(), id(self.sample), self.sample_path,
            self.sample_rate, self.start, self.end, parse_length(self.duration.get()),
            bool(self.loop.get()), self.lfo_target.get(),
            arp_step_seconds(self.arp_bpm.get(), self.arp_division.get()) if arpeggiate else None,
            (tuple(self.key_samples.get(note) for note in notes)
             if arpeggiate or (len(notes) == 1 and self.arpeggiator.get()) else ()),
            tuple((name, knob.get()) for name, knob in self.knobs.items()),
            repr(self.patch), repr(self.effects),
        )

    def _play_worker(self, notes, cache_key, arpeggiate, request):
        with self._play_lock:
            if request == self._play_request:
                self._render_and_play(notes, cache_key, arpeggiate, request)

    def _render_and_play(self, notes, cache_key, arpeggiate, request):
        try:
            source = self.sample if self.mode.get() == "sample" else None
            regions = []
            waveform = ((self.sample_path, len(source), self.sample_rate, regions)
                        if source is not None and len(source) else None)
            dry = self._render_playback(notes, arpeggiate, waveform=waveform)
            self._live_dry_buffer = dry
            cached = self._live_wet_cache.get(cache_key)
            audio = cached if cached is not None else self._process_realtime_effects(dry)
            if request != self._play_request or not len(audio):
                return
            if cached is None and audio.nbytes <= WET_CACHE_BYTES:
                self._live_wet_cache[cache_key] = audio
                while sum(item.nbytes for item in self._live_wet_cache.copy().values()) > WET_CACHE_BYTES:
                    self._live_wet_cache.pop(next(iter(self._live_wet_cache), None), None)
            self.preview_data = audio
            self.root.after(0, self.wave.draw)
            token = self._start_stream(audio, track_waveform=bool(regions))
            if regions:
                self.root.after(0, lambda: self.wave.follow_playback(token, source, len(audio), regions))
            active = sum(effect.get("enabled", True) for effect in self.effects)
            self.root.after(0, lambda: self.status.set(
                f"Live: {'arpeggio • ' if arpeggiate else ''}{notes_label(notes)} • "
                f"{active} active rack effect(s)"))
        except Exception as exc:
            self.root.after(0, lambda e=exc: messagebox.showerror("Playback failed", str(e)))

    def _start_stream(self, audio, repeats=None, track_waveform=False):
        with self._stream_lock:
            self._stream_token += 1
            token = self._stream_token
            previous = self._stream_process
            if previous and previous.poll() is None:
                previous.terminate()
            process = subprocess.Popen(
                ["pacat", "--playback", "--raw", "--format=s16le",
                 f"--rate={RATE}", "--channels=2", f"--device={PULSE_SINK}",
                 f"--latency-msec={PLAYBACK_LATENCY_MS}"],
                stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL, bufsize=0)
            self._stream_process = process
            self._stream_buffer = np.asarray(audio)
            self._stream_position = 0
            self._stream_waveform = track_waveform
            self._stream_waveform_start = None
            self._stream_waveform_frames = 0
            if repeats is None:
                selected = max(0, min(64, int(self.loop_count.get())))
                repeats = (0 if selected == 0 else selected) if self.loop.get() else 1
            self._stream_repeats_remaining = max(0, int(repeats))
        threading.Thread(target=self._stream_writer,
                         args=(token, process), daemon=True).start()
        return token

    def _stream_writer(self, token, process):
        try:
            while True:
                with self._stream_lock:
                    if token != self._stream_token or process is not self._stream_process:
                        break
                    audio = self._stream_buffer
                    position = self._stream_position
                    if audio is None or not len(audio):
                        break
                    if position >= len(audio):
                        if self._stream_repeats_remaining == 1:
                            break
                        if self._stream_repeats_remaining > 1:
                            self._stream_repeats_remaining -= 1
                        position = 0
                        self._stream_position = 0
                    end = min(len(audio), position + 512)
                    chunk = np.array(audio[position:end], copy=True)
                    self._stream_position = end
                pcm = (np.clip(chunk, -1.0, 1.0) * 32767.0).astype("<i2").tobytes()
                written = process.stdin.write(pcm)
                with self._stream_lock:
                    if token == self._stream_token and self._stream_waveform and written:
                        if self._stream_waveform_start is None:
                            self._stream_waveform_start = time.monotonic() + PLAYBACK_LATENCY_MS / 1000
                        self._stream_waveform_frames += written // 4
        except (BrokenPipeError, OSError):
            pass
        finally:
            try:
                process.stdin.close()
            except (BrokenPipeError, OSError, AttributeError):
                pass
            process.wait()
            with self._stream_lock:
                if process is self._stream_process:
                    self._stream_process = None
                    self._stream_waveform = False

    def waveform_playback_position(self, token, frames):
        with self._stream_lock:
            if (token != self._stream_token or self._stream_process is None
                    or len(self._stream_buffer) != frames):
                return False, None
            if self._stream_waveform_start is None:
                return True, None
            elapsed = int((time.monotonic() - self._stream_waveform_start) * RATE)
            if elapsed < 0 or not self._stream_waveform_frames:
                return True, None
            # Follow the submitted audio if the writer falls behind the wall clock.
            queued_limit = max(0, self._stream_waveform_frames - RATE * PLAYBACK_LATENCY_MS // 1000)
            return True, min(elapsed, queued_limit) % frames

    def _replace_stream_buffer(self, audio, expected_token=None):
        if expected_token is not None and expected_token != self._stream_token:
            return
        self.preview_data = audio
        self.wave.draw()
        with self._stream_lock:
            if expected_token is not None and expected_token != self._stream_token:
                return
            process = self._stream_process
            if not process or process.poll() is not None:
                return
            position = self._stream_position
            self._stream_buffer = np.asarray(audio)
            self._stream_position = min(position, max(0, len(audio) - 1))

    def export(self):
        panel = keyboard_panel(self)
        if panel is not None:
            return panel.export_take()
        if self._export_busy:
            self.status.set("A sample is already being saved.")
            return
        try:
            length = parse_length(self.duration.get())
        except ValueError as error:
            self.status.set(str(error))
            return
        arpeggiate = bool(self.arpeggiator.get() and self.arp_order)
        if length == 0 and not arpeggiate:
            self.status.set("Length is 0 seconds.")
            return
        os.makedirs(EXPORTS, exist_ok=True)
        rendered = "-".join(note_name(n).replace("#", "s") for n in self.current_notes)
        base = f"figlib_{self.genre.get()}_{rendered}_{time.strftime('%H%M%S')}"
        path = filedialog.asksaveasfilename(
            parent=self.root,
            title="Export audio",
            initialdir=EXPORTS,
            initialfile=base,
            defaultextension=".wav",
            filetypes=(("WAV audio", "*.wav"), ("MP3 audio", "*.mp3")),
        )
        if not path:
            return
        notes = list(self.arp_order if arpeggiate else self.current_notes)
        cache_key = self._live_playback_key(notes, arpeggiate)
        selected_loops = max(0, min(64, int(self.loop_count.get())))
        export_loops = (selected_loops if selected_loops > 0 else 1) if (
            arpeggiate and self.loop.get()) else 1
        self._export_busy = True
        self.save_button.configure(state="disabled", text="Saving…")
        self.status.set(f"Exporting {os.path.basename(path)}…")
        threading.Thread(target=self._export_worker,
                         args=(path, notes, cache_key, arpeggiate,
                               export_loops), daemon=True).start()

    def send_sample_to(self, target=None):
        panel = keyboard_panel(self)
        if panel is not None:
            return panel.send_take(target)
        helper = os.environ.get("TEMP_SUITE_SEND", "/usr/local/libexec/temporaman-send-sample")
        command = [helper, "--source", "figsynth"]
        if target:
            command += ["--target", target]
        try:
            subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        except OSError as error:
            self.status.set(f"Could not send sample: {error}")

    def send_to_tape(self):
        panel = keyboard_panel(self)
        if panel is not None:
            return panel.send_take("tape")
        if self._export_busy:
            self.status.set("A sample is already being saved.")
            return
        if not tape_is_open():
            self.status.set("Open TempTape to send audio.")
            return
        options = TapeExportDialog(self.root).result
        if options is None:
            return
        seconds, bpm, beats = options
        arpeggiate = bool(self.arpeggiator.get() and self.arp_order)
        notes = list(self.arp_order if arpeggiate else self.current_notes)
        try:
            if seconds is None and parse_length(self.duration.get()) == 0 and not arpeggiate:
                self.status.set("Length is 0 seconds.")
                return
            key = self._live_playback_key(notes, arpeggiate)
            loops = max(1, min(64, int(self.loop_count.get()))) if arpeggiate and self.loop.get() else 1
        except ValueError as error:
            self.status.set(str(error))
            return
        label = f"FigSynth {self.genre.get()} " + " ".join(note_name(n) for n in notes)
        self._export_busy = True
        self.status.set("Sending to Tape…")
        threading.Thread(target=self._send_to_tape_worker,
                         args=(label, notes, key, arpeggiate, loops, seconds, bpm, beats), daemon=True).start()

    def _send_to_tape_worker(self, label, notes, key, arpeggiate, loops, seconds=None, bpm=None, beats=None, track=None):
        try:
            with tempfile.TemporaryDirectory(prefix="figsynth-tape-") as folder:
                path = os.path.join(folder, "sound.wav")
                if seconds is None:
                    audio = self._audio_for_export(notes, key, arpeggiate, loops)
                else:
                    frames = max(1, round(seconds * RATE))
                    dry = self._render_playback(notes, arpeggiate, duration=seconds, bpm=bpm)
                    if arpeggiate and len(dry):
                        dry = self._repeat_count(dry, math.ceil(frames / len(dry)))
                    dry = np.pad(dry[:frames], ((0, max(0, frames - len(dry))), (0, 0)))
                    wet = self._process_live_macros(dry)
                    audio = np.pad(wet[:frames], ((0, max(0, frames - len(wet))), (0, 0)))
                self._write_audio_file(path, audio)
                helper = os.environ.get("TEMPORATAPE_SEND", "/usr/local/bin/temporatape-send")
                command = [helper, path, "--name", label, "--focus-if-open"]
                if track is not None:
                    command += ["--track", str(track)]
                if bpm is not None and bpm.is_integer() and beats <= 4096:
                    command += ["--bpm", str(int(bpm)), "--beats", str(beats)]
                result = subprocess.run(command,
                                        capture_output=True, text=True, check=False)
                if result.returncode:
                    raise RuntimeError(result.stderr.strip() or f"Tape sender exited with status {result.returncode}.")
            self.root.after(0, self._finish_tape_send)
        except Exception as error:
            self.root.after(0, lambda exc=error: self._finish_tape_send(exc))

    def _finish_tape_send(self, error=None):
        self._export_busy = False
        self.status.set(f"Could not send to Tape: {error}" if error else "Sent to Tape.")

    def _audio_for_export(self, notes, cache_key, arpeggiate, export_loops):
        audio = self._live_wet_cache.get(cache_key)
        if audio is None or (export_loops > 1 and parse_length(self.duration.get()) is None):
            dry = self._render_playback(notes, arpeggiate)
            if export_loops > 1:
                dry = self._repeat_count(dry, export_loops)
            return self._process_live_macros(dry)
        return self._repeat_count(audio, export_loops) if export_loops > 1 else audio

    def _export_worker(self, path, notes, cache_key, arpeggiate=False,
                       export_loops=1):
        try:
            audio = self._audio_for_export(notes, cache_key, arpeggiate, export_loops)
            self._write_audio_file(path, audio)
            self.root.after(0, lambda: self._finish_export(path))
        except Exception as exc:
            self.root.after(0, lambda e=exc: self._finish_export(None, e))

    def _finish_export(self, path, error=None):
        self._export_busy = False
        self.save_button.configure(state="normal", text="Export audio")
        if error is not None:
            messagebox.showerror("Export failed", str(error))
            return
        self.status.set(f"Saved {os.path.basename(path)}.")

    @staticmethod
    def _write_audio_file(path, audio):
        suffix = os.path.splitext(path)[1].lower()
        if suffix == ".wav":
            sf.write(path, audio, RATE, subtype="PCM_16")
            return
        if suffix != ".mp3":
            raise ValueError("Choose a .wav or .mp3 filename")
        descriptor, temporary = tempfile.mkstemp(prefix="figsynth-export-", suffix=".wav")
        os.close(descriptor)
        try:
            sf.write(temporary, audio, RATE, subtype="PCM_16")
            subprocess.run(
                ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                 "-i", temporary, "-codec:a", "libmp3lame", "-q:a", "2", path],
                check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                text=True)
        finally:
            try:
                os.unlink(temporary)
            except FileNotFoundError:
                pass
