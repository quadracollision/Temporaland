"""Control backing-app transports without replacing FigSynth's own playback."""
import queue
import threading
import tkinter as tk


SOURCES = (
    ("tape", "TempTape", (("Play from cursor", "play"), ("Stop", "stop"))),
    ("acid", "TemporAcid", (("Play sequence", "play"), ("Play current page", "play_page"), ("Stop", "stop"))),
    ("sampler", "TempSamp", (("Play pattern", "play"), ("Play song", "play_song"), ("Stop", "stop"))),
)


def transport_command(source, action):
    allowed = {key: (label, {value for _, value in commands}) for key, label, commands in SOURCES}
    if source not in allowed or action not in allowed[source][1]:
        raise ValueError("Unknown playback source or command")
    label = allowed[source][0]
    # Import lazily: menus can be opened even in a standalone source checkout
    # without a live workspace. The installed shared client owns socket paths.
    from sample_share import ensure_app, request
    try:
        state = request(source) if action == "stop" else ensure_app(source)
    except (FileNotFoundError, ConnectionRefusedError):
        return f"{label} is not open."
    if action == "stop":
        # Stop also cancels pending playback; it never launches another app.
        request(source, "stop")
        return f"Stopped {label}."
    # Tape and Acid expose toggle-style Play commands. Never toggle off or
    # restart an existing backing performance when the user asks to play it.
    if state.get("playing"):
        return f"{label} is already playing. Stop it first to change playback mode."
    if state.get("busy"):
        raise ValueError(f"{label} is busy. {state.get('status', 'Finish its current operation first.')}")
    request(source, action)
    return f"Started {label}. Play FigSynth alongside it."


class PlaybackMenu:
    """One serialized worker keeps socket waits out of Tk's event loop."""
    def __init__(self, root, status, sender=transport_command):
        self.root, self.status, self.sender = root, status, sender
        self.commands, self.results = queue.Queue(), queue.Queue()
        self.worker = None
        self.menu = None
        self.closed = False
        self.poll_id = root.after(75, self.poll)
        root.bind("<Destroy>", self.destroyed, add="+")

    def attach(self, button):
        button.bind("<Button-3>", self.popup, add="+")
        return button

    def popup(self, event):
        if self.closed:
            return "break"
        if self.menu is not None:
            self.menu.destroy()
        menu = self.menu = tk.Menu(self.root, tearoff=False)
        menu.add_command(label="Play alongside FigSynth", state="disabled")
        menu.add_separator()
        for source, label, commands in SOURCES:
            child = tk.Menu(menu, tearoff=False)
            for text, action in commands:
                child.add_command(label=text, command=lambda s=source, a=action: self.send(s, a))
            menu.add_cascade(label=label, menu=child)
        try:
            menu.tk_popup(event.x_root, event.y_root)
        finally:
            menu.grab_release()
        return "break"

    def send(self, source, action):
        if self.closed:
            return
        label = next((label for key, label, _ in SOURCES if key == source), source)
        self.status.set(f"{'Stopping' if action == 'stop' else 'Starting'} {label}…")
        self.commands.put((source, action))
        if self.worker is None:
            self.worker = threading.Thread(target=self.work, daemon=True)
            self.worker.start()

    def work(self):
        while True:
            command = self.commands.get()
            if command is None or self.closed:
                return
            try:
                self.results.put(self.sender(*command))
            except Exception as error:
                self.results.put(f"Playback command failed: {error}")

    def poll(self):
        if self.closed:
            return
        while True:
            try:
                self.status.set(self.results.get_nowait())
            except queue.Empty:
                break
        self.poll_id = self.root.after(75, self.poll)

    def destroyed(self, event):
        if event.widget is self.root:
            self.close()

    def close(self):
        if self.closed:
            return
        self.closed = True
        self.commands.put(None)
        try:
            self.root.after_cancel(self.poll_id)
            if self.menu is not None:
                self.menu.destroy()
        except tk.TclError:
            pass
