#!/usr/bin/env bash
# Local desktop setup only: no user accounts, services, nginx or VNC.
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
case "${1:-}" in
  --dependencies)
    sudo apt-get update
    sudo apt-get install -y build-essential pkg-config libsdl2-dev python3-dev python3-venv cython3 default-jdk-headless cmake curl unzip automake libtool pkg-config \
      libasound2-dev libasound2-plugins libaubio-dev libjack-jackd2-dev liblo-dev libqt5opengl5-dev librubberband-dev libsamplerate0-dev libsndfile1-dev qt5-qmake qtbase5-dev libqt5svg5-dev libqt5xmlpatterns5-dev qttools5-dev ladspa-sdk libarchive-dev libpulse-dev rustup \
      python3-tk python3-gi python3-gi-cairo gir1.2-gtk-3.0 python3-numpy python3-scipy \
      python3-soundfile python3-pil xserver-xephyr xauth x11-utils x11-xserver-utils \
      openbox tint2 dbus-x11 pulseaudio-utils ffmpeg librsvg2-common audacity pcmanfm mousepad xterm xarchiver xdotool hydrogen hydrogen-data hydrogen-drumkits puredata-gui puredata-core puredata-extra espeak-ng yt-dlp
    ;;
  --extras)
    sudo apt-get update
    sudo apt-get install -y audacity hydrogen puredata-gui puredata-core espeak-ng xterm pcmanfm mousepad xarchiver yt-dlp
    ;;
  --help|-h)
    printf 'Usage: ./deploy/install-local.sh [--dependencies|--extras|--help]\nWithout options, build the custom applications and generate the local desktop entry.\n'
    exit 0
    ;;
  '') ;;
  *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
esac
if [[ "${1:-}" == --dependencies || "${1:-}" == --extras ]]; then exit 0; fi
make -C "$repo_root" -j2 all
make -C "$repo_root" fm338
"$repo_root/deploy/install-local-programs.sh"
python="${TEMPORALAND_PYTHON:-/usr/bin/python3}"
"$python" "$repo_root/scripts/local-workspace.py" doctor
"$python" - "$repo_root" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
command = str(root/'temporaland').replace('\\', '\\\\').replace('"', '\\"').replace('%', '%%')
entry = root/'Temporaland.desktop'
entry.write_text('[Desktop Entry]\nType=Application\nName=Temporaland\nComment=Local Linux music desktop in one window\n'
                 'Exec="'+command+'"\nIcon='+str(root/'deploy/desktop/icons/temporaman-applications.svg')+
                 '\nTerminal=false\nCategories=AudioVideo;Audio;\n')
entry.chmod(0o755)
PY
printf '\nStart your local desktop with:\n  %s/temporaland\n' "$repo_root"
