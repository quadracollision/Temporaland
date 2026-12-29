"""Fetch and parse Reddit and fallback feeds for Vintage Obscura."""

import json
import re
import time
from datetime import datetime
from urllib.error import HTTPError
from urllib.parse import parse_qs, urlencode, urlsplit
from urllib.request import Request, urlopen

from temporaman_vintage_cache import Track


REDDIT_FEED = "https://www.reddit.com/r/vintageobscura/new.json"
ARCHIVE_FEED = "https://arctic-shift.photon-reddit.com/api/posts/search"
RADIO_FEED = "https://public.api.bsky.app/xrpc/app.bsky.feed.getAuthorFeed"
VIDEO_ID = re.compile(r"[A-Za-z0-9_-]{11}\Z")
YEAR = re.compile(r"\s*\((?:18|19|20)[0-9?]{2}\)")
FEED_LABELS = {"reddit": "Reddit", "archive": "Reddit archive", "radio": "Vintage Obscura Radio"}
PAGE_SIZE = 50
ARCHIVE_START = 1325376000  # January 2012
ARCHIVE_FIELDS = "created_utc,title,url,link_flair_text,id"
ARCHIVE_RETRY_STATUS = (422, 502, 503, 504)
DAY_SECONDS = 86400
FLAIR_PAGE_SIZE = 100
FLAIR_SCAN_PAGES = 4


def video_link(url, validate):
    if not isinstance(url, str) or not validate(url):
        return None
    parts = urlsplit(url)
    path = parts.path.strip("/").split("/")
    if parts.hostname == "youtu.be":
        video = path[0]
    elif path[0] in {"shorts", "embed", "live", "v"} and len(path) >= 2:
        video = path[1]
    else:
        video = parse_qs(parts.query).get("v", [""])[0]
    return f"https://www.youtube.com/watch?v={video}" if VIDEO_ID.fullmatch(video) else None


def reddit_tracks(posts, validate):
    tracks = []
    for post in posts:
        video = video_link(post.get("url_overridden_by_dest") or post.get("url"), validate)
        if video:
            permalink = post.get("permalink") or ""
            if not permalink and re.fullmatch(r"[a-z0-9]+", post.get("id") or ""):
                permalink = f"/r/vintageobscura/comments/{post['id']}/"
            reddit = f"https://www.reddit.com{permalink}" if permalink.startswith("/") else ""
            tracks.append(Track(post["title"], video, post.get("link_flair_text") or "",
                                reddit, int(post.get("created_utc") or 0)))
    return tracks


def parse_reddit(document, validate):
    listing = document["data"]
    return reddit_tracks((entry["data"] for entry in listing["children"]), validate), listing.get("after")


def parse_archive(document, validate, limit=PAGE_SIZE):
    posts = document["data"]
    cursor = int(posts[-1]["created_utc"]) if len(posts) >= limit else None
    return reddit_tracks(posts, validate), cursor


def parse_radio(document, validate):
    tracks = []
    for entry in document.get("feed", []):
        record = entry["post"]["record"]
        links = [feature.get("uri") for facet in record.get("facets", [])
                 for feature in facet.get("features", []) if feature.get("uri")]
        external = record.get("embed", {}).get("external", {})
        links.append(external.get("uri"))
        video = next((link for url in links if (link := video_link(url, validate))), None)
        if video:
            title = record.get("text", "").split("\n", 1)[0].strip()
            # The feed sometimes appends a caption to the original title on the same line.
            year = YEAR.search(title)
            title = title[:year.end()] if year else title
            reddit = next((url for url in links if url and urlsplit(url).hostname in
                           ("redd.it", "www.reddit.com", "reddit.com")), "")
            try:
                published = int(datetime.fromisoformat(record.get("createdAt", "")).timestamp())
            except (TypeError, ValueError):
                published = 0
            tracks.append(Track(title or external.get("title") or video, video, reddit=reddit, published=published))
    return tracks, document.get("cursor")


def fetch_feed(source, cursor, validate):
    if source == "reddit":
        query = {"limit": PAGE_SIZE, "raw_json": 1}
        if cursor:
            query["after"] = cursor
        base, parse = REDDIT_FEED, parse_reddit
    elif source == "archive":
        return fetch_archive_page(cursor, validate, PAGE_SIZE)
    else:
        query = {"actor": "vintageobscura.net", "limit": PAGE_SIZE}
        if cursor:
            query["cursor"] = cursor
        base, parse = RADIO_FEED, parse_radio
    return parse(fetch_json(base, query), validate)


def fetch_archive_page(cursor, validate, limit):
    before = int(time.time()) if cursor is None else cursor
    if before <= ARCHIVE_START:
        return [], None
    query = {"subreddit": "vintageobscura", "limit": limit, "sort": "desc",
             "fields": ARCHIVE_FIELDS, "before": before}
    for days in (30, 7):
        after = max(ARCHIVE_START, before - days * DAY_SECONDS)
        try:
            document = fetch_json(ARCHIVE_FEED, query | {"after": after})
        except HTTPError as error:
            if days == 7 or error.code not in ARCHIVE_RETRY_STATUS:
                raise
        except TimeoutError:
            if days == 7:
                raise
        else:
            tracks, next_cursor = parse_archive(document, validate, limit=limit)
            # A short page ends the date window, even if there are older posts.
            next_cursor = next_cursor or after
            return tracks, next_cursor if ARCHIVE_START < next_cursor < before else None


def fetch_flair(flair, cursor, validate):
    # Archive flair searches can time out. Page by date and cache all YouTube
    # tracks encountered so the other flair filters can use them as well.
    tracks = []
    for _ in range(FLAIR_SCAN_PAGES):
        try:
            page, cursor = fetch_archive_page(cursor, validate, FLAIR_PAGE_SIZE)
        except OSError:
            if tracks:
                return tracks, cursor
            raise
        tracks.extend(page)
        if cursor is None or any(track.flair == flair for track in page):
            break
    return tracks, cursor


def fetch_json(base, query):
    request = Request(f"{base}?{urlencode(query)}", headers={
        "User-Agent": "TemporamanVintage/1.0 (desktop music browser)",
        "Accept": "application/json",
    })
    with urlopen(request, timeout=10) as response:
        return json.loads(response.read(2 * 1024 * 1024))
