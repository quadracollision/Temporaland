"""Persistent cache for the Vintage Obscura discovery feed."""

import json
import os
import sqlite3
import time
from contextlib import closing
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Track:
    title: str
    video: str
    flair: str = ""
    reddit: str = ""
    published: int = 0


class TrackCache:
    def __init__(self, path=None):
        data = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local/share"))
        self.path = Path(path) if path is not None else data / "temporaman" / "vintage-obscura.sqlite3"
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with closing(self.connect()) as db, db:
            db.executescript("""
                CREATE TABLE IF NOT EXISTS tracks (
                    video TEXT PRIMARY KEY,
                    title TEXT NOT NULL,
                    flair TEXT NOT NULL,
                    reddit TEXT NOT NULL,
                    published INTEGER NOT NULL
                );
                CREATE TABLE IF NOT EXISTS feeds (
                    source TEXT PRIMARY KEY,
                    cursor TEXT NOT NULL,
                    updated INTEGER NOT NULL
                );
                CREATE TABLE IF NOT EXISTS playback_settings (
                    id INTEGER PRIMARY KEY CHECK (id = 1),
                    autoplay INTEGER NOT NULL,
                    shuffle INTEGER NOT NULL
                );
            """)

    def connect(self):
        return sqlite3.connect(self.path, timeout=2)

    def read(self):
        with closing(self.connect()) as db:
            tracks = [Track(*row) for row in db.execute("""
                SELECT title, video, flair, reddit, published
                FROM tracks ORDER BY published DESC, rowid ASC
            """)]
            feeds = {source: json.loads(cursor) for source, cursor in db.execute("""
                SELECT source, cursor FROM feeds WHERE source NOT LIKE 'flair:%' ORDER BY updated DESC
            """)}
        return tracks, feeds

    def playback_settings(self):
        with closing(self.connect()) as db:
            row = db.execute("SELECT autoplay, shuffle FROM playback_settings WHERE id = 1").fetchone()
            return tuple(map(bool, row)) if row else (False, False)

    def save_playback_settings(self, autoplay, shuffle):
        with closing(self.connect()) as db, db:
            db.execute("INSERT OR REPLACE INTO playback_settings VALUES (1, ?, ?)", (autoplay, shuffle))

    def flair_cursors(self):
        with closing(self.connect()) as db:
            return {source.removeprefix("flair:"): json.loads(cursor) for source, cursor in db.execute(
                "SELECT source, cursor FROM feeds WHERE source LIKE 'flair:%'")}

    def save_page(self, source, cursor, tracks, *, more):
        with closing(self.connect()) as db, db:
            if not more:
                previous = db.execute("SELECT cursor FROM feeds WHERE source = ?", (source,)).fetchone()
                if previous is not None:
                    cursor = json.loads(previous[0])
            db.executemany("""
                INSERT INTO tracks (title, video, flair, reddit, published)
                VALUES (?, ?, ?, ?, ?)
                ON CONFLICT(video) DO UPDATE SET
                    title = excluded.title,
                    flair = excluded.flair,
                    reddit = CASE WHEN excluded.reddit <> '' THEN excluded.reddit ELSE tracks.reddit END,
                    published = MAX(tracks.published, excluded.published)
                WHERE (excluded.flair <> '' AND tracks.flair = '')
                   OR (excluded.published >= tracks.published AND (
                       excluded.flair <> '' OR tracks.flair = ''
                   ))
            """, [(row.title, row.video, row.flair, row.reddit, row.published) for row in tracks])
            db.execute("""
                INSERT INTO feeds (source, cursor, updated) VALUES (?, ?, ?)
                ON CONFLICT(source) DO UPDATE SET cursor = excluded.cursor, updated = excluded.updated
            """, (source, json.dumps(cursor), time.time_ns()))
