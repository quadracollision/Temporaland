"""Writer for plain-text Pure Data canvases."""

import math


def atom(value):
    if isinstance(value, (float, int)):
        if not math.isfinite(value):
            raise ValueError("A Pd object argument must be finite")
        return format(value, ".12g")
    return "".join("\\" + char if char in "\\ ;,$" else char for char in str(value))


class PdGraph:
    def __init__(self, width=1050, height=770):
        self.objects = [f"#N canvas 70 70 {width} {height} 12;"]
        self.declarations = []
        self.connections = []

    def _add(self, kind, x, y, line):
        index = len(self.objects) - 1
        self.objects.append(f"#X {kind} {x} {y} {line};")
        return index

    def declare(self, *arguments):
        self.declarations.append("#X declare " + " ".join(map(atom, arguments)) + ";")

    def obj(self, x, y, *arguments):
        return self._add("obj", x, y, " ".join(map(atom, arguments)))

    def msg(self, x, y, *arguments):
        return self._add("msg", x, y, " ".join(map(atom, arguments)))

    def text(self, x, y, value):
        return self._add("text", x, y, " ".join(atom(word) for word in value.split()))

    def connect(self, source, dest, outlet=0, inlet=0):
        self.connections.append(f"#X connect {source} {outlet} {dest} {inlet};")

    def serial(self, *nodes):
        for source, dest in zip(nodes, nodes[1:]):
            self.connect(source, dest)

    def text_file(self):
        return "\n".join(self.objects[:1] + self.declarations + self.objects[1:] + self.connections) + "\n"
