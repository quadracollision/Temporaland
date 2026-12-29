"""Mobile controls for the running FigSynth2 instrument."""
import threading

from .bridge import AppBridge
from .values import number, studio_path


def attach(app):
    from figsynth.tape_export import export_length, project_bpm
    from figsynth.length import parse_length
    from figsynth.parameters import ENUM_OPTIONS, numeric_defaults, parameter_control_spec
    from figsynth.patches import INIT_PRESET, read_patch, write_patch
    from figsynth.oscillators import default_oscillator
    from pySynth.oscillator import Oscillator
    from figsynth.music import CHORDS
    from figsynth.recording import recording_sources
    import numpy as np
    from pySynth.routing import EFFECT_DISPATCH

    def state():
        effect_controls = []
        for effect in app.effects:
            func = EFFECT_DISPATCH[effect["type"]]
            effect_controls.append([
                {"name": key, "value": effect["params"].get(key, default),
                 **parameter_control_spec(key, default, func),
                 "options": ENUM_OPTIONS.get((effect["type"], key))}
                for key, default in numeric_defaults(func).items() if key != "bundle"])
        return {
            "status": app.status.get(), "busy": app._export_busy,
            "mode": app.mode.get(), "preset": app.genre.get(),
            "presets": [INIT_PRESET, *sorted(app.randomizer.genres)],
            "length": app.duration.get(), "loop": app.loop.get(), "loops": app.loop_count.get(),
            "start": app.start, "end": app.end, "sample": app.sample_path,
            "knobs": [{"name": name, "label": knob.label, "value": knob.get(),
                       "low": knob.low, "high": knob.high} for name, knob in app.knobs.items()],
            "arp": app.arpeggiator.get(), "bpm": app.arp_bpm.get(),
            "division": app.arp_division.get(), "order": list(app.arp_order),
            "octave": app.octave.get(), "notes": list(app.current_notes), "customNotes": sorted(app.custom_notes),
            "keyboard": app.keyboard_choice.get(), "chords": list(CHORDS),
            "recording": app.input_take is not None, "source": app.input_source,
            "inputs": getattr(app, "_mobile_inputs", []),
            "oscillators": app.patch.get("oscillators", []) if app.patch else [],
            "waveforms": sorted(Oscillator.WAVEFORMS, key=str.casefold),
            "waveform": preview(),
            "effects": [{"type": effect["type"], "enabled": effect.get("enabled", True),
                         "params": {key: value for key, value in effect.get("params", {}).items() if key != "bundle"}}
                        for effect in app.effects],
            "effectControls": effect_controls,
            "effectCatalog": sorted(name for name in EFFECT_DISPATCH if name != "keyed_sidechain"),
        }

    def preview():
        audio = app.preview_data
        if audio is None:
            audio = app.sample
        if audio is None or not len(audio):
            return []
        points = np.asarray(audio)[::max(1, len(audio) // 256)][:256]
        if points.ndim == 2:
            points = points.mean(axis=1)
        return np.nan_to_num(points).tolist()

    def command(action, args):
        if action == "note":
            app.trigger_key(number(args[0], 12, 107, True))
        elif action == "stop":
            app.stop_audio()
        elif action == "keyboard":
            choice = args[0]
            if choice not in ("Single note", "Custom chord") and choice.removeprefix("Chord — ") not in CHORDS:
                raise ValueError("Choose a chord.")
            app.keyboard_choice.set(choice)
            app.keyboard_choice_changed()
        elif action == "custom_notes":
            app.custom_notes = {number(note, 12, 107, True) for note in args}
            app.current_notes = sorted(app.custom_notes) or [app.current_note]
            app.redraw_keyboard()
        elif action == "knob":
            knob = app.knobs[args[0]]
            knob.set(number(args[1], knob.low, knob.high), notify=True)
        elif action == "length":
            parse_length(args[0])
            app.duration.set(args[0])
        elif action == "loop":
            app.loop.set(bool(number(args[0], 0, 1, True)))
            app.loop_changed()
        elif action == "loops":
            app.loop_count.set(number(args[0], 0, 64, True))
            app.loop_changed()
        elif action == "arp":
            app.arpeggiator.set(bool(number(args[0], 0, 1, True)))
            app.arpeggiator_changed()
        elif action == "arp_order":
            app.arp_order = [number(n, 12, 107, True) for n in args]
            app.update_arp_controls()
            app.redraw_keyboard()
        elif action == "arp_play":
            app.play_arpeggio()
        elif action == "bpm":
            app.arp_bpm.set(str(number(args[0], 20, 400)))
        elif action == "division":
            if args[0] not in ("1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64", "1/128"):
                raise ValueError("Choose a step division.")
            app.arp_division.set(args[0])
        elif action == "reset":
            app.reset_defaults()
        elif action == "preset":
            if args[0] not in app.randomizer.genres and args[0] != INIT_PRESET:
                raise ValueError("Unknown preset.")
            app.genre.set(args[0])
            app.new_sound()
        elif action == "share_export":
            if app._export_busy:
                raise ValueError("Wait for the current export.")
            shared = studio_path(args[0], (".wav",))
            if shared.parent != studio_path("imports/shared_samples") or shared.exists():
                raise ValueError("Choose a new shared sample file.")
            path = str(shared)
            arpeggiate = bool(app.arpeggiator.get() and app.arp_order)
            notes = list(app.arp_order if arpeggiate else app.current_notes)
            key = app._live_playback_key(notes, arpeggiate)
            loops = max(1, min(64, int(app.loop_count.get()))) if arpeggiate and app.loop.get() else 1
            app._export_busy = True
            threading.Thread(target=app._export_worker, args=(path, notes, key, arpeggiate, loops), daemon=True).start()
        elif action == "import_shared":
            if app._export_busy or app.input_take is not None:
                raise ValueError("FigSynth2 is busy.")
            path = studio_path(args[0], (".wav",))
            if path.parent != studio_path("imports/shared_samples"):
                raise ValueError("Choose a shared sample file.")
            backup = path.with_suffix(".previous.fig")
            write_patch(backup, app.patch_document())
            app.load_sample_file(str(path))
            app.status.set(f"Shared sample loaded. Previous patch saved to {backup.name}")
        elif action == "import":
            app.load_sample_file(str(studio_path(args[0])))
        elif action == "inputs":
            def store_inputs(sources, error):
                app._mobile_inputs = sources
                app.status.set(error or "Recording inputs refreshed.")
            def worker():
                try:
                    sources = recording_sources()
                    app.root.after(0, store_inputs, sources, None)
                except Exception as error:
                    app.root.after(0, store_inputs, [], str(error))
            threading.Thread(target=worker, daemon=True).start()
        elif action == "input":
            sources = getattr(app, "_mobile_inputs", [])
            if args[0] not in dict(sources):
                raise ValueError("Choose an available audio input.")
            app.input_source = args[0]
        elif action == "record":
            if app.input_take is not None:
                app._request_recording_stop()
            else:
                sources = dict(getattr(app, "_mobile_inputs", []))
                if app.input_source not in sources:
                    raise ValueError("Refresh inputs and choose a source first.")
                app._start_recording(app.input_source, sources[app.input_source])
        elif action == "open":
            app.apply_patch_document(read_patch(studio_path(args[0], (".fig",))))
        elif action == "save":
            write_patch(studio_path(args[0], (".fig",)), app.patch_document())
            app.status.set("Patch saved.")
        elif action == "osc_add":
            if len(app.patch.get("oscillators", [])) >= 32:
                raise ValueError("The oscillator stack is full.")
            app.patch.setdefault("oscillators", []).append(default_oscillator())
            app.refresh_oscillator_list(len(app.patch["oscillators"]) - 1)
            app.oscillator_changed()
        elif action == "osc_remove":
            index = number(args[0], 0, len(app.patch.get("oscillators", [])) - 1, True)
            app.refresh_oscillator_list(index)
            app.remove_oscillator()
        elif action == "osc_value":
            index = number(args[0], 0, len(app.patch.get("oscillators", [])) - 1, True)
            config = app.patch["oscillators"][index]
            if args[1] == "waveform":
                if args[2] not in Oscillator.WAVEFORMS or args[2] == "sample":
                    raise ValueError("Choose an oscillator waveform.")
                value = args[2]
            else:
                specs = {
                    "gain": (0, 1.5), "detune": (-100, 100), "phase": (0, 1),
                    "pulse_width": (.01, .99), "morph_pos": (0, 1), "unison": (1, 8),
                    "unison_detune": (0, 50), "unison_spread": (0, 1),
                    "fm_ratio": (.1, 10), "fm_depth": (0, 10),
                }
                low, high = specs[args[1]]
                value = number(args[2], low, high, args[1] == "unison")
            app.set_oscillator_parameter(config, args[1], value)
            _, selected = app.selected_oscillator()
            control = getattr(app, "osc_controls", {}).get(args[1])
            if selected is config and control is not None:
                control.set(value)
        elif action == "effect_add":
            kind = args[0]
            if kind not in EFFECT_DISPATCH or kind == "keyed_sidechain":
                raise ValueError("Unknown effect.")
            app.effects.append({"type": kind, "enabled": True, "params": numeric_defaults(EFFECT_DISPATCH[kind])})
            app.rack.refresh_chain()
            app.refresh_assignment_targets()
            app.schedule_waveform()
            app.schedule_macro_rebuild()
        elif action == "effect_remove":
            app.effects.pop(number(args[0], 0, len(app.effects) - 1, True))
            app.rack.refresh_chain()
            app.refresh_assignment_targets()
            app.schedule_waveform()
            app.schedule_macro_rebuild()
        elif action == "effect_value":
            effect = app.effects[number(args[0], 0, len(app.effects) - 1, True)]
            func = EFFECT_DISPATCH[effect["type"]]
            defaults = numeric_defaults(func)
            key = args[1]
            if key not in defaults or key == "bundle":
                raise ValueError("Unknown parameter.")
            default = defaults[key]
            spec = parameter_control_spec(key, default, func)
            options = ENUM_OPTIONS.get((effect["type"], key))
            if options:
                if args[2] not in options:
                    raise ValueError("Choose an available option.")
                value = args[2]
            elif spec["kind"] == "bool":
                value = bool(number(args[2], 0, 1, True))
            elif spec["kind"] in ("knob", "encoder"):
                value = number(args[2], spec.get("low", -1e9), spec.get("high", 1e9),
                               spec.get("integer", False))
            else:
                value = args[2]
            app.effect_parameter_changed(effect, key, value)
            app.rack.update_parameter(effect, key, value)
        elif action == "tape":
            if app._export_busy:
                raise ValueError("Wait for the current export.")
            track = number(args[0], 1, 4096, True)
            seconds, bpm, beats = export_length(args[1], args[2], project_bpm())
            arpeggiate = bool(app.arpeggiator.get() and app.arp_order)
            notes = list(app.arp_order if arpeggiate else app.current_notes)
            key = app._live_playback_key(notes, arpeggiate)
            loops = max(1, int(app.loop_count.get())) if arpeggiate and app.loop.get() else 1
            app._export_busy = True
            app.status.set("Sending to TempTape…")
            threading.Thread(target=app._send_to_tape_worker,
                             args=("FigSynth2", notes, key, arpeggiate, loops, seconds, bpm, beats, track),
                             daemon=True).start()
        else:
            raise ValueError("Unknown control.")

    from .native_layout import tk_layout
    bridge = AppBridge("figsynth", state, command, lambda: tk_layout(app.root))
    def poll():
        bridge.poll()
        app.root.after(30, poll)
    app.root.after(30, poll)
    return bridge
