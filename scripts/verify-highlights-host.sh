#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
module="$(realpath "${1:?Soma module}")"
work="$(mktemp -d /tmp/soma-highlights-host.XXXXXX)"
echo "Evidence: $work"
trap 'rm -rf -- "$work/home" "$work/modules" "$work/resources" "$work/bundled"' EXIT
cfg="$work/home/config/obs-studio"
mkdir -p "$cfg/basic/profiles/Untitled" "$work/clips" "$work/home/runtime" "$work/modules" "$work/resources/soma-highlights-probe" "$work/bundled" "$work/empty"
chmod 700 "$work/home/runtime"
g++ -std=c++17 -fPIC -shared -I/usr/local/include/obs "$repo/scripts/verify-highlights-host.cpp" $(pkg-config --cflags --libs Qt6Widgets Qt6Test Qt6Network) -L/usr/local/lib -Wl,-rpath,/usr/local/lib -lobs -lobs-frontend-api -o "$work/modules/soma-highlights-probe.so"
cp "$module" "$work/modules/live-latent-lab-soma.so"
cp -a "$repo/data" "$work/resources/live-latent-lab-soma"
bundled=/usr/lib/x86_64-linux-gnu/obs-plugins
for m in obs-ffmpeg obs-x264 obs-outputs rtmp-services obs-transitions image-source obs-filters; do cp "$bundled/$m.so" "$work/bundled/"; done
printf '[General]\nFirstRun=true\nConfirmOnExit=false\n[Basic]\nProfile=Untitled\nProfileDir=Untitled\nSceneCollection=Untitled\nSceneCollectionFile=Untitled.json\nConfigOnNewProfile=false\n' >"$cfg/user.ini"
cat >"$cfg/basic/profiles/Untitled/basic.ini" <<INI
[General]
Name=Untitled
[Output]
Mode=Simple
[SimpleOutput]
FilePath=$work/clips
RecFormat2=mkv
RecQuality=Small
RecEncoder=x264
RecRB=true
RecRBTime=5
RecRBSize=64
RecRBPrefix=Highlight
StreamEncoder=x264
[Video]
BaseCX=320
BaseCY=240
OutputCX=320
OutputCY=240
FPSType=0
FPSCommon=30
[Audio]
SampleRate=48000
ChannelSetup=Stereo
INI
run_host(){
local reopen="$1" log="$2"
env -i PATH=/usr/bin:/bin SOMA_HIGHLIGHT_REOPEN="$reopen" LANG=C.UTF-8 HOME="$work/home" XDG_CONFIG_HOME="$work/home/config" XDG_DATA_HOME="$work/home/data" XDG_CACHE_HOME="$work/home/cache" XDG_RUNTIME_DIR="$work/home/runtime" OBS_PLUGINS_PATH="$work/modules" OBS_PLUGINS_DATA_PATH="$work/resources" QT_QPA_PLATFORM=xcb DBUS_SESSION_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" DBUS_SYSTEM_BUS_ADDRESS="unix:path=$work/home/runtime/nonexistent" PULSE_SERVER="unix:$work/home/runtime/nonexistent-pulse" LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=2 CUDA_VISIBLE_DEVICES="" xvfb-run -a -s '-screen 0 1280x720x24' timeout --kill-after=5 45 bwrap --unshare-net --die-with-parent --ro-bind / / --bind "$work" "$work" --tmpfs /home --tmpfs /run/user --dev /dev --proc /proc --ro-bind "$work/bundled" "$bundled" --ro-bind "$work/empty" /usr/local/lib/obs-plugins --chdir "$work" /usr/bin/obs --multi --disable-missing-files-check >"$log" 2>&1 || { tail -65 "$log";exit 1; }
}
run_host 0 "$work/host.log"
grep '^info: HIGHLIGHT' "$work/host.log"
grep -q 'HIGHLIGHTS .* PASS=1' "$work/host.log"
count=0
while IFS= read -r -d '' f; do
 ffprobe -v error -select_streams v:0 -show_entries stream=codec_name,width,height -of csv=p=0 "$f"
 count=$((count+1))
done < <(find "$work/clips" -maxdepth 1 -name '*.mkv' -print0)
[[ "$count" == 4 ]]
ffmpeg -nostdin -v error -xerror -i "$work/clips/montage.mkv" -f null -
ffmpeg -nostdin -v error -xerror -i "$work/clips/chat-montage.mkv" -f null -
grep -q "HIGHLIGHT_CHAT .* PASS=1" "$work/host.log"

run_host 1 "$work/reopen.log"
grep "HIGHLIGHTS_REOPEN" "$work/reopen.log"
grep -q "HIGHLIGHTS_REOPEN .* PASS=1" "$work/reopen.log"
