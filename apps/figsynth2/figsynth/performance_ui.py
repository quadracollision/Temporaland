"""Keyboard assignment editor; the player itself never invokes this renderer."""

import os
import queue
import threading
import tkinter as tk
from tkinter import ttk

from .audio_logic import PULSE_SINK, RATE
from .music import notes_label
from .performance import (KEYS, KeyboardBank, KeyboardPlayer, capture_sound,
                          parse_notes, render_assignment)


class KeyboardPanel(tk.Frame):
    def __init__(self, parent, app):
        super().__init__(parent, bg="#d7d7d7")
        self.app = app
        self.bank = KeyboardBank()
        self.player = KeyboardPlayer(PULSE_SINK)
        self.enabled = tk.BooleanVar(master=self, value=True)
        self.key = tk.StringVar(master=self, value="q")
        self.notes = tk.StringVar(master=self, value="C4 Eb4 G4")
        self.info = tk.StringVar(master=self, value="No keys assigned yet.")
        self.pressed, self.releases = set(), {}
        self.results = queue.Queue()
        self.busy = False
        self.closed = False

        row = tk.Frame(self, bg="#d7d7d7")
        row.pack(fill="x", padx=12, pady=10)
        tk.Checkbutton(row, text="Play assigned keys", variable=self.enabled,
                       bg="#d7d7d7", command=self.mode_changed).pack(side="left")
        tk.Button(row, text="Stop all", command=self.stop).pack(side="right")
        tk.Label(self, bg="#d7d7d7", anchor="w", justify="left",
                 text="Set a sound in Instrument, then render a note or chord onto a key.\n"
                      "Each press plays the saved sound to the end. Different keys can play together.").pack(fill="x", padx=16)

        editor = tk.LabelFrame(self, text="Assign the current sound", bg="#d7d7d7")
        editor.pack(fill="x", padx=12, pady=12)
        tk.Label(editor, text="Key", bg="#d7d7d7").grid(row=0, column=0, padx=6, pady=10)
        ttk.Combobox(editor, textvariable=self.key, values=list(KEYS), width=4,
                     state="readonly").grid(row=0, column=1)
        tk.Label(editor, text="Notes", bg="#d7d7d7").grid(row=0, column=2, padx=6)
        ttk.Entry(editor, textvariable=self.notes, width=36).grid(row=0, column=3, sticky="ew")
        tk.Button(editor, text="Use current notes", command=self.use_current).grid(row=0, column=4, padx=6)
        self.render_button = tk.Button(editor, text="Render & assign", command=self.assign)
        self.render_button.grid(row=0, column=5, padx=6)
        editor.columnconfigure(3, weight=1)
        tk.Label(editor, bg="#d7d7d7", anchor="w",
                 text="Examples: Q → C4 Eb4 G4 (chord), or Q → C4, W → Eb4, E → G4 (separate keys).").grid(
                     row=1, column=0, columnspan=6, sticky="w", padx=6, pady=(0, 8))

        area = tk.Frame(self, bg="#d7d7d7")
        area.pack(fill="both", expand=True, padx=12)
        self.table = ttk.Treeview(area, columns=("key", "notes", "sound", "length"),
                                  show="headings", selectmode="browse", height=10)
        for name, title, width in (("key", "Key", 60), ("notes", "Notes", 240),
                                   ("sound", "Captured sound", 260), ("length", "Length", 90)):
            self.table.heading(name, text=title)
            self.table.column(name, width=width, stretch=name in ("notes", "sound"))
        scroll = ttk.Scrollbar(area, orient="vertical", command=self.table.yview)
        self.table.configure(yscrollcommand=scroll.set)
        self.table.pack(side="left", fill="both", expand=True)
        scroll.pack(side="right", fill="y")
        self.table.bind("<<TreeviewSelect>>", self.selected)
        self.table.bind("<Double-1>", lambda _: self.play_selected())
        actions = tk.Frame(self, bg="#d7d7d7")
        actions.pack(fill="x", padx=12, pady=8)
        tk.Button(actions, text="Play selected", command=self.play_selected).pack(side="left")
        tk.Button(actions, text="Remove selected", command=self.remove).pack(side="left", padx=6)
        tk.Label(actions, textvariable=self.info, bg="#d7d7d7").pack(side="right")
        tk.Label(self, bg="#d7d7d7", anchor="w",
                 text="Assignments last for this session and stay unchanged when you edit the instrument. Render again to replace a key.").pack(
                     fill="x", padx=16, pady=(0, 10))
        app.tabs.bind("<<NotebookTabChanged>>", lambda _: self.mode_changed(), add="+")
        app.root.bind("<KeyRelease>", self.key_release, add="+")
        app.root.bind("<FocusOut>", lambda _: self.after_idle(self.check_focus), add="+")
        self.bind("<Destroy>", self.destroyed, add="+")
        self.poll_id = self.after(50, self.poll)

    def active(self):
        return not self.closed and self.enabled.get() and self.app.tabs.select() == str(self)

    def mode_changed(self):
        self.reset_keys()
        if self.active():
            # Warm the shared stream before the first key press.
            self.app.stop_audio()
            try:
                self.player.start()
            except OSError as error:
                self.app.status.set(f"Keyboard playback unavailable: {error}")
        else:
            self.player.close()

    def use_current(self):
        self.notes.set(notes_label(self.app.current_notes).replace(" + ", " "))

    def selected(self, _event=None):
        selected = self.table.selection()
        if selected:
            item = self.bank.assignments[selected[0]]
            self.key.set(item.key)
            self.notes.set(item.label)

    def assign(self):
        if self.busy:
            return
        try:
            key = self.key.get().lower()
            if key not in KEYS or len(key) != 1:
                raise ValueError("Choose a letter or number key.")
            notes = parse_notes(self.notes.get(), self.app.octave.get())
            snapshot = capture_sound(self.app)
            source = (os.path.basename(self.app.sample_path or "Sample")
                      if self.app.mode.get() == "sample" else self.app.genre.get())
        except (ValueError, tk.TclError) as error:
            self.app.status.set(str(error))
            return
        self.busy = True
        self.render_button.configure(state="disabled", text="Rendering…")
        self.app.status.set(f"Rendering {notes_label(notes)} for {key.upper()}…")
        def work():
            try:
                self.results.put((key, notes, source, render_assignment(snapshot, notes), None))
            except Exception as error:
                self.results.put((key, notes, source, None, str(error)))
        threading.Thread(target=work, daemon=True).start()

    def poll(self):
        if self.closed:
            return
        try:
            key, notes, source, audio, error = self.results.get_nowait()
        except queue.Empty:
            pass
        else:
            self.busy = False
            self.render_button.configure(state="normal", text="Render & assign")
            try:
                if error:
                    raise ValueError(error)
                item = self.bank.assign(key, notes, source, audio)
                values = (key.upper(), item.label, source, f"{len(item.audio)/RATE:.2f}s")
                if self.table.exists(key):
                    self.table.item(key, values=values)
                else:
                    self.table.insert("", "end", iid=key, values=values)
                self.table.selection_set(key)
                self.table.focus_set()
                self.update_info()
                self.app.status.set(f"{key.upper()} is ready: {item.label}. Press the key to play.")
            except ValueError as error:
                self.app.status.set(f"Could not assign sound: {error}")
        if self.player.error:
            self.app.status.set(self.player.error)
            self.player.error = None
        self.poll_id = self.after(50, self.poll)

    def trigger(self, key):
        item = self.bank.assignments.get(key)
        if item is None:
            self.app.status.set(f"{key.upper()} has no sound assigned.")
            return
        try:
            self.player.trigger(item)
            self.app.status.set(f"{key.upper()}: {item.label}")
        except OSError as error:
            self.app.status.set(f"Keyboard playback unavailable: {error}")

    def key_press(self, event):
        if not self.active():
            return False
        if event.state & (0x4 | 0x8 | 0x40 | 0x80):
            return False  # Leave Ctrl/Alt/Meta shortcuts alone.
        if event.widget.winfo_class() in ("Entry", "TEntry", "Spinbox", "TSpinbox", "TCombobox", "Text"):
            return False
        key = event.keysym.lower()
        if key == "escape":
            self.stop()
        elif len(key) == 1 and key in KEYS:
            release = self.releases.pop(key, None)
            if release:
                self.after_cancel(release)
            if key not in self.pressed:
                self.pressed.add(key)
                self.trigger(key)
        else:
            return False
        # Consume the performance key path, even when no sound is assigned.
        # It must never fall through into the render-on-keypress instrument.
        return True

    def key_release(self, event):
        key = event.keysym.lower()
        if key in self.pressed:
            pending = self.releases.pop(key, None)
            if pending:
                self.after_cancel(pending)
            def release():
                self.releases.pop(key, None)
                self.pressed.discard(key)
            self.releases[key] = self.after_idle(release)

    def check_focus(self):
        if not self.closed and self.app.root.focus_displayof() is None:
            self.reset_keys()

    def reset_keys(self):
        for pending in self.releases.values():
            self.after_cancel(pending)
        self.releases.clear()
        self.pressed.clear()

    def stop(self):
        self.player.mixer.stop()
        self.reset_keys()

    def play_selected(self):
        selected = self.table.selection()
        if selected:
            self.trigger(selected[0])
            self.table.focus_set()

    def remove(self):
        selected = self.table.selection()
        if selected:
            key = selected[0]
            self.stop()
            del self.bank.assignments[key]
            self.table.delete(key)
            self.update_info()

    def update_info(self):
        self.info.set(f"{len(self.bank.assignments)} keys · {self.bank.nbytes/1024/1024:.1f} MB")

    def destroyed(self, event):
        if event.widget is self and not self.closed:
            self.closed = True
            self.after_cancel(self.poll_id)
            self.reset_keys()
            self.player.close()
