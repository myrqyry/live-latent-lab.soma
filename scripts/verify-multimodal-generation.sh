#!/usr/bin/env bash
# Explicit CPU qualification using synthetic local media and existing model files.
set -euo pipefail
if [[ $# != 4 || ( "$4" != vision && "$4" != audio ) ]]; then
 echo "Usage: $0 LLAMA_SERVER MODEL_GGUF PROJECTOR_GGUF vision|audio" >&2;exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d /tmp/soma-vlm.XXXXXX)
echo "Evidence: $work"
python3 - "$work" <<'PY'
import pathlib,struct,sys,zlib
root=pathlib.Path(sys.argv[1])
def chunk(name,data):
 return struct.pack('!I',len(data))+name+data+struct.pack('!I',zlib.crc32(name+data)&0xffffffff)
for name,rgb in [('red',(255,0,0)),('blue',(0,0,255))]:
 png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!2I5B',128,128,8,2,0,0,0))
 png+=chunk(b'IDAT',zlib.compress((b'\0'+bytes(rgb)*128)*128))+chunk(b'IEND',b'')
 (root/(name+'.png')).write_bytes(png)
PY
if [[ "$4" == audio ]]; then
 for word in mango orchid; do
   espeak-ng -w "$work/raw.wav" "The password is $word."
   ffmpeg -nostdin -hide_banner -loglevel error -i "$work/raw.wav" -ar 16000 -ac 1 "$work/$word.wav"
   rm "$work/raw.wav"
 done
fi
c++ -std=c++17 -O1 -fPIC -I"$root/src" "$root/tests/verify-multimodal-generation.cpp" -I/usr/local/include/obs $(pkg-config --cflags --libs Qt6Core Qt6Network) -L/usr/local/lib -lobs -o "$work/probe"
CUDA_VISIBLE_DEVICES="" timeout 240 "$work/probe" "$(realpath "$1")" "$(realpath "$2")" "$(realpath "$3")" "$work" "$4" 2>&1 | tee "$work/result.log"
