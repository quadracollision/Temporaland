"""Describe visible native widget panels without changing their layout or size."""


def tk_layout(root):
    origin = (root.winfo_rootx(), root.winfo_rooty())
    regions = []
    targets = []

    def rect(widget):
        return [widget.winfo_rootx() - origin[0], widget.winfo_rooty() - origin[1],
                widget.winfo_width(), widget.winfo_height()]

    def add(box, name="", scale=1.5, fit=False):
        if box[2] > 3 and box[3] > 3:
            regions.append({"rect": box, "name": name, "scale": scale, "fit": fit})

    def visit(widget, depth=0):
        box = rect(widget)
        if hasattr(widget, "label") and type(widget).__name__ == "Knob":
            targets.append({"name": widget.label, "rect": box, "kind": "knob"})
        children = [child for child in widget.winfo_children()
                    if child.winfo_ismapped() and child.winfo_toplevel() is root]
        kind = widget.winfo_class()
        if kind in ("TNotebook", "Notebook") and children:
            top = min(rect(c)[1] for c in children)
            height = max(0, top - box[1])
            found = {}
            for x in range(0, box[2], 2):
                try:
                    index = widget.index(f"@{x},{max(1,height//2)}")
                except Exception:
                    continue
                if index not in found:
                    found[index] = [x, x+2]
                else:
                    found[index][1] = x+2
            if found:
                for index, (left, right) in found.items():
                    add([box[0]+left, box[1], right-left, height], str(widget.tab(index, "text")).strip(), 1.8)
            else:
                add([box[0], box[1], box[2], height], "Tabs", 1.8)
        container = kind in ("Frame", "TFrame", "Labelframe", "TLabelframe", "Panedwindow", "TPanedwindow", "TNotebook")
        if not children or not container or depth > 7 or (box[2] <= 240 and box[3] <= 300):
            add(box, type(widget).__name__, scale=1.5 if kind not in ("Canvas", "Text", "Listbox", "Treeview") else 1.25,
                fit=type(widget).__name__ == "Waveform")
            return
        # Preserve control groups and native spacing. Split wide rows only at widget edges.
        if kind in ("Labelframe", "TLabelframe"):
            top = min(rect(c)[1] for c in children)
            add([box[0], box[1], box[2], max(0, top-box[1])], "Group label")
        pending = []
        def flush():
            if not pending:
                return
            xs, ys = [r[0] for r in pending], [r[1] for r in pending]
            add([min(xs), min(ys), max(r[0]+r[2] for r in pending)-min(xs),
                 max(r[1]+r[3] for r in pending)-min(ys)])
            pending.clear()
        for child in children:
            bounds = rect(child)
            child_kind = child.winfo_class()
            if hasattr(child, "label") and type(child).__name__ == "Knob":
                targets.append({"name": child.label, "rect": bounds, "kind": "knob"})
            is_container = child_kind in ("Frame", "TFrame", "Labelframe", "TLabelframe", "TNotebook", "Panedwindow", "TPanedwindow")
            if is_container or bounds[2] > 240 or bounds[3] > 150:
                flush()
                visit(child, depth + 1)
            else:
                if pending and (abs(bounds[1]-pending[0][1]) > 30 or
                                max(bounds[0]+bounds[2], pending[0][0]+pending[0][2])-min(bounds[0],pending[0][0]) > 240):
                    flush()
                pending.append(bounds)
        flush()

    for child in root.winfo_children():
        if child.winfo_ismapped() and child.winfo_toplevel() is root:
            visit(child)
    return {"window": {"x": origin[0], "y": origin[1], "width": root.winfo_width(), "height": root.winfo_height()},
            "regions": regions, "targets": targets}


def gtk_layout(editor):
    from gi.repository import Gtk
    window = editor.window
    _, ox, oy = window.get_window().get_origin()
    def bounds(widget):
        point = widget.translate_coordinates(window, 0, 0)
        return [point[0], point[1], widget.get_allocated_width(), widget.get_allocated_height()]
    regions = []
    for row in (editor.tools, editor.edit, editor.timeline_tools):
        pending = []
        def flush():
            if pending:
                x, y = min(r[0] for r in pending), min(r[1] for r in pending)
                regions.append({"rect": [x, y, max(r[0]+r[2] for r in pending)-x,
                                          max(r[1]+r[3] for r in pending)-y], "scale": 1.6})
                pending.clear()
        for child in row.get_children():
            if child.get_visible():
                box = bounds(child)
                if pending and box[0]+box[2]-pending[0][0] > 320:
                    flush()
                pending.append(box)
        flush()
    # The timeline remains a single native editing surface, including pinned track headers.
    timeline = editor.scroll.get_parent()
    regions += [{"rect": bounds(timeline), "name": "Timeline", "scale": 1.25},
                {"rect": bounds(editor.status), "name": "Status", "scale": 1.3}]
    return {"window": {"x": ox, "y": oy, "width": window.get_allocated_width(), "height": window.get_allocated_height()},
            "regions": regions}
