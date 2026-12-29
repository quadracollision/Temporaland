"""Shared downloader and Vintage Obscura controls for touch browsers."""
from .bridge import AppBridge
from .values import number


def attach(app):
    browser = app.browser

    def state():
        result = {
            "url": app.url.get(), "format": app.format.get(), "start": app.start_time.get(),
            "end": app.end_time.get(), "status": app.status.get(), "busy": app.running,
        }
        if browser is not None:
            offset = getattr(app, "_mobile_offset", 0)
            player = browser.player
            result.update({
                "search": browser.search.get(), "flair": browser.filter.get(),
                "flairs": list(browser.filter_box.cget("values")), "total": len(browser.filtered),
                "offset": offset, "loading": browser.loading,
                "tracks": [{"id": i, "title": track.title, "flair": track.flair}
                           for i, track in enumerate(browser.filtered[offset:offset + 150], offset)],
                "playing": player.job is not None, "position": player.position.get(),
                "duration": player.media.duration if player.media else 0,
                "playback": player.preview_status.get(), "recording": bool(player.recording or player.record_armed),
                "recordStatus": player.record_status.get(), "shuffle": browser.shuffle.get(),
                "autoplay": browser.autoplay.get(),
            })
        return result

    def command(action, args):
        if action in ("url", "start", "end"):
            entry = {"url": app.url, "start": app.start_time, "end": app.end_time}[action]
            entry.delete(0, "end")
            entry.insert(0, args[0])
        elif action == "format":
            if args[0] not in ("WAV", "MP3", "FLAC"):
                raise ValueError("Choose an audio format.")
            app.format.set(args[0])
        elif action == "download":
            app.start()
        elif action == "cancel":
            app.stop()
        elif action == "tape":
            track = number(args[0], 1, 4096, True)
            app.start(to_tape=True, tape_track=track)
        elif browser is None:
            raise ValueError("Unknown control.")
        elif action in ("search", "flair"):
            if action == "flair" and args[0] not in browser.filter_box.cget("values"):
                raise ValueError("Choose a listed flair.")
            getattr(browser, "filter" if action == "flair" else "search").set(args[0])
            app._mobile_offset = 0
        elif action == "offset":
            app._mobile_offset = number(args[0], 0, max(0, len(browser.filtered) - 1), True)
        elif action == "more":
            browser.refresh(more=True)
        elif action == "refresh":
            browser.refresh()
        elif action == "select":
            index = number(args[0], 0, len(browser.filtered) - 1, True)
            browser.list.selection_clear(0, "end")
            browser.list.selection_set(index)
            browser.choose()
        elif action == "play":
            browser.play_requested()
        elif action == "stop":
            browser.player.stop_preview()
        elif action == "seek":
            if not browser.player.media:
                raise ValueError("Load a track first.")
            offset = number(args[0], 0, browser.player.media.duration)
            browser.player.start_playback(offset)
        elif action == "record":
            browser.player.toggle_record()
        elif action in ("shuffle", "autoplay"):
            getattr(browser, action).set(bool(number(args[0], 0, 1, True)))
            if action == "shuffle":
                browser.toggle_shuffle()
            else:
                browser.save_playback_settings()
        else:
            raise ValueError("Unknown control.")

    name = "vintage" if browser is not None else "downloader"
    from .native_layout import tk_layout
    bridge = AppBridge(name, state, command, lambda: tk_layout(app.root))
    def poll():
        bridge.poll()
        app.root.after(30, poll)
    app.root.after(30, poll)
    return bridge
