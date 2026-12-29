"""Slice-local effect rack with complete control cards and modulation curves."""
from copy import deepcopy
from gi.repository import Gtk
from tape_effect_catalog import effect_catalog, legacy_effect, new_effect
from tape_fx_curve import CurveDialog
from tape_fx_knob import Knob


def choose_effect(parent, title='Add slice FX'):
    available = effect_catalog()
    dialog = Gtk.Dialog(title=title, transient_for=parent, modal=True)
    dialog.add_buttons('Cancel', Gtk.ResponseType.CANCEL, 'Add', Gtk.ResponseType.OK)
    choice = Gtk.ComboBoxText(margin=14)
    for key, (name, _) in sorted(available.items(), key=lambda item:item[1][0].casefold()):
        choice.append(key, name)
    choice.set_active_id('filter')
    if choice.get_active_id() is None:
        choice.set_active(0)
    dialog.get_content_area().add(choice)
    dialog.show_all()
    result = new_effect(choice.get_active_id()) if dialog.run()==Gtk.ResponseType.OK else None
    dialog.destroy()
    return result


class ClipFXDialog(Gtk.Dialog):
    def __init__(self, parent, clip, duration, initial=None):
        super().__init__(title=f'Slice FX — {clip.name}', transient_for=parent, modal=True)
        self.effects = [legacy_effect(lane) for lane in clip.lanes]+deepcopy(clip.effects)
        if initial is not None:
            self.effects.append(initial)
        self.duration = max(1,duration)
        self.cards = {}
        self.add_buttons('Cancel', Gtk.ResponseType.CANCEL, 'Apply', Gtk.ResponseType.OK)
        self.set_default_size(700,560)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=10)
        self.get_content_area().add(box)
        add = Gtk.Button(label='Add FX')
        add.connect('clicked',self.add)
        box.pack_start(add,False,False,0)
        scroll = Gtk.ScrolledWindow(hexpand=True,vexpand=True)
        scroll.set_policy(Gtk.PolicyType.NEVER,Gtk.PolicyType.AUTOMATIC)
        scroll.set_overlay_scrolling(False)
        self.stack = Gtk.Box(orientation=Gtk.Orientation.VERTICAL,spacing=8)
        scroll.add(self.stack)
        box.pack_start(scroll,True,True,0)
        self.refresh()
        self.show_all()

    def refresh(self):
        for widget in self.stack.get_children():
            widget.destroy()
        self.cards.clear()
        for index, slot in enumerate(self.effects):
            self.section(index,slot)
        self.stack.show_all()

    def section(self,index,slot):
        title,specs = effect_catalog()[slot.effect]
        expander = Gtk.Expander(expanded=not slot.collapsed)
        heading = Gtk.Box(spacing=8)
        enabled = Gtk.CheckButton(label=title)
        enabled.set_active(slot.enabled)
        heading.pack_start(enabled,True,True,0)
        for label,action in (('↑',lambda _:self.reorder(slot,-1)),('↓',lambda _:self.reorder(slot,1)),
                             ('Remove',lambda _:self.remove(slot))):
            button = Gtk.Button(label=label)
            button.connect('clicked',action)
            heading.pack_start(button,False,False,0)
        expander.set_label_widget(heading)
        expander.connect('notify::expanded',lambda widget,_:setattr(slot,'collapsed',not widget.get_expanded()))
        grid = Gtk.Grid(column_spacing=14,row_spacing=12,margin=12)
        expander.add(grid)
        enabled.connect('toggled',lambda widget:(setattr(slot,'enabled',widget.get_active()),grid.set_sensitive(widget.get_active())))
        grid.set_sensitive(slot.enabled)
        amount_spec = dict(kind='knob',default=1.,low=0.,high=1.,integer=False,label='Effect amount')
        grid.attach(self.numeric_card(slot,slot.amount,amount_spec,True),0,0,1,1)
        numeric = {lane.parameter:lane for lane in slot.controls}
        for number,(name,spec) in enumerate(specs.items(),1):
            if spec['kind'] in ('choice','bool'):
                card = self.option_card(slot,name,spec)
            else:
                card = self.numeric_card(slot,numeric[name],spec)
            grid.attach(card,number%4,number//4,1,1)
        self.stack.pack_start(expander,False,False,0)

    def numeric_card(self,slot,lane,spec,whole=False):
        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL,spacing=3)
        enabled = Gtk.CheckButton(label=spec['label'])
        enabled.set_active(lane.enabled)
        card.pack_start(enabled,False,False,0)
        body = Gtk.Box(orientation=Gtk.Orientation.VERTICAL,spacing=3)
        card.pack_start(body,False,False,0)
        encoder = spec['kind']=='encoder'
        step = spec.get('step',1 if lane.integer else max(.0001,(lane.high-lane.low)/1000))
        value = Gtk.SpinButton.new_with_range(-1e9 if encoder else lane.low,1e9 if encoder else lane.high,step)
        value.set_digits(0 if lane.integer else 4)
        value.set_width_chars(10)
        value.set_value(lane.initial)
        def change(number):
            number = round(number) if lane.integer else number
            if abs(number-lane.initial)<1e-10:
                return
            if encoder:
                lane.low = min(lane.low,number)
                lane.high = max(lane.high,number)
                if lane.low<=0:
                    lane.logarithmic = False
            lane.initial = number
            lane.points = [(tick,number if tick==0 else old) for tick,old in lane.points]
            value.set_value(number)
            knob.queue_draw()
        knob = Knob(lane,spec,change)
        body.pack_start(knob,False,False,0)
        body.pack_start(value,False,False,0)
        value.connect('value-changed',lambda widget:change(widget.get_value()))
        modulate = Gtk.Button(label=f'Modulate ({len(lane.points)})' if lane.points else 'Modulate…')
        modulate.connect('clicked',lambda _:self.modulate(slot,lane,whole))
        body.pack_start(modulate,False,False,0)
        body.set_sensitive(lane.enabled)
        enabled.connect('toggled',lambda widget:(setattr(lane,'enabled',widget.get_active()),body.set_sensitive(widget.get_active())))
        self.cards[(id(slot),lane.parameter)] = dict(enabled=enabled,knob=knob,value=value,modulate=modulate)
        return card

    def option_card(self,slot,name,spec):
        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL,spacing=8)
        enabled = Gtk.CheckButton(label=spec['label'])
        enabled.set_active(name not in slot.disabled)
        card.pack_start(enabled,False,False,0)
        if spec['kind']=='choice':
            control = Gtk.ComboBoxText()
            for option in spec['choices']:
                control.append(option,option)
            control.set_active_id(str(slot.values[name]))
            control.connect('changed',lambda widget:slot.values.__setitem__(name,widget.get_active_id()))
        else:
            control = Gtk.CheckButton(label='On')
            control.set_active(slot.values[name])
            control.connect('toggled',lambda widget:slot.values.__setitem__(name,widget.get_active()))
        card.pack_start(control,False,False,0)
        control.set_sensitive(name not in slot.disabled)
        def toggle(widget):
            if widget.get_active():
                slot.disabled = [key for key in slot.disabled if key!=name]
            elif name not in slot.disabled:
                slot.disabled.append(name)
            control.set_sensitive(widget.get_active())
        enabled.connect('toggled',toggle)
        self.cards[(id(slot),name)] = dict(enabled=enabled,choice=control)
        return card

    def modulate(self,slot,lane,whole=False):
        title = 'Effect amount' if whole else lane.parameter.replace('_',' ')
        dialog = CurveDialog(self,lane,self.duration,f'{slot.effect.replace("_"," ")} — {title}')
        if dialog.run()==Gtk.ResponseType.OK:
            if whole:
                slot.amount = dialog.curve
            else:
                index = next(i for i,old in enumerate(slot.controls) if old is lane)
                slot.controls[index] = dialog.curve
            self.refresh()
        dialog.destroy()

    def add(self,*_):
        effect = choose_effect(self)
        if effect is not None:
            self.effects.append(effect)
            self.refresh()

    def remove(self,slot):
        self.effects = [effect for effect in self.effects if effect is not slot]
        self.refresh()

    def reorder(self,slot,direction):
        index = next(i for i,old in enumerate(self.effects) if old is slot)
        target = index+direction
        if 0<=target<len(self.effects):
            self.effects.insert(target,self.effects.pop(index))
            self.refresh()
