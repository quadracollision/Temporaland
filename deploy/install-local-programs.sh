#!/usr/bin/env bash
# Build the same pinned third-party programs as the hosted workspace, locally.
# No services, system users or /usr writes. Run install-local.sh --dependencies first.
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
prefix="$repo_root/build/local-deps/usr"
mkdir -p "$prefix/bin" "$repo_root/build/local-build"
export PATH="$prefix/bin:$PATH"
export TMPDIR="$repo_root/build/local-build"
selected="${1:-all}"
case "$selected" in all|sunvox|yt-dlp|shuriken|hydrogen|OpenRB-338|speech) ;; *) printf "Unknown program: %s\n" "$selected" >&2; exit 2 ;; esac

if [[ "$selected" == all || "$selected" == sunvox ]]; then
  if [[ ! -x "$prefix/bin/sunvox" ]]; then
    printf "Building SunVox…\n"
sunvox_download="$(mktemp)"
sunvox_directory="$(mktemp -d)"
curl -fsSL https://www.warmplace.ru/soft/sunvox/sunvox-2.1.4d.zip -o "$sunvox_download"
printf '%s  %s\n' 'acd94ae4acd6ab60bee1f5ba117082cd2ea51f7e87871f1776d11cfd24a59880' "$sunvox_download" | sha256sum -c -
unzip -q "$sunvox_download" -d "$sunvox_directory"
install -m 0755 \
  "$sunvox_directory/sunvox/sunvox/linux_x86_64/sunvox" "${prefix}/bin/sunvox"
install -d -m 0755 "${prefix}/share/doc/sunvox"
install -m 0644 \
  "$sunvox_directory/sunvox/docs/license/sunvox.txt" \
  "${prefix}/share/doc/sunvox/LICENSE"
rm -rf "$sunvox_directory"
rm -f "$sunvox_download"
  fi
fi

if [[ "$selected" == all || "$selected" == yt-dlp ]]; then
  if [[ ! -x "$prefix/bin/yt-dlp" ]]; then
    printf "Building YouTube tools…\n"
yt_dlp_download="$(mktemp)"
curl -fsSL https://github.com/yt-dlp/yt-dlp/releases/download/2026.11.23/yt-dlp -o "$yt_dlp_download"
printf '%s  %s\n' 'e8665ed64d6b9172773e812f891fb707a0cb1ee8d9ef4fc1acb00cabee4c5256' "$yt_dlp_download" | sha256sum -c -
install -m 0755 "$yt_dlp_download" "${prefix}/bin/yt-dlp"
rm -f "$yt_dlp_download"

deno_download="$(mktemp)"
deno_directory="$(mktemp -d)"
curl -fsSL https://github.com/denoland/deno/releases/download/v2.9.8/deno-x86_64-unknown-linux-gnu.zip -o "$deno_download"
printf '%s  %s\n' 'e890975bc2549807bbcc0b584ffafda72cc7c93349dd99c80483dd784f6c4609' "$deno_download" | sha256sum -c -
unzip -q "$deno_download" -d "$deno_directory"
install -m 0755 "$deno_directory/deno" "${prefix}/bin/deno"
rm -f "$deno_download"
rm -r "$deno_directory"

  fi
fi

if [[ "$selected" == all || "$selected" == shuriken ]]; then
  if [[ ! -x "$prefix/bin/shuriken" ]]; then
    printf "Building Shuriken…\n"
shuriken_archive="$(mktemp)"
shuriken_directory="$(mktemp -d)"
curl -fsSL https://codeload.github.com/rock-hopper/shuriken/tar.gz/d09afc719d813c1436c702ab0c33f9d50d652dc1 -o "$shuriken_archive"
printf '%s  %s\n' 'bedcf22ff61361c6f10fc7902b5d97a693993e69272b81f70e6ad034f3d4f895' "$shuriken_archive" | sha256sum -c -
tar -xzf "$shuriken_archive" --strip-components=1 -C "$shuriken_directory"
(
  cd "$shuriken_directory"
  nice -n 15 ./build
)
install -m 0755 "$shuriken_directory/release/shuriken" "${prefix}/bin/shuriken"
rm -f "$shuriken_archive"
rm -r "$shuriken_directory"

  fi
fi

if [[ "$selected" == all || "$selected" == hydrogen ]]; then
  if [[ ! -x "$prefix/bin/hydrogen" ]]; then
    printf "Building Hydrogen…\n"
hydrogen_source="$(mktemp -d)"
curl -fsSL https://codeload.github.com/hydrogen-music/hydrogen/tar.gz/refs/tags/1.2.2 \
  -o "$hydrogen_source/source.tar.gz"
printf '%s  %s\n' 'b38173b28cc260e5e02a7300f171cf7fefafd8c3763f31f6f8b2aafccb4bc7b5' \
  "$hydrogen_source/source.tar.gz" | sha256sum -c -
tar -xzf "$hydrogen_source/source.tar.gz" --strip-components=1 -C "$hydrogen_source"
patch -d "$hydrogen_source" -p1 < "$repo_root/integrations/hydrogen/tape-export.patch"
cmake -S "$hydrogen_source" -B "$hydrogen_source/build" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DWANT_SHARED=OFF -DWANT_DEBUG=OFF -DWANT_CPPUNIT=OFF \
  -DWANT_RUBBERBAND=OFF
cmake --build "$hydrogen_source/build" --target hydrogen --parallel 1
install -D -m 0755 "$hydrogen_source/build/src/gui/hydrogen" \
  "${prefix}/bin/hydrogen"
mkdir -p "$prefix/share/hydrogen"
cp -a "$hydrogen_source/data" "$prefix/share/hydrogen/"
rm -rf "$hydrogen_source"

  fi
fi

if [[ "$selected" == all || "$selected" == OpenRB-338 ]]; then
  if [[ ! -x "$prefix/bin/OpenRB-338" ]]; then
    printf "Building OpenRB-338…\n"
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
install -m 0755 "$openrb_release_root/orb" "${prefix}/bin/orb"
install -d -m 0755 "${prefix}/share/doc/openrb-338"
install -m 0644 "$openrb_release_root/LICENSE" \
  "${prefix}/share/doc/openrb-338/LICENSE"

openrb_standard="$(mktemp)"
curl -fsSL https://raw.githubusercontent.com/pingw33n/OpenRB-338/v2026.1118.0919/assets/Standard.rbm \
  -o "$openrb_standard"
printf '%s  %s\n' \
  '6355b5f14fc2ebfe7ed9e6e42208f97817f96c5e30ed42fdca4205d3cdab5fbe' \
  "$openrb_standard" | sha256sum -c -
rm -rf "${prefix}/share/openrb-338/standard-template"
install -d -m 0755 "${prefix}/share/openrb-338/standard-template"
"${prefix}/bin/orb" mod unpack -o "${prefix}/share/openrb-338/standard-template" \
  "$openrb_standard"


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
install -m 0755 \
  "$openrb_source_directory/target/release/OpenRB-338" "${prefix}/bin/OpenRB-338"
install -m 0755 \
  "$openrb_source_directory/target/release/orb" "${prefix}/bin/orb"
rm -rf "$openrb_release_directory" "$openrb_source_directory"
rm -f "$openrb_release" "$openrb_standard" "$openrb_source"
  fi
fi

if [[ "$selected" == all || "$selected" == speech ]]; then
piper_env="$repo_root/build/local-deps/piper-1.8.0"
if ! "$piper_env/bin/python" -c 'import piper' 2>/dev/null; then
  python3 -m venv "$piper_env"
  "$piper_env/bin/python" -m pip install --disable-pip-version-check \
    --only-binary=:all: 'piper-tts==1.8.0'
fi

models="$prefix/share/temporaman/speech"
model=en_US-libritts_r-medium.onnx
model_hash=10bb85e071d616fcf4071f369f1799d0491492ab3c5d552ec19fb548fac13195
voice_url=https://huggingface.co/rhasspy/piper-voices/resolve/e9c8a39444359388adaa94255becb37a5a2b8e51/en/en_US/libritts_r/medium
install -d -m 0755 "$models"
if ! printf '%s  %s\n' "$model_hash" "$models/$model" | sha256sum -c --status || \
   [[ ! -s "$models/$model.json" || ! -s "$models/MODEL_CARD" ]]; then
  download_dir="$(mktemp -d)"
  trap 'rm -r -- "$download_dir"' EXIT
  for file in "$model" "$model.json" MODEL_CARD; do
    curl -fsSL --retry 3 --max-time 180 "$voice_url/$file?download=true" -o "$download_dir/$file"
  done
  printf '%s  %s\n' "$model_hash" "$download_dir/$model" | sha256sum -c -
  install -m 0644 "$download_dir/$model" "$download_dir/$model.json" "$download_dir/MODEL_CARD" "$models/"
fi

fi
