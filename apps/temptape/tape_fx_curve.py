"""Reusable local-time modulation graph for effect cards."""
from copy import deepcopy
import math
from gi.repository import Gdk, Gtk
from tape_automation import from_fraction, to_fraction
from tape_lane_edit import value_at
from tape_project import TICKS


class CurveDialog(Gtk.Dialog):
    def __init__(self, parent, lane, duration, title):
        super().__init__(title=title, transient_for=parent, modal=True)
        self.curve = deepcopy(lane)
        self.duration = max(1, duration)
        self.drag = None
        self.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Apply", Gtk.ResponseType.OK)
        self.set_default_size(600, 330)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=12)
        self.get_content_area().add(box)
        options = Gtk.Box(spacing=10)
        self.enabled = Gtk.CheckButton(label="Enabled")
        self.enabled.set_active(lane.enabled)
        self.enabled.connect("toggled", lambda w: setattr(self.curve, 'enabled', w.get_active()))
        self.smooth = Gtk.CheckButton(label="Smooth (off = instant)")
        self.smooth.set_active(lane.smooth)
        self.smooth.connect("toggled", self.options)
        self.value = Gtk.SpinButton.new_with_range(lane.low, lane.high, 1 if lane.integer else (lane.high-lane.low)/1000)
        self.value.set_digits(0 if lane.integer else 4)
        self.value.set_value(lane.initial)
        self.value.connect("value-changed", self.initial_value)
        clear = Gtk.Button(label="Clear points")
        clear.connect("clicked", self.clear)
        for widget in (self.enabled, self.smooth, Gtk.Label(label="Initial"), self.value, clear):
            options.pack_start(widget, False, False, 0)
        box.pack_start(options, False, False, 0)
        self.graph = Gtk.DrawingArea(hexpand=True, vexpand=True)
        self.graph.set_size_request(480, 200)
        self.graph.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK | Gdk.EventMask.POINTER_MOTION_MASK)
        self.graph.connect("draw", self.draw)
        self.graph.connect("button-press-event", self.press)
        self.graph.connect("button-release-event", self.release)
        self.graph.connect("motion-notify-event", self.motion)
        box.pack_start(self.graph, True, True, 0)
        self.readout = Gtk.Label(label="Click to add; drag to move; right-click a point to remove.", xalign=0)
        box.pack_start(self.readout, False, False, 0)
        self.show_all()

    def lane(self):
        return self.curve

    def clear(self, *_):
        self.curve.points = []
        self.graph.queue_draw()

    def options(self, *_):
        self.curve.smooth = self.smooth.get_active()
        self.graph.queue_draw()

    def initial_value(self, *_):
        self.curve.initial = self.value.get_value_as_int() if self.curve.integer else self.value.get_value()
        self.curve.points = [(tick, self.curve.initial if tick==0 else value) for tick,value in self.curve.points]
        self.graph.queue_draw()

    def coordinates(self, tick, value):
        width, height = self.graph.get_allocated_width(), self.graph.get_allocated_height()
        return 44 + tick / self.duration * max(1, width - 58), 10 + (1 - to_fraction(self.lane(), value)) * max(1, height - 40)

    def draw(self, _, cr):
        width, height = self.graph.get_allocated_width(), self.graph.get_allocated_height()
        cr.set_source_rgb(.09, .11, .13)
        cr.paint()
        lane = self.lane()
        if not lane:
            return
        cr.select_font_face("Sans")
        cr.set_font_size(11)
        for part in range(5):
            tick = round(self.duration * part / 4)
            x, _ = self.coordinates(tick, lane.initial)
            cr.set_source_rgb(.23, .26, .28)
            cr.move_to(x, 10)
            cr.line_to(x, height - 30)
            cr.stroke()
            cr.set_source_rgb(.75, .8, .8)
            cr.move_to(max(0, x - 10), height - 10)
            cr.show_text(f"{tick / TICKS:g}b")
        points = sorted({0: lane.initial, **dict(lane.points)}.items())
        points = [(tick, value) for tick, value in points if tick <= self.duration]
        if not points or points[-1][0] < self.duration:
            points.append((self.duration, value_at(lane, self.duration)))
        cr.set_source_rgb(*((.5, .86, .7) if lane.enabled else (.45, .48, .5)))
        cr.move_to(*self.coordinates(*points[0]))
        previous = points[0][1]
        for tick, value in points[1:]:
            if not lane.smooth:
                cr.line_to(*self.coordinates(tick, previous))
            cr.line_to(*self.coordinates(tick, value))
            previous = value
        cr.stroke()
        for tick, value in lane.points:
            if tick <= self.duration:
                cr.arc(*self.coordinates(tick, value), 4, 0, math.tau)
                cr.fill()

    def press(self, _, event):
        lane = self.lane()
        if not lane:
            return True
        near = min(lane.points, key=lambda point: math.dist(self.coordinates(*point), (event.x, event.y)), default=None)
        if near and math.dist(self.coordinates(*near), (event.x, event.y)) > 9:
            near = None
        if event.button == 3:
            if near:
                lane.points.remove(near)
                self.graph.queue_draw()
        elif event.button == 1:
            self.drag = near
            self.update_point(event)
        return True

    def update_point(self, event):
        lane = self.lane()
        tick = round(max(0, min(1, (event.x - 44) / max(1, self.graph.get_allocated_width() - 58))) * self.duration)
        value = from_fraction(lane, 1 - (event.y - 10) / max(1, self.graph.get_allocated_height() - 40))
        points = dict(lane.points)
        if self.drag:
            points.pop(self.drag[0], None)
        points[tick] = value
        lane.points = sorted(points.items())
        self.drag = (tick, value)
        self.readout.set_text(f"Beat {tick / TICKS:.3f} · {lane.parameter}: {value:g}")
        self.graph.queue_draw()

    def motion(self, _, event):
        if self.drag is not None and event.state & Gdk.ModifierType.BUTTON1_MASK:
            self.update_point(event)
        return True

    def release(self, *_):
        self.drag = None
        return True
