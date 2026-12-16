#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
engine="${OBS_CI_ENGINE_ROOT:?Missing verified shared engine}"
pin="${ENGINE_REVISION:?Missing immutable engine pin}"
[[ "$(git -C "$engine" rev-parse HEAD)" == "$pin" ]]
case "$TARGET" in
  linux-x86_64)
    CI_ROOT="$root"
    source "$root/.github/scripts/ci-project.sh"
    ci_select_profile
    ci_preserve_rust_home
    exec bash "$engine/scripts/run-linux-caller.sh" "$root"
    ;;
  windows-x64|macos-arm64|macos-x86_64)
    python "$root/tests/test_native_adapter.py"
    python "$root/tests/test_buildspec.py"
    python "$root/tests/test_dependency_cache.py"
    exec python "$engine/scripts/native_caller.py" "$root"
    ;;
  *) echo "Unsupported caller target: $TARGET" >&2; exit 1 ;;
esac
