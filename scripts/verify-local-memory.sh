#!/usr/bin/env bash
# Real local index across two managed server lifecycles; no user profile.
set -euo pipefail
if [[ $# != 3 ]]; then
 echo "Usage: $0 LLAMA_SERVER MODEL_GGUF PROJECTOR_GGUF" >&2;exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d /tmp/soma-local-memory.XXXXXX)
echo "Evidence: $work"
python3 - "$work" <<'PY'
import math,pathlib,struct,sys,wave,zlib
root=pathlib.Path(sys.argv[1])
def chunk(name,data):
 return struct.pack('!I',len(data))+name+data+struct.pack('!I',zlib.crc32(name+data)&0xffffffff)
for name,rgb in [('red',(255,0,0)),('blue',(0,0,255))]:
 png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!2I5B',128,128,8,2,0,0,0))
 png+=chunk(b'IDAT',zlib.compress((b'\0'+bytes(rgb)*128)*128))+chunk(b'IEND',b'')
 (root/(name+'.png')).write_bytes(png)
for name,freq in [('low',440),('high',1200)]:
 with wave.open(str(root/(name+'.wav')),'wb') as w:
  w.setparams((1,2,16000,0,'NONE','not compressed'))
  w.writeframes(b''.join(struct.pack('<h',int(8000*math.sin(2*math.pi*freq*i/16000))) for i in range(32000)))
PY
sdk="${OBS_SDK_PREFIX:-/usr/local}"
c++ -std=c++17 -O1 -fPIC -I"$root/src" -I"$sdk/include/obs" "$root/tests/verify-local-memory.cpp" $(pkg-config --cflags --libs Qt6Core Qt6Network) -L"$sdk/lib" -lobs -o "$work/probe"
CUDA_VISIBLE_DEVICES="" timeout 240 "$work/probe" "$(realpath "$1")" "$(realpath "$2")" "$(realpath "$3")" "$work" 2>&1 | tee "$work/result.log"
