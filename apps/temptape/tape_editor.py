#!/usr/bin/python3
"""TempTape desktop editor."""

# Shared source helpers are also installed under /usr/local/share/temporaman.
from pathlib import Path as _BootstrapPath
import sys as _bootstrap_sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in _BootstrapPath(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                _BootstrapPath("/usr/local/share/temporaman"))
_bootstrap_sys.path.insert(0, str(_runtime))
from temporaman_paths import configure as _configure_paths
_configure_paths(__file__, apps=())

from dataclasses import asdict, replace
from fractions import Fraction
import fcntl
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_foreign("cairo")
from gi.repository import Gdk, GLib, Gtk
import soundfile as sf

from tape_lane_edit import move_points, replace_points, slice_points, split_points
from tape_audio import Transport
from tape_automation import AutomationCache, catalog, from_fraction, new_lane, to_fraction
from tape_project import AUDIO, BAR, INBOX, RATE, ROOT, TICKS, Clip, Tape, Track, atomic_path, write_json
from tape_waveform import Waveforms
from tape_multiselect import MultiSelection

ROW, RULER, HEADER, LANE_HEIGHT = 65, 29, 135, 53
ICON_PATH = Path(os.environ.get("TEMPORAMAN_ICON_DIR", "/usr/local/share/icons"))/'temporaman-tape.png'
GRID_DIVISIONS = (1, 2, 4, 8, 16, 32, 64, 128, 256)


class Editor(MultiSelection):
    def __init__(self):
        self.tape = Tape()
        self.autosave = ROOT / "current.tape"
        self.project = None
        self.selected = self.drag = self.transport = None
        self.init_multi_selection()
        self.history = []
        self.selection = self.range_anchor = self.range_move = None
        self.drag_pointer = None
        self.lane_drag = None
        self.active_lane = self.lane_selection = self.lane_range_drag = None
        self.lane_clipboard = None
        self.show_lanes = True
        self.automation = AutomationCache()
        self.clipboard = []
        self.processing = False
        self.pending_playback = False
        self.track, self.cursor = 0, 0
        self.scale, self.grid_ticks = 136 / BAR, TICKS
        self.zoom_offset = None
        self.waveforms = Waveforms()
        self.inputs = {}
        self.record_settings = ROOT / "inputs.json"
        try:
            self.offsets = json.loads(self.record_settings.read_text())
        except (OSError, ValueError):
            self.offsets = {}
        self.window = Gtk.Window(title="TempTape")
        if ICON_PATH.is_file():
            self.window.set_icon_from_file(str(ICON_PATH))
        self.window.set_default_size(1050, 510)
        self.window.connect("delete-event", self.close)
        self.space_held = False
        self.window.connect("key-press-event", self.key)
        self.window.connect("key-release-event", self.key_release)
        self.window.connect("focus-out-event", self.reset_space)
        self.transport_keys = Gtk.AccelGroup()
        self.window.add_accel_group(self.transport_keys)
        self.transport_keys.connect(Gdk.KEY_space, Gdk.ModifierType(0), Gtk.AccelFlags.VISIBLE,
                                    lambda *_: self.space_toggle())
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.window.add(box)
        self.tools = Gtk.Box(spacing=5, margin=6)
        self.edit = Gtk.Box(spacing=5, margin_start=6, margin_end=6, margin_bottom=6)
        self.timeline_tools = Gtk.Box(spacing=5, margin_start=6, margin_end=6, margin_bottom=6)
        box.pack_start(self.tools, False, False, 0)
        box.pack_start(self.edit, False, False, 0)
        box.pack_start(self.timeline_tools, False, False, 0)
        for label, action in (("New", self.new), ("Open", self.open), ("Save as", self.save),
                              ("Play / Stop", self.play), ("Record", self.record), ("Input", self.input_dialog),
                              ("Import", self.pick_audio), ("Export", self.export), ("Add FX lane", self.add_lane)):
            self.button(self.tools, label, action)
        self.metronome = Gtk.CheckButton(label="Click")
        self.tools.pack_start(self.metronome, False, False, 0)
        lanes = Gtk.CheckButton(label="Lanes")
        lanes.set_active(True)
        lanes.connect("toggled", self.toggle_lanes)
        self.tools.pack_start(lanes, False, False, 0)
        self.lanes_toggle = lanes
        self.tools.pack_start(Gtk.Label(label="BPM"), False, False, 0)
        self.tempo = Gtk.SpinButton.new_with_range(40, 300, 1)
        self.tempo.set_value(120)
        self.tempo.connect("value-changed", self.set_tempo)
        self.tools.pack_start(self.tempo, False, False, 0)
        self.grid_controls()
        for label, action in (("Undo", self.undo), ("Split", self.split), ("Duplicate", self.duplicate),
                              ("Delete", self.delete), ("Join", self.join), ("PeteShift", self.peteshift), ("Fit bars", self.fit_bars), ("Fades", self.fades), ("Add track", self.add_track)):
            self.button(self.edit, label, action)
        self.button(self.timeline_tools, "− Zoom", lambda: self.zoom(.8))
        self.button(self.timeline_tools, "+ Zoom", lambda: self.zoom(1.25))
        self.select_tool = Gtk.ToggleButton(label="Select range")
        self.select_tool.set_tooltip_text("Drag to highlight audio. Shift-drag also selects.")
        self.timeline_tools.pack_start(self.select_tool, False, False, 0)
        self.edit_controls()
        for label, tooltip, end in (("<", "Go to timeline start", False),
                                    (">", "Go to the last clip's end", True)):
            button = Gtk.Button(label=label)
            button.set_tooltip_text(tooltip)
            button.connect("clicked", lambda _, finish=end: self.jump_boundary(finish))
            self.timeline_tools.pack_start(button, False, False, 0)
        self.scroll = Gtk.ScrolledWindow()
        self.scroll.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        self.scroll.set_overlay_scrolling(False)
        timeline = Gtk.Overlay()
        timeline.add(self.scroll)
        box.pack_start(timeline, True, True, 0)
        self.track_headers = Gtk.DrawingArea(halign=Gtk.Align.START, valign=Gtk.Align.FILL)
        self.track_headers.set_size_request(HEADER, -1)
        self.track_headers.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.SCROLL_MASK |
                                      Gdk.EventMask.SMOOTH_SCROLL_MASK)
        timeline.add_overlay(self.track_headers)
        self.track_headers.connect("draw", self.draw_headers)
        self.track_headers.connect("button-press-event", self.press_header)
        self.track_headers.connect("scroll-event", self.scroll_headers)
        self.scroll.get_vadjustment().connect("value-changed", lambda _: self.track_headers.queue_draw())
        def fit_headers(*_):
            scrollbar = self.scroll.get_hscrollbar()
            self.track_headers.set_margin_bottom(scrollbar.get_allocated_height() if scrollbar.get_child_visible() else 0)
        self.scroll.connect("size-allocate", fit_headers)
        self.canvas = Gtk.DrawingArea()
        self.canvas.set_can_focus(True)
        self.scroll.add(self.canvas)
        self.canvas.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK |
                               Gdk.EventMask.POINTER_MOTION_MASK | Gdk.EventMask.SCROLL_MASK |
                               Gdk.EventMask.SMOOTH_SCROLL_MASK)
        self.canvas.connect("draw", self.draw)
        self.canvas.connect("scroll-event", self.scroll_timeline)
        self.canvas.connect("button-press-event", self.press)
        self.canvas.connect("motion-notify-event", self.motion)
        self.canvas.connect("button-release-event", self.release)
        self.canvas.drag_dest_set(Gtk.DestDefaults.ALL, [], Gdk.DragAction.COPY)
        self.canvas.drag_dest_add_uri_targets()
        self.canvas.connect("drag-data-received", self.drop)
        self.status = Gtk.Label(xalign=0, margin=7)
        box.pack_end(self.status, False, False, 0)
        self.input_name = self.offsets.get("last")
        if self.autosave.exists():
            try:
                self.tape.restore(json.loads(self.autosave.read_text()))
                self.tempo.set_value(self.tape.bpm)
            except (OSError, ValueError, KeyError, TypeError, RuntimeError) as error:
                self.message(str(error))
        self.resize()
        GLib.timeout_add(200, self.incoming)
        GLib.timeout_add(35, self.update_transport)
        GLib.timeout_add(30, self.scroll_drag)

    def button(self, box, title, action):
        button = Gtk.Button(label=title)
        button.connect("clicked", lambda *_: action())
        box.pack_start(button, False, False, 0)

    def grid_controls(self):
        self.snap = Gtk.CheckButton(label="Snap")
        self.snap.set_active(True)
        self.snap.set_tooltip_text("G toggles snap. Hold Alt to bypass it while editing.")
        self.grid = Gtk.ComboBoxText()
        self.grid.set_tooltip_text("Grid division and left/right arrow step")
        for division in GRID_DIVISIONS:
            self.grid.append(str(BAR // division), "Bar" if division == 1 else f"1/{division}")
        self.grid.set_active_id(str(self.grid_ticks))
        self.grid_finer = Gtk.Button(label="−")
        self.grid_finer.set_tooltip_text("Finer grid")
        self.grid_finer.connect("clicked", lambda _: self.grid.set_active(self.grid.get_active() + 1))
        self.grid_coarser = Gtk.Button(label="+")
        self.grid_coarser.set_tooltip_text("Coarser grid")
        self.grid_coarser.connect("clicked", lambda _: self.grid.set_active(self.grid.get_active() - 1))
        self.grid.connect("changed", self.set_grid)
        for control in (self.snap, self.grid_finer, self.grid, self.grid_coarser):
            self.timeline_tools.pack_start(control, False, False, 0)

    def set_grid(self, control):
        index = control.get_active()
        self.grid_ticks = BAR // GRID_DIVISIONS[index]
        self.grid_finer.set_sensitive(index < len(GRID_DIVISIONS) - 1)
        self.grid_coarser.set_sensitive(index > 0)
        self.canvas.queue_draw()

    def edit_controls(self):
        button = Gtk.MenuButton(label="Edit")
        menu = Gtk.Menu()
        shortcuts = Gtk.AccelGroup()
        self.window.add_accel_group(shortcuts)
        for label, key, action in (("Cut", "x", self.cut), ("Copy", "c", self.copy), ("Paste", "v", self.paste),
                                   ("Split", "i", self.split), ("Join", "j", self.join)):
            item = Gtk.MenuItem(label=label)
            item.connect("activate", lambda _, fn=action: fn())
            item.add_accelerator("activate", shortcuts, Gdk.keyval_from_name(key),
                                 Gdk.ModifierType.CONTROL_MASK, Gtk.AccelFlags.VISIBLE)
            menu.append(item)
        menu.show_all()
        button.set_popup(menu)
        self.edit.pack_start(button, False, False, 0)

    def message(self, text):
        self.status.set_text(text)

    def resize(self):
        end = max((self.tape.end_tick(c) for c in self.tape.clips), default=0)
        for track in self.tape.tracks:
            for lane in track.lanes:
                end = max(end, lane.points[-1][0] if lane.points else 0)
        bars = max(16, math.ceil(max(end, self.cursor) / BAR) + 2)
        self.canvas.set_size_request(HEADER + round(bars * BAR * self.scale), self.track_top(len(self.tape.tracks)))
        self.canvas.queue_draw()

    def checkpoint(self):
        self.history.append(self.tape.document())
        del self.history[:-64]

    def changed(self):
        self.tape.wet_clips.clear()
        self.tape.wet_tracks.clear()
        self.resize()
        try:
            write_json(self.autosave, self.tape.document())
            return True
        except OSError as error:
            self.message(f"Could not autosave: {error}")
            return False

    def available(self):
        if self.processing:
            self.message("Wait for the audio edit to finish.")
            return False
        if self.transport:
            self.message("Stop playback to edit.")
            return False
        return True

    def undo(self):
        if self.available() and self.history:
            self.tape.restore(self.history.pop())
            self.clear_group()
            self.active_lane = self.lane_selection = None
            self.selected = self.selection = None
            self.track = min(self.track, len(self.tape.tracks) - 1)
            self.tempo.set_value(self.tape.bpm)
            self.changed()

    def set_tempo(self, control):
        bpm = control.get_value_as_int()
        if bpm == self.tape.bpm:
            return
        if not self.available():
            control.set_value(self.tape.bpm)
            return
        self.checkpoint()
        for clip in self.tape.clips:
            clip.span = 0
        self.tape.bpm = bpm
        self.changed()

    def zoom(self, amount, anchor=None):
        scale = min(.4, max(.012, self.scale * amount))
        if scale == self.scale:
            return
        if anchor is not None:
            adjustment = self.scroll.get_hadjustment()
            visible_x = anchor - adjustment.get_value()
            offset = adjustment.get_value() if self.zoom_offset is None else self.zoom_offset
            tick = max(0, (offset + visible_x - HEADER) / self.scale)
            if self.zoom_offset is None:
                GLib.idle_add(self.apply_zoom_offset)
            self.zoom_offset = max(0, HEADER + tick * scale - visible_x)
        self.scale = scale
        self.resize()

    def apply_zoom_offset(self):
        self.scroll.get_hadjustment().set_value(self.zoom_offset)
        self.zoom_offset = None

    def scroll_timeline(self, _, event):
        if event.direction == Gdk.ScrollDirection.SMOOTH:
            valid, dx, dy = event.get_scroll_deltas()
            if not valid or abs(dx) > abs(dy) or not dy:
                return False
        elif event.direction in (Gdk.ScrollDirection.UP, Gdk.ScrollDirection.DOWN):
            dy = -1 if event.direction == Gdk.ScrollDirection.UP else 1
        else:
            return False
        if event.state & Gdk.ModifierType.SHIFT_MASK:
            adjustment = self.scroll.get_vadjustment()
            adjustment.set_value(adjustment.get_value() + dy * adjustment.get_step_increment())
        elif not (self.drag or self.group_drag or self.range_anchor or self.range_move or self.lane_drag or self.lane_range_drag):
            self.zoom(1.25 ** -max(-4, min(4, dy)), event.x)
        return True

    def x(self, tick):
        return HEADER + tick * self.scale

    def at(self, x, state=0):
        tick = max(0, round((x - HEADER) / self.scale))
        if self.snap.get_active() and not state & Gdk.ModifierType.MOD1_MASK:
            return round(tick / self.grid_ticks) * self.grid_ticks
        return tick

    def clip_at(self, x):
        return next((clip for clip in reversed(self.tape.clips)
                     if clip.track == self.track and self.x(clip.tick) <= x < self.x(self.tape.end_tick(clip))), None)

    @staticmethod
    def lane_height(lane):
        return 23 if lane.collapsed else LANE_HEIGHT

    def lane_rows(self, index):
        top = self.track_top(index) + ROW
        for lane in self.tape.tracks[index].lanes:
            yield lane, top
            top += self.lane_height(lane)

    def track_top(self, index):
        height = RULER + ROW * index
        if self.show_lanes:
            height += sum(self.lane_height(lane) for track in self.tape.tracks[:index] for lane in track.lanes)
        return height

    def row(self, y):
        bottom = RULER
        for index, track in enumerate(self.tape.tracks):
            bottom += ROW + (sum(self.lane_height(lane) for lane in track.lanes) if self.show_lanes else 0)
            if y < bottom:
                return index
        return len(self.tape.tracks) - 1

    def toggle_lanes(self, control):
        self.show_lanes = control.get_active()
        self.resize()

    def add_lane(self):
        if not self.available():
            return
        try:
            available = catalog()
        except (ImportError, RuntimeError, ValueError) as error:
            self.message(f"Could not load FigLib: {error}")
            return
        if not available:
            self.message("No automatable FigLib effects were found.")
            return
        track = self.tape.tracks[self.track]
        dialog = Gtk.Dialog(title=f"Add FX lane to {track.name}", transient_for=self.window)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Add lane", Gtk.ResponseType.OK)
        row = dialog.get_content_area()
        effect, parameter = Gtk.ComboBoxText(), Gtk.ComboBoxText()
        smooth = Gtk.CheckButton(label="Smooth changes")
        smooth.set_active(True)
        for ident, (label, _) in sorted(available.items(), key=lambda entry: entry[1][0].casefold()):
            effect.append(ident, label)
        def parameters(*_):
            parameter.remove_all()
            for ident, (label, *_) in available[effect.get_active_id()][1].items():
                parameter.append(ident, label)
            parameter.set_active(0)
        effect.connect("changed", parameters)
        effect.set_active_id("keiko_gain")
        if effect.get_active_id() is None:
            effect.set_active(0)
        for widget in (Gtk.Label(label="Effect"), effect, Gtk.Label(label="Parameter"), parameter, smooth):
            row.pack_start(widget, False, False, 4)
        dialog.show_all()
        if dialog.run() == Gtk.ResponseType.OK:
            lane = new_lane(effect.get_active_id(), parameter.get_active_id(), smooth.get_active())
            self.checkpoint()
            track.lanes.append(lane)
            self.show_lanes = True
            self.lanes_toggle.set_active(True)
            self.changed()
            self.message("Click to add a point; drag to move it. Shift-drag selects a range to cut, copy or move.")
        dialog.destroy()

    def remove_lane(self, track, lane):
        track.lanes.remove(lane)
        if self.active_lane is lane:
            self.active_lane = self.lane_selection = None

    def lane_menu(self, event, track, lane):
        menu = Gtk.Menu()
        self.active_lane = lane
        self.clear_group()
        for title, action in (
            ("Expand lane" if lane.collapsed else "Collapse lane", lambda: setattr(lane, "collapsed", not lane.collapsed)),
            ("Use steps" if lane.smooth else "Smooth changes", lambda: setattr(lane, "smooth", not lane.smooth)),
            ("Bypass lane" if lane.enabled else "Enable lane", lambda: setattr(lane, "enabled", not lane.enabled)),
            ("Remove lane", lambda: self.remove_lane(track, lane)),
        ):
            item = Gtk.MenuItem(label=title)
            def activate(_, callback=action):
                self.checkpoint()
                callback()
                self.changed()
            item.connect("activate", activate)
            menu.append(item)
        menu.append(Gtk.SeparatorMenuItem())
        for title, action in (("Cut range", self.cut), ("Copy range", self.copy),
                              ("Paste", self.paste), ("Split at cursor / range", self.split),
                              ("Delete range", self.delete)):
            item = Gtk.MenuItem(label=title)
            item.connect("activate", lambda _, fn=action: fn())
            menu.append(item)
        menu.show_all()
        menu.popup_at_pointer(event)

    def draw_lane(self, cr, lane, y, x1, x2):
        cr.set_source_rgb(.15, .168, .19)
        cr.rectangle(x1, y, x2 - x1, self.lane_height(lane) - 1)
        cr.fill()
        if lane.collapsed:
            return
        def value_y(value):
            return y + LANE_HEIGHT - 8 - (LANE_HEIGHT - 16) * to_fraction(lane, value)
        points = list(lane.points)
        if not points or points[0][0] != 0:
            points.insert(0, (0, lane.initial))
        cr.set_source_rgb(*((.55, .86, .69) if lane.enabled else (.43, .49, .48)))
        cr.move_to(self.x(points[0][0]), value_y(points[0][1]))
        previous = points[0][1]
        for tick, value in points[1:]:
            x = self.x(tick)
            if not lane.smooth:
                cr.line_to(x, value_y(previous))
            cr.line_to(x, value_y(value))
            previous = value
        cr.line_to(max(x2, self.x(points[-1][0])), value_y(previous))
        cr.stroke()
        if self.lane_selection and self.lane_selection[0] is lane:
            _, start, end = self.lane_selection
            cr.set_source_rgba(.95, .74, .34, .28)
            cr.rectangle(self.x(start), y, self.x(end) - self.x(start), LANE_HEIGHT - 1)
            cr.fill()
            cr.set_source_rgb(.98, .78, .4)
        for tick, value in lane.points:
            cr.arc(self.x(tick), value_y(value), 3.5, 0, math.tau)
            cr.fill()

    def lane_press(self, event, y, track, lane):
        if self.active_lane is not lane:
            self.lane_selection = None
        self.active_lane = lane
        self.selection = self.selected = None
        if event.x < HEADER or lane.collapsed:
            if event.button == 1:
                self.checkpoint()
                lane.collapsed = not lane.collapsed
                self.changed()
            elif event.button == 3:
                self.lane_menu(event, track, lane)
            return True
        tick = self.at(event.x, event.state)
        if event.button == 1 and (self.select_tool.get_active() or event.state & Gdk.ModifierType.SHIFT_MASK):
            self.lane_selection = (lane, tick, tick)
            self.lane_range_drag = ("select", lane, tick, tick, list(lane.points))
            self.cursor = tick
            self.canvas.queue_draw()
            return True
        if self.lane_selection and self.lane_selection[0] is lane:
            _, start, end = self.lane_selection
            if self.x(start) <= event.x <= self.x(end):
                if event.button == 3:
                    self.lane_menu(event, track, lane)
                    return True
                if event.button == 1:
                    self.lane_range_drag = ("move", lane, start, end, list(lane.points), tick, event.x)
                    self.checkpoint()
                    return True
        self.lane_selection = None
        self.cursor = tick
        candidates = [(tick, value) for tick, value in lane.points if abs(self.x(tick) - event.x) <= 6]
        point = min(candidates, key=lambda item: abs(self.x(item[0]) - event.x)) if candidates else None
        if event.button == 3:
            if point:
                self.checkpoint()
                lane.points.remove(point)
                self.changed()
            return True
        if event.button != 1:
            return True
        self.checkpoint()
        self.lane_drag = (lane, y, point, list(lane.points))
        if point is None:
            self.move_lane(event.x, event.y, event.state)
        return True

    def move_lane(self, x, y, state):
        lane, top, original, points = self.lane_drag
        tick = self.at(x, state)
        fraction = (top + LANE_HEIGHT - 8 - y) / (LANE_HEIGHT - 16)
        value = from_fraction(lane, fraction)
        next_points = dict(points)
        if original:
            next_points.pop(original[0], None)
        next_points[tick] = value
        lane.points = sorted(next_points.items())
        self.message(f"{lane.parameter.replace('_', ' ')} · {value:.4g}")
        self.canvas.queue_draw()

    def draw(self, _, cr):
        x1, y1, x2, y2 = cr.clip_extents()
        cr.set_source_rgb(.094, .108, .115)
        cr.paint()
        cr.select_font_face("Sans")
        cr.set_font_size(12)
        for i, track in enumerate(self.tape.tracks):
            y = self.track_top(i)
            cr.set_source_rgb(.19, .21, .22)
            cr.rectangle(HEADER, y + ROW - 1, x2, 1)
            cr.fill()
        grid = self.grid_ticks
        while grid < BAR and grid * self.scale < 6:
            grid *= 2
        view_start = max(0, int((x1 - HEADER) / self.scale) // grid * grid)
        for tick in range(view_start, int((x2 - HEADER) / self.scale) + 1, grid):
            x = int(self.x(tick))
            strong = tick % BAR == 0
            beat = tick % TICKS == 0
            cr.set_source_rgb(*((.34, .38, .39) if strong else (.19, .23, .24) if beat else (.14, .17, .18)))
            cr.rectangle(x, 0 if strong else RULER, 1, y2)
            cr.fill()
            if strong:
                self.text(cr, x + 4, 19, str(tick // BAR + 1))
        if self.show_lanes:
            for index, track in enumerate(self.tape.tracks):
                for lane, y in self.lane_rows(index):
                    if y < y2 and y + self.lane_height(lane) > y1:
                        self.draw_lane(cr, lane, y, x1, x2)
        for clip in self.tape.clips:
            self.draw_clip(cr, clip, x1, x2)
        highlight = self.selection
        if self.range_move:
            start, _, original_track, _, _, target, end, track = self.range_move
            if (target, track) != (start, original_track):
                highlight = (target, end, track)
        if highlight:
            start, end, track = highlight
            y = self.track_top(track)
            cr.set_source_rgba(.83, .69, .36, .33)
            cr.rectangle(self.x(start), y, self.x(end) - self.x(start), ROW - 1)
            cr.fill()
            cr.set_source_rgb(.97, .75, .35)
            for boundary in (start, end):
                cr.rectangle(self.x(boundary), y, 1, ROW - 1)
            cr.fill()
        tick = self.tape.tick(self.transport.frame) if self.transport else self.cursor
        cr.set_source_rgb(1, .75, .32)
        cr.rectangle(self.x(max(0, tick)), 0, 2, y2)
        cr.fill()
        self.track_headers.queue_draw()

    def draw_headers(self, _, cr):
        cr.set_source_rgb(.094, .108, .115)
        cr.paint()
        cr.translate(0, -self.scroll.get_vadjustment().get_value())
        cr.select_font_face("Sans")
        cr.set_font_size(12)
        for index, track in enumerate(self.tape.tracks):
            y = self.track_top(index)
            chosen = index in self.selected_tracks or any(clip.track == index for clip in self.selected_clips)
            cr.set_source_rgb(*((.23, .36, .36) if chosen else (.18, .24, .25) if index == self.track else (.135, .15, .16)))
            cr.rectangle(0, y, HEADER - 1, ROW - 1)
            cr.fill()
            self.text(cr, 9, y + 20, track.name[:18])
            self.text(cr, 9, y + 43, "M", track.mute)
            self.text(cr, 31, y + 43, "S", track.solo)
            self.text(cr, 52, y + 43, f"{round(track.gain * 100)}%")
            if self.show_lanes:
                for lane, top in self.lane_rows(index):
                    cr.set_source_rgb(.15, .168, .19)
                    cr.rectangle(0, top, HEADER - 1, self.lane_height(lane) - 1)
                    cr.fill()
                    self.text(cr, 7, top + 16, ("▸ " if lane.collapsed else "▾ ") + lane.effect.replace("_", " ")[:17])
                    if lane.collapsed:
                        continue
                    self.text(cr, 9, top + 35, lane.parameter.replace("_", " ")[:12])
                    self.text(cr, 86, top + 35, "Off" if not lane.enabled else "Smooth" if lane.smooth else "Step")

    def press_header(self, _, event):
        horizontal = self.scroll.get_hadjustment().get_value()
        vertical = self.scroll.get_vadjustment().get_value()
        copied = event.copy()
        translated = copied.button
        translated.y += vertical
        handled = self.press(self.canvas, translated)
        self.scroll.get_hadjustment().set_value(horizontal)
        self.scroll.get_vadjustment().set_value(vertical)
        return handled

    def scroll_headers(self, _, event):
        direction = event.direction
        if direction == Gdk.ScrollDirection.SMOOTH:
            valid, dx, dy = event.get_scroll_deltas()
            if not valid:
                return False
        elif direction in (Gdk.ScrollDirection.UP, Gdk.ScrollDirection.DOWN):
            dy = -1 if direction == Gdk.ScrollDirection.UP else 1
        else:
            return False
        adjustment = self.scroll.get_vadjustment()
        adjustment.set_value(adjustment.get_value() + dy * adjustment.get_step_increment())
        return True

    @staticmethod
    def text(cr, x, y, text, active=False):
        cr.set_source_rgb(*((1, .72, .34) if active else (.88, .92, .92)))
        cr.move_to(x, y)
        cr.show_text(text)

    def draw_clip(self, cr, clip, viewport_start, viewport_end):
        x = self.x(clip.tick)
        audio_width = self.x(self.tape.end_tick(clip)) - x
        width = max(4, audio_width)
        if x + width < viewport_start or x > viewport_end:
            return
        y = self.track_top(clip.track) + 5
        cr.set_source_rgb(*((.23, .57, .52) if clip is self.selected or self.group_selected(clip) else (.17, .37, .38)))
        cr.rectangle(x, y, width, ROW - 10)
        cr.fill()
        cr.save()
        cr.rectangle(x + 1, y + 1, max(1, width - 2), ROW - 12)
        cr.clip()
        samples_per_pixel = self.tape.duration(clip) / audio_width
        first = max(0, math.floor(viewport_start - x))
        audible_width = min(audio_width, clip.length / samples_per_pixel)
        last = min(math.ceil(audible_width), math.ceil(viewport_end - x))
        cr.set_source_rgb(.55, .8, .73)
        if first < last:
            low, high = self.waveforms.extrema(self.tape.audio[clip.asset], clip, samples_per_pixel, first, last)
            for pixel, (bottom, top) in enumerate(zip(low, high), first):
                cr.rectangle(x + pixel, y + 35 - 17 * top, 1, max(1, 17 * (top - bottom)))
            cr.fill()
        self.text(cr, x + 5, y + 14, ("[FX] " if clip.lanes or clip.effects else "") + clip.name[:125])
        cr.restore()

    def edit_clip_fx(self, clip, add=False):
        if not self.available():
            return
        try:
            from tape_clip_fx import ClipFXDialog, choose_effect
            initial = choose_effect(self.window) if add else None
            if add and initial is None:
                return
            dialog = ClipFXDialog(self.window, clip, self.tape.end_tick(clip) - clip.tick, initial)
            if dialog.run() == Gtk.ResponseType.OK:
                self.checkpoint()
                clip.lanes = []
                clip.effects = dialog.effects
                self.changed()
            dialog.destroy()
        except (ImportError, RuntimeError, ValueError) as error:
            self.message(f"Could not edit slice FX: {error}")

    def share_clip_to(self, clip, target):
        if not self.available():
            return
        snapshot = self.snapshot()
        index = next(index for index, item in enumerate(self.tape.clips) if item is clip)
        piece = snapshot.clips[index]
        snapshot.clips = [piece]
        self.processing = True
        self.message("Rendering slice for sample send…")
        def finish(error=None):
            self.processing = False
            self.message(f"Could not send sample: {error}" if error else "Sample sent.")
        def worker():
            try:
                from sample_share import send_file
                self.automation.prepare_clips(snapshot)
                audio = snapshot.wet_clips.get(id(piece))
                if audio is None:
                    audio = snapshot.clip_audio(piece)
                with tempfile.TemporaryDirectory(prefix="temptape-share-") as directory:
                    path = Path(directory) / "slice.wav"
                    sf.write(path, audio, RATE, subtype="FLOAT")
                    send_file(path, target, piece.name)
                GLib.idle_add(finish)
            except Exception as error:
                GLib.idle_add(finish, str(error))
        threading.Thread(target=worker, daemon=True).start()

    def clip_menu(self, event, clip):
        menu = Gtk.Menu()
        for title, add in (("Add FX…", True), ("Edit FX / modulation…", False)):
            item = Gtk.MenuItem(label=title)
            item.set_sensitive(add or bool(clip.lanes or clip.effects))
            item.connect("activate", lambda _, adding=add: self.edit_clip_fx(clip, adding))
            menu.append(item)
        menu.append(Gtk.SeparatorMenuItem())
        for target, name in (("acid", "TemporAcid"), ("sampler", "TempSamp"), ("figsynth", "FigSynth2")):
            item = Gtk.MenuItem(label=f"Send to {name}")
            item.connect("activate", lambda _, target=target: self.share_clip_to(clip, target))
            menu.append(item)
        menu.show_all()
        menu.popup_at_pointer(event)
        self.context_menu = menu

    def focus_canvas(self):
        # GtkViewport scrolls a newly focused drawing area to its top-left.
        # Our canvas spans the entire song; a waveform click must keep the
        # user's viewport and the pointer's timeline coordinates unchanged.
        horizontal = self.scroll.get_hadjustment()
        vertical = self.scroll.get_vadjustment()
        x, y = horizontal.get_value(), vertical.get_value()
        self.canvas.grab_focus()
        horizontal.set_value(x)
        vertical.set_value(y)

    def press(self, _, event):
        if event.button == 3 and event.x >= HEADER and event.y >= RULER and self.available():
            self.track = self.row(event.y)
            if event.y < self.track_top(self.track) + ROW:
                clip = self.clip_at(event.x)
                if clip:
                    self.clear_group()
                    self.selected = clip
                    self.active_lane = self.lane_selection = self.selection = None
                    self.clip_menu(event, clip)
                    self.canvas.queue_draw()
                    return True
        if self.show_lanes and event.y >= RULER:
            index = self.row(event.y)
            track = self.tape.tracks[index]
            for lane, top in self.lane_rows(index):
                if top <= event.y < top + self.lane_height(lane):
                    if self.available():
                        self.track = index
                        self.focus_canvas()
                        return self.lane_press(event, top, track, lane)
                    return True
        if event.button != 1:
            return False
        self.active_lane = self.lane_selection = None
        self.focus_canvas()
        if not self.available():
            return True
        if event.y >= RULER and event.x < HEADER and event.y - self.track_top(self.row(event.y)) <= 25:
            self.track = self.row(event.y)
            if event.type != Gdk.EventType.DOUBLE_BUTTON_PRESS:
                self.select_track_group(event)
                return True
        previous_cursor = self.cursor
        previous_range = self.selection
        self.selection = self.range_anchor = None
        if event.y >= RULER:
            self.track = self.row(event.y)
        if event.x < HEADER and event.y >= RULER:
            track = self.tape.tracks[self.track]
            if event.type == Gdk.EventType.DOUBLE_BUTTON_PRESS:
                if event.y - self.track_top(self.track) <= 25:
                    self.rename_track(track)
            elif event.y - self.track_top(self.track) > 25:
                self.checkpoint()
                if event.x < 26:
                    track.mute = not track.mute
                elif event.x < 50:
                    track.solo = not track.solo
                else:
                    value = self.number("Track level (%)", round(track.gain * 100), 0, 200)
                    if value is not None:
                        track.gain = value / 100
                self.changed()
        elif event.x >= HEADER:
            self.cursor = self.at(event.x, event.state)
            if event.y >= RULER:
                clip = self.clip_at(event.x)
                if clip and event.state & Gdk.ModifierType.CONTROL_MASK:
                    self.toggle_clip_group(clip)
                    return True
                grouped = clip and self.group_selected(clip)
                if not grouped or event.state & Gdk.ModifierType.SHIFT_MASK or self.select_tool.get_active():
                    self.clear_group()
                self.selected = clip
                extend = bool(event.state & Gdk.ModifierType.SHIFT_MASK)
                select = extend or self.select_tool.get_active()
                if previous_range and not select:
                    start, end, track = previous_range
                    if track == self.track and self.x(start) <= event.x < self.x(end):
                        self.selection = previous_range
                        self.range_move = (start, end, track, event.x, event.y, start, end, track)
                if clip and not select and not self.range_move:
                    if grouped and self.begin_group_drag(clip, event):
                        self.canvas.queue_draw()
                        return True
                    right, left = self.x(self.tape.end_tick(clip)), self.x(clip.tick)
                    edge = min(10, (right - left) / 4)
                    mode = "start" if event.x - left <= edge else "end" if right - event.x <= edge else "move"
                    self.drag = (clip, replace(clip), event.x, event.y, mode)
                if not self.drag and not self.range_move:
                    self.range_anchor = (previous_cursor if extend else self.cursor, event.x, self.track)
                    self.set_range(self.cursor)
        self.canvas.queue_draw()
        return True

    def rename_track(self, track):
        dialog = Gtk.Dialog(title="Rename track", transient_for=self.window, modal=True)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Rename", Gtk.ResponseType.OK)
        dialog.set_default_response(Gtk.ResponseType.OK)
        name = Gtk.Entry(text=track.name, activates_default=True, margin=10, width_chars=28)
        dialog.get_content_area().add(name)
        dialog.show_all()
        name.grab_focus()
        name.select_region(0, -1)
        accepted = dialog.run() == Gtk.ResponseType.OK
        updated = name.get_text().strip()
        dialog.destroy()
        if accepted and updated and updated != track.name:
            self.checkpoint()
            track.name = updated
            self.changed()

    def set_range(self, tick):
        anchor, _, track = self.range_anchor
        start, end = sorted((anchor, tick))
        old = self.selection
        self.selection = (start, end, track) if start < end else None
        if old == self.selection:
            return
        points = ([start, end] if self.selection else []) + (list(old[:2]) if old else [])
        if points:
            x, right = math.floor(self.x(min(points))), math.ceil(self.x(max(points)))
            self.canvas.queue_draw_area(x - 2, self.track_top(track), right - x + 5, ROW)

    def motion(self, _, event):
        if self.lane_range_drag:
            mode, lane, start, end, original, *origin = self.lane_range_drag
            tick = self.at(event.x, event.state)
            if mode == "select":
                self.lane_selection = (lane, min(start, tick), max(start, tick))
            else:
                target = max(0, start + tick - origin[0])
                lane.points = list(original)
                move_points(lane, start, end, target)
                self.lane_selection = (lane, target, target + end - start)
                self.cursor = target
            self.canvas.queue_draw()
            return
        if self.lane_drag:
            self.move_lane(event.x, event.y, event.state)
            return
        if not (self.drag or self.group_drag or self.range_anchor or self.range_move):
            return
        self.drag_pointer = (event.x - self.scroll.get_hadjustment().get_value(), event.y, event.state)
        self.move_pointer(event.x, event.y, event.state)

    def scroll_drag(self):
        if not self.drag_pointer:
            return True
        x, y, state = self.drag_pointer
        adjustment = self.scroll.get_hadjustment()
        width = adjustment.get_page_size()
        delta = min(0, x - 28) + max(0, x - width + 28)
        if delta:
            before = adjustment.get_value()
            adjustment.set_value(before + min(40, max(-40, delta / 2)))
            if adjustment.get_value() != before:
                self.move_pointer(x + adjustment.get_value(), y, state)
        return True

    def move_pointer(self, x, y, state):
        if self.group_drag:
            self.move_group(x, y, state)
            return
        if self.range_anchor:
            _, origin, _ = self.range_anchor
            if abs(x - origin) >= 2 or self.selection:
                self.set_range(self.at(x, state))
            return
        if self.range_move:
            start, end, track, origin, old_y, target, _, target_track = self.range_move
            if abs(x - origin) > 2 or abs(y - old_y) > 2 or (target, target_track) != (start, track):
                tick = self.at(self.x(start) + x - origin, state)
                self.range_move = (start, end, track, origin, old_y, tick, tick + end - start, self.row(y))
                self.canvas.queue_draw()
            return
        if not self.drag:
            return
        clip, original, origin, old_y, mode = self.drag
        if abs(x - origin) < 2 and abs(y - old_y) < 2:
            if clip != original:
                vars(clip).update(vars(original))
                self.canvas.queue_draw()
            return
        if mode == "move":
            clip.tick = self.at(self.x(original.tick) + x - origin, state)
            clip.track = self.row(y)
        else:
            old_start = self.tape.frame(original.tick)
            old_end = old_start + original.length
            tick = self.at(x, state)
            edge = self.tape.frame(tick)
            if mode == "start" and old_start - original.first <= edge < old_end:
                clip.tick, clip.first = tick, original.first + edge - old_start
                clip.length, clip.span = old_end - edge, 0
            elif mode == "end":
                maximum = len(self.tape.audio[clip.asset]) - clip.first
                clip.length = min(maximum, max(1, edge - old_start))
                clip.span = 0
            clip.lanes = self.tape.trim_lanes(original, clip.tick - original.tick,
                                              clip.tick - original.tick + max(1, self.tape.tick(clip.length)))
            clip.effects = self.tape.trim_effects(original, clip.tick - original.tick,
                                                 clip.tick - original.tick + max(1, self.tape.tick(clip.length)))
        self.canvas.queue_draw()

    def release(self, _, event=None):
        if event and event.button != 1:
            return
        if self.lane_range_drag:
            mode = self.lane_range_drag[0]
            self.lane_range_drag = None
            if mode == "move":
                self.changed()
            self.message("Automation range selected. Ctrl+C / X / V; drag in Move mode to move it.")
            return
        if self.lane_drag:
            self.lane_drag = None
            self.changed()
            return
        if event and self.drag_pointer:
            self.move_pointer(event.x, event.y, event.state)
        self.drag_pointer = None
        self.range_anchor = None
        if self.group_drag:
            self.finish_group_drag()
            return
        if self.range_move:
            start, end, track, _, _, target, target_end, target_track = self.range_move
            self.range_move = None
            if (target, target_track) != (start, track):
                pieces = [replace(part, tick=target + part.tick - start, track=target_track)
                          for clip in self.ranges(start, end, track)
                          if (part := self.tape.fragment(clip, start, end))]
                if pieces:
                    self.checkpoint()
                    self.replace_range(start, end, track)
                    self.tape.clips.extend(pieces)
                    self.selected = pieces[0]
                    self.selection = (target, target_end, target_track)
                    self.track = target_track
                    self.cursor = target
                    self.changed()
            else:
                # Pressing inside a highlighted range only arms a possible
                # move. A plain click collapses the range at the clicked time;
                # it must not seek back to the old selection's start.
                self.selection = None
                self.canvas.queue_draw()
        if self.selection:
            self.cursor = self.selection[0]
            self.canvas.queue_draw()
        if self.drag:
            clip, original, *_ = self.drag
            self.drag = None
            if clip != original:
                document = self.tape.document()
                index = next(i for i, candidate in enumerate(self.tape.clips) if candidate is clip)
                document["clips"][index] = asdict(original)
                self.history.append(document)
                del self.history[:-64]
                self.track, self.cursor = clip.track, clip.tick
                self.changed()

    def add_track(self):
        if self.available():
            self.checkpoint()
            self.tape.tracks.append(Track(f"Track {len(self.tape.tracks) + 1}"))
            self.changed()

    def ranges(self, start, end, track):
        for clip in self.tape.clips:
            if clip.track == track and clip.tick < end and start < self.tape.end_tick(clip):
                yield clip

    def cut(self):
        if self.available():
            self.copy()
            if self.active_lane and self.lane_selection or (not self.active_lane and (self.selection or self.selected_audio())):
                self.delete()

    def copy(self):
        if self.active_lane:
            if self.lane_selection and self.lane_selection[1] < self.lane_selection[2]:
                lane, start, end = self.lane_selection
                self.lane_clipboard = (lane.effect, lane.parameter, end - start, slice_points(lane, start, end))
                self.message("Copied automation")
            else:
                self.message("Shift-drag or use Select to highlight an automation range first.")
            return
        self.lane_clipboard = None
        if self.selection:
            start, end, track = self.selection
            self.clipboard_track = track
            self.clipboard = [replace(piece, tick=piece.tick - start)
                              for clip in self.ranges(start, end, track)
                              if (piece := self.tape.fragment(clip, start, end))]
        elif clips := self.selected_audio():
            start = min(clip.tick for clip in clips)
            self.clipboard_track = min(clip.track for clip in clips)
            self.clipboard = [replace(clip, tick=clip.tick-start) for clip in clips]
        else:
            return
        self.message("Copied audio" if self.clipboard else "No audio in this range")

    def paste(self):
        if self.active_lane:
            if not self.lane_clipboard or not self.available():
                return
            lane = self.active_lane
            effect, parameter, length, points = self.lane_clipboard
            if (lane.effect, lane.parameter) != (effect, parameter):
                self.message("Paste into a lane for the same effect and parameter.")
                return
            self.checkpoint()
            replace_points(lane, self.cursor, self.cursor + length, points)
            self.lane_selection = (lane, self.cursor, self.cursor + length)
            self.changed()
            return
        if self.clipboard and self.available():
            self.checkpoint()
            if self.selection:
                self.replace_range(*self.selection)
            pasted = [replace(clip, tick=self.cursor + clip.tick, track=self.track + clip.track - self.clipboard_track)
                      for clip in self.clipboard]
            while max(clip.track for clip in pasted) >= len(self.tape.tracks):
                self.tape.tracks.append(Track(f"Track {len(self.tape.tracks) + 1}"))
            self.tape.clips.extend(pasted)
            self.clear_group()
            self.selected_clips = pasted
            self.selected = pasted[0]
            self.selection = None
            self.changed()

    def split(self):
        if not self.available():
            return
        if self.active_lane:
            ticks = self.lane_selection[1:] if self.lane_selection else (self.cursor,)
            self.checkpoint()
            split_points(self.active_lane, ticks)
            self.changed()
            self.message("Automation split points added. Select a range to move or copy it.")
            return
        if self.selection:
            start, end, track = self.selection
            points = (start, end)
        else:
            track = self.track
            points = (self.cursor,)
        changed = False
        clips = []
        for clip in self.tape.clips:
            end_tick = self.tape.end_tick(clip)
            cuts = [tick for tick in points if clip.track == track and clip.tick < tick < end_tick]
            if not cuts:
                clips.append(clip)
                continue
            changed = True
            bounds = [clip.tick, *cuts, end_tick]
            clips.extend(piece for a, b in zip(bounds, bounds[1:]) if (piece := self.tape.fragment(clip, a, b)))
        if changed:
            self.checkpoint()
            self.tape.clips = clips
            self.selected = next((clip for clip in clips if clip.track == track and clip.tick == points[0]), None)
            self.changed()
        else:
            self.message("Place the playhead or selection boundary inside a clip.")

    def replace_range(self, start, end, track):
        clips = []
        for clip in self.tape.clips:
            limit = self.tape.end_tick(clip)
            if clip.track != track or clip.tick >= end or limit <= start:
                clips.append(clip)
            else:
                clips.extend(piece for a, b in ((clip.tick, start), (end, limit))
                             if (piece := self.tape.fragment(clip, a, b)))
        self.tape.clips = clips

    def join(self):
        if self.active_lane:
            self.message("Automation points already share one continuous lane.")
            return
        if not self.available():
            return
        if not self.selection:
            self.message("Highlight clips on one track to join them.")
            return
        start, end, track = self.selection
        clips = list(self.ranges(start, end, track))
        if len(clips) < 2:
            self.message("Highlight at least two clips on one track.")
            return
        self.run_audio_edit(lambda: self.tape.join(clips, track, start, end),
                            lambda: self.replace_range(start, end, track), "Joining audio…")

    def peteshift(self):
        if not self.available():
            return
        if not self.selection:
            self.message("Highlight the target length on a clip first.")
            return
        start, end, track = self.selection
        candidates = list(self.ranges(start, end, track))
        clip = next((c for c in candidates if c.tick <= start < self.tape.end_tick(c)), None)
        if clip is None:
            self.message("Start the target selection inside the source clip.")
            return
        dialog = Gtk.MessageDialog(transient_for=self.window, text="PeteShift",
                                   secondary_text="Fit the complete clip to the highlighted duration.")
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Keep pitch", 1, "Tape speed", 2)
        choice = dialog.run()
        dialog.destroy()
        if choice in (1, 2):
            self.run_audio_edit(lambda: self.tape.peteshift(clip, start, end, choice == 1),
                                lambda: self.tape.clips.remove(clip), "Stretching audio…")

    def run_audio_edit(self, render, remove, progress):
        self.processing = True
        self.message(progress)
        def finish(clip, error):
            self.processing = False
            if error:
                self.message(str(error))
                return
            self.checkpoint()
            remove()
            self.tape.clips.append(clip)
            self.clear_group()
            self.selected = clip
            self.selection = None
            self.changed()
            self.message("Audio edit complete")
        def worker():
            try:
                GLib.idle_add(finish, render(), None)
            except (ValueError, OSError, RuntimeError, subprocess.SubprocessError) as error:
                detail = getattr(error, "stderr", None)
                GLib.idle_add(finish, None, detail.decode(errors="replace").strip() if detail else error)
        threading.Thread(target=worker, daemon=True).start()

    def toggle_snap(self):
        self.snap.set_active(not self.snap.get_active())

    def navigate(self, key):
        if not self.available() or self.drag or self.group_drag or self.range_anchor or self.range_move or self.lane_drag or self.lane_range_drag:
            return
        if key in ("Left", "Right"):
            direction = 1 if key == "Right" else -1
            if self.snap.get_active():
                step = self.cursor // self.grid_ticks + 1 if direction > 0 else (self.cursor - 1) // self.grid_ticks
                self.cursor = max(0, step * self.grid_ticks)
            else:
                self.cursor = max(0, self.cursor + direction * self.grid_ticks)
        else:
            direction = 1 if key == "Down" else -1
            self.track = max(0, min(len(self.tape.tracks) - 1, self.track + direction))
        self.selected = self.clip_at(self.x(self.cursor))
        self.selection = None
        if self.x(self.cursor) + 12 >= self.canvas.get_size_request()[0]:
            self.resize()
            GLib.idle_add(self.reveal_cursor)
        else:
            self.reveal_cursor()
        self.canvas.queue_draw()

    def reveal_cursor(self):
        x, y = self.x(self.cursor), self.track_top(self.track)
        self.scroll.get_hadjustment().clamp_page(max(0, x - HEADER - 12), x + 12)
        self.scroll.get_vadjustment().clamp_page(y, y + ROW)

    def jump_boundary(self, end):
        if not self.available() or self.drag or self.group_drag or self.range_anchor or self.range_move or self.lane_drag or self.lane_range_drag:
            return
        last = max(self.tape.clips, key=self.tape.end_tick, default=None) if end else None
        self.cursor = self.tape.end_tick(last) if last else 0
        if last:
            self.track = last.track
        self.selected = last
        self.selection = None
        self.resize()
        GLib.idle_add(self.reveal_cursor)
        self.canvas.queue_draw()

    def duplicate(self):
        if self.active_lane:
            if self.lane_selection and self.available():
                end = self.lane_selection[2]
                self.copy()
                self.cursor = end
                self.paste()
            return
        clips = self.selected_audio()
        if len(clips) > 1 and self.available():
            self.checkpoint()
            delta = max(self.tape.end_tick(clip) for clip in clips) - min(clip.tick for clip in clips)
            duplicated = [replace(clip, tick=clip.tick+delta) for clip in clips]
            self.tape.clips.extend(duplicated)
            self.clear_group()
            self.selected_clips = duplicated
            self.selected = duplicated[0]
            self.changed()
            return
        if self.selected and self.available():
            self.checkpoint()
            self.clear_group()
            self.selected = replace(self.selected, tick=self.tape.end_tick(self.selected))
            self.tape.clips.append(self.selected)
            self.changed()

    def delete(self):
        if self.active_lane:
            if self.lane_selection and self.available():
                lane, start, end = self.lane_selection
                self.checkpoint()
                replace_points(lane, start, end)
                self.lane_selection = None
                self.changed()
            return
        if (self.selection or self.selected_audio()) and self.available():
            self.checkpoint()
            if self.selection:
                self.replace_range(*self.selection)
            else:
                removed = {id(clip) for clip in self.selected_audio()}
                self.tape.clips = [clip for clip in self.tape.clips if id(clip) not in removed]
            self.clear_group()
            self.selected = self.selection = None
            self.changed()

    def fit_bars(self):
        clip = self.selected
        if clip and self.available():
            initial = max(1, round((self.tape.end_tick(clip) - clip.tick) / BAR))
            bars = self.number("Clip length in bars (trim or pad)", initial, 1, 1024)
            if bars is not None:
                self.checkpoint()
                clip.span = bars * BAR
                self.changed()

    def fades(self):
        clip = self.selected
        if not clip or not self.available():
            return
        fade_in = self.number("Fade in (ms)", round(clip.fade_in * 1000 / RATE), 0, 30000)
        if fade_in is None:
            return
        fade_out = self.number("Fade out (ms)", round(clip.fade_out * 1000 / RATE), 0, 30000)
        if fade_out is not None:
            self.checkpoint()
            clip.fade_in = fade_in * RATE // 1000
            clip.fade_out = fade_out * RATE // 1000
            clip.fade_offset = clip.fade_length = 0
            self.changed()

    def reset_space(self, *_):
        self.space_held = False
        return False

    def key_release(self, _, event):
        if Gdk.keyval_to_lower(event.keyval) == Gdk.KEY_space:
            self.space_held = False
        return False

    def space_toggle(self):
        focus = self.window.get_focus()
        if ((isinstance(focus, Gtk.Entry) and not isinstance(focus, Gtk.SpinButton))
                or isinstance(focus, Gtk.TextView)):
            return False
        if not self.space_held:
            self.space_held = True
            self.play()
        return True

    def key(self, _, event):
        key = Gdk.keyval_name(Gdk.keyval_to_lower(event.keyval))
        ctrl = event.state & Gdk.ModifierType.CONTROL_MASK
        focus = self.window.get_focus()
        modifiers = Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.SHIFT_MASK | Gdk.ModifierType.MOD1_MASK
        if key in ("Left", "Right", "Up", "Down") and not event.state & modifiers:
            if isinstance(focus, (Gtk.Entry, Gtk.ComboBox)):
                return False
            self.navigate(key)
            return True
        if key == "space" and not event.state & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.MOD1_MASK):
            return self.space_toggle()
        action = ({"x": self.cut, "c": self.copy, "v": self.paste, "i": self.split, "j": self.join,
                   "d": self.duplicate, "z": self.undo, "s": self.save, "o": self.open}.get(key) if ctrl else
                  {"Delete": self.delete, "BackSpace": self.delete, "s": self.split, "g": self.toggle_snap}.get(key))
        if action and not isinstance(focus, Gtk.Entry):
            action()
            return True
        return False

    def picker(self, title, action, patterns, default=None):
        dialog = Gtk.FileChooserDialog(title=title, transient_for=self.window, action=action)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Choose", Gtk.ResponseType.OK)
        if default:
            dialog.set_current_name(default)
            dialog.set_do_overwrite_confirmation(True)
        initial = Path.home() / ("exports" if default else "imports")
        if initial.is_dir():
            dialog.set_current_folder(str(initial))
        file_filter = Gtk.FileFilter()
        file_filter.set_name("Supported files")
        for pattern in patterns:
            file_filter.add_pattern(pattern)
        dialog.add_filter(file_filter)
        result = dialog.get_filename() if dialog.run() == Gtk.ResponseType.OK else None
        dialog.destroy()
        return result

    def number(self, title, initial, low, high):
        dialog = Gtk.Dialog(title=title, transient_for=self.window)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "OK", Gtk.ResponseType.OK)
        value = Gtk.SpinButton.new_with_range(low, high, 1)
        value.set_value(initial)
        dialog.get_content_area().pack_start(value, True, True, 12)
        dialog.show_all()
        result = value.get_value_as_int() if dialog.run() == Gtk.ResponseType.OK else None
        dialog.destroy()
        return result

    def new(self):
        if not self.available():
            return
        self.checkpoint()
        self.tape.restore(Tape().document())
        self.clear_group()
        self.active_lane = self.lane_selection = None
        self.project = self.selected = self.selection = None
        self.track = self.cursor = 0
        self.tempo.set_value(self.tape.bpm)
        self.window.set_title("TempTape")
        self.changed()

    def open(self):
        if not self.available():
            return
        path = self.picker("Open Tape", Gtk.FileChooserAction.OPEN, ("*.tape",))
        if path:
            try:
                self.tape.restore(json.loads(Path(path).read_text()))
                self.clear_group()
                self.active_lane = self.lane_selection = None
                self.project = path
                self.window.set_title(f"{Path(path).stem} — TempTape")
                self.history.clear()
                self.selected = self.selection = None
                self.track = self.cursor = 0
                self.tempo.set_value(self.tape.bpm)
                self.changed()
            except (OSError, ValueError, TypeError, KeyError, RuntimeError) as error:
                self.message(f"Could not open project: {error}")

    def save(self):
        path = self.picker("Save Tape", Gtk.FileChooserAction.SAVE, ("*.tape",),
                           Path(self.project).name if self.project else "Untitled.tape")
        if not path:
            return
        if not path.lower().endswith(".tape"):
            path += ".tape"
        try:
            write_json(path, self.tape.document())
            self.project = path
            self.window.set_title(f"{Path(path).stem} — TempTape")
            self.message(f"Saved {Path(path).name}")
        except OSError as error:
            self.message(f"Could not save project: {error}")

    def import_at(self, path, track, tick):
        try:
            clip = self.tape.import_audio(path, track, tick)
            self.checkpoint()
            self.tape.clips.append(clip)
            self.clear_group()
            self.selected = clip
            self.changed()
        except (OSError, ValueError, RuntimeError) as error:
            self.message(f"Could not import audio: {error}")

    def pick_audio(self):
        if self.available():
            path = self.picker("Import", Gtk.FileChooserAction.OPEN, ("*.wav", "*.flac", "*.aiff", "*.ogg", "*.mp3"))
            if path:
                self.import_at(path, self.track, self.cursor)

    def drop(self, _, context, x, y, selection, _info, timestamp):
        accepted = self.available()
        if accepted:
            tick = self.at(x)
            for uri in selection.get_uris() or []:
                try:
                    path, _host = GLib.filename_from_uri(uri)
                except GLib.Error:
                    continue
                self.import_at(path, self.row(y), tick)
                if self.selected:
                    tick = self.tape.end_tick(self.selected)
        Gtk.drag_finish(context, accepted, False, timestamp)

    def incoming(self):
        if self.transport or self.drag or self.group_drag or self.range_move or self.range_anchor or self.lane_drag or self.lane_range_drag or self.processing:
            return True
        for packet in sorted(INBOX.glob("*.json")):
            ident = packet.stem
            if ident in self.tape.received:
                self.changed() and packet.unlink(missing_ok=True)
                continue
            previous = self.tape.document()
            try:
                meta = json.loads(packet.read_text())
                sequence = bool(meta.get("sequence"))
                items = meta.get("sequence") or meta.get("stems") or [{**meta, "asset": ident}]
                lengths = [len(self.tape.load_audio(item["asset"])) for item in items]
                bpm, beats = meta.get("bpm"), meta.get("beats")
                if not self.tape.clips and bpm and 40 <= bpm <= 300:
                    self.tape.bpm = bpm
                span = round(Fraction(beats) * TICKS) if beats and bpm == self.tape.bpm else 0
                track = self.track
                destinations = meta.get("append_tracks")
                position = meta.get("insert_tick")
                if position is not None and (type(position) is not int or not 0 <= position <= 1_000_000_000):
                    raise ValueError("Invalid cursor position")
                tick = self.cursor if position is None else position
                if destinations is not None:
                    count = 1 if sequence else len(items)
                    if (len(destinations) != count or len(set(destinations)) != count
                            or any(type(index) is not int or not 0 <= index < 4096 for index in destinations)):
                        raise ValueError("Invalid destination tracks")
                    if position is None:
                        tick = max((self.tape.end_tick(clip) for clip in self.tape.clips
                                    if clip.track in destinations), default=0)
                    if sequence:
                        destinations = destinations * len(items)
                else:
                    finish = tick + (span or self.tape.tick(max(lengths)))
                    occupied = {clip.track for clip in self.tape.clips
                                if clip.tick < finish and tick < self.tape.end_tick(clip)}
                    count = 1 if sequence else len(items)
                    while any(index in occupied for index in range(track, track + count)):
                        track += 1
                    destinations = [track] * len(items) if sequence else list(range(track, track + len(items)))
                clips = []
                for index, item, frames in zip(destinations, items, lengths):
                    name = str(item["name"])[:125]
                    while index >= len(self.tape.tracks):
                        self.tape.tracks.append(Track(f"Track {len(self.tape.tracks) + 1}"))
                    if ("stems" in meta and self.tape.tracks[index].name == f"Track {index + 1}"
                            and not any(old.track == index for old in self.tape.clips)):
                        self.tape.tracks[index].name = name
                    item_span = round(Fraction(item["beats"]) * TICKS) if sequence and bpm == self.tape.bpm else span
                    clip = Clip(item["asset"], name, index, tick, 0, frames, item_span)
                    clips.append(clip)
                    if sequence:
                        tick = self.tape.end_tick(clip)
                self.tape.clips.extend(clips)
                self.tape.received.add(ident)
                if not self.changed():
                    self.tape.restore(previous)
                    break
                self.history.append(previous)
                del self.history[:-64]
                self.clear_group()
                self.selected = clips[0]
                self.tempo.set_value(self.tape.bpm)
                packet.unlink(missing_ok=True)
                label = f'{meta["name"]} · {len(clips)} stems' if "stems" in meta else clips[0].name
                self.message(f"Received {label}" + (" · original tempo" if beats and not span else ""))
            except (OSError, ValueError, TypeError, KeyError, RuntimeError) as error:
                self.tape.restore(previous)
                self.message(f"Could not receive audio: {error}")
                try:
                    packet.rename(packet.with_suffix(".failed"))
                except OSError:
                    pass
        return True

    def input_dialog(self):
        if not self.available():
            return
        try:
            result = subprocess.check_output(["pactl", "-f", "json", "list", "sources"], timeout=3)
            sources = json.loads(result)
        except (OSError, subprocess.SubprocessError, ValueError) as error:
            self.message(f"Could not list audio inputs: {error}")
            return
        dialog = Gtk.Dialog(title="Recording input", transient_for=self.window)
        dialog.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Use input", Gtk.ResponseType.OK)
        row = dialog.get_content_area()
        row.set_spacing(8)
        device = Gtk.ComboBoxText()
        for source in sources:
            device.append(source["name"], source["description"])
        if not device.set_active_id(self.input_name or "") and sources:
            device.set_active(next((i for i, src in enumerate(sources) if not src["name"].endswith(".monitor")), 0))
        offset = Gtk.SpinButton.new_with_range(-2000, 2000, 1)
        def load_offset(*_):
            offset.set_value(self.offsets.get(device.get_active_id(), 0))
        device.connect("changed", load_offset)
        load_offset()
        row.pack_start(device, False, False, 8)
        row.pack_start(Gtk.Label(label="Recording offset (ms), positive moves takes earlier"), False, False, 0)
        row.pack_start(offset, False, False, 8)
        dialog.show_all()
        if dialog.run() == Gtk.ResponseType.OK and device.get_active_id():
            self.input_name = device.get_active_id()
            self.offsets["last"] = self.input_name
            self.offsets[self.input_name] = offset.get_value_as_int()
            write_json(self.record_settings, self.offsets)
            self.message(device.get_active_text())
        dialog.destroy()

    def snapshot(self):
        snapshot = Tape()
        snapshot.audio = self.tape.audio.copy()
        snapshot.restore(self.tape.document())
        return snapshot

    def with_automation(self, launch):
        active = any(any(lane.enabled for lane in [*self.tape.tracks[clip.track].lanes, *clip.lanes]) or any(fx.enabled for fx in clip.effects)
                     for clip in self.tape.clips)
        if not active:
            launch(self.tape)
            return
        snapshot = self.snapshot()
        self.processing = True
        self.pending_playback = True
        self.message("Rendering track automation…")
        def complete(error=None):
            wanted = self.pending_playback
            self.pending_playback = False
            self.processing = False
            if not wanted:
                self.message("Stopped")
            elif error:
                self.message(f"Could not render automation: {error}")
            else:
                launch(snapshot)
        def worker():
            try:
                self.automation.prepare(snapshot)
                GLib.idle_add(complete)
            except (ImportError, OSError, RuntimeError, ValueError, TypeError) as error:
                GLib.idle_add(complete, str(error))
        threading.Thread(target=worker, daemon=True).start()

    def play(self):
        if self.processing:
            if self.pending_playback:
                self.pending_playback = False
                self.message("Playback canceled. Finishing current render…")
            return
        if self.transport:
            self.transport.request_stop()
            return
        end = max((self.tape.end_tick(clip) for clip in self.tape.clips), default=BAR)
        if end <= self.cursor:
            self.cursor = 0
        stop = self.tape.frame(end)
        def launch(tape):
            self.transport = Transport(tape, tape.frame(self.cursor), stop, self.metronome.get_active())
            self.message("Playing")
        self.with_automation(launch)

    def record(self):
        if self.processing:
            if self.pending_playback:
                self.pending_playback = False
                self.message("Recording canceled. Finishing current render…")
            return
        if self.transport:
            self.transport.request_stop()
            return
        if not self.input_name:
            self.input_dialog()
        if not self.input_name:
            return
        def launch(tape):
            fd, path = tempfile.mkstemp(prefix="temporatape-take-", suffix=".wav")
            os.close(fd)
            self.transport = Transport(tape, tape.frame(self.cursor), None, self.metronome.get_active(),
                                       tape.frame(BAR), self.input_name, path)
            self.message("One-bar count-in")
        self.with_automation(launch)

    def update_transport(self):
        transport = self.transport
        if transport is None:
            return True
        if not transport.done.is_set():
            if transport.recording and transport.frame >= transport.start:
                self.message("Recording · press Record or Stop to finish")
            self.canvas.queue_draw()
            return True
        self.transport = None
        if transport.error:
            self.message(f"Audio error: {transport.error}")
        elif transport.recording:
            try:
                source = Path(transport.recording)
                clip = self.tape.import_audio(source, self.track, self.cursor)
                trim = transport.count_in + round(self.offsets.get(self.input_name, 0) * RATE / 1000)
                clip.first = max(0, trim)
                clip.length -= clip.first
                if clip.length > 0:
                    self.checkpoint()
                    clip.name = "Recorded take"
                    self.tape.clips.append(clip)
                    self.clear_group()
                    self.selected = clip
                    self.changed()
                    self.message("Take added")
                else:
                    (AUDIO / f"{clip.asset}.wav").unlink(missing_ok=True)
                    self.tape.audio.pop(clip.asset, None)
                    self.message("Recording stopped during the count-in")
            except (OSError, ValueError, RuntimeError) as error:
                self.message(f"Could not add take: {error}")
        else:
            self.message("Stopped")
        if transport.recording:
            Path(transport.recording).unlink(missing_ok=True)
        self.canvas.queue_draw()
        return True

    def export(self):
        if not self.available():
            return
        end = max((self.tape.end_tick(c) for c in self.tape.clips), default=BAR)
        bars = self.number("Export first N bars", math.ceil(end / BAR), 1, 1024)
        if bars is None:
            return
        path = self.picker("Export", Gtk.FileChooserAction.SAVE, ("*.wav",), "TempTape.wav")
        if not path:
            return
        if not path.lower().endswith(".wav"):
            path += ".wav"
        self.export_audio(path, bars)

    def export_audio(self, path, bars):
        snapshot = self.snapshot()
        def worker():
            try:
                end_frame = snapshot.frame(bars * BAR)
                self.automation.prepare(snapshot)
                with atomic_path(path) as temp:
                    with sf.SoundFile(temp, "w", RATE, 2, "PCM_24", format="WAV") as out:
                        for start in range(0, end_frame, RATE):
                            out.write(snapshot.mix(start, min(RATE, end_frame - start)))
                GLib.idle_add(self.message, f"Exported {bars} bars")
            except (ImportError, OSError, RuntimeError, ValueError, TypeError) as error:
                GLib.idle_add(self.message, f"Export failed: {error}")
        self.message("Exporting WAV")
        threading.Thread(target=worker, daemon=True).start()

    def close(self, *_):
        if self.processing:
            self.message("Wait for the audio edit to finish.")
            return True
        if self.transport:
            self.transport.request_stop()
            self.message("Stopping audio. Close again when it has stopped.")
            return True
        Gtk.main_quit()
        return False


def main():
    GLib.set_prgname("temporatape")
    ROOT.mkdir(parents=True, exist_ok=True)
    with (ROOT / "editor.lock").open("w") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return
        editor = Editor()
        sys.path.insert(0, os.environ.get("TEMPORAMAN_MOBILE_LIB", "/usr/local/share/temporaman"))
        try:
            from mobile.tape import attach
            editor.mobile = attach(editor)
        except ImportError:
            pass
        editor.window.show_all()
        editor.incoming()
        Gtk.main()


if __name__ == "__main__":
    main()
