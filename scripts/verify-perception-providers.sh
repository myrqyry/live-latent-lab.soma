#!/usr/bin/env bash
set -euo pipefail
if [[ $# == 0 ]] || { [[ "$1" != sight && "$1" != sight-read && "$1" != sound && "$1" != yamnet && "$1" != media ]]; }; then
  echo "Usage: $0 sight|sight-read SIGHT_MODULE SIGHT_DATA PORTRAIT_512 FACE_TASK MEDIAPIPE_RUNTIME" >&2
  echo "       $0 sound SOUND_MODULE SOUND_DATA WHISPER_MODEL PCM_F32LE_48000_MONO" >&2
  echo "       $0 yamnet SOUND_MODULE SOUND_DATA MEDIAPIPE_123_RUNTIME YAMNET_MODEL PCM_F32LE_48000_MONO" >&2
  echo "       $0 media STREAMING_MEDIA_MODULE MODULE_DATA" >&2
  exit 2
fi
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d /tmp/soma-perception.XXXXXX)"
echo "Evidence: $work"
mkdir -p "$work/config" "$work/home" "$work/cache" "$work/runtime"
chmod 700 "$work/runtime"
g++ -std=c++17 -O2 -fPIC -pthread -I/usr/local/include/obs -I"$root/src" "$root/tests/verify-perception-providers.cpp" $(pkg-config --cflags --libs Qt6Core Qt6Network Qt6Gui Qt6Widgets) -L/usr/local/lib -lobs -o "$work/probe"
SOMA_PROBE_CONFIG_ROOT="$work/config" HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" XDG_RUNTIME_DIR="$work/runtime" TMPDIR="$work" LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a timeout 150 bwrap --unshare-net --die-with-parent --ro-bind / / --dev /dev --proc /proc --bind "$work" "$work" "$work/probe" "$@" >"$work/result.log" 2>&1 || { tail -65 "$work/result.log"; exit 1; }
grep -E '^SOMA_.*_REAL|^Actual sensory suggestion:' "$work/result.log"
