#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-only
"""On-demand native FM338 export dialog; the synthesizer remains a small C app."""
import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def rendered_files(meta, directory):
    names = meta["files"]
    if not names or any(Path(name).name != name for name in names):
        raise ValueError("Invalid rendered filenames")
    return [Path(directory) / name for name in names]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", type=Path, required=True)
    parser.add_argument("--renderer", required=True)
    parser.add_argument("--song", action="store_true")
    parser.add_argument("--patterns", action="store_true")
    parser.add_argument("--machine", default="Selected machine")
    args = parser.parse_args()
    from pathlib import Path as _Path
    _runtime = next((p / "libs/runtime" for p in _Path(__file__).resolve().parents
                     if (p / "libs/runtime/temporaman_paths.py").is_file()),
                    _Path("/usr/local/share/temporaman"))
    sys.path.insert(0,str(_runtime))
    from temporaman_paths import configure
    configure(__file__,apps=("temptape",))
    import gi
    gi.require_version("Gtk", "3.0")
    from gi.repository import Gtk, GLib

    class ExportDialog(Gtk.Dialog):
        def __init__(self, directory):
            super().__init__(title="FM338 → TempTape")
            self.directory = Path(directory)
            self.process = None
            self.stage = ""
            self.code = 2
            self.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Send to Tape", Gtk.ResponseType.OK)
            self.set_default_response(Gtk.ResponseType.OK)
            self.connect("response", self.respond)
            self.connect("delete-event", lambda *_: self.cancel() or True)
            grid = Gtk.Grid(column_spacing=12, row_spacing=10, margin=16)
            self.get_content_area().add(grid)
            self.source = Gtk.ComboBoxText()
            self.source.append("patterns", "Current patterns")
            self.source.append("song", "Full sequence")
            self.source.set_active_id("song" if args.song else "patterns")
            self.machines = Gtk.ComboBoxText()
            self.machines.append("all", "All machines")
            self.machines.append("selected", args.machine)
            self.machines.set_active_id("all")
            self.repeats = Gtk.SpinButton.new_with_range(1, 32, 1)
            self.repeats.set_value(1)
            self.stems = Gtk.CheckButton(label="Separate machine stems")
            self.stems.set_active(True)
            for row, (name, widget) in enumerate((("Source", self.source), ("Machines", self.machines),
                                                  ("Repeats", self.repeats))):
                grid.attach(Gtk.Label(label=name, xalign=0), 0, row, 1, 1)
                grid.attach(widget, 1, row, 1, 1)
            grid.attach(self.stems, 0, 3, 2, 1)
            self.info = Gtk.Label(xalign=0, wrap=True, max_width_chars=48)
            self.source.connect("changed", self.describe)
            self.machines.connect("changed", self.describe)
            grid.attach(self.info, 0, 4, 2, 1)
            self.progress = Gtk.ProgressBar(no_show_all=True)
            grid.attach(self.progress, 0, 5, 2, 1)
            self.controls = (self.source, self.machines, self.repeats, self.stems)
            self.describe()
            self.show_all()

        def describe(self, *_):
            self.info.set_text("All sequence bars, including recorded automation." if self.source.get_active_id() == "song"
                               else "One pattern cycle." if self.machines.get_active_id() == "selected"
                               else "One bar of the current patterns.")

        def cancel(self):
            if self.process and self.process.poll() is None:
                self.process.terminate()
                try:
                    self.process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    self.process.kill()
                    self.process.wait()
            self.code = 2
            Gtk.main_quit()
            return True

        def respond(self, _, response):
            if response != Gtk.ResponseType.OK:
                self.cancel()
                return
            if self.process:
                return
            command = [args.renderer, "--render-tape", str(args.snapshot), str(self.directory),
                       self.source.get_active_id(), self.machines.get_active_id(),
                       "stems" if self.stems.get_active() else "mix", str(self.repeats.get_value_as_int())]
            for widget in self.controls:
                widget.set_sensitive(False)
            self.set_response_sensitive(Gtk.ResponseType.OK, False)
            self.info.set_text("Rendering…")
            self.progress.show()
            self.start(command, "render")

        def start(self, command, stage):
            self.stage = stage
            self.stdout = (self.directory / "stdout").open("w+")
            self.stderr = (self.directory / "stderr").open("w+")
            try:
                self.process = subprocess.Popen(command, stdout=self.stdout, stderr=self.stderr)
            except OSError as error:
                self.stdout.close()
                self.stderr.close()
                self.fail(str(error))
                return
            GLib.timeout_add(100, self.poll)

        def fail(self, message):
            self.process = None
            self.progress.hide()
            self.info.set_text(message.strip() or "Export failed. Try again.")
            for widget in self.controls:
                widget.set_sensitive(True)
            self.set_response_sensitive(Gtk.ResponseType.OK, True)

        def poll(self):
            self.progress.pulse()
            code = self.process.poll()
            if code is None:
                return True
            self.stdout.seek(0)
            output = self.stdout.read()
            self.stderr.seek(0)
            error = self.stderr.read()
            self.stdout.close()
            self.stderr.close()
            self.process = None
            if code:
                self.fail(error)
            else:
                try:
                    meta = json.loads(output)
                    files = rendered_files(meta, self.directory)
                    sys.path.insert(0, os.environ.get("TEMPORATAPE_MODULE_DIR",
                                                       "/usr/local/share/temporaman/temporatape"))
                    from tape_destination import choose_tracks
                    from tape_project import send_files, editor_is_open
                    self.hide()
                    placement = choose_tracks(files, "FM338", with_position=True)
                    if placement is None:
                        self.code = 2
                        Gtk.main_quit()
                        return False
                    destinations, insert_tick = placement
                    send_files(files, "FM338", meta["bpm"], Fraction(meta["steps"], 4),
                               stems=meta["stems"], append_tracks=destinations, insert_tick=insert_tick)
                    launcher = os.environ.get("TEMPORATAPE_LAUNCHER", "/usr/local/libexec/audacity-studio-open-app")
                    if editor_is_open() and Path(launcher).is_file():
                        subprocess.Popen([launcher, "tape"], stdin=subprocess.DEVNULL,
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
                except (ValueError, KeyError, TypeError, OSError, ImportError, EOFError) as error:
                    self.show()
                    self.fail(str(error))
                    return False
                self.code = 0
                Gtk.main_quit()
            return False

    try:
        with tempfile.TemporaryDirectory(prefix="fm338-render-") as directory:
            dialog = ExportDialog(directory)
            Gtk.main()
            dialog.destroy()
            return dialog.code
    finally:
        args.snapshot.unlink(missing_ok=True)


if __name__ == "__main__":
    raise SystemExit(main())
