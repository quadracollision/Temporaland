"""Choose destination tracks for audio sent by any studio application."""
import json
from pathlib import Path

import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk

from tape_project import ROOT, editor_cursor


def choose_tracks(sources, name, *, with_position=False, at_cursor=False):
    try:
        tracks = json.loads((ROOT / "current.tape").read_text())["tracks"]
    except FileNotFoundError:
        tracks = [{"name": f"Track {index + 1}"} for index in range(4)]
    dialog = Gtk.Dialog(title="Send to TempTape", modal=True)
    dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Send", Gtk.ResponseType.OK)
    dialog.set_default_response(Gtk.ResponseType.OK)
    grid = Gtk.Grid(column_spacing=12, row_spacing=8, margin=14)
    dialog.get_content_area().add(grid)
    choices = []
    for index, source in enumerate(sources):
        label = Path(source).stem if len(sources) > 1 else name or Path(source).stem
        grid.attach(Gtk.Label(label=label, xalign=0), 0, index, 1, 1)
        choice = Gtk.ComboBoxText()
        for number, track in enumerate(tracks):
            choice.append(str(number), f"{number + 1} · {track['name']}")
        choice.append("new", "New track")
        choice.set_active_id(str(index) if index < len(tracks) else "new")
        grid.attach(choice, 1, index, 1, 1)
        choices.append(choice)
    placement = Gtk.ComboBoxText()
    placement.append("append", "Append to track")
    placement.append("cursor", "At cursor")
    placement.set_active_id("cursor" if at_cursor else "append")
    info = Gtk.Label(xalign=0, wrap=True)
    info.set_no_show_all(True)
    if with_position:
        grid.attach(Gtk.Label(label="Placement", xalign=0), 0, len(sources), 1, 1)
        grid.attach(placement, 1, len(sources), 1, 1)
    grid.attach(info, 0, len(sources)+1, 2, 1)
    dialog.show_all()
    while dialog.run() == Gtk.ResponseType.OK:
        destinations = []
        next_track = len(tracks)
        for choice in choices:
            selected = choice.get_active_id()
            destinations.append(next_track if selected == "new" else int(selected))
            next_track += selected == "new"
        if len(set(destinations)) == len(destinations):
            try:
                tick = editor_cursor() if with_position and placement.get_active_id()=="cursor" else None
            except (OSError, ValueError) as error:
                info.set_text(str(error))
                info.show()
                continue
            dialog.destroy()
            return (destinations, tick) if with_position else destinations
        info.set_text("Choose a separate track for each stem.")
        info.show()
    dialog.destroy()
    return None
