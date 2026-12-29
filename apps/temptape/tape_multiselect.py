"""Track and clip groups for aligned audio copy and movement."""
from dataclasses import replace
from gi.repository import Gdk


class MultiSelection:
    def init_multi_selection(self):
        self.selected_tracks = set()
        self.selected_clips = []
        self.group_drag = None
        self.clipboard_track = 0

    def clear_group(self):
        self.selected_tracks.clear()
        self.selected_clips.clear()

    def group_selected(self, clip):
        return clip.track in self.selected_tracks or any(clip is chosen for chosen in self.selected_clips)

    def selected_audio(self):
        clips = [clip for clip in self.tape.clips if self.group_selected(clip)]
        if not clips and self.selected and any(self.selected is clip for clip in self.tape.clips):
            clips = [self.selected]
        return clips

    def select_track_group(self, event):
        index = self.track
        if event.state & Gdk.ModifierType.SHIFT_MASK:
            anchor = min(len(self.tape.tracks)-1, getattr(self, 'track_anchor', index))
            self.selected_tracks.update(range(min(anchor, index), max(anchor, index) + 1))
        elif event.state & Gdk.ModifierType.CONTROL_MASK:
            if index in self.selected_tracks:
                self.selected_tracks.remove(index)
            else:
                self.selected_tracks.add(index)
            self.track_anchor = index
        else:
            self.selected_tracks = {index}
            self.track_anchor = index
        self.selected_clips.clear()
        self.selection = self.range_anchor = None
        self.selected = next((clip for clip in self.tape.clips if clip.track in self.selected_tracks), None)
        self.canvas.queue_draw()
        self.track_headers.queue_draw()
        self.message(f"{len(self.selected_tracks)} tracks selected · Ctrl-click to add/remove · drag audio to move · Ctrl+C / X / V")

    def toggle_clip_group(self, clip):
        chosen = self.selected_audio()
        self.selected_tracks.clear()
        if any(clip is old for old in chosen):
            chosen = [old for old in chosen if old is not clip]
        else:
            chosen.append(clip)
        self.selected_clips = chosen
        self.selected = chosen[-1] if chosen else None
        self.selection = self.range_anchor = None
        self.canvas.queue_draw()
        self.track_headers.queue_draw()

    def begin_group_drag(self, clip, event):
        clips = self.selected_audio()
        if len(clips) < 2 or not any(clip is old for old in clips):
            return False
        self.group_drag = (clip, event.x, event.y, [(old, replace(old)) for old in clips],
                           self.tape.document(), set(self.selected_tracks))
        return True

    def move_group(self, x, y, state):
        anchor, origin, old_y, originals, _, tracks = self.group_drag
        original = next(old for clip, old in originals if clip is anchor)
        moved = abs(x - origin) >= 2 or abs(y - old_y) >= 2
        delta = self.at(self.x(original.tick) + x - origin, state) - original.tick if moved else 0
        delta = max(delta, -min(old.tick for _, old in originals))
        rows = tracks or {old.track for _, old in originals}
        track_delta = self.row(y) - original.track if moved else 0
        track_delta = max(-min(rows), min(len(self.tape.tracks) - 1 - max(rows), track_delta))
        for clip, old in originals:
            clip.tick, clip.track = old.tick + delta, old.track + track_delta
        self.selected_tracks = {track + track_delta for track in tracks}
        self.canvas.queue_draw()
        self.track_headers.queue_draw()

    def finish_group_drag(self):
        anchor, _, _, originals, document, _ = self.group_drag
        self.group_drag = None
        if any((clip.tick, clip.track) != (old.tick, old.track) for clip, old in originals):
            self.history.append(document)
            del self.history[:-64]
            self.track, self.cursor = anchor.track, anchor.tick
            self.changed()
