#!/usr/bin/env bash
# Optional Linux desktop qualification, with no access to the user's home,
# display, network, live profile or installed third-party plugins.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
soma="$(realpath "${1:?Soma module .so}")"
soma_data="$(realpath "${2:?Soma data directory}")"
fixture="$(realpath "${3:?soma-managed-test fixture executable}")"
sdk="${4:-/usr/local}"
real_runtime=${SOMA_REAL_RUNTIME:-}
real_model=${SOMA_REAL_MODEL:-}
real_projector=${SOMA_REAL_PROJECTOR:-}
host=/usr/bin/obs
bundled=/usr/lib/x86_64-linux-gnu/obs-plugins
legacy=/usr/local/lib/obs-plugins
work="$(mktemp -d /tmp/soma-assistant-host.XXXXXX)"
echo "Evidence: $work"
mkdir -p "$work/modules" "$work/resources/soma-host-probe" "$work/bundled" "$work/empty" \
         "$work/home/config/obs-studio" "$work/home/runtime"
chmod 700 "$work/home/runtime"
g++ -std=c++17 -fPIC -shared -I"$sdk/include/obs" "$root/scripts/verify-assistant-host.cpp" \
    $(pkg-config --cflags --libs Qt6Widgets Qt6Network Qt6Test) -L"$sdk/lib" \
    -Wl,-rpath,"$sdk/lib" -lobs -lobs-frontend-api -o "$work/modules/soma-host-probe.so"
cp "$soma" "$work/modules/live-latent-lab-soma.so"
cp "$fixture" "$work/fixture-server"
printf GGUF > "$work/fixture.gguf"
cat > "$work/PRIVATE_CRASH_REPORT.txt" <<'CRASH_FIXTURE'
Unhandled exception: c0000005
Fault address: 123ABC (C:\PRIVATE_CRASH_USER\obs-browser.dll)
libobs version: 33.0.1 (64-bit)
Thread ABC: PRIVATE_CRASH_THREAD (Crashed)
Stack EIP Arg0 Arg1 Arg2 Arg3 Address
0001 0002 0003 0004 0005 0006 obs-browser.dll!PRIVATE_CRASH_FUNCTION
0001 0002 0003 0004 0005 0006 obs.dll!PRIVATE_CRASH_FUNCTION
Thread DEF:
Stack EIP Arg0 Arg1 Arg2 Arg3 Address
0001 0002 0003 0004 0005 0006 nvwgf2umx.dll!PRIVATE_CRASH_FUNCTION
CRASH_FIXTURE

# Real media metadata probe fixture: no user recording, no audio device, no network.
ffmpeg -nostdin -hide_banner -loglevel error -f lavfi -i color=c=blue:s=160x90:r=25 \
    -f lavfi -i sine=frequency=440:sample_rate=48000 -t 1 -threads 1 \
    -c:v libx264 -pix_fmt yuv420p -c:a aac "$work/PRIVATE_RECORDING_PROBE.mkv"

cp -a "$soma_data" "$work/resources/live-latent-lab-soma"
aftermarket=${SOMA_AFTERMARKET:-}
if [[ -n "$aftermarket" ]]; then
    cp "$(realpath "$aftermarket")" "$work/modules/aftermarket.so"
    mkdir -p "$work/resources/aftermarket" "$work/home/config/obs-studio/plugin_config/aftermarket"
    printf '{"enabled":true,"motion":false,"rules":[]}\n' > "$work/home/config/obs-studio/plugin_config/aftermarket/rules.json"
fi
music_timeline=${SOMA_MUSIC_TIMELINE:-}
if [[ -n "$music_timeline" ]]; then
    cp "$(realpath "$music_timeline")" "$work/modules/timeline.so"
    cp -a "$(realpath "${SOMA_MUSIC_TIMELINE_DATA:?Timeline data directory}")" "$work/resources/timeline"
fi
for m in obs-ffmpeg obs-x264 obs-outputs rtmp-services obs-transitions image-source obs-filters text-freetype2; do
    cp "$bundled/$m.so" "$work/bundled/"
done
# Explicit optional real installed plugin qualification. Copy just the
# modules and assets; do not expose the user's live profile/runtime.
if [[ -n "${SOMA_PROVIDER_PLUGINS:-}" ]]; then
    for plugin in obs-streaming-media obs-shaderfilter hypershader; do
        base="$SOMA_PROVIDER_PLUGINS/$plugin"
        cp "$base/bin/64bit/$plugin.so" "$work/modules/"
        mkdir -p "$work/resources/$plugin"
        # Streaming playback isn't qualified in the network-isolated probe.
        if [[ "$plugin" != obs-streaming-media ]]; then
            cp -a "$base/data/." "$work/resources/$plugin/"
        else
            mkdir -p "$work/resources/$plugin/runtime"
            cat > "$work/resources/$plugin/runtime/yt-dlp" <<'SEARCH_FIXTURE'
#!/bin/sh
for arg in "$@"; do last="$arg"; done
test "$last" = 'ytsearch5:Big Buck Bunny Blender' || exit 1
printf '%s\n' '{"entries":[{"id":"aqz-KE-bpKQ","title":"Big Buck Bunny Official","channel":"Blender","duration":596}]}'
SEARCH_FIXTURE
            chmod 755 "$work/resources/$plugin/runtime/yt-dlp"
        fi
    done
fi
# Optional real Browser Source registration/readback. Keep the large CEF
# distribution read-only in the sandbox instead of copying it or exposing
# other installed modules to the qualification host.
browser_mount=()
if [[ "${SOMA_REAL_BROWSER:-0}" == 1 ]]; then
    mkdir -p "$work/browser-original"
    for entry in obs-browser.so obs-browser-page libcef.so libEGL.so libGLESv2.so libvulkan.so.1 chrome_100_percent.pak chrome_200_percent.pak resources.pak icudtl.dat v8_context_snapshot.bin locales; do
        test -e "$bundled/$entry"
        ln -s "$work/browser-original/$entry" "$work/bundled/$entry"
    done
    for entry in "$bundled"/libvk_swiftshader.so "$bundled"/vk_swiftshader_icd.json; do
        if [[ -e "$entry" ]]; then ln -s "$work/browser-original/$(basename "$entry")" "$work/bundled/$(basename "$entry")"; fi
    done
    browser_mount=(--ro-bind "$bundled" "$work/browser-original")
fi
printf '[General]\nFirstRun=true\n' > "$work/home/config/obs-studio/user.ini"
# Seed only the isolated profile. The real OBS launch creates the newer log.
mkdir -p "$work/home/config/obs-studio/logs"
printf '12:00:01.001: Video stopped, number of skipped frames due to encoding lag: 5/100 (5.0%%)\n12:00:02.001: NVENC error: PRIVATE_COPILOT_LOG\n' > "$work/home/config/obs-studio/logs/2001-01-01 00-00-00.txt"

deadline=40
if [[ "${SOMA_COPILOT_EXPIRY:-0}" == 1 ]]; then deadline=65; fi
if [[ -n "${SOMA_PROVIDER_PLUGINS:-}" ]]; then deadline=65; fi
if [[ -n "$music_timeline" ]]; then deadline=65; fi
if [[ -n "$real_runtime" ]]; then
    real_runtime=$(realpath "$real_runtime")
    real_model=$(realpath "${real_model:?SOMA_REAL_MODEL}")
    real_projector=$(realpath "${real_projector:?SOMA_REAL_PROJECTOR}")
    if [[ -z "${SOMA_REAL_TRANSFORM:-}" && -z "${SOMA_REAL_OVERLAY:-}" && -z "${SOMA_REAL_MCP:-}" ]]; then
    for word in mango orchid; do
        espeak-ng -w "$work/raw.wav" "The password is $word."
        ffmpeg -nostdin -hide_banner -loglevel error -i "$work/raw.wav" -af apad -t 2.1 -ar 48000 -ac 1 -f f32le "$work/$word.f32"
        rm "$work/raw.wav"
    done
    fi
    deadline=150
fi
env -i PATH=/usr/bin:/bin LANG=C.UTF-8 TMPDIR="$work" HOME="$work/home" \
    XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data" \
    XDG_CACHE_HOME="$work/home/cache" XDG_RUNTIME_DIR="$work/home/runtime" \
    OBS_PLUGINS_PATH="$work/modules" OBS_PLUGINS_DATA_PATH="$work/resources" \
    QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 MESA_SHADER_CACHE_DISABLE=true LP_NUM_THREADS=4 \
    DBUS_SESSION_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" \
    DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" \
    PULSE_SERVER="unix:$work/home/runtime/nonexistent-pulse" SOMA_HOST_RECEIPT="$work/receipt" \
    SOMA_FIXTURE_EXECUTABLE="$work/fixture-server" SOMA_FIXTURE_MODEL="$work/fixture.gguf" \
    SOMA_REAL_RUNTIME="$real_runtime" SOMA_REAL_MODEL="$real_model" SOMA_REAL_PROJECTOR="$real_projector" SOMA_REAL_TRANSFORM="${SOMA_REAL_TRANSFORM:-}" SOMA_REAL_OVERLAY="${SOMA_REAL_OVERLAY:-}" SOMA_REAL_MCP="${SOMA_REAL_MCP:-}" SOMA_REAL_BROWSER="${SOMA_REAL_BROWSER:-0}" \
    SOMA_COPILOT_EXPIRY="${SOMA_COPILOT_EXPIRY:-0}" \
    SOMA_BUFFERING_PROBE="${SOMA_BUFFERING_PROBE:-0}" \
    SOMA_PROVIDER_PROBE="$([[ -n "${SOMA_PROVIDER_PLUGINS:-}" ]] && echo 1 || echo 0)" \
    SOMA_CUE_PROBE="$([[ -n "$aftermarket" ]] && echo 1 || echo 0)" \
    SOMA_MUSIC_PROBE="$([[ -n "$music_timeline" ]] && echo 1 || echo 0)" CUDA_VISIBLE_DEVICES="" \
    xvfb-run -a -s '-screen 0 1280x720x24' timeout --kill-after=5 "$deadline" \
    bwrap --unshare-net --die-with-parent --ro-bind / / --bind "$work" "$work" \
    --tmpfs /home --tmpfs /run/user --dev /dev --proc /proc \
    "${browser_mount[@]}" --ro-bind "$work/bundled" "$bundled" --ro-bind "$work/empty" "$legacy" \
    --chdir "$work" "$host" --multi --disable-missing-files-check >"$work/host.log" 2>&1 || {
        tail -70 "$work/host.log"; exit 1;
    }
cat "$work/receipt"
grep -q '^PASS ' "$work/receipt"
grep -F '[live-latent-lab-soma] plugin unloaded' "$work/host.log"
