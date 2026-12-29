"""Cursor placement keeps the handoff explicit and append backward compatible."""
import json
from pathlib import Path
import sys
import tempfile
import wave
from unittest import TestCase, mock


_REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(_REPO / "libs/runtime"))
from temporaman_paths import configure
configure(__file__, apps=("temptape", "figsynth2"))
import tape_project as project


class CursorSendTests(TestCase):
    def test_cursor_manifest_and_legacy_append(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "source.wav"
            with wave.open(str(source), "wb") as wav:
                wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
                wav.writeframes(b"\0\0" * 480)
            with mock.patch.object(project, "AUDIO", root / "audio"), mock.patch.object(project, "INBOX", root / "inbox"):
                project.send_files([source], stems=False, append_tracks=[2], insert_tick=6720)
                meta = json.loads(next((root / "inbox").glob("*.json")).read_text())
                self.assertEqual(meta["insert_tick"], 6720)
                self.assertEqual(meta["append_tracks"], [2])
                for packet in (root / "inbox").glob("*.json"):
                    packet.unlink()
                project.send_files([source], stems=False, append_tracks=[2])
                self.assertNotIn("insert_tick", json.loads(next((root / "inbox").glob("*.json")).read_text()))
                for invalid in (-1, True, 1.5, "1", 1_000_000_001):
                    with self.assertRaises(ValueError):
                        project.send_files([source], insert_tick=invalid)

    def test_live_cursor_response_validation(self):
        with mock.patch.object(project.socket, "socket") as make:
            client = make.return_value.__enter__.return_value
            for value in (0, 6720, 1_000_000_000):
                client.recv.return_value = json.dumps({"state": {"cursor": value}}).encode() + b"\n"
                self.assertEqual(project.editor_cursor(), value)
            for reply in ({"state": {"cursor": True}}, {"error": "closed"}, [], {"state": None}):
                client.recv.return_value = json.dumps(reply).encode() + b"\n"
                with self.assertRaises(ValueError):
                    project.editor_cursor()
