#!/usr/bin/env bash
set -euo pipefail

if [[ "$(id -u)" -ne 0 ]]; then
  printf 'Run this installer as root.\n' >&2
  exit 1
fi

# shellcheck disable=SC1091
source /etc/os-release
if [[ "${ID:-}" != "ubuntu" || "${VERSION_CODENAME:-}" != "noble" ]]; then
  printf 'This installer is pinned to Ubuntu 24.04 (noble).\n' >&2
  exit 1
fi

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "$script_dir/.." && pwd)"
# Public HTTPS URL is deployment configuration, not a source-code constant.
STUDIO_URL="${STUDIO_URL:-https://studio.example.com/temporaman/}"
printf '%s\n' "$STUDIO_URL" | grep -Eq '^https://[^[:space:]]+/temporaman/?$' || {
  printf 'STUDIO_URL must be an HTTPS URL ending in /temporaman/.\n' >&2
  exit 1
}
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
  adwaita-icon-theme audacity automake build-essential calf-plugins cmake curl cython3 dbus-x11 default-jdk-headless eq10q ffmpeg gir1.2-gtk-3.0 guitarix-lv2 \
  invada-studio-plugins-lv2 libasound2-dev libasound2-plugins libaubio-dev lsp-plugins-lv2 \
  libgl1-mesa-dev libjack-jackd2-dev liblo-dev libqt5opengl5-dev \
  libpulse-dev librsvg2-common librubberband-dev libsamplerate0-dev libsndfile1-dev libtool mda-lv2 mousepad nginx \
  libsdl2-dev libxkbcommon-x11-0 novnc openbox padthv1-lv2 patch pcmanfm pkg-config pulseaudio pulseaudio-utils python3 python3-dev python3-numpy python3-scipy python3-soundfile python3-tk python3-pil rustup swh-lv2 \
  puredata-core puredata-dev puredata-doc puredata-gui python3-gi python3-rtmidi python3-websockets qt5-qmake qtbase5-dev samplv1-lv2 so-synth-lv2 synthv1-lv2 tint2 \
  python3-gi-cairo libarchive-dev libqt5svg5-dev libqt5xmlpatterns5-dev qttools5-dev ladspa-sdk unzip websockify x11-utils x11vnc x42-plugins xarchiver xdotool xvfb

apt-get install -y --no-install-recommends -t noble-backports hydrogen

hydrogen_source="$(mktemp -d)"
curl -fsSL https://codeload.github.com/hydrogen-music/hydrogen/tar.gz/refs/tags/1.2.2 \
  -o "$hydrogen_source/source.tar.gz"
printf '%s  %s\n' 'b38173b28cc260e5e02a7300f171cf7fefafd8c3763f31f6f8b2aafccb4bc7b5' \
  "$hydrogen_source/source.tar.gz" | sha256sum -c -
tar -xzf "$hydrogen_source/source.tar.gz" --strip-components=1 -C "$hydrogen_source"
patch -d "$hydrogen_source" -p1 < "$repo_root/integrations/hydrogen/tape-export.patch"
cmake -S "$hydrogen_source" -B "$hydrogen_source/build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DWANT_SHARED=OFF -DWANT_DEBUG=OFF -DWANT_CPPUNIT=OFF \
  -DWANT_RUBBERBAND=OFF
cmake --build "$hydrogen_source/build" --target hydrogen --parallel 1
install -D -o root -g root -m 0755 "$hydrogen_source/build/src/gui/hydrogen" \
  /usr/local/libexec/temporaman-hydrogen/hydrogen
rm -rf "$hydrogen_source"

bash "$repo_root/deploy/install-speech-engines.sh"

if ! id audacity-studio >/dev/null 2>&1; then
  useradd --system --create-home --home-dir /srv/audacity-studio --shell /usr/sbin/nologin audacity-studio
fi

install -d -o audacity-studio -g audacity-studio -m 0750 \
  /srv/audacity-studio /srv/audacity-studio/imports \
  /srv/audacity-studio/projects /srv/audacity-studio/exports /srv/audacity-studio/projects/JoJoBeans
install -d -o audacity-studio -g audacity-studio -m 0700 /srv/audacity-studio/audio-inputs
if [[ ! -f /srv/audacity-studio/audio-inputs/asoundrc-inputs.conf ]]; then
  install -o audacity-studio -g audacity-studio -m 0600 /dev/null \
    /srv/audacity-studio/audio-inputs/asoundrc-inputs.conf
fi
install -d -o audacity-studio -g audacity-studio -m 0750 /srv/audacity-studio/Documents/Hydrogen
if [[ ! -e "/srv/audacity-studio/Documents/Hydrogen/Audacity imports" ]]; then
  ln -s /srv/audacity-studio/imports "/srv/audacity-studio/Documents/Hydrogen/Audacity imports"
fi
install -d -o audacity-studio -g audacity-studio -m 0750 \
  /srv/audacity-studio/Documents/SunVox /srv/audacity-studio/projects/SunVox
if [[ ! -e "/srv/audacity-studio/Documents/SunVox/Audacity imports" ]]; then
  ln -s /srv/audacity-studio/imports "/srv/audacity-studio/Documents/SunVox/Audacity imports"
fi
if [[ ! -e "/srv/audacity-studio/Documents/SunVox/Projects" ]]; then
  ln -s /srv/audacity-studio/projects/SunVox "/srv/audacity-studio/Documents/SunVox/Projects"
fi
install -d -o audacity-studio -g audacity-studio -m 0750 \
  /srv/audacity-studio/Documents/OpenRB-338 \
  /srv/audacity-studio/projects/OpenRB-338 \
  /srv/audacity-studio/projects/OpenRB-338/Mods
if [[ ! -e "/srv/audacity-studio/Documents/OpenRB-338/Mods" ]]; then
  ln -s /srv/audacity-studio/projects/OpenRB-338/Mods \
    "/srv/audacity-studio/Documents/OpenRB-338/Mods"
fi
if [[ ! -e "/srv/audacity-studio/Documents/OpenRB-338/Exports" ]]; then
  ln -s /srv/audacity-studio/exports \
    "/srv/audacity-studio/Documents/OpenRB-338/Exports"
fi
install -d -o root -g audacity-studio -m 0750 /etc/audacity-studio
install -d -o root -g root -m 0755 /var/www/temporaman \
  /usr/local/libexec /usr/local/share/applications /usr/local/share/icons

if [[ ! -s /etc/audacity-studio/password ]]; then
  umask 0027
  openssl rand -base64 24 | tr -d '\n' > /etc/audacity-studio/password
fi
chown root:audacity-studio /etc/audacity-studio/password
chmod 0640 /etc/audacity-studio/password
install -o root -g root -m 0644 "$repo_root/deploy/desktop/tint2rc" /etc/audacity-studio/tint2rc

install -o root -g root -m 0755 "$repo_root/services/desktop/audacity-studio-launch" /usr/local/libexec/audacity-studio-launch
install -o root -g root -m 0755 "$repo_root/services/desktop/audacity-studio-open-app" /usr/local/libexec/audacity-studio-open-app
install -o root -g root -m 0755 "$repo_root/apps/downloader/main.py" /usr/local/libexec/temporaman-downloader
install -o root -g root -m 0644 "$repo_root/apps/vintage-obscura/temporaman_vintage.py" /usr/local/libexec/temporaman_vintage.py
install -o root -g root -m 0644 "$repo_root/apps/vintage-obscura/temporaman_vintage_cache.py" /usr/local/libexec/temporaman_vintage_cache.py
install -o root -g root -m 0644 "$repo_root/apps/vintage-obscura/temporaman_vintage_feed.py" /usr/local/libexec/temporaman_vintage_feed.py
install -o root -g root -m 0644 "$repo_root/apps/vintage-obscura/temporaman_vintage_player.py" /usr/local/libexec/temporaman_vintage_player.py
install -o root -g root -m 0755 "$repo_root/apps/speech/main.py" /usr/local/libexec/temporaman-speech
rm -f /usr/local/libexec/temporaman-files
install -o root -g root -m 0755 "$repo_root/services/web/server.py" /usr/local/libexec/audacity-studio-web
install -o root -g root -m 0755 "$repo_root/services/web/server.py" /usr/local/libexec/audacity-studio-upload
install -o root -g root -m 0755 "$repo_root/services/desktop/app_server.py" /usr/local/libexec/audacity-studio-apps
install -o root -g root -m 0755 "$repo_root/services/midi/server.py" /usr/local/libexec/temporaman-midi
install -o root -g root -m 0755 "$repo_root/services/collaboration/server.py" /usr/local/libexec/audacity-studio-collab
install -o root -g root -m 0755 "$repo_root/services/desktop/window_server.py" /usr/local/libexec/temporaman-window
install -o root -g root -m 0755 "$repo_root/integrations/openrb338/openrb-figlib-kit.py" \
  /usr/local/libexec/openrb-figlib-kit
install -o root -g root -m 0644 "$repo_root/integrations/audacity/plugins/peteshift.ny" /usr/share/audacity/plug-ins/peteshift.ny
install -d -o audacity-studio -g audacity-studio -m 0750 /srv/audacity-studio/.audacity-files /srv/audacity-studio/.audacity-files/plug-ins
install -o root -g root -m 0644 "$repo_root/integrations/audacity/plugins/import-at-cursor.ny" /srv/audacity-studio/.audacity-files/plug-ins/import-at-cursor.ny
install -o root -g root -m 0644 "$repo_root/integrations/audacity/plugins/send-to-tape.ny" /srv/audacity-studio/.audacity-files/plug-ins/send-to-tape.ny
install -d -o audacity-studio -g audacity-studio -m 0700 /srv/audacity-studio/.local/share/temporatape/audacity-send
install -o root -g root -m 0755 "$repo_root/integrations/audacity/temporaman-audacity-tape.py" /usr/local/libexec/temporaman-audacity-tape
install -m 0644 "$repo_root/deploy/systemd/temporaman-audacity-tape.service" "$repo_root/deploy/systemd/temporaman-audacity-tape.path" /etc/systemd/system/
install -d -o root -g root -m 0755 /usr/local/share/temporaman/figlib-sampler
cp -a "$repo_root/apps/figsynth2/." /usr/local/share/temporaman/figlib-sampler/
install -d /usr/local/share/temporaman/figlib-sampler/figlib54
cp -a "$repo_root/libs/figlib/." /usr/local/share/temporaman/figlib-sampler/figlib54/
install -m 0644 "$repo_root/libs/runtime/temporaman_paths.py" /usr/local/share/temporaman/temporaman_paths.py
install -m 0644 "$repo_root/libs/figlib/figlib_runtime.py" /usr/local/share/temporaman/figlib_runtime.py
ln -sfn main.py /usr/local/share/temporaman/figlib-sampler/figlib-sampler.py
chown -R root:root /usr/local/share/temporaman/figlib-sampler
find /usr/local/share/temporaman/figlib-sampler -type d -exec chmod 0755 {} +
chmod 0755 /usr/local/share/temporaman/figlib-sampler/main.py
cc -O3 -shared -fPIC \
  /usr/local/share/temporaman/figlib-sampler/figlib54/src/pySynth/effects/_render_kernels.c \
  -lm -o /usr/local/share/temporaman/figlib-sampler/figlib54/src/pySynth/effects/_render_kernels.so
python3 /usr/local/share/temporaman/figlib-sampler/figlib54/src/pySynth/effects/keiko.py \
  /usr/local/share/temporaman/figlib-sampler/figlib54/src/pySynth/effects/keiko_java/keiko-effects.jar
make -C "$repo_root/integrations/puredata"
install -d -o root -g root -m 0755 /usr/local/lib/temporaman/pd
install -o root -g root -m 0755 "$repo_root/integrations/puredata/figlib_pd.pd_linux" \
  "$repo_root/integrations/puredata/figlib-pd-render" /usr/local/lib/temporaman/pd/
install -o root -g root -m 0644 "$repo_root/web/login.html" /var/www/temporaman/login.html
install -o root -g root -m 0644 "$repo_root/web/shrine.html" /var/www/temporaman/shrine.html
install -o root -g root -m 0644 "$repo_root/web/collab.js" /var/www/temporaman/collab.js
install -o root -g root -m 0644 "$repo_root/web/workspace.css" /var/www/temporaman/workspace.css
install -d /var/www/temporaman/mobile /usr/local/share/temporaman/mobile
install -m 0644 "$repo_root/web/mobile/"* /var/www/temporaman/mobile/
rm -f /var/www/temporaman/mobile/{acid,common,downloader,figsynth,index,sampler,speech,tape}.js /var/www/temporaman/mobile/mobile.css
install -m 0644 "$repo_root/services/mobile/mobile/"*.py /usr/local/share/temporaman/mobile/
install -m 0755 "$repo_root/services/mobile/server.py" /usr/local/libexec/temporaman-mobile
install -m 0755 "$repo_root/libs/sample-transfer/sample_share.py" /usr/local/libexec/temporaman-send-sample
install -m 0644 "$repo_root/libs/sample-transfer/sample_share.py" /usr/local/share/temporaman/sample_share.py
install -o root -g root -m 0644 "$repo_root/web/work-view.js" /var/www/temporaman/work-view.js
install -o root -g root -m 0644 "$repo_root/web/temporaman-work-cover-logo.png" /usr/share/novnc/temporaman-work-cover-logo.png
install -o root -g root -m 0644 "$repo_root/web/audio-input.js" /var/www/temporaman/audio-input.js
install -o root -g root -m 0644 "$repo_root/web/midi-input.js" /var/www/temporaman/midi-input.js
install -o root -g root -m 0644 "$repo_root/deploy/desktop/launchers/"*.desktop /usr/local/share/applications/
install -o root -g root -m 0755 "$repo_root/apps/fm338/desktop/tape_export.py" /usr/local/libexec/temporaman-fm338-tape
sh "$repo_root/apps/fm338/desktop/build.sh"
install -o root -g root -m 0755 "$repo_root/apps/fm338/build/fm338/desktop/fm338" /usr/local/bin/fm338
install -d -o audacity-studio -g audacity-studio -m 0755 /srv/audacity-studio/projects/FM338
make -C "$repo_root" all
install -o root -g root -m 0755 "$repo_root/build/tempsamp/tempsamp" /usr/local/bin/jojobeans
install -o root -g root -m 0755 "$repo_root/build/temporacid/temporacid" /usr/local/bin/temporaman-acid
install -d /usr/local/share/temporaman/temporatape
install -o root -g root -m 0755 "$repo_root/apps/temptape/"*.py /usr/local/share/temporaman/temporatape/
ln -sfn /usr/local/share/temporaman/temporatape/tape_send.py /usr/local/bin/temporatape-send
install -o root -g root -m 0644 "$repo_root/build/temporacid/acid-oscillators.bin" /usr/local/share/temporaman/figlib-sampler/
install -o root -g root -m 0644 "$repo_root/libs/native-common/file_picker.py" /usr/local/libexec/temporaman-acid-picker
install -o root -g root -m 0644 "$repo_root/apps/tempsamp/hydrogen_kit.py" /usr/local/libexec/temporaman-hydrogen-kit.py
rm -f /usr/local/share/applications/temporaman-giada.desktop \
  /usr/local/share/applications/temporaman-koala.desktop /usr/local/share/applications/temporaman-browser.desktop \
  /usr/local/libexec/temporaman-giada
install -o root -g root -m 0644 "$repo_root/deploy/desktop/icons/"* /usr/local/share/icons/
bash "$repo_root/deploy/install-application-place.sh"
install -o audacity-studio -g audacity-studio -m 0644 "$repo_root/deploy/desktop/asoundrc" /srv/audacity-studio/.asoundrc
# Remove artifacts from releases that still bundled WebSynth and Tiny-LV2.
rm -rf /var/www/temporaman/synth
rm -f /usr/local/bin/temporaman-lv2 \
  /usr/local/share/applications/temporaman-lv2.desktop \
  /usr/local/share/icons/temporaman-lv2.svg

sunvox_download="$(mktemp)"
sunvox_directory="$(mktemp -d)"
curl -fsSL https://www.warmplace.ru/soft/sunvox/sunvox-2.1.4d.zip -o "$sunvox_download"
printf '%s  %s\n' 'acd94ae4acd6ab60bee1f5ba117082cd2ea51f7e87871f1776d11cfd24a59880' "$sunvox_download" | sha256sum -c -
unzip -q "$sunvox_download" -d "$sunvox_directory"
install -o root -g root -m 0755 \
  "$sunvox_directory/sunvox/sunvox/linux_x86_64/sunvox" /usr/local/bin/sunvox
install -d -o root -g root -m 0755 /usr/local/share/doc/sunvox
install -o root -g root -m 0644 \
  "$sunvox_directory/sunvox/docs/license/sunvox.txt" \
  /usr/local/share/doc/sunvox/LICENSE
rm -rf "$sunvox_directory"
rm -f "$sunvox_download"
# Remove the application replaced by SunVox when upgrading an older host.
rm -f /usr/local/bin/chipwave-studio \
  /usr/local/share/applications/temporaman-chipwave.desktop \
  /usr/local/share/icons/temporaman-chipwave.svg
rm -rf /usr/local/lib/chipwave-studio-0.2.22.0
# Remove Helio when upgrading an older host. Saved user files are preserved.
rm -f /usr/local/bin/helio \
  /usr/local/share/applications/temporaman-helio.desktop \
  /usr/local/share/icons/temporaman-helio.svg

yt_dlp_download="$(mktemp)"
curl -fsSL https://github.com/yt-dlp/yt-dlp/releases/download/2026.11.23/yt-dlp -o "$yt_dlp_download"
printf '%s  %s\n' 'e8665ed64d6b9172773e812f891fb707a0cb1ee8d9ef4fc1acb00cabee4c5256' "$yt_dlp_download" | sha256sum -c -
install -o root -g root -m 0755 "$yt_dlp_download" /usr/local/bin/yt-dlp
rm -f "$yt_dlp_download"

deno_download="$(mktemp)"
deno_directory="$(mktemp -d)"
curl -fsSL https://github.com/denoland/deno/releases/download/v2.9.8/deno-x86_64-unknown-linux-gnu.zip -o "$deno_download"
printf '%s  %s\n' 'e890975bc2549807bbcc0b584ffafda72cc7c93349dd99c80483dd784f6c4609' "$deno_download" | sha256sum -c -
unzip -q "$deno_download" -d "$deno_directory"
install -o root -g root -m 0755 "$deno_directory/deno" /usr/local/bin/deno
rm -f "$deno_download"
rm -r "$deno_directory"

shuriken_archive="$(mktemp)"
shuriken_directory="$(mktemp -d)"
curl -fsSL https://codeload.github.com/rock-hopper/shuriken/tar.gz/d09afc719d813c1436c702ab0c33f9d50d652dc1 -o "$shuriken_archive"
printf '%s  %s\n' 'bedcf22ff61361c6f10fc7902b5d97a693993e69272b81f70e6ad034f3d4f895' "$shuriken_archive" | sha256sum -c -
tar -xzf "$shuriken_archive" --strip-components=1 -C "$shuriken_directory"
(
  cd "$shuriken_directory"
  nice -n 15 ./build
)
install -o root -g root -m 0755 "$shuriken_directory/release/shuriken" /usr/local/bin/shuriken
rm -f "$shuriken_archive"
rm -r "$shuriken_directory"

openrb_version=2026.1118.0919
openrb_release="$(mktemp)"
openrb_release_directory="$(mktemp -d)"
curl -fsSL \
  "https://github.com/pingw33n/OpenRB-338/releases/download/v${openrb_version}/OpenRB-338-${openrb_version}-x86_64-unknown-linux-gnu.tar.gz" \
  -o "$openrb_release"
printf '%s  %s\n' \
  '90eeacc44b7881efdc39531af1b98ef0751b03b3642f4c78e38cdad990ef5fa9' \
  "$openrb_release" | sha256sum -c -
tar -xzf "$openrb_release" -C "$openrb_release_directory"
openrb_release_root="$openrb_release_directory/OpenRB-338-${openrb_version}-x86_64-unknown-linux-gnu"
install -o root -g root -m 0755 "$openrb_release_root/orb" /usr/local/bin/orb
install -d -o root -g root -m 0755 /usr/local/share/doc/openrb-338
install -o root -g root -m 0644 "$openrb_release_root/LICENSE" \
  /usr/local/share/doc/openrb-338/LICENSE

openrb_standard="$(mktemp)"
curl -fsSL https://raw.githubusercontent.com/pingw33n/OpenRB-338/v2026.1118.0919/assets/Standard.rbm \
  -o "$openrb_standard"
printf '%s  %s\n' \
  '6355b5f14fc2ebfe7ed9e6e42208f97817f96c5e30ed42fdca4205d3cdab5fbe' \
  "$openrb_standard" | sha256sum -c -
rm -rf /usr/local/share/openrb-338/standard-template
install -d -o root -g root -m 0755 /usr/local/share/openrb-338/standard-template
/usr/local/bin/orb mod unpack -o /usr/local/share/openrb-338/standard-template \
  "$openrb_standard"
chown -R root:root /usr/local/share/openrb-338

openrb_source="$(mktemp)"
openrb_source_directory="$(mktemp -d)"
curl -fsSL \
  https://codeload.github.com/pingw33n/OpenRB-338/tar.gz/79e003326a657e0ebfa92fdb18101069fe1f55a3 \
  -o "$openrb_source"
printf '%s  %s\n' \
  'a805a9442fb35811c00f9dd00db7671385c1413108c612187a1b26d014a9ac4a' \
  "$openrb_source" | sha256sum -c -
tar -xzf "$openrb_source" --strip-components=1 -C "$openrb_source_directory"
patch -d "$openrb_source_directory" -p1 < "$repo_root/integrations/openrb338/figlib-menu.patch"
patch -d "$openrb_source_directory" -p1 < "$repo_root/integrations/openrb338/tape-export.patch"
install -m 0644 "$repo_root/integrations/openrb338/tape_export.rs" \
  "$openrb_source_directory/crates/orb-ui/src/tape_export.rs"
rustup toolchain install 1.99.1 --profile minimal
(
  cd "$openrb_source_directory"
  rustup run 1.99.1 cargo build --release \
    -p orb-ui --bin OpenRB-338 -p orb-cli --bin orb
)
install -o root -g root -m 0755 \
  "$openrb_source_directory/target/release/OpenRB-338" /usr/local/bin/OpenRB-338
install -o root -g root -m 0755 \
  "$openrb_source_directory/target/release/orb" /usr/local/bin/orb
rm -rf "$openrb_release_directory" "$openrb_source_directory"
rm -f "$openrb_release" "$openrb_standard" "$openrb_source"

install -o root -g root -m 0644 "$repo_root/deploy/systemd/audacity-studio.service" /etc/systemd/system/audacity-studio.service
install -o root -g root -m 0644 "$repo_root/deploy/systemd/audacity-studio-upload.service" /etc/systemd/system/audacity-studio-upload.service
install -o root -g root -m 0644 "$repo_root/deploy/systemd/audacity-studio-apps.service" /etc/systemd/system/audacity-studio-apps.service
install -o root -g root -m 0644 "$repo_root/deploy/systemd/audacity-studio-collab.service" /etc/systemd/system/audacity-studio-collab.service
install -o root -g root -m 0644 "$repo_root/deploy/systemd/temporaman-window.service" /etc/systemd/system/temporaman-window.service
install -m 0644 "$repo_root/deploy/systemd/temporaman-mobile.service" /etc/systemd/system/temporaman-mobile.service
install -o root -g root -m 0644 "$repo_root/deploy/nginx/audacity-studio.nginx" /etc/nginx/snippets/temporaman.conf
install -o root -g root -m 0644 "$repo_root/deploy/nginx/audacity-studio-midi.nginx" /etc/nginx/snippets/temporaman-midi.conf
install -o root -g root -m 0644 "$repo_root/deploy/systemd/audacity-studio-midi.service" /etc/systemd/system/audacity-studio-midi.service

# Include the installed snippet inside the destination host's HTTPS server.
# Leave unrelated virtual hosts and their certificates untouched.
printf '%s\n' "$STUDIO_URL" > /etc/audacity-studio/url
chmod 0644 /etc/audacity-studio/url
printf 'Nginx HTTPS server must include /etc/nginx/snippets/temporaman.conf;\n'

install -o root -g root -m 0750 /dev/stdin /usr/local/sbin/audacity-studio-password <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
printf 'Studio URL: '
cat /etc/audacity-studio/url
printf 'Password: '
cat /etc/audacity-studio/password
printf '\n'
EOF

systemctl disable --now xpra-server.socket xpra-server.service 2>/dev/null || true
systemctl daemon-reload
systemctl enable --now audacity-studio-midi
systemctl enable --now audacity-studio
systemctl enable --now audacity-studio-upload
systemctl enable --now audacity-studio-apps
systemctl enable --now audacity-studio-collab
systemctl enable --now temporaman-audacity-tape.path
systemctl enable --now temporaman-window
systemctl enable --now temporaman-mobile

for attempt in $(seq 1 30); do
  if ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14500$' && \
     ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14501$' && \
     ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14502$' && \
     ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14503$' && \
     ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14504$' && \
     ss -ltn | awk '{print $4}' | grep -q '^127.0.0.1:14505$'; then
    break
  fi
  if [[ "$attempt" -eq 30 ]]; then
    systemctl --no-pager --full status audacity-studio || true
    journalctl -u audacity-studio -n 100 --no-pager || true
    printf 'The studio did not become ready.\n' >&2
    exit 1
  fi
  sleep 1
done

nginx -t
systemctl reload nginx
printf '\nStudio services installed. Configure the HTTPS server for %s\n' "$STUDIO_URL"
/usr/local/sbin/audacity-studio-password
