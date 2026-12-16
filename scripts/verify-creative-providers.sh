#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
: "${SOUND_READER_PYTHON:?Existing Piper worker interpreter}"
: "${SOUND_READER_ASSETS:?Existing Piper assets directory}"
sound="$(realpath "${1:?Sound module}")"
sound_data="$(realpath "${2:?Sound data}")"
sight="$(realpath "${3:?Sight module}")"
sight_data="$(realpath "${4:?Sight data}")"
test -r "$SOUND_READER_ASSETS/piper/en_US-amy-low.onnx"
work="$(mktemp -d /tmp/soma-creative-providers.XXXXXX)"
echo "Evidence: $work"
mkdir -m700 "$work/lll-sound-tts"
export XDG_RUNTIME_DIR="$work"
mkdir -p "$work/config" "$work/cache" "$work/home"
"$SOUND_READER_PYTHON" "$sound_data/../tools/tts_worker.py" --mode reader --assets "$SOUND_READER_ASSETS" --socket "$work/lll-sound-tts/speech.sock" --device cpu >"$work/server.log" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true' EXIT
for i in $(seq 1 100); do [[ -S "$work/lll-sound-tts/speech.sock" ]] && break; kill -0 "$pid"; sleep .1; done
test -S "$work/lll-sound-tts/speech.sock"
g++ -std=c++17 -fPIC -I/usr/local/include/obs -I"$root/src" "$root/tests/verify-creative-providers.cpp" $(pkg-config --cflags --libs Qt6Core) -L/usr/local/lib -lobs -o "$work/probe"
gpu=()
if [[ "${SOMA_PROBE_GPU:-}" == 1 ]]; then
  for node in /dev/nvidia0 /dev/nvidiactl /dev/nvidia-uvm /dev/nvidia-uvm-tools; do
    if [[ -c "$node" ]]; then gpu+=(--dev-bind "$node" "$node"); fi
  done
fi
SOMA_PROBE_CONFIG_ROOT="$work/config" TMPDIR="$work" HOME="$work/home" XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a timeout 260 bwrap --unshare-net --die-with-parent --ro-bind / / --dev /dev "${gpu[@]}" --proc /proc --bind "$work" "$work" "$work/probe" "$sound" "$sound_data" "$sight" "$sight_data" >"$work/result.log" 2>&1 || { tail -65 "$work/result.log"; exit 1; }
grep -E '^Soma ->' "$work/result.log"
