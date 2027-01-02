"""Temporaman's shared file chooser. Prints selected local paths separated by NULs."""

import json
import os
from pathlib import Path
import sys


STUDIO = Path(os.environ.get("TEMPORAMAN_MOBILE_HOME", "/srv/audacity-studio"))
FOLDERS = {
    name: Path(os.environ.get(f"ACID_{setting}_DIR") or STUDIO / name)
    for name, setting in (("imports", "IMPORT"), ("exports", "EXPORT"), ("projects", "PROJECT"))
}
OPTIONS = {
    "import": ("Import sample", "imports", ("wav", "mp3"), ""),
    "export": ("Export WAV", "exports", ("wav",), "TemporAcid.wav"),
    "open": ("Open TemporAcid project", "projects", ("tacid",), ""),
    "save": ("Save TemporAcid project", "projects", ("tacid",), "TemporAcid.tacid"),
}


def gtk_pick(title, directory, patterns, name, extension, *, filetypes=None, multiple=False, folder=False):
    import gi

    gi.require_version("Gtk", "3.0")
    from gi.repository import GLib, Gtk

    initialized, _ = Gtk.init_check()
    if not initialized:
        raise RuntimeError("GTK display unavailable")
    saving = bool(name)
    action = Gtk.FileChooserAction.SELECT_FOLDER if folder else (
        Gtk.FileChooserAction.SAVE if saving else Gtk.FileChooserAction.OPEN
    )
    dialog = Gtk.FileChooserDialog(title=title, action=action)
    dialog.add_buttons("_Cancel", Gtk.ResponseType.CANCEL, "_Save" if saving else "_Open", Gtk.ResponseType.ACCEPT)
    dialog.set_default_response(Gtk.ResponseType.ACCEPT)
    dialog.set_default_size(740, 500)
    dialog.set_keep_above(True)
    dialog.set_local_only(True)
    dialog.set_select_multiple(multiple)
    dialog.set_current_folder(str(directory))
    for shortcut in FOLDERS.values():
        if shortcut.is_dir():
            try:
                dialog.add_shortcut_folder(str(shortcut))
            except GLib.Error:
                pass
    filters = {}
    if not folder:
        groups = filetypes or [(" / ".join(kind.upper() for kind in patterns), patterns)]
        if not saving and not any("*" in kinds for _, kinds in groups):
            groups = [*groups, ("All files", ("*",))]
        for label, kinds in groups:
            file_filter = Gtk.FileFilter()
            file_filter.set_name(label)
            suffixes = tuple("." + kind.lower() for kind in kinds if kind != "*")
            filters[file_filter] = suffixes
            if "*" in kinds:
                file_filter.add_pattern("*")
            else:
                file_filter.add_custom(
                    Gtk.FileFilterFlags.FILENAME,
                    lambda info, supported: bool(info.filename and info.filename.lower().endswith(supported)),
                    suffixes,
                )
            dialog.add_filter(file_filter)
    if saving:
        dialog.set_current_name(name)
        dialog.set_do_overwrite_confirmation(True)

    try:
        while dialog.run() == Gtk.ResponseType.ACCEPT:
            if multiple:
                return dialog.get_filenames()
            selected = dialog.get_filename()
            if not selected:
                continue
            supported = tuple(suffix for group in filters.values() for suffix in group)
            if not saving or selected.lower().endswith(supported):
                return selected
            selected_filter = filters.get(dialog.get_filter(), ())
            if not filetypes or not Path(selected).suffix:
                selected += selected_filter[0] if selected_filter else extension
            else:
                return selected
            if not os.path.exists(selected):
                return selected
            confirm = Gtk.MessageDialog(
                transient_for=dialog, modal=True, message_type=Gtk.MessageType.QUESTION,
                buttons=Gtk.ButtonsType.YES_NO, text=f"Replace {Path(selected).name}?"
            )
            response = confirm.run()
            confirm.destroy()
            if response == Gtk.ResponseType.YES:
                return selected
        return [] if multiple else ""
    finally:
        dialog.destroy()


def tk_pick(title, directory, patterns, name, extension, *, filetypes=None, multiple=False, folder=False):
    import tkinter as tk
    from tkinter import filedialog, messagebox

    root = tk.Tk()
    root.withdraw()
    groups = filetypes or [("Supported files", patterns), ("All files", ("*",))]
    types = [(label, tuple("*" if kind == "*" else f"*.{kind}" for kind in kinds)) for label, kinds in groups]
    try:
        if folder:
            return filedialog.askdirectory(title=title, initialdir=directory, mustexist=True)
        if multiple:
            return filedialog.askopenfilenames(title=title, initialdir=directory, filetypes=types)
        if name:
            selected_type = tk.StringVar(value=groups[0][0])
            path = filedialog.asksaveasfilename(
                title=title, initialdir=directory, filetypes=types, initialfile=name, typevariable=selected_type,
                defaultextension="" if filetypes else extension
            )
            if path and filetypes and not Path(path).suffix:
                kinds = dict(groups).get(selected_type.get(), ())
                if kinds and kinds[0] != "*":
                    path += "." + kinds[0]
                    if os.path.exists(path) and not messagebox.askyesno(
                        title, f"Replace {Path(path).name}?", parent=root
                    ):
                        return ""
            return path
        return filedialog.askopenfilename(title=title, initialdir=directory, filetypes=types)
    finally:
        root.destroy()


def choose(title, directory, patterns, name="", extension="", **options):
    directory = Path(directory).expanduser().resolve()
    if not directory.is_dir():
        directory = Path.home()
    try:
        return gtk_pick(title, directory, patterns, name, extension, **options)
    except (ImportError, ValueError, RuntimeError):
        return tk_pick(title, directory, patterns, name, extension, **options)


def main(mode, current):
    title, folder, patterns, name = OPTIONS[mode]
    directory = FOLDERS[folder]
    if current and mode in ("open", "save"):
        directory = Path(current).resolve().parent
        if mode == "save":
            name = Path(current).name
    extension = "." + patterns[0]
    write_paths(choose(title, directory, patterns, name, extension))


def write_paths(selection):
    paths = [selection] if isinstance(selection, str) else selection
    for path in paths or [""]:
        sys.stdout.buffer.write(os.fsencode(path) + b"\0")


if __name__ == "__main__":
    if sys.argv[1] == "--request":
        write_paths(choose(**json.loads(sys.argv[2])))
    elif sys.argv[1] == "--browse":
        mode, title, directory, name, *patterns = sys.argv[2:]
        extension = "." + patterns[0] if name else ""
        write_paths(choose(title, directory, patterns, name, extension,
                           multiple=mode == "multi", folder=mode == "folder"))
    else:
        main(*sys.argv[1:])
