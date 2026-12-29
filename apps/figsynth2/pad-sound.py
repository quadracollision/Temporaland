"""Pick or render a FigLib sound for a Temporaman Sampler pad."""

# Shared source helpers are also installed under /usr/local/share/temporaman.
from pathlib import Path as _BootstrapPath
import sys as _bootstrap_sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in _BootstrapPath(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                _BootstrapPath("/usr/local/share/temporaman"))
_bootstrap_sys.path.insert(0, str(_runtime))
from temporaman_paths import configure as _configure_paths
_configure_paths(__file__, apps=('figsynth2',))


import argparse
import os
from pathlib import Path
import sys

from figsynth.figlib_runtime import FIGLIB_RELEASE, figlib_source

sys.path.insert(0, figlib_source(Path(__file__).resolve().parent))
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")

import numpy as np
import soundfile as sf
from figsynth.file_picker import askopenfilename
from figsynth.oscillators import Oscillator
from figsynth.patches import PATCH_DIRECTORY, read_patch
from figsynth.piano_logic import PianoRollLogicMixin


RATE = 44100
ROOT = 60
DEFAULT_SHAPE = {
    "Pitch": 0, "Attack": .01, "Decay": .1, "Sustain": .8, "Release": .15,
    "Cutoff": 18000, "Resonance": .1, "LFO rate": 3, "LFO depth": 0, "Volume": .8,
}


def patch_audio(path):
    document = read_patch(path)
    settings = document.get("settings", {})
    shape = document.get("shape", {})
    knobs = {name: float(shape[name]) if shape.get(name) is not None else value
             for name, value in DEFAULT_SHAPE.items()}
    sample = None
    rate = RATE
    if document["mode"] == "sample":
        source = document.get("sample_path")
        if not source:
            raise ValueError("This patch has no sample")
        sample, rate = sf.read(path.parent / source, always_2d=True)
    state = {
        "mode": document["mode"], "patch": document.get("synth"), "effects": document.get("effects", []),
        "knobs": knobs, "sample": sample, "sample_rate": rate,
        "start": float(settings.get("start", 0)), "end": float(settings.get("end", 1)),
        "duration": settings.get("duration", 2), "loop": settings.get("loop", False),
        "lfo_target": settings.get("lfo_target", "pitch"),
    }
    return PianoRollLogicMixin._render_sound_state(state, ROOT)


def oscillator_audio(wave, duration):
    if wave == "sample" or wave not in Oscillator.WAVEFORMS:
        raise ValueError("Choose a FigLib oscillator")
    if not .05 <= duration <= 10:
        raise ValueError("Choose a length from 0.05 to 10 seconds")
    oscillator = Oscillator(waveform=wave, frequency=440 * 2 ** ((ROOT - 69) / 12))
    oscillator.set_sample_rate(RATE)
    audio = oscillator.generate(duration)
    # The sampler still applies its own pad envelope at playback.
    edge = min(RATE // 200, len(audio) // 2)
    fade = np.linspace(0, 1, edge)
    audio[:edge] *= fade
    audio[-edge:] *= fade[::-1]
    return audio


def pick_sound(pad):
    import gi

    gi.require_version("Gtk", "3.0")
    from gi.repository import Gtk

    dialog = Gtk.Dialog(title=f"{FIGLIB_RELEASE} Sounds · Pad {pad:02}", modal=True)
    dialog.set_default_size(440, 440)
    dialog.set_keep_above(True)
    dialog.add_button("Cancel", Gtk.ResponseType.CANCEL)
    dialog.add_button("Open .fig…", Gtk.ResponseType.APPLY)
    render = dialog.add_button("Load Pad", Gtk.ResponseType.OK)
    render.set_sensitive(False)
    dialog.set_default_response(Gtk.ResponseType.OK)
    body = dialog.get_content_area()
    body.set_border_width(12)
    body.set_spacing(8)
    search = Gtk.SearchEntry(placeholder_text="Search oscillators")
    body.pack_start(search, False, False, 0)
    model = Gtk.ListStore(str, str)
    for wave in Oscillator.WAVEFORMS:
        if wave != "sample":
            model.append([wave.replace("_", " ").title(), wave])
    filtered = model.filter_new()
    filtered.set_visible_func(lambda rows, row, *_: search.get_text().casefold() in rows[row][0].casefold())
    tree = Gtk.TreeView(model=filtered, headers_visible=False, activate_on_single_click=False)
    tree.append_column(Gtk.TreeViewColumn("Sound", Gtk.CellRendererText(), text=0))
    selection = tree.get_selection()
    selection.connect("changed", lambda current: render.set_sensitive(current.get_selected()[1] is not None))
    tree.connect("row-activated", lambda *_: dialog.response(Gtk.ResponseType.OK))
    def filter_sounds(entry):
        filtered.refilter()
        first = filtered.get_iter_first()
        if first is not None and entry.get_text():
            selection.select_iter(first)

    search.connect("changed", filter_sounds)
    search.connect("activate", lambda *_: dialog.response(Gtk.ResponseType.OK) if render.get_sensitive() else None)
    scroll = Gtk.ScrolledWindow()
    scroll.add(tree)
    body.pack_start(scroll, True, True, 0)
    options = Gtk.Box(spacing=8)
    options.pack_start(Gtk.Label(label="Length (seconds)"), False, False, 0)
    length = Gtk.SpinButton.new_with_range(.05, 10, .05)
    length.set_digits(2)
    length.set_value(2)
    options.pack_start(length, False, False, 0)
    body.pack_start(options, False, False, 0)
    dialog.show_all()
    search.grab_focus()
    try:
        response = dialog.run()
        if response == Gtk.ResponseType.OK:
            rows, row = selection.get_selected()
            if row is not None:
                return rows[row][1], None, length.get_value()
    finally:
        dialog.destroy()
    if response == Gtk.ResponseType.APPLY:
        path = askopenfilename(title="Open a FigSynth2 patch", initialdir=PATCH_DIRECTORY,
                               filetypes=(("FigSynth2 patch", "*.fig"),))
        if path:
            return None, Path(path), 0
    return None, None, 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("pad", type=int)
    parser.add_argument("patch", nargs="?", type=Path)
    args = parser.parse_args()
    try:
        wave, patch, duration = (None, args.patch, 0) if args.patch else pick_sound(args.pad)
        if not wave and not patch:
            return 2  # Picker canceled
        audio = patch_audio(patch) if patch else oscillator_audio(wave, duration)
        if not len(audio) or not np.isfinite(audio).all():
            raise ValueError("The sound produced no usable audio")
        peak = np.max(np.abs(audio))
        if peak == 0:
            raise ValueError("The sound rendered as silence")
        if peak > .99:
            audio *= .99 / peak
        output = args.destination
        sf.write(output / "sound.wav", audio, RATE, subtype="PCM_16")
        name = patch.stem if patch else wave.replace("_", " ").title()
        (output / "name.txt").write_text(name.replace("\n", " ").replace("\r", " "), encoding="utf-8")
    except Exception as error:
        summary = str(error).partition("\n")[0] or type(error).__name__
        (args.destination / "error.txt").write_text(summary[:150], encoding="utf-8")
        return 1
    return 0


if __name__ == "__main__":
    os.nice(5)
    sys.exit(main())
