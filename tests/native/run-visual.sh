#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
module="$(realpath "$1")"
root=$(mktemp -d "${TMPDIR:-/tmp}/soma-visual.XXXXXX")
echo "Evidence: $root"
trap 'rc=$?; if [[ $rc == 0 ]]; then rm -rf -- "$root"; else echo "Retained: $root"; fi' EXIT
home="$root/home";cfg="$home/.config/obs-studio"
sys=/usr/lib/x86_64-linux-gnu/obs-plugins
mkdir -p "$root/system" "$cfg/plugins/live-latent-lab-soma/bin/64bit" "$cfg/plugins/live-latent-lab-soma/data" "$cfg/plugins/visual-probe/bin/64bit"
for mod in image-source obs-filters obs-ffmpeg obs-outputs obs-x264 obs-transitions text-freetype2 rtmp-services linux-pulseaudio; do
  if [[ -f "$sys/$mod.so" ]]; then cp -L "$sys/$mod.so" "$root/system/$mod.so"; fi
done
g++ -std=c++17 -fPIC -shared "$repo/tests/native/visual-probe.cpp" -o "$cfg/plugins/visual-probe/bin/64bit/visual-probe.so" $(pkg-config --cflags --libs Qt6Widgets Qt6Test Qt6Network) -I/usr/include/obs -lobs -lobs-frontend-api
cp "$module" "$cfg/plugins/live-latent-lab-soma/bin/64bit/live-latent-lab-soma.so"
cp -a "$repo/data/." "$cfg/plugins/live-latent-lab-soma/data/"
printf '[General]\nFirstRun=true\n' >"$cfg/user.ini"
unset OBS_PLUGINS_PATH OBS_PLUGINS_DATA_PATH
if [[ -n "${SOMA_STANDALONE_FRAMEBRIDGE:-}" ]]; then
    mkdir -p "$cfg/plugins/obs-framebridge/bin/64bit" "$cfg/plugins/obs-framebridge/data"
    cp "$SOMA_STANDALONE_FRAMEBRIDGE" "$cfg/plugins/obs-framebridge/bin/64bit/obs-framebridge.so"
    cp -a "${SOMA_STANDALONE_DATA:?standalone data directory}/." "$cfg/plugins/obs-framebridge/data/"
fi
for phase in initial restart; do
  args=(); expected=80
  if [[ "${SOMA_TEST_OPENCV:-}" == 1 ]]; then args+=(FB_OPENCV=1); expected=121; fi
  if [[ -n "${SOMA_STANDALONE_FRAMEBRIDGE:-}" ]]; then args+=(FB_COEXIST=1); fi
  if [[ "$phase" == restart ]]; then args+=(FB_RESTART=1); expected=12; fi
  set +e
  timeout 100s xvfb-run -a -s '-screen 0 1600x1000x24' env HOME="$home" XDG_CONFIG_HOME="$home/.config" XDG_CACHE_HOME="$home/.cache" XDG_DATA_HOME="$home/.local/share" LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2 "${args[@]}" bwrap --unshare-net --bind / / --ro-bind "$root/system" "$sys" -- obs --multi --disable-shutdown-check --no-updater >"$root/$phase.log" 2>&1
  rc=$?
  set -e
  grep 'FBPROBE ' "$root/$phase.log" || true
  echo "$phase EXIT=$rc"
  [[ "$rc" == 0 ]]
  [[ $(grep -c 'FBPROBE .*=[1]$' "$root/$phase.log") == "$expected" ]]
  ! grep -q 'FBPROBE .*=[0]$' "$root/$phase.log"
done
