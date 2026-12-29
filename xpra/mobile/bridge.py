"""Run app commands on its GUI thread through a private local socket."""
import json
import atexit
import os
from pathlib import Path
import socket
import time


class AppBridge:
    def __init__(self, name, state, command, layout=None):
        self.state = state
        self.command = command
        self.layout = layout
        directory = Path(os.environ.get("TEMPORAMAN_MOBILE_RUNTIME",
                                       os.environ.get("XDG_RUNTIME_DIR", "/tmp") + "/temporaman-mobile"))
        directory.mkdir(mode=0o700, parents=True, exist_ok=True)
        self.path = directory / (name + ".sock")
        self.server = socket.socket(socket.AF_UNIX)
        self.path.unlink(missing_ok=True)
        self.server.bind(str(self.path))
        os.chmod(self.path, 0o600)
        self.server.listen(16)
        self.server.setblocking(False)
        self.clients = {}
        self.output = {}
        atexit.register(self.close)

    def poll(self):
        for _ in range(8):
            try:
                client, _ = self.server.accept()
            except BlockingIOError:
                break
            client.setblocking(False)
            self.clients[client] = (bytearray(), time.monotonic())
        for client, (buffer, started) in list(self.clients.items()):
            if client in self.output:
                self.flush(client, started)
                continue
            try:
                chunk = client.recv(16384)
                buffer.extend(chunk)
                if len(buffer) > 16384:
                    raise ValueError("Command is too large.")
                if b"\n" not in buffer:
                    if not chunk or time.monotonic() - started > 1:
                        self.drop(client)
                    continue
                parts = buffer.decode().split("\n", 1)[0].split("\t")
                result = ({"layout": self.layout()} if parts[0] == "layout" and self.layout else
                          self.command(parts[0], parts[1:]) if parts[0] != "state" else None)
                payload = result if result is not None else {"running": True, "state": self.state()}
            except BlockingIOError:
                if time.monotonic() - started > 1:
                    self.drop(client)
                continue
            except Exception as error:
                payload = {"error": str(error)}
            try:
                self.output[client] = memoryview(json.dumps(payload, allow_nan=False).encode() + b"\n")
                self.flush(client, started)
            except (OSError, ValueError):
                self.drop(client)
        return True

    def flush(self, client, started):
        try:
            data = self.output[client]
            sent = client.send(data)
            if sent < len(data) and time.monotonic() - started < 1:
                self.output[client] = data[sent:]
                return
        except BlockingIOError:
            if time.monotonic() - started < 1:
                return
        except OSError:
            pass
        self.drop(client)

    def drop(self, client):
        self.clients.pop(client, None)
        self.output.pop(client, None)
        client.close()

    def close(self):
        if self.server.fileno() < 0:
            return
        for client in list(self.clients):
            self.drop(client)
        self.server.close()
        self.path.unlink(missing_ok=True)
