"""Search and choose a keyboard voicing."""

import tkinter as tk
from tkinter import ttk

from .music import CHORD_GROUPS, note_name, notes_label


def open_chord_library(parent, choice, root_note, on_choose):
    dialog = tk.Toplevel(parent)
    dialog.title("Chord Library")
    dialog.transient(parent)
    dialog.minsize(620, 340)
    dialog.geometry("690x500")

    panel = ttk.Frame(dialog, padding=12)
    panel.pack(fill="both", expand=True)
    root_names = [note_name(note) for note in range(128)]
    root_value = tk.StringVar(master=dialog, value=note_name(max(0, min(127, root_note))))
    root_row = ttk.Frame(panel)
    root_row.pack(fill="x", pady=(0, 8))
    ttk.Label(root_row, text="Root note").pack(side="left", padx=(0, 8))
    root_picker = ttk.Combobox(root_row, textvariable=root_value, values=root_names,
                               state="readonly", width=8)
    root_picker.pack(side="left")
    ttk.Label(panel, text="Search by name or symbol").pack(anchor="w")
    query = tk.StringVar(master=dialog)
    search = ttk.Entry(panel, textvariable=query)
    search.pack(fill="x", pady=(4, 10))

    results = ttk.Frame(panel)
    results.pack(fill="both", expand=True)
    tree = ttk.Treeview(results, columns=("symbol", "notes"), selectmode="browse")
    tree.heading("#0", text="Chord", anchor="w")
    tree.heading("symbol", text="Symbol", anchor="w")
    tree.heading("notes", text=f"Notes at {note_name(root_note)}", anchor="w")
    tree.column("#0", width=248, minwidth=195)
    tree.column("symbol", width=92, minwidth=75, stretch=False)
    tree.column("notes", width=290, minwidth=220)
    scrollbar = ttk.Scrollbar(results, command=tree.yview)
    tree.configure(yscrollcommand=scrollbar.set)
    scrollbar.pack(side="right", fill="y")
    tree.pack(side="left", fill="both", expand=True)

    actions = ttk.Frame(panel)
    actions.pack(fill="x", pady=(10, 0))
    ttk.Button(actions, text="Cancel", command=dialog.destroy).pack(side="right")
    choices = {}

    def choose(_event=None):
        selection = tree.selection()
        if selection and selection[0] in choices:
            selected = choices[selection[0]]
            dialog.destroy()
            on_choose(selected, root_names.index(root_value.get()))
        return "break"

    use = ttk.Button(actions, text="Use chord", command=choose)
    use.pack(side="right", padx=(0, 6))

    def selection_changed(_event=None):
        use.state(["!disabled"] if tree.selection() and tree.selection()[0] in choices else ["disabled"])

    def add_chord(group, name, symbol, notes, value):
        item = tree.insert(group, "end", text=name, values=(symbol, notes))
        choices[item] = value

    def populate(*_):
        root_note = root_names.index(root_value.get())
        tree.heading("notes", text=f"Notes at {note_name(root_note)}")
        selection = tree.selection()
        active = choices.get(selection[0], choice) if selection else choice
        tree.delete(*tree.get_children())
        choices.clear()
        terms = query.get().casefold().replace("♭", "b").replace("♯", "#").split()
        if all(term in "custom chord" for term in terms):
            add_chord("", "Custom Chord", "", "Choose your own notes", "Custom chord")
        for category, shapes in CHORD_GROUPS.items():
            matches = [
                (name, symbol, intervals) for name, symbol, intervals in shapes
                if all(term in f"{name} {symbol} {category}".casefold() for term in terms)
            ]
            if matches:
                group = tree.insert("", "end", text=category, open=True)
                for name, symbol, intervals in matches:
                    notes = notes_label(root_note + interval for interval in intervals
                                        if 0 <= root_note + interval <= 127)
                    add_chord(group, name, symbol, notes, f"Chord — {name}")
        selected = next((item for item, value in choices.items() if value == active),
                        next(iter(choices), ""))
        if selected:
            tree.selection_set(selected)
            tree.focus(selected)
            tree.see(selected)
        selection_changed()

    def double_click(event):
        if tree.identify_row(event.y) in choices:
            return choose()

    query.trace_add("write", populate)
    root_picker.bind("<<ComboboxSelected>>", populate)
    tree.bind("<<TreeviewSelect>>", selection_changed)
    tree.bind("<Double-1>", double_click)
    dialog.bind("<Return>", choose)
    dialog.bind("<Escape>", lambda _event: dialog.destroy())
    populate()
    dialog.wait_visibility()
    dialog.grab_set()
    search.focus_set()
    return dialog
