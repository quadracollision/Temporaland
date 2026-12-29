"""File browser for loading samples from the shared desktop."""

from pathlib import Path
import tkinter as tk
from tkinter import font, ttk
from .file_picker import shared_pick


AUDIO_SUFFIXES = {".wav", ".wave", ".flac", ".ogg", ".opus", ".aif", ".aiff", ".mp3", ".au", ".caf"}


def pick_sample(parent, directory, places):
    selected = shared_pick(title="Load a sample", initialdir=str(directory),
                           filetypes=(("Audio files", tuple("*" + suffix for suffix in sorted(AUDIO_SUFFIXES))),))
    if selected is not None:
        return selected
    dialog = tk.Toplevel(parent)
    dialog.title("Load a sample")
    dialog.transient(parent)
    dialog.geometry("850x520")
    dialog.minsize(580, 360)
    panel = ttk.Frame(dialog, padding=12)
    panel.pack(fill="both", expand=True)

    current = Path(directory)
    selected = None
    entries = []
    visible = {}
    location = tk.StringVar(master=dialog)
    query = tk.StringVar(master=dialog)
    all_files = tk.BooleanVar(master=dialog)
    status = tk.StringVar(master=dialog)

    def browse(folder):
        nonlocal current, entries
        try:
            entries = sorted(((item, item.is_dir()) for item in folder.iterdir()
                              if not item.name.startswith(".")),
                             key=lambda entry: (not entry[1], entry[0].name.casefold()))
        except OSError as error:
            status.set(error.strerror or str(error))
            return
        current = folder
        location.set(str(current))
        if query.get():
            query.set("")
        else:
            refresh()

    def visit_address(_event):
        try:
            target = current / Path(location.get().strip()).expanduser()
            if target.is_file():
                accept(target)
            else:
                browse(target.resolve())
        except (OSError, RuntimeError, ValueError) as error:
            status.set(str(error))
        return "break"

    navigation = ttk.Frame(panel)
    navigation.pack(fill="x", pady=(0, 8))
    for label, folder in places:
        folder = Path(folder)
        if folder.is_dir():
            ttk.Button(navigation, text=label, command=lambda path=folder: browse(path)).pack(side="left", padx=(0, 5))

    address_bar = ttk.Frame(panel)
    address_bar.pack(fill="x", pady=(0, 8))
    ttk.Button(address_bar, text="Up", width=5, command=lambda: browse(current.parent)).pack(side="left", padx=(0, 6))
    address = ttk.Entry(address_bar, textvariable=location)
    address.pack(side="left", fill="x", expand=True)
    address.bind("<Return>", visit_address)

    filter_bar = ttk.Frame(panel)
    filter_bar.pack(fill="x", pady=(0, 8))
    ttk.Label(filter_bar, text="Search").pack(side="left", padx=(0, 6))
    search = ttk.Entry(filter_bar, textvariable=query)
    search.pack(side="left", fill="x", expand=True)
    ttk.Checkbutton(filter_bar, text="Show all files", variable=all_files).pack(side="left", padx=(10, 0))

    results = ttk.Frame(panel)
    results.pack(fill="both", expand=True)
    tree = ttk.Treeview(results, show="headings", columns=("name", "kind"), selectmode="browse")
    tree.heading("name", text="Name", anchor="w")
    tree.heading("kind", text="Type", anchor="w")
    tree.column("name", width=690, minwidth=290)
    tree.column("kind", width=87, stretch=False)
    name_font = font.nametofont("TkDefaultFont")
    vertical = ttk.Scrollbar(results, command=tree.yview)
    horizontal = ttk.Scrollbar(results, orient="horizontal", command=tree.xview)
    tree.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
    results.rowconfigure(0, weight=1)
    results.columnconfigure(0, weight=1)
    tree.grid(row=0, column=0, sticky="nsew")
    vertical.grid(row=0, column=1, sticky="ns")
    horizontal.grid(row=1, column=0, sticky="ew")

    actions = ttk.Frame(panel)
    actions.pack(fill="x", pady=(8, 0))
    ttk.Button(actions, text="Cancel", command=dialog.destroy).pack(side="right")
    open_button = ttk.Button(actions, text="Open", command=lambda: open_selection())
    open_button.pack(side="right", padx=(0, 6))
    ttk.Label(actions, textvariable=status).pack(side="left")

    def refresh(*_):
        tree.delete(*tree.get_children())
        visible.clear()
        terms = query.get().casefold().split()
        for item, is_dir in entries:
            suffix = item.suffix.lower()
            if ((is_dir or all_files.get() or suffix in AUDIO_SUFFIXES)
                    and all(term in item.name.casefold() for term in terms)):
                row = tree.insert("", "end", values=(item.name, "Folder" if is_dir else suffix.lstrip(".").upper()))
                visible[row] = (item, is_dir)
        longest = max((item.name for item, _ in visible.values()), key=len, default="")
        tree.column("name", width=max(690, 24 + name_font.measure(longest)))
        first = next(iter(visible), None)
        if first:
            tree.selection_set(first)
            tree.focus(first)
        open_button.state(["!disabled"] if first else ["disabled"])
        status.set(f"{len(visible)} items" if visible else "No matching files")

    def accept(item):
        nonlocal selected
        selected = str(item)
        dialog.destroy()

    def open_selection(_event=None):
        rows = tree.selection()
        if rows:
            item, is_dir = visible[rows[0]]
            if is_dir:
                browse(item)
            elif item.is_file():
                accept(item)
            else:
                status.set("This file is no longer available.")
        return "break"

    def open_clicked(event):
        row = tree.identify_row(event.y)
        if row in visible:
            tree.selection_set(row)
            open_selection()
        return "break"

    query.trace_add("write", refresh)
    all_files.trace_add("write", refresh)
    tree.bind("<Double-1>", open_clicked)
    tree.bind("<Return>", open_selection)
    search.bind("<Return>", open_selection)
    search.bind("<Down>", lambda _event: tree.focus_set())
    dialog.bind("<Escape>", lambda _event: dialog.destroy())
    browse(current)
    dialog.wait_visibility()
    dialog.grab_set()
    search.focus_set()
    dialog.wait_window()
    return selected
