"""Vintage Obscura track browser and download selection."""

import queue
import random
import sqlite3
import threading
import tkinter as tk
from tkinter import ttk

from temporaman_vintage_cache import TrackCache
from temporaman_vintage_feed import FEED_LABELS, fetch_feed, fetch_flair
from temporaman_vintage_player import VintagePlayer


ALL_FLAIRS = "All flairs"


class VintageBrowser(ttk.Frame):
    def __init__(self, parent, downloader, ytdlp, cookies, validate):
        super().__init__(parent, padding=(14, 14, 6, 14))
        self.downloader = downloader
        self.validate = validate
        self.source = None
        self.cursor = None
        self.flair_cursors = {}
        self.tracks = []
        self.cache = None
        self.showing_saved = False
        self.filtered = []
        self.loading = False
        self.prefetch_remaining = 0
        self.events = queue.SimpleQueue()
        self.shuffle_played = set()
        self.search = tk.StringVar()
        self.filter = tk.StringVar(value=ALL_FLAIRS)
        self.feed_status = tk.StringVar(value="Loading tracks…")
        self.autoplay = tk.BooleanVar(value=False)
        self.shuffle = tk.BooleanVar(value=False)

        header = ttk.Frame(self)
        header.pack(fill="x", pady=(0, 8))
        ttk.Label(header, text="r/VintageObscura", font=("TkDefaultFont", 14, "bold")).pack(side="left")
        self.reload_button = ttk.Button(header, text="Refresh", command=self.refresh)
        self.reload_button.pack(side="right")
        top = ttk.Frame(self)
        top.pack(fill="x", pady=(0, 6))
        ttk.Label(top, text="Search loaded tracks").pack(side="left", padx=(0, 5))
        ttk.Entry(top, textvariable=self.search).pack(side="left", fill="x", expand=True)
        self.filter_box = ttk.Combobox(top, textvariable=self.filter, values=(ALL_FLAIRS,), state="disabled", width=18)
        self.filter_box.pack(side="right", padx=(8, 0))

        listing = ttk.Frame(self)
        listing.pack(fill="both", expand=True)
        self.list = tk.Listbox(listing, exportselection=False, activestyle="dotbox", height=16, width=38)
        vertical = ttk.Scrollbar(listing, command=self.scroll)
        horizontal = ttk.Scrollbar(listing, orient="horizontal", command=self.list.xview)
        self.list.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
        listing.rowconfigure(0, weight=1)
        listing.columnconfigure(0, weight=1)
        self.list.grid(row=0, column=0, sticky="nsew")
        vertical.grid(row=0, column=1, sticky="ns")
        horizontal.grid(row=1, column=0, sticky="ew")
        self.list.bind("<<ListboxSelect>>", self.choose)
        self.list.bind("<Double-1>", self.preview_selected)
        self.list.bind("<Return>", self.preview_selected)
        for event in ("<MouseWheel>", "<Button-4>", "<Button-5>", "<End>", "<Next>", "<Down>"):
            self.list.bind(event, lambda _event: self.after_idle(self.load_at_bottom))
        self.search.trace_add("write", self.display)
        self.filter.trace_add("write", self.display)

        self.player = VintagePlayer(self, downloader, ytdlp, cookies, self.play_requested, self.track_ended)
        self.player.pack(fill="x")
        ttk.Checkbutton(self.player.controls, text="Autoplay", variable=self.autoplay,
                        command=self.save_playback_settings).pack(side="left", padx=(0, 6))
        self.shuffle_button = ttk.Checkbutton(self.player.controls, text="Shuffle", variable=self.shuffle,
                                              command=self.toggle_shuffle)
        self.shuffle_button.state(["disabled"])
        self.shuffle_button.pack(side="left")
        self.more_button = ttk.Button(self.player.controls, text="More tracks",
                                      command=lambda: self.refresh(True), state="disabled")
        self.more_button.pack(side="right")
        ttk.Label(self, textvariable=self.feed_status).pack(anchor="w")
        self.poll_job = self.after(100, self.poll)

    def scroll(self, *args):
        self.list.yview(*args)
        self.after_idle(self.load_at_bottom)

    def load_at_bottom(self):
        if self.can_load_more() and self.filtered and self.list.yview()[1] >= .99:
            self.refresh(True)

    def can_load_more(self):
        flair = self.filter.get()
        if flair != ALL_FLAIRS:
            return flair not in self.flair_cursors or self.flair_cursors[flair] is not None
        return bool(self.cursor)

    def update_more_button(self):
        filtered = self.filter.get() != ALL_FLAIRS
        self.more_button.configure(text="More in this flair" if filtered else "More tracks")
        self.more_button.state(["!disabled"] if self.can_load_more() and not self.loading else ["disabled"])

    def open_feed(self):
        try:
            self.cache = TrackCache()
            self.tracks, feeds = self.cache.read()
            self.flair_cursors = self.cache.flair_cursors()
            autoplay, shuffle = self.cache.playback_settings()
            self.autoplay.set(autoplay)
            self.shuffle.set(shuffle)
        except (OSError, sqlite3.Error, ValueError) as error:
            self.cache = None
            self.downloader.write_log(f"Could not open the local track database. {error}\n")
        else:
            if self.tracks:
                self.source, self.cursor = next(iter(feeds.items()), (None, None))
                self.showing_saved = True
                self.update_flairs()
                return
        self.refresh()

    def refresh(self, more=False):
        if self.loading or (more and not self.can_load_more()):
            return
        self.loading = True
        if not more:
            self.prefetch_remaining = 2 if not self.tracks else 0
        self.reload_button.state(["disabled"])
        self.more_button.state(["disabled"])
        self.feed_status.set("Loading older tracks…" if more else "Loading tracks…")
        source, cursor = (self.source, self.cursor) if more else ("reddit", None)
        flair = self.filter.get() if more and self.filter.get() != ALL_FLAIRS else ""
        flair_cursor = self.flair_cursors.get(flair)

        def load():
            if flair:
                try:
                    tracks, next_cursor = fetch_flair(flair, flair_cursor, self.validate)
                    self.events.put(("archive", tracks, next_cursor, more, flair))
                except (OSError, ValueError, KeyError, TypeError) as error:
                    self.events.put((None, str(error), None, more, flair))
                return
            choices = (source,) if more else ("reddit", "archive", "radio")
            for used in choices:
                try:
                    tracks, next_cursor = fetch_feed(used, cursor, self.validate)
                    if tracks or more or used == choices[-1]:
                        self.events.put((used, tracks, next_cursor, more, ""))
                        return
                except (OSError, ValueError, KeyError, TypeError) as error:
                    if used == choices[-1]:
                        self.events.put((None, str(error), None, more, ""))

        threading.Thread(target=load, daemon=True).start()

    def display(self, *_, preserve=False):
        top = self.list.nearest(0) if preserve else 0
        selection = self.list.curselection() if preserve else ()
        selected = self.filtered[selection[0]].video if selection else None
        query = self.search.get().casefold().split()
        tag = self.filter.get()
        self.filtered = [track for track in self.tracks
                         if (tag == ALL_FLAIRS or tag == track.flair)
                         and all(word in track.title.casefold() for word in query)]
        self.list.delete(0, "end")
        for index, track in enumerate(self.filtered):
            self.list.insert("end", track.title)
            if track.video == selected:
                self.list.selection_set(index)
        if self.filtered and top:
            self.list.yview(top)
        if self.source or self.showing_saved:
            label = "Local library" if self.showing_saved else FEED_LABELS[self.source]
            if self.source == "radio" and not any(track.flair for track in self.tracks):
                label += " · Reddit flairs unavailable"
            count = f"{len(self.filtered)} of {len(self.tracks)}" if len(self.filtered) != len(self.tracks) else str(len(self.tracks))
            self.feed_status.set(f"{count} tracks loaded · {label}")
        self.update_more_button()
        self.shuffle_button.state(["!disabled"] if self.filtered or self.shuffle.get() else ["disabled"])

    def update_flairs(self, *, preserve=False):
        flairs = {track.flair for track in self.tracks if track.flair}
        options = (ALL_FLAIRS, *sorted(flairs, key=str.casefold))
        self.filter_box.configure(values=options, state="readonly" if flairs else "disabled")
        if self.filter.get() not in options:
            self.filter.set(ALL_FLAIRS)
        else:
            self.display(preserve=preserve)

    def choose(self, _event=None):
        choice = self.list.curselection()
        if choice and choice[0] < len(self.filtered):
            self.downloader.url.delete(0, "end")
            self.downloader.url.insert(0, self.filtered[choice[0]].video)

    def save_playback_settings(self):
        if self.cache is None:
            return
        try:
            self.cache.save_playback_settings(self.autoplay.get(), self.shuffle.get())
        except (OSError, sqlite3.Error) as error:
            self.downloader.write_log(f"Could not save playback settings. {error}\n")

    def toggle_shuffle(self):
        self.save_playback_settings()
        self.shuffle_played.clear()
        if self.shuffle.get() and self.filtered and self.player.job is None and self.player.resolver is None:
            self.play_index(random.randrange(len(self.filtered)))

    def play_requested(self):
        self.shuffle_played.clear()
        if self.shuffle.get() and self.filtered and not self.downloader.url.get().strip():
            self.play_index(random.randrange(len(self.filtered)))
        else:
            self.player.preview()

    def preview_selected(self, _event=None):
        self.choose()
        self.play_requested()
        return "break"

    def play_index(self, index):
        self.list.selection_clear(0, "end")
        self.list.selection_set(index)
        self.list.activate(index)
        self.list.see(index)
        self.choose()
        self.player.preview()

    def track_ended(self, url):
        if not (self.autoplay.get() or self.shuffle.get()):
            return
        current = next((i for i, track in enumerate(self.filtered) if track.video == url), None)
        if current is None:
            return
        if self.shuffle.get():
            self.shuffle_played.add(url)
            remaining = [i for i, track in enumerate(self.filtered) if track.video not in self.shuffle_played]
            if remaining:
                self.play_index(random.choice(remaining))
                return
        elif current + 1 < len(self.filtered):
            self.play_index(current + 1)
            return
        self.player.preview_status.set("End of list.")

    def close(self):
        self.after_cancel(self.poll_job)
        self.player.stop_preview()

    def poll(self):
        try:
            source, result, cursor, more, flair = self.events.get_nowait()
        except queue.Empty:
            pass
        else:
            self.loading = False
            self.reload_button.state(["!disabled"])
            if source is None:
                self.prefetch_remaining = 0
                self.feed_status.set(f"Could not refresh the feed. {result}")
            else:
                if flair:
                    self.flair_cursors[flair] = cursor
                else:
                    if more and cursor == self.cursor:
                        cursor = None
                    self.source, self.cursor = source, cursor
                    self.showing_saved = False
                try:
                    if self.cache is not None:
                        self.cache.save_page(f"flair:{flair}" if flair else source, cursor, result, more=more)
                        self.tracks, feeds = self.cache.read()
                        if not flair:
                            self.cursor = feeds[source]
                except (OSError, sqlite3.Error, ValueError) as error:
                    self.cache = None
                    self.downloader.write_log(f"Could not save tracks to the local database. {error}\n")
                if self.cache is None:
                    tracks = self.tracks + result if more else result + self.tracks
                    unique = {}
                    for track in tracks:
                        unique.setdefault(track.video, track)
                    self.tracks = list(unique.values())
                self.update_flairs(preserve=more)
                if flair and self.filter.get() == flair and not any(track.flair == flair for track in result):
                    self.feed_status.set(f"No {flair} tracks on this page. Try More in this flair." if cursor else
                                         f"No older {flair} tracks found.")
            self.update_more_button()
            if not flair and self.filter.get() == ALL_FLAIRS and self.cursor and self.prefetch_remaining:
                self.prefetch_remaining -= 1
                self.refresh(True)
        self.player.poll()
        self.poll_job = self.after(100, self.poll)
