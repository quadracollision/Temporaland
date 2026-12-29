"""Small GTK rotary controls; bounded knobs and unbounded encoders."""
import math
from gi.repository import Gdk, Gtk
from tape_automation import from_fraction, to_fraction


class Knob(Gtk.DrawingArea):
    def __init__(self, lane, spec, changed):
        super().__init__()
        self.lane, self.spec, self.changed = lane, spec, changed
        self.drag = None
        self.set_size_request(66, 60)
        self.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK |
                        Gdk.EventMask.POINTER_MOTION_MASK | Gdk.EventMask.SCROLL_MASK)
        self.connect('draw', self.draw)
        self.connect('button-press-event', self.press)
        self.connect('motion-notify-event', self.motion)
        self.connect('button-release-event', self.release)
        self.connect('scroll-event', self.scroll)
        self.set_tooltip_text('Drag vertically or scroll. Double-click restores the default value.')

    def draw(self, _, cr):
        x, y = self.get_allocated_width()/2, self.get_allocated_height()/2
        cr.set_source_rgb(.16,.18,.20)
        cr.arc(x,y,23,0,math.tau);cr.fill_preserve()
        cr.set_source_rgb(.5,.56,.59);cr.set_line_width(1.5);cr.stroke()
        if self.spec['kind']=='encoder':
            fraction = (self.lane.initial/max(.01,self.spec.get('step',.01))/80) % 1
        else:
            fraction = max(0,min(1,to_fraction(self.lane,self.lane.initial)))
        angle = math.pi*.75+fraction*math.pi*1.5
        cr.set_source_rgb(.52,.86,.73) if self.get_sensitive() else cr.set_source_rgb(.4,.43,.45)
        cr.set_line_width(3)
        cr.move_to(x+math.cos(angle)*8,y+math.sin(angle)*8)
        cr.line_to(x+math.cos(angle)*20,y+math.sin(angle)*20);cr.stroke()

    def press(self, _, event):
        if event.button!=1:
            return False
        if event.type==Gdk.EventType.DOUBLE_BUTTON_PRESS:
            self.changed(self.spec['default'])
            self.drag = None
        else:
            self.drag = (event.y,self.lane.initial)
        return True

    def motion(self, _, event):
        if self.drag is None or not event.state & Gdk.ModifierType.BUTTON1_MASK:
            return False
        y,value = self.drag
        fine = .1 if event.state & Gdk.ModifierType.SHIFT_MASK else 1
        if self.spec['kind']=='encoder':
            value += (y-event.y)*self.spec.get('step',.01)*fine
        else:
            value = from_fraction(self.lane,to_fraction(self.lane,value)+(y-event.y)/150*fine)
        self.changed(round(value) if self.lane.integer else value)
        return True

    def release(self, *_):
        self.drag = None
        return True

    def scroll(self, _, event):
        direction = 1 if event.direction==Gdk.ScrollDirection.UP else -1
        if self.spec['kind']=='encoder':
            value = self.lane.initial+direction*self.spec.get('step',.01)
        else:
            value = from_fraction(self.lane,to_fraction(self.lane,self.lane.initial)+direction*.02)
        self.changed(round(value) if self.lane.integer else value)
        return True
