"""Touch controls for the live TempTape editor."""
import json
import subprocess
import uuid
import threading

from .bridge import AppBridge
from .values import number, studio_path


def attach(editor):
    from gi.repository import GLib
    from tape_project import TICKS, write_json
    clip_ids = {}

    def sync_clip_ids():
        live = {id(clip) for clip in editor.tape.clips}
        for key in set(clip_ids) - live:
            del clip_ids[key]
        for clip in editor.tape.clips:
            if id(clip) not in clip_ids:
                clip_ids[id(clip)] = (clip, uuid.uuid4().hex)

    def find_clip(key):
        sync_clip_ids()
        for clip, ident in clip_ids.values():
            if ident == key:
                return clip
        raise ValueError("This clip changed. Select it again.")

    def state():
        sync_clip_ids()
        tape = editor.tape
        return {
            "bpm": tape.bpm, "cursor": editor.cursor, "track": editor.track,
            "playing": bool(editor.transport), "busy": editor.processing,
            "snap": editor.snap.get_active(), "grid": editor.grid_ticks, "ticks": TICKS,
            "status": editor.status.get_text(),
            "recording": bool(editor.transport and editor.transport.recording),
            "inputs": getattr(editor, "_mobile_inputs", []), "source": editor.input_name,
            "tracks": [{"name": t.name, "gain": t.gain, "mute": t.mute, "solo": t.solo} for t in tape.tracks],
            "clips": [{"id": clip_ids[id(c)][1], "name": c.name, "track": c.track, "start": c.tick,
                       "end": tape.end_tick(c), "selected": c is editor.selected,
                       "waveKey": wave_key(c)}
                      for c in tape.clips],
        }

    def wave_key(clip):
        return f"{clip.asset}:{clip.first}:{clip.length}:{clip.span}"

    def command(action, args):
        tape = editor.tape
        if action == "waveform":
            import numpy as np
            clip = find_clip(args[0])
            duration = tape.duration(clip)
            audible = min(clip.length, duration)
            low, high = editor.waveforms.extrema(tape.load_audio(clip.asset), clip, audible / 160, 0, 160)
            return {"waveform": {"key": wave_key(clip),
                                "peaks": np.nan_to_num(np.column_stack((low, high))).tolist(),
                                "portion": audible / duration}}
        if action in ("play", "stop"):
            if action == "play" or editor.transport:
                editor.play()
            return
        if action == "record":
            if not editor.input_name:
                raise ValueError("Choose a recording input first.")
            editor.record()
            return
        if action == "jump":
            editor.jump_boundary(bool(number(args[0], 0, 1, True)))
            return
        if not editor.available():
            raise ValueError(editor.status.get_text())
        if action == "cursor":
            editor.cursor = number(args[0], 0, 1_000_000_000, True)
            editor.selected = editor.selection = None
        elif action == "track":
            editor.track = number(args[0], 0, len(tape.tracks) - 1, True)
        elif action == "add_track":
            editor.add_track()
            return
        elif action == "track_setting":
            index = number(args[0], 0, len(tape.tracks) - 1, True)
            field = args[1]
            if field not in ("name", "gain", "mute", "solo"):
                raise ValueError("Unknown track setting.")
            value = args[2][:125] if field == "name" else number(args[2], 0, 2 if field == "gain" else 1)
            editor.checkpoint()
            setattr(tape.tracks[index], field, value)
            editor.changed()
        elif action == "bpm":
            editor.tempo.set_value(number(args[0], 40, 300, True))
        elif action == "snap":
            editor.snap.set_active(bool(number(args[0], 0, 1, True)))
        elif action == "grid":
            if not editor.grid.set_active_id(str(number(args[0], 15, TICKS * 4, True))):
                raise ValueError("Unknown grid division.")
        elif action == "select":
            editor.selected = find_clip(args[0])
            editor.track, editor.cursor = editor.selected.track, editor.selected.tick
            editor.selection = None
        elif action == "move":
            clip = find_clip(args[0])
            track = number(args[1], 0, len(tape.tracks) - 1, True)
            tick = number(args[2], 0, 1_000_000_000, True)
            if editor.snap.get_active():
                tick = round(tick / editor.grid_ticks) * editor.grid_ticks
            editor.checkpoint()
            clip.track, clip.tick = track, tick
            editor.selected = clip
            editor.changed()
        elif action == "range":
            start, end = sorted(number(a, 0, 1_000_000_000, True) for a in args[:2])
            track = number(args[2], 0, len(tape.tracks) - 1, True)
            editor.selection = (start, end, track) if start != end else None
        elif action in ("copy", "paste", "split", "join", "delete", "undo", "duplicate"):
            getattr(editor, action)()
        elif action == "import":
            editor.import_at(str(studio_path(args[0])), editor.track, editor.cursor)
        elif action == "inputs":
            def store_inputs(sources, error):
                editor._mobile_inputs = sources
                editor.message(error or "Recording inputs refreshed")
                return False
            def worker():
                try:
                    sources = json.loads(subprocess.check_output(["pactl", "-f", "json", "list", "sources"], timeout=2))
                    GLib.idle_add(store_inputs, [[s["name"], s.get("description", s["name"])] for s in sources], None)
                except (OSError, ValueError, subprocess.SubprocessError) as error:
                    GLib.idle_add(store_inputs, [], str(error))
            threading.Thread(target=worker, daemon=True).start()
        elif action == "input":
            if args[0] not in dict(getattr(editor, "_mobile_inputs", [])):
                raise ValueError("Choose an available audio input.")
            editor.input_name = args[0]
        elif action == "save":
            path = studio_path(args[0], (".tape",))
            write_json(path, editor.tape.document())
            editor.project = str(path)
            editor.window.set_title(path.stem + " — TempTape")
        elif action == "open":
            path = studio_path(args[0], (".tape",))
            editor.tape.restore(json.loads(path.read_text()))
            editor.project = str(path)
            editor.selected = editor.selection = None
            editor.track = editor.cursor = 0
            editor.history.clear()
            editor.tempo.set_value(editor.tape.bpm)
            editor.window.set_title(path.stem + " — TempTape")
            editor.changed()
        elif action == "export":
            path = studio_path(args[0], (".wav",))
            bars = number(args[1], 1, 1024, True)
            editor.export_audio(str(path), bars)
        else:
            raise ValueError("Unknown control.")
        editor.resize()
        editor.reveal_cursor()

    from .native_layout import gtk_layout
    bridge = AppBridge("tape", state, command, lambda: gtk_layout(editor))
    GLib.timeout_add(30, bridge.poll)
    return bridge
