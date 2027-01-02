#!/usr/bin/env bash
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
qa=$(mktemp -d /tmp/temporaland-local-audio-XXXXXX)
pulse_pid=''
cleanup() {
  if [[ -n "$pulse_pid" ]]; then kill "$pulse_pid" 2>/dev/null || true; wait "$pulse_pid" 2>/dev/null || true; fi
  rm -rf "$qa"
}
trap cleanup EXIT
mkdir -p "$qa/runtime" "$qa/pulse"
chmod 700 "$qa/runtime" "$qa/pulse"
export TEMPORALAND_COMPUTER_HOME="${TEMPORALAND_COMPUTER_HOME:-$HOME}"
export PYTHONPATH="$(/usr/bin/python3 -m site --user-site)${PYTHONPATH:+:$PYTHONPATH}"
export HOME="$qa" XDG_RUNTIME_DIR="$qa/runtime" PULSE_RUNTIME_PATH="$qa/pulse" PULSE_STATE_PATH="$qa/state"
export PULSE_SERVER="unix:$qa/pulse/native"
pulseaudio --daemonize=no --use-pid-file=no --exit-idle-time=-1 --disable-shm=yes -n \
  -L "module-native-protocol-unix socket=$qa/pulse/native auth-anonymous=1" \
  -L 'module-null-sink sink_name=temporaland_test rate=44100 channels=2' > "$qa/pulse.log" 2>&1 &
pulse_pid=$!
for attempt in $(seq 1 50); do
  if pactl info >/dev/null 2>&1; then break; fi
  sleep .1
done
if ! pactl info >/dev/null; then cat "$qa/pulse.log"; exit 1; fi
xvfb-run -a "${NATIVE_TEST_PYTHON:-/usr/bin/python3}" "$repo_root/tests/integration/local_desktop_window.py"
