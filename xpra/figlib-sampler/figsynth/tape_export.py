"""Choose an exact duration for a sound sent to TempTape."""
import math
import json
import os
from pathlib import Path
import tkinter as tk
from tkinter import messagebox, simpledialog, ttk


def project_bpm():
    root = Path(os.environ.get("TEMPORATAPE_HOME", Path.home() / ".local/share/temporatape"))
    try:
        project = json.loads((root / "current.tape").read_text())
    except FileNotFoundError:
        return 120
    bpm = float(project["bpm"])
    if not math.isfinite(bpm) or not 40 <= bpm <= 300:
        raise ValueError("TempTape's project tempo is invalid.")
    return bpm


def export_length(amount, unit, bpm):
    if unit == "Current sound":
        return None, None, None
    amount, bpm = float(amount), float(bpm)
    if not math.isfinite(amount) or amount <= 0:
        raise ValueError("Length must be greater than zero.")
    if not math.isfinite(bpm) or not 40 <= bpm <= 300:
        raise ValueError("BPM must be between 40 and 300.")
    beats = amount * 4 if unit == "Bars" else amount
    seconds = amount if unit == "Seconds" else beats * 60 / bpm
    if seconds > 7200:
        raise ValueError("Choose a length of up to two hours.")
    return seconds, bpm if unit != "Seconds" else None, beats if unit != "Seconds" else None


class TapeExportDialog(simpledialog.Dialog):
    def __init__(self, parent):
        self.tempo_job = None
        super().__init__(parent, title="Send to TempTape")

    def body(self, parent):
        self.amount = tk.StringVar(value="1")
        self.unit = tk.StringVar(value="Current sound")
        self.bpm = tk.StringVar()
        ttk.Label(parent, text="Length").grid(row=0, column=0, padx=5, pady=5)
        value = ttk.Entry(parent, textvariable=self.amount, width=10)
        value.grid(row=0, column=1, padx=5)
        units = ttk.Combobox(parent, textvariable=self.unit,
                             values=("Current sound", "Bars", "Beats", "Seconds"),
                             state="readonly", width=15)
        units.grid(row=0, column=2, padx=5)
        ttk.Label(parent, text="TempTape BPM").grid(row=1, column=0, padx=5, pady=5)
        ttk.Label(parent, textvariable=self.bpm).grid(row=1, column=1, padx=5)
        def update(*_):
            value.configure(state="disabled" if self.unit.get() == "Current sound" else "normal")
        units.bind("<<ComboboxSelected>>", update)
        update()
        self.refresh_tempo()
        return units

    def refresh_tempo(self):
        try:
            self.bpm.set(f"{project_bpm():g}")
        except (OSError, ValueError, KeyError, TypeError):
            self.bpm.set("Unavailable")
        self.tempo_job = self.after(500, self.refresh_tempo)

    def destroy(self):
        if self.tempo_job is not None:
            self.after_cancel(self.tempo_job)
            self.tempo_job = None
        super().destroy()

    def validate(self):
        try:
            bpm = project_bpm() if self.unit.get() in ("Bars", "Beats") else 120
            self.result = export_length(self.amount.get(), self.unit.get(), bpm)
            return True
        except (OSError, ValueError, KeyError, TypeError) as error:
            messagebox.showerror("Export length", str(error), parent=self)
            return False
