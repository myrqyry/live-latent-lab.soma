#!/usr/bin/env python3
"""Isolated Linux bridge qualification using the provider's existing Ninja build.
No provider source edits, no authenticated chat, no live OBS profile."""
import os
import pathlib
import shlex
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
if len(sys.argv) not in (2,4):
    sys.exit("usage: verify-chatterino-audience.py CHATTERINO_BUILD [LLAMA_SERVER GGUF]")
build = pathlib.Path(sys.argv[1]).resolve(strict=True)
work = pathlib.Path(tempfile.mkdtemp(prefix="soma-c7-audience-"))
print("Evidence:", work, flush=True)
subprocess.run(["cmake","--build",str(build),"--target","obs-host-chat-bridge-test","--parallel","2"],check=True)
commands=subprocess.check_output(["ninja","-t","commands","obs-host-chat-bridge-test"],cwd=build,text=True).splitlines()
compile_cmd=next(shlex.split(c) for c in reversed(commands) if " -c " in c and c.endswith("/tests/obs-host/ChatBridgeIntegrationTest.cpp"))
original_obj=compile_cmd[compile_cmd.index("-o")+1]
obj=str(work/"consumer.o")
for flag in ("-o","-MF","-MT"):
    compile_cmd[compile_cmd.index(flag)+1]=obj+(".d" if flag=="-MF" else "")
compile_cmd[compile_cmd.index("-c")+1]=str(root/"tests/verify-chatterino-audience.cpp")
compile_cmd+=["-I"+str(root/"src"),"-O1"]
subprocess.run(compile_cmd,cwd=build,check=True)
link=next(shlex.split(c) for c in reversed(commands) if original_obj in c and " -o src/obs-host-chat-bridge-test " in c)
assert link[:2]==[":","&&"] and link[-2:]==["&&",":"]
link=link[2:-2]
link[link.index(original_obj)]=obj
exe=work/"probe"
link[link.index("-o")+1]=str(exe)
subprocess.run(link,cwd=build,check=True)
for name in ("home","runtime","cache","config"):
    (work/name).mkdir(mode=0o700)
env={**os.environ,"HOME":str(work/"home"),"XDG_RUNTIME_DIR":str(work/"runtime"),"XDG_CONFIG_HOME":str(work/"config"),"XDG_CACHE_HOME":str(work/"cache"),"TMPDIR":str(work),"CUDA_VISIBLE_DEVICES":"","LIBGL_ALWAYS_SOFTWARE":"1"}
args=["xvfb-run","-a","timeout","150","bwrap","--unshare-net","--die-with-parent","--ro-bind","/","/","--bind",str(work),str(work),"--dev","/dev","--proc","/proc",str(exe)]+[str(pathlib.Path(p).resolve(strict=True)) for p in sys.argv[2:]]
with (work/"result.log").open("w") as log:
    result=subprocess.run(args,env=env,stdout=log,stderr=subprocess.STDOUT,cwd=work)
for line in (work/"result.log").read_text(errors="replace").splitlines():
    if line.startswith(("PASS ","FAIL ","Actual audience-to-agent")):print(line)
sys.exit(result.returncode)
