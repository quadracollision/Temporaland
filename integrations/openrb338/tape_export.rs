//! Render the desktop song through OpenRB's exporter, one mixer channel at a time.
use std::path::PathBuf;
use std::process::Command;

use orb_cli::encode::Format;
use orb_cli::mods::ModOpts;
use orb_cli::render::{DEFAULT_IDLE_BLOCKS, DEFAULT_QUALITY, Renderer};
use orb_engine::song::Song;

const MACHINES: [&str; 4] = ["303 A", "303 B", "808", "909"];
fn sender() -> PathBuf {
    std::env::var_os("TEMPORATAPE_SEND").map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/usr/local/bin/temporatape-send"))
}

pub(super) fn available() -> bool {
    if !sender().is_file() {
        return false;
    }
    let root = std::env::var_os("TEMPORATAPE_HOME").map(PathBuf::from).or_else(|| {
        std::env::var_os("HOME").map(|home| PathBuf::from(home).join(".local/share/temporatape"))
    });
    root.and_then(|path| std::fs::File::open(path.join("editor.lock")).ok())
        .is_some_and(|lock| matches!(lock.try_lock_shared(), Err(std::fs::TryLockError::WouldBlock)))
}

pub(super) fn stems(label: &str, mut song: Song, mods: ModOpts) -> Result<(), String> {
    if song.globals.song_mode == 0 {
        // The active pattern plays for one bar from the beginning.
        song.globals.loop_start = 0;
        song.globals.loop_end = 768;
    }
    let ticks = song.globals.loop_end.saturating_sub(song.globals.loop_start);
    if ticks == 0 || song.globals.tempo == 0 {
        return Err("The export loop is empty.".into());
    }

    let directory = tempfile::Builder::new()
        .prefix("openrb-tape-")
        .tempdir()
        .map_err(|e| e.to_string())?;
    let mut renderer = Renderer::new(mods);
    let mut paths: Vec<PathBuf> = Vec::new();
    for (active, machine) in MACHINES.iter().enumerate() {
        let mut stem = song.clone();
        for (index, channel) in stem.mixer.channels.iter_mut().enumerate() {
            if index != active {
                channel.enabled = 0;
            }
        }
        let path = directory.path().join(format!("{machine}.wav"));
        renderer
            .render_to_file(label, &stem, DEFAULT_IDLE_BLOCKS, Format::Wav, DEFAULT_QUALITY, &path)
            .map_err(|orb_cli::Fail(_, error)| error)?;
        paths.push(path);
    }
    let mut send = Command::new(sender());
    send.arg("--name").arg(label).arg("--focus-if-open");
    if song.globals.tempo % 1000 == 0 && (40_000..=300_000).contains(&song.globals.tempo) {
        send.arg("--bpm").arg((song.globals.tempo / 1000).to_string())
            .arg("--beats").arg(format!("{ticks}/192"));
    }
    let result = send.arg("--stems").args(paths).output().map_err(|e| e.to_string())?;
    if result.status.success() {
        Ok(())
    } else {
        let error = String::from_utf8_lossy(&result.stderr);
        Err(format!("Could not send stems to Temporatape. {}", error.trim()))
    }
}
