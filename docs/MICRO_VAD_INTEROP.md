# Optional Sound Micro VAD context

2026-12-06: Sound c78d32c provides the existing v1 classification
broker for its opt-in native `lll.sound.micro_vad` filter. Soma now
recognizes that producer during discovery, including when no STT,
YAMNet or TTS source exists. Select the discovered classification
channel through the existing opt-in perception controls. The normal
selected-channel reader retains the provider's sequence and the
advisory "Voice activity (score ...)" text, not an assertion that
speech occurred. No model ownership, new recording, automatic
agent trigger, cloud permission, timestamp infrastructure or
change to existing context admission/retention policy.

RED: actual VAD-only OBS module could not be discovered.
GREEN: tests/soma-micro-vad.cpp loads that real module into
libobs 32.0.1 and feeds the pinned 3-second speech fixture at
48 kHz stereo. Observed "Voice activity (score 1)", sequence 97;
new context admission, duplicate rejection, disable, expiry
and removal all passed. Existing soma-inventory and soma-context
tests also passed. Reproduce on Linux with:

```sh
c++ -std=c++17 -O2 -Isrc -I"$(pkg-config --variable=includedir libobs)/obs" \
  tests/soma-micro-vad.cpp $(pkg-config --libs libobs) -pthread -o /tmp/soma-micro-vad
xvfb-run -a /tmp/soma-micro-vad "$SOUND_MODULE" "$SOUND_DATA" "$SPEECH_PCM16"
```

Use the explicitly qualified Sound candidate and the 48000-sample
mono PCM16LE 16 kHz speech fixture from pymicro-features (see Sound
docs/micro-vad-qualification.md). This exercises production discovery
and context logic against live model scores, not the installed Soma
module, actual model prompt, or complete native UI. No installation,
full suite or push. Unrelated ongoing MCP changes were not included.

## Full local installation acceptance (2026-12-06)

Current main 9741443 full native Qt build: all 22 CTest cases passed
(16.90 s). Production Soma context reader tested with the actual
installed expanded Sound module: Voice activity score 1, sequence 97,
new/duplicate admission, disable, expiry and removal all passed.
The isolated full OBS host test passed both before and after replacing
the per-user Soma module. These host workflows used fixture endpoints;
this is not an actual language model or external MCP service evaluation.
Only one installed module changed, with verified SHA-256 receipt and
rollback copy. No user profile changes, external calls, or OBS restart.
Temporary stage removed; concurrent documentation edits untouched.
Evidence: Windows AI-Storage wake-probe.Gay4nj/reconcile-2026-12-06.
