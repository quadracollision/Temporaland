#!/usr/bin/env bash
set -euo pipefail
repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
qa_root="$(mktemp -d /tmp/temporaland-ui-XXXXXX)"
trap 'rm -rf "$qa_root"' EXIT
python="${NATIVE_TEST_PYTHON:-python3}"
for test in native_tape_click_focus native_tape_lanes native_tape_multiselect native_tape_effect_rack native_figsynth_keyboard; do
  test_home="$qa_root/$test"
  mkdir -p "$test_home"
  env GDK_BACKEND=x11 HOME="$test_home" XDG_DATA_HOME="$test_home/data" \
    TEMPORATAPE_HOME="$test_home/tape" TEMPORAMAN_MOBILE_HOME="$test_home" \
    TEMPORAMAN_MOBILE_RUNTIME="$test_home/runtime" \
    TEMPORAMAN_APP_LAUNCHER=/bin/true TEMPORATAPE_LAUNCHER=/bin/true \
    PYTHONPATH="$repo_root/apps/temptape:$repo_root/libs/runtime:$repo_root/libs/figlib:$repo_root/libs/figlib/src:$repo_root/libs/sample-transfer:$repo_root/services/mobile:$repo_root/apps/figsynth2" \
    xvfb-run -a "$python" "$repo_root/tests/integration/$test.py"
done
