"""Export editable FigLib processor graphs for Pure Data."""

import argparse
import copy
import inspect
import math
import os
from pathlib import Path
import shutil
import tempfile

from pySynth.pdgraph import PdGraph
from pySynth.routing import EFFECT_DISPATCH

from .patches import read_patch, validate_patch_document, write_patch


def _editable_parameters(graph, setup, node, effect, x, y):
    function = EFFECT_DISPATCH[effect["type"]]
    if not setup:
        return
    for line, (name, parameter) in enumerate(inspect.signature(function).parameters.items()):
        default = parameter.default
        if name == "sample_rate" or type(default) not in (int, float, bool, str):
            continue
        value = effect.get("params", {}).get(name, default)
        if not isinstance(value, (int, float, bool, str)) or (
                isinstance(value, (int, float)) and not math.isfinite(value)):
            raise ValueError(f"Invalid value for {effect['type']}.{name}")
        column, row = divmod(line, 4)
        box = graph.msg(x + column * 214, y + row * 23, "param", name, int(value) if isinstance(value, bool) else value)
        graph.connect(setup, box)
        graph.connect(box, node)


def build_companion_graph(document, patch_asset):
    graph = PdGraph(1100, 780)
    graph.declare("-path", os.environ.get("FIGLIB_PD_EXTERNAL_DIR", "/usr/local/lib/temporaman/pd"), "-lib", "figlib_pd")
    graph.text(19, 55, "FigLib patch. Click Play or send a MIDI note. Each effect box processes the shared stereo arrays in order.")
    graph.text(19, 78, "Parameter messages are editable. Click a changed message to update its processor before playing the next note.")
    setup = graph.obj(751, 120, "loadbang")
    play = graph.obj(21, 112, "bng", 20, 250, 50, 0, "empty", "empty", "Play", 25, 9, 0, 12, "#fcfcfc", "#000000", "#000000")
    midi_note = graph._add("floatatom", 21, 149, "5 0 127 0 MIDI_note - - 0")
    input_note = graph.obj(145, 112, "notein")
    trigger = graph.obj(145, 149, "stripnote")
    graph.connect(input_note, trigger, outlet=0, inlet=0)
    graph.connect(input_note, trigger, outlet=1, inlet=1)
    graph.connect(play, midi_note)
    load_note = graph.msg(751, 154, "set", 60)
    graph.serial(setup, load_note, midi_note)
    arrays = ("$0-left", "$0-right")
    graph.obj(391, 111, "array", "define", arrays[0])
    graph.obj(391, 146, "array", "define", arrays[1])
    source = graph.obj(21, 196, "figlib_source", *arrays, patch_asset, 60)
    graph.connect(midi_note, source)
    graph.connect(trigger, source)
    previous = source
    y = 260
    for index, effect in enumerate(document.get("effects", [])):
        if not effect.get("enabled", True):
            continue
        key = effect["type"]
        function = EFFECT_DISPATCH[key]
        count = len([p for p in inspect.signature(function).parameters.values()
                     if p.name != "sample_rate" and type(p.default) in (int, float, bool, str)])
        graph.text(21, y - 22, getattr(function, "display_name", key))
        node = graph.obj(21, y, "figlib_fx", *arrays, patch_asset, index, key)
        _editable_parameters(graph, setup, node, effect, 410, y)
        graph.connect(previous, node)
        previous = node
        y += 120 if count > 1 else 72
    level = graph.obj(21, y, "figlib_level", *arrays, patch_asset, document.get("shape", {}).get("Volume", .8))
    graph.connect(previous, level)
    speaker = graph.obj(21, y + 110, "dac~", 1, 2)
    for index, array in enumerate(arrays):
        player = graph.obj(21 + index * 176, y + 60, "tabplay~", array)
        graph.connect(level, player)
        graph.connect(player, speaker, inlet=index)
    graph.text(410, y + 61, "Turn on Pd DSP to hear playback.")
    return graph


def export_pd(document, destination, source_directory=None):
    """Save a Pure Data effect graph and a self-contained FigLib source asset."""
    validate_patch_document(document)
    destination = Path(destination)
    if destination.suffix.lower() != ".pd":
        raise ValueError("Pure Data patches use the .pd extension")
    destination = destination.resolve()
    if destination.exists() and not destination.is_file():
        raise ValueError("The Pure Data destination is not a file")
    parent = destination.parent
    asset_dir = Path(tempfile.mkdtemp(prefix=destination.stem + "-figlib-", dir=parent))
    opening = None
    try:
        asset = copy.deepcopy(document)
        for effect in asset.get("effects", []):
            if not isinstance(effect, dict) or effect.get("type") not in EFFECT_DISPATCH:
                raise ValueError("This patch contains an unknown FigLib effect")
        if asset["mode"] == "sample":
            raw_path = Path(asset.get("sample_path") or "")
            origin = raw_path if raw_path.is_absolute() else Path(source_directory or Path.cwd()) / raw_path
            if not origin.is_file():
                raise ValueError(f"Referenced sample was not found: {origin}")
            copied = "source" + origin.suffix
            shutil.copyfile(origin, asset_dir / copied)
            asset["sample_path"] = copied
        write_patch(asset_dir / "source.fig", asset)
        build = build_companion_graph(asset, f"{asset_dir.name}/source.fig")
        with tempfile.NamedTemporaryFile(dir=parent, prefix=f".{destination.name}-",
                                         mode="w", encoding="utf-8", delete=False) as scratch:
            opening = Path(scratch.name)
            scratch.write(build.text_file())
        os.replace(opening, destination)
    except BaseException:
        if opening is not None:
            opening.unlink(missing_ok=True)
        shutil.rmtree(asset_dir)
        raise
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    print(export_pd(read_patch(args.source), args.destination, args.source.resolve().parent))
