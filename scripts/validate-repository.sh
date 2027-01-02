#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

while IFS= read -r -d '' script; do
  bash -n "$script"
done < <(find scripts deploy services -type f \( -name '*.sh' -o -name 'audacity-studio-launch' -o -name 'audacity-studio-open-app' \) -print0)
bash -n apps/fm338/desktop/build.sh
sh -n temporaland
python3 -m compileall -q apps/desktop apps/figsynth2 apps/temptape apps/downloader apps/speech apps/vintage-obscura libs/runtime libs/sample-transfer services integrations/openrb338 integrations/audacity deploy tests scripts/local-workspace.py
python3 -m unittest discover -s tests/figsynth2
python3 -m unittest discover -s tests/unit
while IFS= read -r -d '' script; do
  node --check "$script"
done < <(find web -name '*.js' -print0)
node tests/integration/native-mobile.mjs
python3 deploy/stage-assets.py

if [[ ! -s integrations/audacity/plugins/peteshift.ny ]] ||
   ! grep -q '^\$name "PeteShift"' integrations/audacity/plugins/peteshift.ny ||
   ! grep -q '^\$author "Jacob Pereira"' integrations/audacity/plugins/peteshift.ny; then
  printf 'PeteShift Audacity plug-in is missing or has invalid metadata.\n' >&2
  exit 1
fi

if [[ ! -s VERSION ]] || ! grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+' VERSION; then
  printf 'VERSION is missing or invalid.\n' >&2
  exit 1
fi
for release_file in CHANGELOG.md docs/releasing.md docs/release-notes-v0.1.0.md .github/workflows/validate.yml; do
  if [[ ! -s "$release_file" ]]; then
    printf 'Missing release file: %s\n' "$release_file" >&2
    exit 1
  fi
done

required_settings=(
  allow_kasm_sharing
  shared_session_full_control
  allow_kasm_audio
  allow_kasm_uploads
  allow_kasm_downloads
  allow_persistent_profile
)

for setting in "${required_settings[@]}"; do
  if ! grep -q "$setting" docs/configure-kasm.md; then
    printf 'Missing required Kasm setting in configuration guide: %s\n' "$setting" >&2
    exit 1
  fi
done

required_checks=(
  unauthenticated
  'exact running instance'
  'uploads and imports'
  'hear Audacity playback'
  'new session can open'
  '60-minute'
)

for check in "${required_checks[@]}"; do
  if ! grep -qi "$check" docs/pilot-checklist.md; then
    printf 'Missing required pilot check: %s\n' "$check" >&2
    exit 1
  fi
done

printf 'Repository validation passed.\n'
