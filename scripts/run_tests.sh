#!/usr/bin/env bash
# Native build, style, UI tests, gateway probes and the desktop parity contract.
# The desktop app's component tests are run by parity/check_parity.py.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

cmake -S . -B build \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build build --target clean >/dev/null
cmake --build build -j8 >/dev/null

# The tree carries style debt on untouched files (both tools fail on HEAD), so
# the gate is "a change may not add findings": every file this working tree
# touches is compared against its HEAD version.
STYLE_FILES=$(git diff --name-only --diff-filter=ACMR HEAD -- 'src/*.cc' 'src/*.h' 'tests/*.cc' || true)
if [[ -n "$STYLE_FILES" ]]; then
  STYLE_BASE="$(mktemp -d)"
  trap 'rm -rf "$STYLE_BASE"' EXIT
  while IFS= read -r file; do
    [[ -f "$file" ]] || continue
    have=$(clang-format --dry-run --Werror -style=Google "$file" 2>&1 |
           grep -c 'error:' || true)
    base=$(git show "HEAD:$file" 2>/dev/null |
           clang-format --dry-run --Werror -style=Google --assume-filename="$file" - 2>&1 |
           grep -c 'error:' || true)
    if (( have > base )); then
      echo "clang-format: $file adds findings ($base -> $have)" >&2
      exit 1
    fi
    mkdir -p "$STYLE_BASE/$(dirname "$file")"
    git show "HEAD:$file" >"$STYLE_BASE/$file" 2>/dev/null || : >"$STYLE_BASE/$file"
    have=$(/tmp/cpplint-venv/bin/cpplint --root=. "$file" 2>&1 | tail -1 |
           grep -oE '[0-9]+' | tail -1 || true)
    base=$(cd "$STYLE_BASE" &&
           /tmp/cpplint-venv/bin/cpplint --root=. "$file" 2>&1 | tail -1 |
           grep -oE '[0-9]+' | tail -1 || true)
    if (( ${have:-0} > ${base:-0} )); then
      echo "cpplint: $file adds findings (${base:-0} -> ${have:-0})" >&2
      exit 1
    fi
  done <<<"$STYLE_FILES"
  echo "style: changed files add no findings"
else
  echo "style: no changed src/ or tests/ files"
fi

QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure

QT_QPA_PLATFORM=offscreen ./build/hermes_ui --probe 2>&1 | grep -q "profiles=6"
QT_QPA_PLATFORM=offscreen ./build/hermes_ui --probe-ws 2>&1 | grep -q "gateway.ready"

python3 parity/check_parity.py

if [[ "${1:-}" == "--with-e2e" ]]; then
  cd "$HOME/.hermes/hermes-agent/apps/desktop"
  npx playwright test e2e/parity-preferences.spec.ts --reporter=line --workers=1
fi

echo "run_tests: PASS"
