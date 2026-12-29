#!/usr/bin/env python3
"""Report the active studio window's client rectangle for mobile viewing."""

import json
import os
import re
import subprocess
import threading
import time
import ctypes
from ctypes.util import find_library
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


X11_ENV = {**os.environ, "LC_ALL": "C"}
GEOMETRY = ("Absolute upper-left X", "Absolute upper-left Y", "Width", "Height")
cache_lock = threading.Lock()
cached_until = 0.0
cached_window = None
_ignore_x_error = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p)(lambda *_: 0)


class WindowAttributes(ctypes.Structure):
    _fields_ = [(name, kind) for name, kind in (
        ("x", ctypes.c_int), ("y", ctypes.c_int), ("width", ctypes.c_int), ("height", ctypes.c_int),
        ("border_width", ctypes.c_int), ("depth", ctypes.c_int), ("visual", ctypes.c_void_p),
        ("root", ctypes.c_ulong), ("class_", ctypes.c_int), ("bit_gravity", ctypes.c_int),
        ("win_gravity", ctypes.c_int), ("backing_store", ctypes.c_int),
        ("backing_planes", ctypes.c_ulong), ("backing_pixel", ctypes.c_ulong),
        ("save_under", ctypes.c_int), ("colormap", ctypes.c_ulong),
        ("map_installed", ctypes.c_int), ("map_state", ctypes.c_int),
        ("all_event_masks", ctypes.c_long), ("your_event_mask", ctypes.c_long),
        ("do_not_propagate_mask", ctypes.c_long), ("override_redirect", ctypes.c_int),
        ("screen", ctypes.c_void_p))]


def popup_rectangles():
    """Read native menus/tooltips; never move, focus, resize, or grab a window."""
    lib = ctypes.CDLL(find_library("X11"))
    lib.XOpenDisplay.restype = ctypes.c_void_p
    lib.XOpenDisplay.argtypes = [ctypes.c_char_p]
    lib.XDefaultRootWindow.restype = ctypes.c_ulong
    lib.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    lib.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)), ctypes.POINTER(ctypes.c_uint)]
    lib.XGetWindowAttributes.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(WindowAttributes)]
    lib.XFree.argtypes = [ctypes.c_void_p]
    lib.XCloseDisplay.argtypes = [ctypes.c_void_p]
    lib.XSetErrorHandler.argtypes = [ctypes.c_void_p]
    lib.XSetErrorHandler(_ignore_x_error)
    display = lib.XOpenDisplay(None)
    if not display:
        return []
    result = []
    try:
        root, parent, count = ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_uint()
        children = ctypes.POINTER(ctypes.c_ulong)()
        if lib.XQueryTree(display, lib.XDefaultRootWindow(display), ctypes.byref(root), ctypes.byref(parent), ctypes.byref(children), ctypes.byref(count)):
            try:
                for index in range(min(count.value, 512)):
                    attrs = WindowAttributes()
                    if lib.XGetWindowAttributes(display, children[index], ctypes.byref(attrs)) and attrs.map_state == 2 and attrs.override_redirect and attrs.width >= 20 and attrs.height >= 8:
                        result.append({"x": attrs.x, "y": attrs.y, "width": attrs.width + 2*attrs.border_width,
                                       "height": attrs.height + 2*attrs.border_width})
            finally:
                lib.XFree(children)
    finally:
        lib.XCloseDisplay(display)
    return result[-8:]


def x11(*args):
    return subprocess.run(args, capture_output=True, text=True, check=True, timeout=0.4, env=X11_ENV).stdout


def active_window():
    global cached_until, cached_window
    with cache_lock:
        if time.monotonic() < cached_until:
            return cached_window
        cached_window = None
        try:
            active = x11("xprop", "-root", "_NET_ACTIVE_WINDOW")
            match = re.search(r"window id # (0x[0-9a-f]+)", active)
            if match and int(match[1], 16):
                info = x11("xwininfo", "-id", match[1])
                fields = dict(re.findall(r"^\s*([^:\n]+):\s*(-?\d+)\s*$", info, flags=re.M))
                x, y, width, height = (int(fields[key]) for key in GEOMETRY)
                if width > 0 and height > 0:
                    props = x11("xprop", "-id", match[1], "WM_CLASS", "_NET_WM_NAME", "WM_NAME", "WM_TRANSIENT_FOR")
                    classes = next((line for line in props.splitlines() if line.startswith("WM_CLASS")), "")
                    title_line = next((line for line in props.splitlines() if line.startswith("_NET_WM_NAME") and '"' in line),
                                      next((line for line in props.splitlines() if line.startswith("WM_NAME")), ""))
                    title = title_line.split('"', 1)[-1].rsplit('"', 1)[0] if '"' in title_line else ""
                    cached_window = {"x": x, "y": y, "width": width, "height": height,
                                     "id": match[1], "class": classes, "title": title,
                                     "transient": bool(re.search(r"WM_TRANSIENT_FOR.*0x[1-9a-f]", props)),
                                     "popups": popup_rectangles()}
        except (OSError, subprocess.SubprocessError, KeyError, ValueError):
            pass
        cached_until = time.monotonic() + 0.25
        return cached_window


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/active-window":
            self.send_error(404)
            return
        payload = json.dumps(active_window()).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, format, *args):
        pass


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(os.environ.get("TEMPORAMAN_WINDOW_PORT", "14506"))), Handler).serve_forever()
