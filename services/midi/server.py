#!/usr/bin/env python3
"""Relay a browser's MIDI messages to a stable ALSA sequencer port."""

import asyncio
from http import HTTPStatus

import rtmidi
from websockets.exceptions import ConnectionClosed
from websockets.legacy.server import serve


def valid_midi(message: bytes) -> bool:
    if not isinstance(message, bytes) or not message:
        return False
    status = message[0]
    if 0x80 <= status < 0xF0:
        length = 2 if status >> 4 in (0xC, 0xD) else 3
    else:
        length = {0xF2: 3, 0xF3: 2, 0xF6: 1, 0xF8: 1, 0xFA: 1, 0xFB: 1, 0xFC: 1}.get(status, 0)
    return len(message) == length and all(value < 0x80 for value in message[1:])


async def check_origin(path, headers):
    hosts = headers.get_all("Host")
    if path != "/midi" or len(hosts) != 1 or headers.get_all("Origin") != [f"https://{hosts[0]}"]:
        return HTTPStatus.FORBIDDEN, [], b"Open MIDI Input from Temporaman.\n"
    return None


class Relay:
    def __init__(self, output):
        self.output = output
        self.connected = False

    async def handle(self, socket):
        if self.connected:
            await socket.close(1013, "Another controller is connected.")
            return
        self.connected = True
        used_channels = set()
        held = set()
        loop = asyncio.get_running_loop()
        updated = loop.time()
        budget = 1200
        try:
            await socket.send("ready")
            async for message in socket:
                if not valid_midi(message):
                    await socket.close(1008, "Invalid MIDI message.")
                    break
                now = loop.time()
                budget = min(1200, budget + (now - updated) * 1200) - 1
                updated = now
                if budget < 0:
                    await socket.close(1008, "Too many MIDI messages.")
                    break
                status = message[0]
                if status < 0xF0:
                    channel = status & 0xF
                    used_channels.add(channel)
                    if status >> 4 == 0x9 and message[2]:
                        held.add((channel, message[1]))
                    elif status >> 4 in (0x8, 0x9):
                        held.discard((channel, message[1]))
                self.output.send_message(list(message))
        except ConnectionClosed:
            pass
        finally:
            try:
                for channel, key in sorted(held):
                    self.output.send_message([0x80 | channel, key, 0])
                for channel in sorted(used_channels):
                    for control in (64, 66, 123):
                        self.output.send_message([0xB0 | channel, control, 0])
            finally:
                self.connected = False


async def main():
    output = rtmidi.MidiOut(rtmidi.API_LINUX_ALSA, "Temporaman MIDI")
    output.open_virtual_port("Browser MIDI")
    relay = Relay(output)
    async with serve(relay.handle, "127.0.0.1", 14504, process_request=check_origin,
                     max_size=3, max_queue=32, compression=None, ping_interval=15, ping_timeout=10):
        await asyncio.Future()


if __name__ == "__main__":
    asyncio.run(main())
