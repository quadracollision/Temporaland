"""Read one bank of a Hydrogen drumkit into numbered sampler files."""

import contextlib
import pathlib
import shutil
import subprocess
import sys
import tarfile
import xml.etree.ElementTree as ET


PADS = 32
XML_LIMIT = 2 * 1024 * 1024
SAMPLE_LIMIT = 32 * 1024 * 1024
ARCHIVE_LIMIT = 512 * 1024 * 1024
AUDIO_FORMATS = {".wav": "wav", ".flac": "flac", ".ogg": "ogg", ".aif": "aiff",
                 ".aiff": "aiff", ".mp3": "mp3", ".au": "au", ".opus": "ogg"}


def member_name(name):
    path = pathlib.PurePosixPath(name)
    if not name or path.is_absolute() or ".." in path.parts or "\\" in name:
        raise ValueError("Unsafe kit path")
    return path


@contextlib.contextmanager
def open_kit(path):
    if path.name == "drumkit.xml":
        root = path.parent.resolve()

        def local_file(name, limit):
            file = root.joinpath(member_name(name)).resolve()
            if not file.is_relative_to(root) or not file.is_file() or file.stat().st_size > limit:
                raise ValueError("Missing or oversized kit file")
            return file.open("rb")

        yield local_file
        return

    with tarfile.open(path, "r:*") as archive:
        files = {}
        total = 0
        for entry in archive:
            if entry.isfile():
                name = member_name(entry.name)
                total += entry.size
                if name in files or len(files) >= 8192 or total > ARCHIVE_LIMIT:
                    raise ValueError("Invalid kit archive")
                files[name] = entry
        manifests = [name for name in files if name.name == "drumkit.xml"]
        if len(manifests) != 1:
            raise ValueError("Expected one drumkit.xml")
        root = manifests[0].parent

        def archive_file(name, limit):
            entry = files.get(root / member_name(name))
            if entry is None or entry.size > limit:
                raise ValueError("Missing or oversized kit file")
            return archive.extractfile(entry)

        yield archive_file


def instrument_sample(instrument):
    layers = [layer for layer in instrument.iter("layer") if layer.findtext("filename")]
    if not layers:
        return instrument.findtext("filename")

    def layer_distance(layer):
        low = float(layer.findtext("min", "0"))
        high = float(layer.findtext("max", "1"))
        velocity = 105 / 127
        return max(low - velocity, velocity - high, 0)

    return min(layers, key=layer_distance).findtext("filename")


def prepare_kit(path, output, part):
    with open_kit(path) as open_file:
        with open_file("drumkit.xml", XML_LIMIT) as manifest:
            data = manifest.read(XML_LIMIT + 1)
        if len(data) > XML_LIMIT or b"<!DOCTYPE" in data.upper():
            raise ValueError("Invalid kit manifest")
        root = ET.fromstring(data)
        for node in root.iter():
            node.tag = node.tag.rsplit("}", 1)[-1]
        instruments = []
        for instrument in root.findall("./instrumentList/instrument"):
            filename = instrument_sample(instrument)
            if filename and filename.strip():
                instruments.append((instrument.findtext("name") or filename, filename.strip()))

        start = (part - 1) * PADS
        if not 0 <= start < len(instruments):
            raise IndexError("Kit part is empty")
        selected = instruments[start:start + PADS]
        for index, (name, filename) in enumerate(selected):
            suffix = pathlib.PurePosixPath(filename).suffix.lower()
            target = output / f"{index}.wav"
            with open_file(filename, SAMPLE_LIMIT) as sample:
                if suffix == ".wav":
                    with target.open("wb") as wave:
                        shutil.copyfileobj(sample, wave)
                else:
                    if suffix not in AUDIO_FORMATS:
                        raise ValueError(f"Unsupported kit audio format {suffix}")
                    source = output / "sample"
                    try:
                        with source.open("wb") as audio:
                            shutil.copyfileobj(sample, audio)
                        subprocess.run(
                            ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
                             "-protocol_whitelist", "file,pipe", "-f", AUDIO_FORMATS[suffix], "-i", str(source),
                             "-map", "0:a:0", "-ar", "48000", "-ac", "2", "-c:a", "pcm_s16le",
                             "-fs", str(SAMPLE_LIMIT), str(target)],
                            check=True, timeout=20,
                        )
                        if target.stat().st_size >= SAMPLE_LIMIT:
                            raise ValueError("Decoded kit sample is too large")
                    finally:
                        source.unlink(missing_ok=True)
            label = " ".join(name.split())[:31]
            (output / f"{index}.txt").write_text(label, encoding="ascii", errors="replace")

    (output / "kit.txt").write_text(f"{len(selected)} {len(instruments)}\n", encoding="ascii")


if __name__ == "__main__":
    try:
        prepare_kit(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), int(sys.argv[3]))
    except IndexError:
        sys.exit(3)
    except (OSError, ValueError, ET.ParseError, tarfile.TarError, subprocess.SubprocessError) as error:
        print(f"Hydrogen kit: {error}", file=sys.stderr)
        sys.exit(1)
