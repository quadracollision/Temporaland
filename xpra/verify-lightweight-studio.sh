#!/usr/bin/env bash
set -euo pipefail

studio_url="${STUDIO_URL:-$(cat /etc/audacity-studio/url)}"
studio_url="${studio_url%/}"
failures=0
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; failures=$((failures + 1)); }

if systemctl is-active --quiet audacity-studio; then pass 'studio service is active'; else fail 'studio service is inactive'; fi
if systemctl is-enabled --quiet audacity-studio; then pass 'studio starts on boot'; else fail 'studio is not enabled'; fi
for port in 5900 14500 14501 14502; do
  if ss -ltn | awk '{print $4}' | grep -q "^127.0.0.1:$port$"; then pass "localhost:$port is listening"; else fail "localhost:$port is missing"; fi
done
for process in audacity Xvfb x11vnc pulseaudio; do
  if pgrep -u audacity-studio -x "$process" >/dev/null; then pass "$process is running"; else fail "$process is not running"; fi
done
if pgrep -u audacity-studio -f audacity-studio-web >/dev/null; then pass 'login/upload/audio server is running'; else fail 'web helper is not running'; fi
if systemctl is-active --quiet audacity-studio-collab; then pass 'collaboration sidecar is active'; else fail 'collaboration sidecar is inactive'; fi
if test -x /usr/local/share/temporaman/figlib-sampler/figlib-sampler.py; then pass 'FigSynth2 launcher is executable'; else fail 'FigSynth2 launcher cannot be executed'; fi
if python3 -c "import sys; sys.path.insert(0, '/usr/local/share/temporaman/figlib-sampler/figlib54/src'); from pySynth import __version__; from pySynth.routing import EFFECT_DISPATCH; raise SystemExit(__version__ != '54' or len(EFFECT_DISPATCH) != 161)"; then pass 'FigLib54 has all 161 effects'; else fail 'FigLib54 engine or effect stack is incomplete'; fi
if test -s /usr/local/share/temporaman/figlib-sampler/acid-oscillators.bin; then pass 'TemporAcid oscillator bank is installed'; else fail 'TemporAcid oscillator bank is missing'; fi
if runuser -u audacity-studio -- env XDG_RUNTIME_DIR=/run/audacity-studio pactl list short sinks | grep -q $'studio\t'; then pass 'Temporaman playback device exists'; else fail 'Temporaman playback device is missing'; fi
if nginx -t >/dev/null 2>&1; then pass 'nginx configuration is valid'; else fail 'nginx configuration is invalid'; fi

cookie_file="$(mktemp)"
trap 'rm -f "$cookie_file"' EXIT
studio_password="$(cat /etc/audacity-studio/password)"
login_status="$(curl -sS -o /dev/null -w '%{http_code}' -c "$cookie_file" --data-urlencode "password=$studio_password" "$studio_url/api/login")"
if [[ "$login_status" == 204 ]]; then pass 'password login works'; else fail "password login returned $login_status"; fi
for endpoint in shrine.html upload; do
  status="$(curl -sS -o /dev/null -w '%{http_code}' -b "$cookie_file" "$studio_url/$endpoint")"
  if [[ "$status" == 200 ]]; then pass "$endpoint is available after login"; else fail "$endpoint returned $status"; fi
done
if [[ -s /etc/audacity-studio/password ]]; then pass 'studio password exists'; else fail 'studio password is missing'; fi
for dir in imports projects exports; do
  if [[ -d "/srv/audacity-studio/$dir" ]]; then pass "$dir directory exists"; else fail "$dir directory is missing"; fi
done

printf '\nResource snapshot:\n'
systemctl show audacity-studio -p MemoryCurrent -p MemoryPeak -p CPUUsageNSec --no-pager
printf '\nAutomated result: %d failure(s).\n' "$failures"
(( failures == 0 ))
