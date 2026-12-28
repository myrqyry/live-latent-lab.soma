# Verification and release boundaries

## Hosted checkpoint — December 25, 2026

At source revision `4ad269e`, the [shared Soma qualification](https://github.com/myrqyry/live-latent-lab.soma/actions/runs/51788283449)
passed its Linux OBS 32.2.0 caller job and collector. The separate
[template build](https://github.com/myrqyry/live-latent-lab.soma/actions/runs/51788283512)
passed Windows, Ubuntu and formatting; its macOS job was cancelled
and release publication was skipped. This is historical source/build
evidence, not qualification of an interactive macOS host or installed
release. CPU embedding pooling has separate actual-model evidence in
[BitNet qualification](BITNET.md).

## Unified source qualification

The Linux OpenCV/CLI-enabled configuration registers 31 tests and passes all
31 against the production module and CLI. The isolated staged OBS host probe
exercises reviewed native scene actions, the Stagehand conversation,
MCP discovery and invocation review, local memory, diagnostics and scoped
agent suggestions using deterministic provider fixtures. A real native ledger
snapshot captured through Inspect detects an actual synthetic input mute
change; restoring the input returns MATCH. A plain observed capture does not
advance the proven-good pointer. Canary receipt binding and redaction are
covered by the ledger and CLI contracts; the desktop probe does not record a
new canary video.

The stream reader shares bounded typed cost receipts with CLI and managed
generation, preserves epoch fencing across reentrant callbacks, rejects
malformed streams, and omits the CLI metrics envelope on failed requests.
The managed speech lifecycle publishes start and terminal notifications even
for a rejected response; retired MCP draft controls reenable when inference
completes without dispatching a stale tool invocation. Both regressions are
covered by the dispatch and native desktop checks respectively.

The source archive privacy fixture and layout tests pass in both checkouts,
and all 254 tracked source, test, script, data and build configuration files
match byte-for-byte. Native execution was on the public checkout with the
same source/build configuration rather than a redundant second build.
The isolated module uses the same ELF build ID as the compiled binary;
CMake removes its build runpath at staging.

No live output, recording or plugin installation is changed. Real model
speech/ASR integration has earlier narrow qualification, but this checkpoint
does not repeat a live microphone, GPU model inference or Windows/macOS
hosted build. Live ledger GPU facts remain uncollected.

This document preserves chronological, environment-scoped verification
checkpoints. Test counts and source revisions describe the particular
qualification recorded in each section; they are not universal claims
about the current checkout or installed release.

The original 2026-12-05 checkpoint used Soma v0.1.0 at implementation
commit 63442ce and HyperShader integration commit 9218176. These are
source checkpoints, not releases.

## Reproduce local tests

Run the native build/CTest commands in the README. The original 13 cases include
module load, Qt dock, runtime primitives/audio/logging, inventory,
chat transport, memory transport, context, prompt composition, independent
runtime and peer admission. The 15-case checkpoint added managed
subprocess and SSE streaming regressions; Qt also tests managed start,
chat, sharing and Stop through the actual widgets. The previous 16-case
suite also covers profiles, discovery, independent embedding admission
and managed embedding UI. The subsequent 17-case checkpoint added native
action review and Assistant widget tests. Additional buildspec tests:

    python3 tests/test_buildspec.py

Shared adapter tests require the exact engine pin from
.github/workflows/shared-ci.yml; set OBS_CI_ENGINE_ROOT to that checkout
and run python3 tests/test_native_adapter.py. Seven tests passed locally.

For actual inference, use an explicitly configured local test server
with an existing GGUF and key. The runtime and peer binaries accept
PORT MODEL_ALIAS, and read SOMA_TEST_GENERATION_KEY from the environment.
See README and CHIMERA_QUALIFICATION.md for the memory/RAG harness.
The successful Bonsai short-answer tests used the existing llama-prism
runtime, CPU, and explicit reasoning-off server options.

## Copilot cold-start and expiry qualification

The default dock test checks first-run setup navigation, stable tabs,
provider handoff, model path gating, prerequisites and draft preservation.
For actual loopback text inference, use an already running server with an
installed local model (the test neither starts nor downloads a model):

    QT_QPA_PLATFORM=offscreen build_x86_64/soma-dock-test --external-chat 11434 lfm2.5-agent-16k:latest

This uses a disposable Qt dock/runtime and sends only a synthetic prompt,
not live OBS data. On 2026-12-10 the actual Ollama model returned MARIGOLD
in 2727 ms through the Connections-to-Chat handoff and Send control.
This is a text inference smoke test, not a general model-quality evaluation.
The server may retain the model in memory according to its normal policy.

The optional full-duration native OBS expiry check uses the private stage:

    SOMA_COPILOT_EXPIRY=1 scripts/verify-assistant-host.sh /path/to/staged/module.so /path/to/staged/data build_x86_64/soma-managed-test

It executes the real 30-second timer, verifies the countdown changes,
review controls retire, the scene remains unchanged and a stale Apply
cannot mutate it. The measured expiry was 30209 ms; isolated OBS exited
with zero reported leaks. This mode ends after the expiry-specific probe;
the ordinary host run still covers the broader fixture workflows.

## Desktop interoperability

HyperShader's scripts/verify-soma-host.sh accepts the built Soma module,
Soma data directory and built HyperShader module. It builds a test-only
probe and runs actual OBS 32.2.0 with a disposable profile, isolated
network/display and deterministic authenticated loopback HTTP fixture.

Verified: disabled refusal, discovery, submit, native draft delivery,
private libobs effect compilation, revocation and clean shutdown.
No live scene changes, global install or release. This is not evidence
that Bonsai or another model can generate a correct shader: actual
model inference was tested separately. The fixture compiled successfully,
but its visual output was not measured.

## Remaining release gates

- Actual live Sight/Sound producer-to-context/model qualification.
- Stock llama.cpp, GPU performance and cross-plugin GPU resource scheduling.
- Portable Chimera generation build (release 0.9.0 has an ISA mismatch);
  browser-origin isolation and production authentication qualification.
- Managed embedding pooling options and durable memory integration,
  peer streaming, agent authorization, Stagehand migration
  and native creative delegation.
- Windows/macOS builds and broader desktop/renderer compatibility.
- Hosted CI is distinct from local tests; check the remote run results.

## Managed local model and streaming checkpoint (2026-12-05)

15/15 native CTests, 7/7 pinned shared adapter tests, 3/3 buildspec tests,
staged native module loading, and the existing actual OBS/HyperShader
desktop interoperability fixture passed after the changes.

Real managed model test (existing local llama-prism executable and Bonsai
2B ternary GGUF, 99 GPU layers requested, 1024 context, 2 CPU threads,
reasoning explicitly off):

    build_x86_64/soma-managed-test /absolute/path/to/llama-server /absolute/path/to/model.gguf 99

The owned server returned "Hello! How can I help you today?" and was
stopped by the manager. During the run nvidia-smi reported the owned
llama-server process using 596 MiB on the RTX 2070 SUPER. This establishes
GPU-enabled process residency and successful real inference, not exact
layer placement, speedup, or a multi-plugin VRAM budget.

An independent authenticated CPU llama-prism server with the same GGUF
returned the same greeting through the actual SSE client:

    build_x86_64/soma-stream-test PORT MODEL_ALIAS

Provide the fixture server's key using SOMA_TEST_GENERATION_KEY. The
fragmented SSE test also covers separate reasoning fields, missing DONE,
malformed JSON and cancellation. The real model tests are independent
from the Qt fixture and do not establish model quality or complete
production OBS model-to-draft streaming.

## Saved profiles and dedicated embeddings (2026-12-05)

16/16 native CTests, 7/7 pinned CI adapter tests and 3/3 buildspec
tests passed. Staged module loading and isolated actual OBS/HyperShader
fixture passed again. The profile tests cover roundtrip, bounded input,
corrupt-file preservation, cooperative stale-writer refusal, and local
GGUF signature discovery. The Qt test saves and loads an embedding
profile without launching it, explicitly starts the fixture child,
requests a vector through Memory and stops the child. The runtime test
admits independent generation and embedding roles but refuses two
nonzero-GPU-layer requests at once.

Real existing Nomic Embed Text GGUF inference with the local llama-prism
server, mean pooling, 1024 context, 2 CPU threads and zero requested GPU
layers returned 768 finite vector components:

    build_x86_64/soma-managed-test /absolute/path/to/llama-server /absolute/path/to/embedding.gguf 0 embedding

The managed process was stopped. No model weights were copied or
downloaded. The real embedding test is separate from the desktop
fixture and does not establish simultaneous real generation/embedding
performance or standalone embeddings integrated into Chimera indexing.

## Reviewed native assistant (2026-12-05)

The native action test uses actual libobs public and private synthetic
audio inputs. It checks the public catalog, strict operation/parameter
allowlist, no-op refusal, no mutation before confirmation, mute and
volume readback, single-use application, stale state and removal.
The Qt fixture checks model proposal, distinct confirmation and
single-use result for a scene switch.

Real model smoke with the existing Bonsai 2B GGUF, CPU, 1024 context
and reasoning disabled:

    CUDA_VISIBLE_DEVICES="" build_x86_64/soma-actions-test /absolute/path/to/llama-server /absolute/path/to/model.gguf

The original startup attempt timed out. With the qualified CPU
configuration, the first model response was valid JSON but used false
for a mute request. After clarifying the boolean semantics and rejecting
no-ops, the model returned {"op":"set_input_mute","target":"a1","value":true}.
The fixture remained unmuted during proposal and was muted only at
explicit test application; readback verified the result. This is one
real-model smoke, not a model accuracy benchmark.

Actual OBS desktop scene-switch qualification:

    scripts/verify-assistant-host.sh build_x86_64/live-latent-lab-soma.so data build_x86_64/soma-managed-test

The probe starts a deterministic authenticated managed fixture server
in an isolated desktop profile, creates a second scene, checks that
the proposed change leaves the program scene unchanged, confirms the
proposal and verifies frontend program readback. The fixture requires
a writable private TMPDIR; the first sandbox attempt failed without
it. No active OBS instance or private scene collection is used.

## Native visibility, filter controls and reviewed workflows (2026-12-05)

The expanded existing soma-obs-actions regression uses actual libobs
scene items and attached private filters on public inputs. It verifies
visibility and enabled readback, duplicate instances of one source
resolved by exact item identity, removed item/filter refusal, rejection
of unsupported and duplicate workflow steps, and stop-on-stale behavior.
A later stale step prevents the next mutation during preflight; an
already applied earlier step is intentionally not rolled back.

The isolated desktop probe now exercises an actual OBS scene switch
followed by hiding a color-source scene item through the Assistant.
Its deterministic managed HTTP fixture returns two actions; the probe
checks that neither runs before confirmation, that step one does not
run step two, and that both readbacks and receipts are verified after
separate confirmations. It does not measure rendered pixels or
real-model workflow accuracy. The prior actual Bonsai mute smoke is
a separate checkpoint, not a multi-action qualification.

## Creative delegation (2026-12-05)

18 native CTests include creative source discovery, private/removed/
disabled refusal, bounded text, manifest validation and admission
distinctions. The isolated OBS desktop Assistant probe also exercises
the real Create controls: explicit destination selection, model draft,
no premature speech, one admitted send and duplicate-click prevention
with deterministic provider/model fixtures.

The optional real-provider qualification:

    SOUND_READER_PYTHON=/path/to/python SOUND_READER_ASSETS=/path/to/assets \
      scripts/verify-creative-providers.sh SOUND_MODULE SOUND_DATA SIGHT_MODULE SIGHT_DATA

Supply any matching provider loader paths through LD_LIBRARY_PATH. The
first combined attempt failed to load Sight due to the missing ONNX Runtime
soname; using Sight's existing test-runtime directory resolved it. The
successful run used actual Sound expanded and Sight verified modules,
existing Piper en_US-amy-low assets, an isolated CPU worker and a
network-isolated libobs probe. The same Soma creative client returned
accepted, observed one completed speech synthesis and 89,642 nonzero
audio samples; changing the test destination to Edge with cloud
permission still refused local-only speech. Sight's actual start and
stop commands were admitted and status read Stopped, zero frames
(no model configured intentionally). No image synthesis or rendered
pixel qualification, and no real LLM-to-Piper end-to-end desktop test.
No model downloads or global installation.

## One-shot image and music prompts (2026-12-05)

The 18/18 Soma native suite includes the expanded creative fixtures:
distinct source types, separate versioned procedures, bounded prompts,
tag refusal, absent/denied routes and request IDs. The isolated actual
OBS desktop test exercises explicit image/music confirmation, cancellation
at the confirmation dialog, no cross-destination draft reuse and
duplicate-click prevention with deterministic providers. Existing speech
and two-step Assistant workflow tests still pass.

Extend the existing real-provider script with optional environment:

- SOMA_SIGHT_MODEL and SOMA_SIGHT_TAE: existing checkpoint and optional
  TAESD; CPU, 128x128, LCM, seed 42 and one step. Two submitted prompts
  produced distinct nonuniform opaque images through OBS graphics
  readback; the original saved prompt was unchanged.
- SOMA_SOUND_MODELS: existing SA3 GGUF directory; Sound module must
  include diffusion and its qualified sa3-runtime adjacent to the binary.
  SOMA_PROBE_GPU=1 explicitly admits NVIDIA device nodes into the
  network-isolated probe. The RTX 2070 SUPER run generated and played
  a two-second music clip, 85,918 nonzero audio samples, unchanged
  saved prompt. Existing actual Piper audio and cloud refusal passed.

The first image attempt failed because the isolated module config
directory was read-only. Passing an explicit private module config root
resolved it. No live configuration was modified. The provider regressions
also tested opt-in, invalid input and busy refusal. These are separate
real-provider and desktop-fixture tests, not a real LLM-to-media desktop
quality benchmark. Full cross-platform qualification remains open.

The three focused Sight CTests (native options, preview shader, source
OBS) passed; the existing Sound 48 kHz diffusion regression passed
generation, audio, replay, cancel, missing model, recovery and disabled
refusal. Soma's 7 CI adapter and 3 buildspec checks, staged module and
existing HyperShader desktop interoperability fixture passed again.

## Persistent agent profiles and scene suggestions (2026-12-05)

New soma-agents CTest exercises independent notes, stable UUID through
rename, persistence and reload, bounded conversation, stale writer
refusal and corrupt-file preservation. Expanded soma-llama-client test
asserts exact structured role/message transmission over authenticated
loopback and rejects a tool role. Dock widget tests create two agents,
chat with the managed fixture, switch profiles and verify notes and
conversation separation. Isolated actual OBS desktop fixture tests
profile save, explicit chat, an actual frontend scene change triggering
a text-only suggestion, unchanged conversation, and visible-tab
revocation. Existing native workflow and creative confirmation tests
run in the same probe.

Real-model qualification uses the existing llama-prism runtime and
Bonsai 2B GGUF with CPU, authenticated managed process and no-thinking
mode, via:

    build_x86_64/soma-managed-test /path/to/llama-server /path/to/model.gguf 0 agent

The test creates a temporary profile with an approved mango preference,
reloads the persisted record, asks the model about the preference and
asks a follow-up with recent conversation. Both actual replies were
"Mango." The first separate unauthenticated loopback diagnostic (64
output tokens, reasoning enabled) exhausted the budget and returned no
final text; the managed no-thinking test succeeded. No claim of model
generalization, reasoning quality, automatic memory or per-agent
vector isolation. Linux OBS desktop and actual model are qualified in
separate tests. No live install or model downloads.

## Agent semantic recall and sensory event checkpoint

The extended soma-agents test covers stable UUID collection routing,
foreign provenance rejection, recalled user-message construction and
bounds, initial/duplicate/stale observations, confidence-only jitter,
changed sound labels, whole-body tracking transitions and transcript
exclusion. The Qt dock test uses the real Synapse polling path with
synthetic classification observations and the deterministic managed
HTTP child; score changes do not request inference, a class change
produces a suggestion, and hiding the tab revokes it. This is not yet
qualification of an actual installed tracking/YAMNet producer.

The same local authenticated memory HTTP fixture runs against the real
dock in the Qt test and isolated OBS desktop probe. It verifies the
agent-specific create/store/search routes, refusal of foreign
provenance, no implicit send, question and endpoint revision
invalidation, explicit sending of the reviewed message and no
semantic data in an unrelated agent's request. The desktop probe
continues to exercise actual scene events, reviewed native workflows
and creative confirmation with deterministic inference fixtures.

Actual provider qualification used the existing Chimera 0.9.0 binary,
Nomic Embed Text GGUF (768 dimensions), temporary database, and the
existing llama-prism Bonsai 2B GGUF CPU managed model, authenticated
with no-thinking mode. The extended native client created two
UUID-scoped collections, stored distinct synthetic codenames, retrieved
and prepared each independently, and received actual local answers
JUNIPER and ORCHID respectively. No model downloads, user database
changes, or global installation. To repeat, use the existing
verify-chimera-memory.py script with --native-client pointing to
soma-memory-test, and SOMA_TEST_AGENT_RUNTIME and SOMA_TEST_AGENT_MODEL
pointing to the existing llama-server and GGUF. The script uses only
temporary synthetic data. Separate hosted CI and real desktop
model-to-sensor inference are not qualified.

Final verification: 19/19 native CTests; 7/7 shared CI adapter checks;
3/3 buildspec checks; staged module load/unload; isolated desktop
Assistant/Agents/Create fixture and HyperShader interoperability all
passed. The shared CI adapter's expected negative cases report a
CTest error before the Python suite confirms their rejection.

## Actual observation reads and scoped audience signals (2026-12-05)

New soma-audience CTest uses real libobs signal dispatch with normalized
synthetic payloads. It checks late provider registration, exact scope,
live-only envelope agreement, recent-ID deduplication, moderation
invalidation, disconnect and explicit text projection. The isolated OBS
desktop probe checks the actual Agents controls and managed fixture:
other room/replay refusal, selected room delivery, a unique response
from the model fixture proving the scoped text was included, no
conversation mutation, moderation clearing and hiding-tab disconnect.
This is not a live Chatterino/Twitch/Kick connection qualification.

Optional real provider test, Linux:

    scripts/verify-perception-providers.sh sight-read SIGHT_MODULE SIGHT_DATA PORTRAIT_512 FACE_TASK MEDIAPIPE_RUNTIME
    scripts/verify-perception-providers.sh sight SIGHT_MODULE SIGHT_DATA PORTRAIT_512 FACE_TASK MEDIAPIPE_RUNTIME
    scripts/verify-perception-providers.sh sound SOUND_MODULE SOUND_DATA WHISPER_MODEL PCM_F32LE_48000_MONO

The script compiles an independent native consumer, runs under Xvfb
with a private module configuration, read-only filesystem outside
the scratch directory and network isolation. Use the provider's
matching runtime library path (Sight test-runtime) and Sound's
adjacent stt-runtime directory. No live OBS settings touched.

Sight: actual MediaPipe face tracker using the existing 512x512
fixture and local face task, 478 landmarks admitted into Synapse's
window, producer removal clears observations. Strict sight mode adds
a blank-frame transition; this is a known failing diagnostic, not a
required passing CI gate. Two image-source file-switch attempts (PPM,
PNG) and a controlled OBS input with immutable portrait/blank textures
and actual OBS video loop returned 478 landmarks throughout the
transition. Withdrawal still passed. Cause not established; positive
read and withdrawal are separately qualified by sight-read.

Sound: initial older quarantine build did not register the STT source.
The existing expanded build, staged separately with the qualified
local Whisper runtime, passed actual CPU Whisper small.en Q8
transcription on the existing 48 kHz JFK audio fixture, two spoken
utterances for baseline/new sequence, receipt of final text containing
"ask", automatic-suggestion exclusion and producer removal. No new
weights, no microphone or network access. Actual YAMNet class change,
real sensor-to-LLM suggestions, live Chatterino provider delivery and
cross-platform qualification remain open.

Final gates: 20/20 native CTests, 7/7 shared CI adapter checks
(including expected negative fixtures), 3/3 build specification checks,
staged load/unload, isolated OBS Assistant/Agents/Create desktop
fixture and HyperShader interoperability passed. Strict sight
transition remains an explicitly failing optional diagnostic.

## Receiver fix, actual sensory changes and read-only inspection

The earlier strict Sight diagnostic failure above is superseded by
Sight commit dd276bf. Direct legacy and 1.2.3 MediaPipe tests produced
478 -> 0 -> 478. An enabled-receiver/disabled-receiver comparison
isolated the nested render path; the receiver now uses the existing
analysis-capture helper. Sight's new sight_signals_obs_face_loss
regression (actual image-source, enabled overlay, fresh increasing
positive/empty/recovered snapshots) and 13 other focused tests passed.
The independent Soma strict sight probe now also requires recovered
478 landmarks through AgentSignalGate and withdrawal; all passed.
No full Sight model matrix was run.

Actual audio classification:
    scripts/verify-perception-providers.sh yamnet SOUND_MODULE SOUND_DATA MEDIAPIPE_123_RUNTIME YAMNET_MODEL PCM_F32LE_48000_MONO

The initial cached 1998848-byte TFLite model was invalid; no file was
overwritten. The existing complete 4126810-byte model matched Sound's
documented SHA-256 4d8b4a53282dc83ef04e3e7dbc4fbc98082e34e44ed798e16c3a0cdd4c584faf.
Using the expanded Sound module, pinned 1.2.3 library and CPU delegate,
actual OBS synthetic input fed silence, the existing JFK audio fixture,
then silence. Discovery, initial silence, speech transition, silence
transition and withdrawal passed in actual Synapse and AgentSignalGate.
No additional model started for Soma. This qualifies real event
admission, not full sensory-triggered LLM responses. Actual live
Chatterino provider delivery remains open.

soma-inspection uses a real libobs fixture: public sources, private
exclusion, attached filters, duplicate scene items and distinct IDs,
no eager property reads, declared nested property schemas, hidden/
password suppression, no saved settings values, exact identity
revalidation and no mutation. The optional actual-model command is:

    build_x86_64/soma-inspection-test LLAMA_SERVER GGUF

The existing CPU Bonsai 2B model with authenticated managed server
correctly identified the muted synthetic input and left it muted.
It returned a verbose answer despite a one-word request and made
additional unverified commentary; this is not proof of exact instruction
following or general factual accuracy. The isolated real OBS desktop
test checks the new Inspect controls with the deterministic managed
child, including exact reviewed snapshot delivery, question edit/
tab-hide invalidation and no change to scene visibility.

Final qualification: 21/21 Soma native CTests; 7/7 shared CI adapter;
3/3 buildspec; staged module load; actual isolated OBS desktop
Assistant/Inspect/Agents/Create fixture; HyperShader native interop.
No global install, downloads or push.

## Shared GPU admission and real Chatterino bridge qualification

The shared lock header matches both provider implementations.
soma-gpu-admission first failed before integration (a real independent
flock process held the cold inode but Soma started its fixture GPU
server). After integration, the test verifies busy refusal, CPU
independence, ownership during cold start, release at authenticated
readiness, active audio pressure refusal, immediate shutdown release
and invalid runtime-directory refusal. Private scratch inode only.
The Linux CI headless adapter requires the new test; other platforms
retain their previous required set.

Actual authenticated Bonsai 2B with 99 requested GPU layers through
the new managed path returned Hello. NVIDIA process telemetry matched
the owned child PID and showed up to 616 MiB GPU memory. This does not
quantify layer offload, throughput, concurrent streaming stability
or a real collision between simultaneously running providers.

Independent provider qualification (Linux, existing Chatterino
Ninja native-host build with BUILD_OBS_HOST_TESTS=ON):
    python3 scripts/verify-chatterino-audience.py CHATTERINO_BUILD
    python3 scripts/verify-chatterino-audience.py CHATTERINO_BUILD LLAMA_SERVER GGUF

The script rebuilds the current existing provider test target, reuses
its exact local compile and link environment for the independent
Soma consumer, and runs under Xvfb, an isolated home/config directory,
read-only filesystem outside scratch and unshared network. The
actual Chatterino embedded application, Channel observer, ChatBridge
and real libobs signal handler publish synthetic chat. Public delivery,
whisper/held/repost/mirrored rejection, exact room/platform, duplicates,
moderation, metadata-only and disconnect all pass. No login, credentials,
live provider network traffic or chat send. No Chatterino repo changes.
This is actual provider-code qualification, not full OBS module pairing
or live authenticated delivery. Isolated desktop fixture separately
covers the actual Soma Agents view.

The optional local model check uses the actual shared audience prompt,
AgentConversation and managed Synapse lane. Bonsai 2B first returned
generic advice; after prompt refinement it recommended reducing volume
but omitted music, so both strict topic checks failed. The existing
Qwen 3.5 4B Q5_K_M model then passed on CPU, explicitly mentioning
music volume. Its suggested on-air acknowledgment implied a change
would occur; no actual change occurred, so human review remains
necessary. This is a topic-match test, not a correctness guarantee.
The provider-only test passes independently. Real sensory-to-model
response quality remains open.

Final: 22/22 Soma CTests, shared CI adapter 7/7 (expected negative
fixtures), buildspec 3/3, staged module load/unload, isolated OBS
desktop, HyperShader native interop and actual managed GPU response
passed. No live install, push, new model downloads, or changes to the
configured user model.

## Priority-aware dispatch and actual sensory-to-model suggestions

The new soma-dispatch regression uses an authenticated managed child
with a delayed response path. It verifies that invalid managed
requests preserve suggestions, valid foreground and peer admissions
retire only suggestions, competing foreground and background
admissions are rejected, explicit suggestion cancellation does not
cancel foreground generation, normal suggestion completion remains
available, Linux pressure defers new GPU suggestions and retires
active ones, and shutdown disables admission. Initial test compilation
required the libobs target include/link dependency; that was corrected.
The Linux CI headless gate now requires 21 cases (20 on other targets).
The isolated desktop probe triggers a delayed actual scene-change
suggestion and submits a manual question in Agents. The manual answer
arrives and the retired suggestion never appears. This tests actual
UI, HTTP client arbitration and deterministic server behavior, not
server-side GPU preemption.

Real sensory-to-model test: set SOMA_PROBE_LLAMA and SOMA_PROBE_GGUF to
an existing local runtime and GGUF, then run verify-perception-providers.sh
in strict sight or yamnet mode with the same actual provider arguments
documented above. The optional probe starts an authenticated CPU model
and submits the actual gate observation through sensory_prompt,
AgentConversation and suggestManagedMessages. Both runs use the
existing Qwen 3.5 4B Q5_K_M GGUF (no downloads), llama-prism, no
thinking, 2048 context, two threads and 128 output tokens. Network
isolation, private scratch profile and synthetic fixtures remain in
effect. Sight face loss and recovery, and Sound YAMNet silence/speech/
silence plus removal all passed. Both model topic checks passed:
- Sight: suggested adjusting exposure if the lack of facial landmarks
  indicates low contrast or motion blur. Those causes are not
  established by the observation.
- Sound: suggested verifying that the speech originated from the
  intended audio source. The class observation does not identify a
  speaker or message.
The audio fixture paused between phases while awaiting the response,
producing a timestamp discontinuity diagnostic; this is not a real-time
streaming/latency qualification. No camera, microphone, cloud, actual
actions or configured-model changes. Actual model inference and
isolated desktop priority were qualified separately, not an actual
concurrent GPU preemption test.

Final local qualification: 23/23 CTests, 7/7 CI adapter (including
expected negative cases), 3/3 buildspec, staged load/unload, isolated
OBS desktop Assistant/Inspect/Agents/Create/priority and HyperShader
native interoperability, actual Sight and YAMNet event-to-model
topic checks. No global installation or push.

## Expanded OBS relationships and diagnostics (2026-12-05)

Extended soma-inspection initially failed to compile because performance
inspection did not exist. The real libobs fixture now verifies duplicate
source placements, group-local identity, hidden enclosing group vs visible
child, locked item, filter enumeration indices, track mask and sync offset,
choice schema count without labels/values, private placement exclusion,
and unavailable-video/available-audio diagnostics. A headless test revealed
invalid transforms without a video context; production inspection now
omits those transforms. The expanded fixture also needed explicit item
removal and destroy-queue draining to avoid a headless OBS teardown
double-destroy; this was corrected and the regression passed.

Actual isolated OBS desktop uses the native Inspect view to read a
real visual item at (24,42), read render counters and source placements,
enable visible-only diagnostics, prepare/send a reviewed snapshot to
the deterministic model child, and verify review invalidation plus
monitor shutdown on tab hide. The test does not start a stream or
recording. Active-output counters are implemented against the actual
SDK but not qualified with active outputs here. No per-source
bottleneck attribution, nested-scene expansion or actual-model answer
quality claim for the expanded fields.

Final local gates: 23/23 CTests, CI adapter 7/7 and buildspec 3/3,
staged module load/unload, isolated desktop and HyperShader interop.
No global install, model download, push or live OBS changes.

## User-authorized test installation (2026-12-05)

Installed the staged b67130f build into the Linux user OBS plugin
directory (live-latent-lab-soma/bin/64bit and data). OBS 32.2.0 was
closed; no prior Soma installation existed. Installed binary SHA-256:
b4f69bb9195238270528a6d4731e8760c463dadd30f5f921eb330394d8fb08a0.
Exact stage/installed binary and data comparison, library resolution,
module load/unload and isolated desktop workflow using installed bytes
passed. Fresh ModelProfiles configuration saved and reloaded three
optional existing local models (Bonsai 2B GPU 99 layers, Qwen 3.5 4B
CPU, Nomic embeddings CPU); no model launched or download initiated.
Live user profile has not been opened in OBS. Other installed plugins
and settings were untouched. No push or public release.

## Dedicated Soma cleanup

Layout regression first failed on old shaders, localization and demo
feature registry, then passed after removal. All 21 remaining native
CTests passed (23 previously; two removed tests covered unreferenced
starter media/runtime helpers). All Soma tests retained, including module
registration's negative checks for historical demo source IDs. Shared
native CI adapter 7/7, buildspec 3/3, dependency cache 7/7, dedicated
layout 2/2 and actual Soma CPack source privacy 1/1 passed. The source
package test uses a versioned-file copy with synthetic private canaries,
not a generated starter. The shared CI compatibility schema key and
SDK/package flags remain intentionally; historical engineering guidance
points to the canonical starter. Windows/macOS hosted builds not run.

The initial isolated desktop workflow passed but its final unload-log
grep failed after a cosmetic log rename. Restored the existing
lifecycle log contract; final 21/21 CTests, staged module load/unload,
isolated actual OBS desktop workflows and HyperShader native interop
all passed. No changes to peer ABI or OBS dock identity.
Cleaned package installed into the same Linux user plugin location
with OBS closed, after verifying the previous package identity.
The old package is backed up outside the plugin search path.
New installed binary SHA-256:
71545eff8e2eb33b3a037bd2f2fda1ad82a0a0b2ea2bb6ad33cd3d2c9f023de9.
Installed bytes and locale match fresh stage; only those two files
remain. Dependencies resolved and installed module load/unload passed.
Existing model-profile bytes unchanged. No global install, live OBS
launch, model downloads, or push.

## Completion pass: managed health, role drafts and creative receipts

A fixture child deliberately returned an incorrect model alias for
three consecutive authenticated requests after first readiness while
remaining alive. The regression first failed (Soma stayed ready);
after implementation it withdrew availability, advanced revision
and emitted one loss callback, then recovered on the same child
without reauthorization. The dispatch regression confirms managed
peer revocation, no admissions while unavailable, local recovery
without peer consent, and explicit reauthorization followed by a
successful fixture peer request. Actual existing CPU Bonsai 2B
generation and a subsequent authenticated post-inference health
check passed. This does not qualify a stalled active generation
or concurrent real GPU workloads.

Native Qt role isolation initially failed when the embedding form
inherited generation settings. Independent drafts now round-trip
paths and layers correctly. The existing embedding profile test
was updated to explicitly select embedding paths rather than depend
on the old shared fields. The first intermediate full suite failed
that outdated assumption; final 21/21 native tests passed. The
isolated actual OBS desktop fixture additionally refreshes the
selected speech destination after admission and verifies that
the receipt survives without re-enabling duplicate submission.
Actual desktop and HyperShader interoperability, staged module
loading, adapter 7/7, buildspec 3/3 and layout 2/2 passed.

Fresh isolated stage: /tmp/soma-finish-stage.fjYoT0 (local scratch,
not a persistent package). Live OBS was running; the installed
e74d578 build and user profiles were left untouched. No push or
downloads. Active output diagnostics, per-request creative outcomes,
live authenticated chat, managed memory indexing and simultaneous
provider performance remain separate qualification/implementation work.

## Ticketed creative outcomes

The consumer regression initially failed to compile without the
optional receipt reader; after implementation it verifies exact ticket
lookup, unknown and unsupported. The actual provider probes use
existing local models and isolated libobs: Sight produced two distinct
128x128 images on CPU, reported each image_published, retained the
prior successful receipt, and reported cancelled and failed for later
stop and missing-model requests. Evidence /tmp/soma-creative-providers.XcOeZv.
Sound generated a two-second SA3 clip on CUDA0 (RTX 2070 SUPER),
85,918 nonzero captured samples, audio_submitted, later disabled-source
cancellation and missing-model failure, with prior success retained.
Evidence /tmp/soma-creative-providers.VwRufb. Saved prompts unchanged.
Piper local speech and cloud refusal passed separately; speech has no
ticketed completion contract yet. Both provider modules built in
existing dedicated configurations. The full Soma native suite 21/21
and isolated actual OBS desktop fixture passed; the latter checks
image milestone display, old audio provider fallback and refresh
preservation. Neither receipt proves audience-visible/audible output.
Live OBS running; no live replacement, download or push.

## Ticketed speech completion

The consumer test first failed to compile without ticketed speech
submission, then passed with exact ticket lookup, legacy-only
fallback and refusal without a duplicate legacy submission.
Actual isolated provider probe /tmp/soma-creative-providers.HWM3MT
used the existing Piper CPU worker: 84,545 nonzero captured samples,
exact audio_submitted receipt, two distinct cancelled tickets,
invalid voice failure and retained earlier success. Cloud backend
admission refused. The provider's own verify-tts-actions.sh
(/tmp/sound-tts-actions.33Kuvd) passed text, manual actions, actual
Piper rendering and local delegation including two successful queued
tickets, Stop cancellation, unknown ticket and both local API
versions refusing a cloud backend. No model downloads.
Final Soma native regression 21/21 and isolated OBS desktop
(/tmp/soma-assistant-host.rSjJV4) passed, including speech receipt
display and refresh, image receipts and older audio provider fallback.
Fresh isolated stage /tmp/soma-speech-stage.fvjvXG. Live OBS was
running and installed packages were left untouched. No push.

## Provider diagnostics and observed host counter intervals

The native inspection regression initially failed to compile without
provider_health and PerformanceDelta, then passed. It covers bounded
health projection, hidden error text, typed STT milliseconds and
transcript exclusion, missing/removed targets, fresh provider-reported
clock stall, stale phase withdrawal, audio queue/overflow counters,
and host interval baseline, deltas, rollback, sampling gap and reset.
An actual first Whisper read exposed the same-size calldata integer/
double reinterpretation bug (denormal instead of elapsed milliseconds);
the additional typed fixture failed before the ABI-specific getter
fix and passed afterwards.

Actual isolated providers:
- /tmp/soma-perception.odClPd: Sight face landmark model loaded,
  recent inference, 16 successes, zero failures, last_ms 6.389882;
  actual face loss, recovery and health withdrawal after detach passed.
- /tmp/soma-perception.LkDDiw: existing CPU Whisper model, ready,
  sequence/revision 4, 3321 ms inference, zero dropped samples;
  actual final-transcript read and detachment withdrawal passed.
  Only the diagnostic projection excludes transcript text; the
  existing explicitly opted-in perception test still reads it.
- /tmp/soma-perception.Ce0G5K: actual Streaming Media Source module
  and FFmpeg child, empty URL, zero queued microseconds and overflow
  drops; no fresh playback sample correctly reports unknown.
  Actual playback/stall recovery was not exercised in this pass;
  the fresh/stale stall classifications use deterministic fixtures.
  Headless module warned that no frontend main-window callbacks exist,
  expected for this probe; no dock registration or network use.

The full native suite and isolated desktop monitor verified the
visible-only interval display, reviewed provider snapshot and hide
lifecycle. No active live stream or recording was started, no
per-source attribution or real audio-processing load test claimed.

Final 21/21 CTests, 7/7 shared CI adapter, 3/3 buildspec, 2/2 layout,
staged module load/unload, isolated OBS desktop (/tmp/soma-assistant-host.DfVxPy)
and HyperShader interop (/tmp/hyper-soma-host.v3gkfg) passed.
Fresh stage /tmp/soma-diag-qualified-stage.gzhfo3. Live OBS was running;
installed packages and user settings remain untouched. No push.

## EmbeddingGemma 2 local omni qualification

User selected EmbeddingGemma 2 or another omni embedding model.
Preferred checkpoint: ggml-org/embeddinggemma-2-GGUF, pinned immutable
revision 6ea3e3a309d12a4779cfda98b8c19800d2d5da71.
Official Q8_0 text weights 309855456 bytes, SHA-256
2188ac1deca4b77dffefd603c2776a9d76d9d74ec01841392982ebb840b09135.
Matching Q8_0 projector 554821056 bytes, SHA-256
0531309472a6bc6f4b146c3736eee7795ec9db1903c25490d3c937490cef6dd8.
Both actual bytes downloaded and verified; external local model
storage, not committed. Existing Lil Local text-only LiteRT-LM
qualification (2026-11-04) is independent evidence, not omni proof.

Existing llama-tq v2026.10.31 (fed4890a4) loaded the model/projector
but rejected the nested content request with HTTP 500
(/tmp/soma-eg2.QbBozw). Downloaded upstream b11457 CPU archive,
llama-b11457-bin-ubuntu-x64.tar.gz (17733249 bytes),
SHA-256 210eaa41a16e0d24fa44071cb62f95702ef903c84d86506d6482ac919bcee078,
verified against release metadata and extracted separately. Raw
authenticated loopback smoke (/tmp/soma-eg2-upstream.CStNoW) passed.
The native managed-model/MemoryClient path then independently passed
via scripts/verify-omni-embedding.sh (/tmp/soma-omni.bZGLUY):
real 768d text/image/audio vectors, norms within [0.9,1.1],
image red/blue cosine 0.891290, red text query to red 0.728384 vs
blue 0.656784; 440 Hz and 1200 Hz synthetic audio cosine 0.954860.
This establishes input-sensitive image/audio encoding and one
cross-modal retrieval case, not broad semantic quality or a GPU
benchmark. Explicit CPU run; post-inference authenticated health
and owned-process shutdown passed.

Projector profile regression first failed to compile without the field.
The media-client regression likewise failed before embedMedia existed.
Legacy profiles remain readable, projector is embedding-only, role
drafts round-trip, and invalid/oversized/unsupported media is refused.
An intermediate full CTest run overlapped rebuilding its managed
fixture executable; two start-dependent tests failed. Do not count
that run as green; rerun without concurrent build.

Final serial qualification: 21/21 native CTests, including the two
previous start-dependent tests, passed after all builds completed.
Isolated OBS desktop workflow passed (/tmp/soma-assistant-host.uJRENE).
Stage /tmp/soma-eg2-stage.WL8luF. The actual media probe ran against
the owned local server outside OBS; the native desktop fixture did
not exercise the file picker or actual media inference through it.
No live OBS installation, model-profile modification or push.


## Multimodal-first generation (2026-12-05)

The dedicated chatMedia regression failed to compile before the API
existed, then passed. It verifies authenticated bounded inline image
encoding, rejection of bad/oversized/unsupported media, key requirement
and continued refusal of structured messages through generic chat.
Generation and embedding profiles both accept explicit projectors.
Native regression suite 21/21 passed. Staged module load/unload
and isolated OBS desktop (/tmp/soma-assistant-host.onosxa) passed.
Stage /tmp/soma-vlm-stage.WFnz8K. The desktop fixture exercises
existing workflows, not the new media file picker.

Actual Synapse-owned generation via scripts/verify-multimodal-generation.sh,
using the existing checksum-addressed Ollama GGUF/projector blobs
and separately qualified upstream llama.cpp b11457; no new weights
or runtime downloaded in this pass. Explicit CPU and no projector
offload, four threads, 2048 context, reasoning off.
- LFM2.5-VL-450M Q4_K_M (/tmp/soma-vlm.4uwKnx) answered Red and
  Blue to contrasting synthetic images. Exit 0. Visual smoke passed.
- Existing Gemma 4 E4B HauhauCS finetuned Q4_K_M
  (/tmp/soma-vlm.kqneVf) answered Red and Blue to the same images.
  Both spoken password fixtures returned the textual question rather
  than the password. Overall audio-mode exit 3, intentionally failed.
- Independent raw authenticated request with audio first and direct
  transcription prompt (/tmp/soma-gemma-audio.tGnVHE) repeated the
  instruction on both WAV files; changing content order did not
  solve the failure. Runtime reports experimental audio input.
  Root cause is not isolated to checkpoint versus runtime/template.
  Do not claim audio semantic qualification. Official E2B and
  alternative audio-capable checkpoint/runtime evaluation remain next.

These are input-sensitive visual observations, not benchmarks or
claims of full multimodal competence. No real-time capture,
automatic routing, persistent media memory, GPU performance or
live installation tested. User OBS continued running.


## Upstream Gemma 4 E2B audio and vision qualification

The Context7 official llama.cpp library (/ggml-org/llama.cpp) documents
inline base64 WAV input_audio in chat completions and both Gemma 4 E2B
and E4B as audio/vision candidates. Version-specific lookup for b11457
was unavailable in Context7; current documentation was used only as
API guidance and the installed b11457 runtime was tested directly.
References:
- https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md
- https://github.com/ggml-org/llama.cpp/blob/master/docs/multimodal.md

The prior E4B fine-tune logged an outdated Gemma 4 chat-template warning.
A separate authenticated b11457 run with its upstream
google-gemma-4-31B-it.jinja override (/tmp/soma-gemma-template.GrEVFR)
reported vision/video/audio modalities but still mistranscribed both
spoken phrases (one approximate phonetic guess, one echoed instruction).
The override was a diagnostic experiment only, not an E4B fix.
The cause of the original failure is not isolated to model weights,
projector, quantization or template.

Downloaded the upstream ggml-org/gemma-4-E2B-it-GGUF model/projector
pair at immutable revision 2a8538c2e2d4687953a86c422c7c623cfd022880:
- gemma-4-E2B-it-Q4_0.gguf, 2841481184 bytes, SHA-256
  8e30dff3ac4c8434c49a7036fa15564bdbb6044e42bf04550bf1a096ad7e6a52
- mmproj-gemma-4-E2B-it-Q8_0.gguf, 557368096 bytes, SHA-256
  042cc2561806cd3b5cb5efb25cab76911e3100c43cc09d854904f921924b1429

Both exact size and publisher hashes passed before atomic publication
into the existing external model-storage directory
<local-model-storage>/LLM/gemma-4-E2B-it/.
The existing verified b11457 runtime was reused; no global runtime
replacement. The model and projector are not repository assets.

Actual scripts/verify-multimodal-generation.sh audio-mode run
(/tmp/soma-vlm.n8Dg2r) exited 0: Red, Blue, "The password is mango.",
"The password is Orchid." Input was synthetic contrasting PNGs and
16 kHz mono PCM WAV speech generated independently, not text
transcripts. Explicit CPU (zero layers and no projector offload),
2048 context, four threads, reasoning off, owned authenticated
Synapse/llama-server chat path and process shutdown. This is a narrow
visual and spoken-word semantic qualification, not a general
multimodal benchmark, GPU qualification, direct live capture or
proof of joint media reasoning. Existing local E4B remains
vision-qualified only. No installed Soma binary or saved user
profile changed; OBS remained running.

Independent repeat /tmp/soma-vlm.beepp4 also exited 0, correctly
returning both colors and both spoken words. No implementation changes
in this qualification checkpoint; previous 21/21 native suite remains
the last full regression run.


## Gemma 4 API upgrade and local checkpoint qualification

Official API guidance consulted: https://gemma.ai/get-started/best-practices/
and https://github.com/ggml-org/llama.cpp/blob/master/tools/server/README.md,
https://github.com/ggml-org/llama.cpp/blob/master/docs/speculative.md.
Batch/capability regression initially failed to compile before APIs
existed; after implementation exact image/question/audio order, combined
byte budget, invalid member refusal and legacy/unknown modality metadata
passed. Optional MTP/image budget profile regression initially failed to
compile before fields existed; roundtrip, old defaults, embedding-only
restriction and out-of-range/projector requirement passed.

Downloaded b13016 upstream CPU prerelease (published 2026-12-05),
version 1.1.1-dev commit fac2b1567, archive 23809306 bytes,
SHA-256 63f3a3aefa7c02059982b553a85173871e111f58ace687d4885136c4901b96f4.
Separate external-drive runtime:
 <local-model-storage>/LLM/gemma-4-E2B-it/runtime-b13016.Ubc6bG/llama-b13016/llama-server
Original b11457 runtime unchanged. Existing E2B single-image/audio
smoke /tmp/soma-vlm.F2y4Yg passed. New native joint-media test
/tmp/soma-vlm.wgrlje passed all six cases: red, blue, mango, orchid,
red+orchid, blue+mango. The authenticated runtime declared text,
image, audio, video. Video semantics were not exercised.

Official Google QAT pair downloaded to
<local-model-storage>/LLM/gemma-4-E2B-qat/
at immutable revision 675cff42a74c774d6cb76f76d8eacb49b48c9b93:
- gemma-4-E2B_q4_0-it.gguf 3349516256 bytes SHA-256
  fa401b55b07ee70a54c6dae3903c783a6e65064312529ea57175cb5f8dec6634
- gemma-4-E2B-it-mmproj.gguf 986833664 bytes SHA-256
  021059cce659fe7f9170d5599761d7bbaf644b798dab9503aca30dc43e6beb14
Size and published hashes verified before finalizing each file.
Native Synapse probe /tmp/soma-vlm.4uLHNU passed all six cases.
No broad accuracy improvement inferred from this smoke.

Matching ggml-org E2B MTP Q8_0 companion from previously pinned
revision 2a8538c2e2d4687953a86c422c7c623cfd022880:
mtp-gemma-4-E2B-it-Q8_0.gguf 97817696 bytes SHA-256
c4fba8d43b40c9fab8c3db15ca6ef00fd28192208753f1f038269c176437068a.
Stored with original E2B pair, not mixed into QAT qualification.
Raw authenticated b13016 CPU comparison /tmp/soma-mtp.udXxUU used
2048 context, four threads, zero target/draft GPU layers, greedy
decoding, same text prompt and joint-media inputs. Text (102 tokens)
23.73 tok/s baseline vs 18.65 MTP; 41/180 draft tokens accepted.
Blue+mango (16 tokens) 24.79 vs 38.21 tok/s; 10/18 accepted.
Red+orchid (3 tokens) 23.86 vs 14.34 tok/s; 0/6 accepted.
All corresponding greedy outputs identical; single observations,
not averages or GPU benchmarks. MTP defaults off.
Actual native managed MTP plus 280 image-token budget
/tmp/soma-vlm.lvCsPD passed all six cases.
EmbeddingGemma 2 on b13016 /tmp/soma-omni.sKNEqV returned 768d
vectors, image cosine 0.891301, red query/red 0.728940 vs blue
0.656658, audio cosine 0.951940, authenticated health and owned
process shutdown passed. No durable index migration.

Final native suite 21/21 passed following all code changes.
CPU tests explicitly selected zero layers; no implicit GPU fallback.
Native video, tool calling, active live sensory inputs, broad audio
accuracy and GPU MTP performance remain unqualified. No installed
OBS module or saved user profiles modified.

Final isolated staged module load/unload and native OBS assistant-host
qualification passed (stage /tmp/soma-gemma4-stage.wab0mp, host
/tmp/soma-assistant-host.9Irfj7). Pinned shared CI adapter 7/7
(the negative-path CTest diagnostic is intentional), buildspec 3/3,
and layout 2/2 passed.


## Explicit native OBS source evidence

The audio evidence regression initially failed compilation because the
capture API did not exist. Native libobs source callback then produced
32000 mono PCM samples at 16 kHz (64044-byte WAV) from 48 kHz stereo
constant 0.25 float input, exact first PCM sample 8192. It refuses
private/attached-filter/muted targets, captures one complete window,
and stops/discards an incomplete window. Test restores the fixture's
original muted state; intermediate failure exit 14 was that pre-existing
fixture expectation, not a failure of the PCM assertion. No user audio.

Added explicit one-shot video source readback and Evidence native tab.
An intermediate dock-widget test failed because its expected tab
count/index reflected the old eight-tab layout; updated assertions
to preserve ordering and verify the new nine-tab layout. The subsequent
full native run passed 21/21. First isolated desktop test
/tmp/soma-assistant-host.Gp72bH, stage /tmp/soma-evidence-stage.boMcei,
passed: actual showing OBS color source, center red pixel, real
audio source callback, combined JPEG/WAV submission verified by
authenticated child fixture, consumed review and hide retirement.
Actual libobs and OBS frontend, Xvfb/software graphics, synthetic
sources only. The managed child is a deterministic transport fixture,
not a real LLM; prior actual E2B joint-media qualification remains
separate. No live user stream or source captured.

Source capture does not imply on-air pixels, mixed audio, synchronized
timestamps, no dropped frames, HDR fidelity, or acceptable continuous
GPU load. The desktop run reported nonzero graphics-frame timing
outliers (not isolated to capture). No zero-latency claim. Direct
Sight/Sound provider exports and actual real-model live-source
qualification remain separate tasks.

Final full native suite 21/21, buildspec 3/3 and dedicated layout
2/2 passed. Final isolated staged desktop /tmp/soma-assistant-host.69PoUX
(stage /tmp/soma-evidence-final-stage.Jz1zrw) passed, including hiding
while an audio callback was still registered, consuming the exact
joint payload once, and clearing the image on hide. Actual module
unloaded normally. No live installation, model downloads, profile
modification or push.


## Persistent managed EmbeddingGemma 2 index

The vector-index regression failed compilation before the index API
existed, then passed. Tests cover write/reopen, exact ranking,
dimension mismatch, independent space identity, deletion, zero norm
refusal and corrupt-file preservation. Artifact fingerprint test
likewise failed compilation first and then passed; unchanged content
and options produce the same identity, changed image setting changes
it, and changing a recorded file invalidates the launch stamp.

Actual scripts/verify-local-memory.sh run /tmp/soma-local-memory.cFEZnr
used the pinned previously verified EmbeddingGemma 2 Q8_0 weights and
matching projector on upstream b13016, explicit CPU, four threads,
2048 context. It stored five real 768d embeddings (text, red/blue PNGs,
440/1200 Hz WAVs) using Synapse storeLocal, stopped its owned server,
constructed a second Synapse instance, restarted and rebound the same
artifacts, and queried the stored index. Both passes returned all five
records and red query-to-red 0.728940 vs query-to-blue 0.656658.
Exact space prefix 9158f38beca301fc. Exit 0. Index JSON was 82683
bytes with mode 0600 and exact row keys id/mime/source/note/created/
vector; no original media payload. This qualifies durable actual
cross-modal image retrieval and audio embedding storage, not
text-to-audio semantic ranking or large-scale retrieval quality.
No user data, existing Nomic/Chimera collections or model profile altered.

The native dock regression verifies bind, explicit text store and query
against the deterministic authenticated managed child. Full suite
21/21 passed before and after integrating the Evidence Remember actions.
Buildspec 3/3 and layout 2/2 passed. Actual OBS capture/source receipts
and model tests remain separate; no real user stream data involved.

Final isolated desktop /tmp/soma-assistant-host.2rKry0, stage
/tmp/soma-local-index-stage.3HfkMp, passed. The test starts a separate
managed embedding child, binds its artifact hashes, captures native
OBS frame and audio fixtures, explicitly remembers each via Evidence,
and retrieves both notes with source UUID/name provenance through
Local memory. Existing combined generation and hide cleanup also
passed. Deterministic model child for the desktop test; actual model
persistence is independently qualified above. Final staged module
load/unload and pinned shared CI adapter 7/7 passed. No live install,
push, downloads, user data capture or profile changes.


## Reviewed managed-memory recall into reasoning and agents

LocalRecall regression first failed compilation before its API existed,
then passed. It checks exact matching record metadata, shared scope,
raw_media_available=false, changed space/binding refusal, forged-note
refusal and deletion invalidation. The native dock test exercises
explicit shared Generate preparation, exact prompt submission to the
authenticated deterministic child, review consumption and deletion
between preparation and Send (no stale dispatch). Existing private
agent Chimera recall tests continue passing, including foreign
provenance and endpoint revision refusal.

Actual scripts/verify-local-memory.sh run /tmp/soma-local-memory.kUO7tW
with SOMA_RECALL_MODEL and SOMA_RECALL_PROJECTOR set to the existing
upstream Gemma 4 E2B Q4_0 + Q8_0 projector. EmbeddingGemma 2 Q8_0 and
both managed servers used the previously verified b13016 executable,
explicit CPU and four threads, 2048 context. The same five real
768d records survived restart and rebind, red 0.728940 vs blue
0.656658 in both passes. The red visual record's authored note
contained the synthetic codename HAZELQUARTZ. Neither reasoning
question contained the codename. The actual Generate-style composed
prompt returned HAZELQUARTZ; the actual AgentConversation message
path independently returned HAZELQUARTZ. Deleting the record
invalidated the review. Exit 0. This qualifies reviewed retrieval
of a stored visual note, not reconstruction of the original image,
general accuracy, an autonomous agent or direct real-model OBS capture.

Final native regression suite 21/21 passed (31.28 s). Isolated native
OBS desktop /tmp/soma-assistant-host.CS9NvE passed, including real
synthetic source capture, explicit vector storage through the
authenticated child fixture, shared Generate recall with both sensory
notes, shared Agent recall, private-write controls disabled in shared
mode, and assistant switch clearing the review. The desktop model
child is deterministic; the actual two-model qualification above
is separate. No installed module, saved profile or user memory data
changed.

Final staged module registration/unload, layout 2/2, buildspec 3/3
and pinned shared CI adapter 7/7 passed. Stage /tmp/soma-recall-stage.aaXtcv.


## Actual OBS-to-Gemma source and sparse temporal evidence

Optional actual-model mode added to scripts/verify-assistant-host.sh,
using existing b13016 + upstream Gemma 4 E2B Q4_0 and matching Q8_0
projector, isolated Xvfb/bwrap software-graphics OBS, explicitly zero
GPU layers and disabled reasoning. espeak-ng independently generates
mango/orchid phrases, ffmpeg makes padded 48 kHz float mono fixtures,
and native obs_source_output_audio delivers them through the real
source callback. The real color_source_v3 is rendered and mapped
by the existing Evidence capture path; preview pixels are checked.
The real native dock sends the captured JPEG/WAV through Synapse,
not an exported-file substitute or deterministic model fixture.
Initial /tmp/soma-assistant-host.vs8vP7 with default reasoning enabled
returned "No text response from local model"; this does not establish
a general reasoning-mode failure. Explicitly selecting Disable
reasoning in the test (stable control ID added) gave the passing
repeat /tmp/soma-assistant-host.5yC2dw: red + orchid and blue + mango.

TemporalEvidence regression failed compilation before the new API
existed, then passed bounded sample count, minimum spacing, byte cap,
ordered retention, incomplete refusal and exact media payload.
Initial actual three-independent-image run
/tmp/soma-assistant-host.Uoyb8G verified the captured preview pixels
but red/green/blue was answered "green, red, blue"; no semantic pass.
Replaced the temporal representation with an explicitly numbered
single spatial contact sheet. Final actual isolated host
/tmp/soma-assistant-host.1aFkXz, staged module
/tmp/soma-sheet-stage.LoziJ9, exit 0, normal module unload:
- Red + orchid: "red orchid".
- Blue + mango: "The image color is blue and the password spoken in
  the audio is mango."
- Red/green/blue sequence: "red, green, blue".
- Blue/green/red sequence: "blue, green, red".
Both sequences checked each actual captured panel's color, blocked
submission before three frames, consumed the review and verified
retirement while a later sequence was between captures.
Final native suite 21/21 (31.19 s), layout 2/2, buildspec 3/3 passed.
Synthetic fixtures only. No claim of arbitrary video semantics,
synchronized audio/video, continuous capture, latency or GPU load
qualification. Model outputs vary; this is narrow contrasting
semantic evidence, not a general benchmark. No new model downloads
or changes to user memory, profiles or live installation.

Final default isolated desktop regression /tmp/soma-assistant-host.743Z5S
passed the existing capture, local recall, creative and assistant
workflows with the deterministic child; staged registration/unload
and pinned shared CI adapter 7/7 also passed. The adapter's negative
CTest diagnostic is intentional. The user's separate OBS process
was not stopped or replaced.


## Native Gemma function proposals

Raw authenticated b13016 API probe /tmp/soma-tools-api.cOwjfw
used the existing E2B Q4_0 CPU checkpoint, no reasoning; no new
runtime flags required. Returned finish_reason=tool_calls, assistant
role and a function call with string JSON arguments for mute.
Ordinary sky-color question returned text/stop. Regression initially
failed compilation before native-action-tools.hpp existed. The parser
tests reject unknown functions, foreign target IDs, wrong boolean
types, extra arguments, out-of-range volume, incomplete finish reason,
multiple calls in single mode and >4 calls in workflow mode.

First actual integrated libobs native run /tmp/soma-native-action-real.log
passed mute/unmute and verified readback but the unrelated question
proposed volume zero (not applied), so semantic test exited 16.
Separating catalog/policy from the actual user question into system
and user messages fixed that fixture on repeat. Actual final
/tmp/soma-native-action-real2.log exit 0: mute a1 true, unchanged
before confirmation, verified muted, unmute a1 false, verified
unmuted, unrelated question produced no valid action call and left
the source unchanged. Explicit CPU, 2048 context, four threads,
reasoning off. This is narrow semantic qualification, not guaranteed
intent recognition or qualification of every operation with real
model outputs. Other operations still share the existing reviewed
native execution implementation. The original JSON proposal mode
remains default.

Final native regression suite 21/21 passed (32.02 s), layout 2/2,
buildspec 3/3 and pinned shared CI adapter 7/7 passed (the negative
CTest diagnostic is intentional). Isolated desktop
/tmp/soma-assistant-host.20XHEG, stage /tmp/soma-native-tools-stage.YM13kf,
passed native structured two-step scene switch and item visibility,
with separate confirmation and actual frontend readback, and all
existing sensory/recall/creative/agent workflows. The desktop child
uses deterministic proposals, unlike the actual model mute/unmute
qualification. No user scene or live installation altered.

## Stagehand domain skills migration

Focused regression initially failed compilation before DomainSkills
existed, then passed four defaults, relevant-only selection, disabling,
duplicate and built-in override refusal, disabled import, explicit
name activation, stable bounded selection, reload, removal, concurrent
snapshot conflict and corrupt-file preservation. The native dock
test verifies the actual managed child request contains only Audio
Engineer for a microphone question, no native tools in Agent chat,
and only Scene Director for the native scene proposal, with the
original question separate. Changing a skill after a proposal is
prepared retires it before execution. File import parsing/persistence
is tested directly; the interactive OS file chooser is not qualified.

Actual Gemma 4 E2B Q4_0 on b13016, CPU, reasoning disabled:
build_x86_64/soma-actions-test LLAMA_SERVER MODEL native-skills
passed (/tmp/soma-skills-actual.log). The selected Audio Engineer
guidance accompanies the mute and unmute requests; actual source
state remained unchanged before review and both changes passed
native readback. Unrelated sky question produced no action.
This does not establish general skill-following accuracy or support
for the other operations mentioned in the domain guidance.

Final full native suite 21/21 (31.17 s), layout 2/2, buildspec
3/3, shared adapter 7/7 (negative CTest diagnostic intentional).
Isolated OBS desktop /tmp/soma-assistant-host.4g8Z5G passed all
existing fixture workflows; staged module registration and locale
load/unload passed /tmp/soma-skills-stage.ubdIDi. Stagehand source
and user OBS configuration unchanged; no installation or push.


## Native scene transforms

Initial regression returned 91 before the new operation existed.
The headless libobs source could report dimensions but had no
initialized video context; geometry was not usable. The final
headless regression explicitly checks refusal without video,
synthetic snapshot/decoder admission, malformed/partial pairs,
invalid ranges/keys, foreign or ineligible targets and stale
readback refusal. Actual geometry is qualified separately in desktop.

Native suite 21/21 passed (31.39 s), layout 2/2, buildspec 3/3.
The GCC optimized build emitted a maybe-uninitialized warning in
Qt QString destruction attributed to tests/soma-llama.cpp; build
and tests completed. No claim of warning-free build.

Stage /tmp/soma-transform-stage.FUJMrO, fixture host
/tmp/soma-assistant-host.fpBps8 passed. The native UI reviewed
x=320, y=180, scale_x/y=0.5, rotation=15, unchanged before confirmation,
then actual OBS readback matched. Crop/alignment and a locked duplicate
placement were preserved. Locking the target after preparation
returned stale without mutation. All previous desktop workflows
passed and module unloaded.

Actual Gemma 4 E2B Q4_0 with b13016, explicit CPU, reasoning disabled,
SOMA_REAL_TRANSFORM=1, /tmp/soma-assistant-host.WparQo passed.
The actual model's structured proposal was reviewed and applied
through the same UI; readback 320.000 180.000, scale 0.500 0.500,
rot 15.000, status verified. This qualifies the explicit numeric
transform request, not general spatial layout reasoning or every
scene geometry. Only synthetic isolated sources were touched.

Pinned shared CI adapter 7/7 and staged module load/unload passed.


## Persistent reviewed workflow recipes

Initial focused build failed before saved-workflows.hpp existed.
The final headless test saves/reopens a two-action volume/scene cue,
reorders catalog entries, checks exact stable identity, skips a
satisfied step, rejects changed collection/target and changed skipped
guard, verifies the remaining scene callback and all-satisfied no-op.
It refuses unsupported operations, duplicate names, concurrent
snapshot conflict and corrupt-file overwrite. The Qt dock test saves
a prepared scene proposal without mutation, stops its managed child,
reopens persistent storage and applies the saved cue without inference.
All-satisfied replay has no confirmable action.

Native suite 21/21 passed (31.38 s), layout 2/2, buildspec 3/3.
Stage /tmp/soma-saved-stage.3YKg2z, isolated desktop
/tmp/soma-assistant-host.PUPrbP passed. The authenticated deterministic
child proposed a scene switch plus item hide. The native UI saved
both before applying either, then separately confirmed both and
verified actual OBS state. Replay with both satisfied did nothing.
After the managed child stopped, the test restored item visibility,
prepared the same recipe, skipped the already-selected scene and
confirmed the remaining hide; actual readback was verified. The
fixture model restarted and existing transform, inspection, evidence,
creative, memory and agent workflows passed. Normal module unload
and independent staged registration/locale load/unload passed.
This qualifies real native replay, not a new real-model semantic
test or background automation. User OBS profile and running process
were not altered.

Pinned shared CI adapter 7/7 passed (intentional negative CTest diagnostic).


## Explicitly armed scene-entry automation

Initial focused build failed before scene-automation.hpp existed.
The subsequent native regression verifies refusal of scene-switch
recipes, baseline/duplicate suppression, cancellation when leaving
before deferred execution, actual libobs volume readback, cooldown,
revision withdrawal and explicit disarm. The first isolated desktop
run /tmp/soma-assistant-host.bf4QPF failed automatic readback: the
rapid scene round trip did not produce an observed entry. The
scene-name check alone was insufficient to establish that Soma
observed departure. The updated status keeps the armed recipe/scene
visible and exposes waiting-for-entry state; the test waits for that
observed departure before reentry. Rapid unobserved transitions are
not qualified and are not synthesized into triggers.

Final stage /tmp/soma-scene-auto-stage.XzbAkB, actual isolated OBS
/tmp/soma-assistant-host.HS8M1Y passed. The deterministic child
proposed a two-step scene/visibility workflow; after the first
confirmed step the test saved the pending visibility-only recipe.
With the managed child stopped, the native arm dialog Cancel did
not arm or mutate, Yes established a baseline without mutation,
actual subsequent scene entry hid the item and native readback
verified. Immediate reentry during cooldown left the item visible;
explicit disarm prevented subsequent mutation. No new inference
started. Existing desktop workflows and normal unload passed.
Final native suite 21/21 (32.00 s), layout 2/2, buildspec 3/3,
shared adapter 7/7 (intentional negative CTest diagnostic), staged
module registration/locale load/unload passed. The session grant is
not serialized; restart, hidden-dock behavior and Studio Mode
revocation were not separately exercised in this desktop probe.
No changes to the live user OBS process or installation.


## Overlay Kit native composition and installation

Initial focused build failed before overlay-kit.hpp existed. Final
headless creative tests reject wrong view/key/value/step and arbitrary
URLs, check explicit room and synthetic/Studio URL separation, actual
libobs fixture source creation, settings/scene membership and duplicate
refusal. All 21 native tests passed (31.35 s) after integrating
composer and desktop fixture. Isolated host
/tmp/soma-assistant-host.VrkHQ7 passed actual native dock model-patch
delivery (deterministic child), prior wallSize retention, missing room
refusal, Cancel, native source settings/membership and duplicate
refusal, plus existing workflows. Stage /tmp/soma-overlay-stage.LAJXwS.

Actual model qualification /tmp/soma-assistant-host.DBjHPZ used Gemma
4 E2B Q4_0 b13016, explicit CPU and disabled reasoning, with fixture
Browser Source. Repeated with actual installed obs-browser 2.26.9,
CEF 127.0.6533.120, isolated Xvfb/bwrap and no network:
SOMA_REAL_OVERLAY=1 SOMA_REAL_BROWSER=1 (plus existing SOMA_REAL_RUNTIME,
SOMA_REAL_MODEL and SOMA_REAL_PROJECTOR) scripts/verify-assistant-host.sh.
Evidence /tmp/soma-assistant-host.sKwGsT: generated wallStyle ink-wash,
wallColor warm, motion orbit, retained wallSize 48; actual Browser
Source registration, cancellation, creation and settings/membership
readback passed, duplicate refusal, source removal, normal unload.
The host emitted unrelated preview-spacing source/scene-file errors
and expected network update failures in the isolated profile. No
live provider connection or OBS CEF visual rendering is claimed.

Provider browser qualification:
node scripts/verify-overlay-kit-studio.mjs OVERLAY_KIT_DIR PLAYWRIGHT_ENTRY
uses real public f6e7f17 Studio in a fresh Chromium context, external
HTTP blocked. Initial /tmp/soma-overlay-studio.9gegeW failed due to
stale installed Chatbus file dependency missing current source files.
Using the actual checked-in vendor/chatbus via test-only Vite aliases
passed /tmp/soma-overlay-studio.ZsuDDv: Wall imported ink-wash, warm,
orbit and rendered 15 sample items; Chat imported font 28/strip and
rendered a sample message. Screenshots retained in test scratch.
Standalone preview=1&live=0 does not seed samples, so UI explicitly
hands off to Studio, warning that its current editor settings,
profile or channel connections may change. No live profile changed
during tests, no external installation/push.

Final checkpoint rebuild and native regression suite 21/21, layout
2/2, buildspec 3/3, shared CI adapter 7/7 (intentional negative CTest
diagnostic) and staged registration/locale load/unload passed.
Final stage /tmp/soma-overlay-checkpoint.pgSMmP; the last product
change was clarifying the local relay confirmation wording.


## Existing Overlay Kit source editing

Focused red build failed before read_overlay_url existed. First
green fixture confirmed URL/CSS/width preservation but failed
position assertion because a headless scene without video canvas
returned NaN coordinates. Dimensioned fixture then tested item
identity, visibility and lock; actual position was tested in real
OBS. Headless tests cover repeated source parameters, encoded
unknown values and fragment preservation, rejection of wrong
origin/view, preview/profile links and duplicate controlled
keys, stale original URL, source rename, unchanged patch,
CSS/dimensions/placement preservation. Studio subset handoff
has its own red/green test, excluding connection and opaque fields.

Initial staged /tmp/soma-overlay-edit-stage.FX6zsj, native 21/21
(31.30 s); desktop fixture /tmp/soma-assistant-host.ElcjHg passed.
Actual Gemma 4 E2B Q4_0 on CPU with existing b13016 runtime,
actual obs-browser 2.26.9, CEF 127, isolated network namespace:
 /tmp/soma-assistant-host.OWGIO4 passed. Loaded existing source
from GitHub Pages with repeated source params and opaque fragment,
model proposed wallSize 72 preserving ink-wash/warm/orbit.
Cancel preserved original; concurrent fragment change during
confirmation refused stale update; reload and reviewed update
preserved width 1234, height 567, CSS, exact source identity,
two scene placements, position 123/234, visibility and lock.
Actual URL readback and no-op state passed. No live channel
connection or CEF visual delivery claimed. Live user OBS untouched.

Final stage /tmp/soma-overlay-edit-final.UbsJ3W: 21/21 native
(31.50 s), real Gemma and installed Browser Source
/tmp/soma-assistant-host.jrMvPL, full isolated fixture desktop
/tmp/soma-assistant-host.8ZrTzI, staged module registration/locale
load/unload, layout 2/2, buildspec 3/3 and shared adapter 7/7 passed.
Stale edit remains disabled with its draft retained, no fallback to
creation. Existing-source Studio URL tests verify supported subset
and original origin/path with no connection/opaque fields. This
qualifies URL handoff, not a separate visual browser replay.


## Native MCP local client

Red build failed before mcp-client.hpp existed. Focused loopback
fixture covers initialize/initialized, negotiated session headers,
two catalog pages, no call during discovery, exact stale descriptor
refusal, JSON/SSE response handling, tool-reported error and
disconnect. SDK verification:
node scripts/verify-mcp-sdk.mjs STAGEHAND_DIR SOMA_MCP_TEST
uses Stagehand's installed @modelcontextprotocol/sdk 1.27.1 and
its Zod dependency, binding a fresh literal loopback port. Actual
SDK JSON and SSE modes both returned the echo, exactly one session
and one call per mode; no downloads or external endpoint involved.

Initial native desktop /tmp/soma-assistant-host.OUtccx and xNd6Oe
failed to propagate completed discovery while the dock was hidden.
Status/revision changes now refresh controls even when hidden.
Next run x1zWdZ passed MCP controls but failed the existing
inspection probe because the latter used tab indices relative to
the end. Test selection now uses stable tab labels for Inspect,
Evidence and Agents. Full desktop ovdjFJ then passed.

Initial real Gemma run 91D5HU refused a non-JSON response without
invoking any tool. Added opt-in JSON-object response format and
temperature zero for MCP argument drafting only, with a red/green
request regression in soma-llama. Final actual Gemma 4 E2B Q4_0,
b13016, explicit CPU, reasoning disabled, isolated desktop
/tmp/soma-assistant-host.KzaWRs passed: selected tool draft,
Cancel, changed descriptor rejection, manually reviewed echo and
disconnect. The MCP server in this desktop test is a deterministic
loopback fixture; actual SDK interoperability is independently
verified by the preceding SDK test. Neither model nor client has
automatic execution authority. Full final fixture desktop
/tmp/soma-assistant-host.7zrSXo passed the MCP and existing
workflow, evidence, inspection, creative, memory and agent probes.
Stage /tmp/soma-mcp-stage.YoOOSw. Real user OBS untouched.
No stdio, remote endpoint, modern stateless protocol, server export,
full schema validation or unattended tool execution qualification.

Final native suite 22/22 (31.45 s), staged module registration
and locale load/unload, actual SDK JSON and SSE rerun, layout
2/2, buildspec 3/3 and shared adapter 7/7 passed. The adapter's
negative CTest diagnostic is intentional. Concurrent Micro VAD
commit c78fbad is independent of this MCP checkpoint.


## HyperDSP graph authoring

The Audio graphs view uses a bounded catalog snapshot from the loaded
HyperDSP module's packaged sibling tool (or a user-selected JSON export).
The consumer admits only known native/static graph IDs and bounded
numeric parameters/edges; the original JSON is passed to HyperDSP so its
strict parser still rejects duplicate keys and invalid topology. The
provider alone owns graph preparation, admission and publication.

The selected parent UUID/name and attached filter UUID/name/type are
resolved again before the transaction. A full settings snapshot guards
against changes since load, and the current collection is checked by the
widget. Model completion is generation-guarded; validation does not write
settings; editing or changing collection invalidates Apply. Explicit Apply
uses the provider transaction again and verifies exact graph readback.

Linux checks:

```sh
xvfb-run -a ctest --test-dir build_x86_64 --output-on-failure --no-tests=error
../hyperdsp/build/hyperdsp-effects --format native --json >/tmp/soma-graph-catalog.json
QT_QPA_PLATFORM=offscreen build_x86_64/soma-audio-graph-test \
  ../hyperdsp/build/hyperdsp.so ../hyperdsp /tmp/soma-graph-catalog.json
xvfb-run -a build_x86_64/soma-audio-graph-widget-test \
  "$PWD/build_x86_64/soma-managed-test" \
  "$PWD/../hyperdsp/build/hyperdsp.so" "$PWD/../hyperdsp"
```

The real HyperDSP binary accepted the static gain graph and rejected
duplicate keys; validation preserved settings. Peak amplitude changed
from 0.4000 to 0.2005 for −6 dB, with stale, disabled, wrong-owner and
removed-filter guards passing. The native Qt widget exercised the actual
47-entry catalog executable, managed inference transport with a
deterministic authenticated local server, draft-only completion,
validation without mutation, edit invalidation, explicit Apply and
readback, rejection of invalid model output, and collection invalidation.
The catalog-import fixture uses an injected path picker to avoid an
unbounded platform-dialog automation; it still reads the actual JSON file.
This qualifies real provider and Qt workflow, not real-model graph
quality, staged desktop interaction, Windows/macOS runtime, or continuous
live stream performance.


## Framerot instrument authoring

The optional provider-owned v1 schema and typed patch procedure expose 24
instrument controls from actual Framerot native properties. The exact
public parent and attached filter identity, collection, draft generation
and full settings snapshot are guarded before Apply. The consumer shares
the HyperDSP composer's attached-filter resolution and settings snapshot
helpers. Invalid model output cannot mutate the source. Provider validation
is separate from application; exact changed-field readback is checked.

Run the deterministic GUI fixture through CTest or exercise the same
widget with the actual Framerot module:

```sh
xvfb-run -a build_x86_64/soma-instrument-widget-test \
  "$PWD/build_x86_64/soma-managed-test" \
  "$PWD/../framerot/build-framerot/framerot.so" "$PWD/../framerot"
```

Both passed: 3 fixture / 24 real provider fields; managed authenticated
fixture draft, validation without settings mutation, edit invalidation,
explicit application/readback, invalid output rejection, collection
invalidation and preservation of wet mix and audio routing. The Framerot
native 19-test regression suite passed, including new procedure checks
in landscape and portrait OBS tests. Real LLM quality, pixel comparison
of this generated patch, staged desktop interaction, Windows/macOS and
sustained streaming performance remain unqualified.

## Managed text cost receipts (2026-12-06)

The existing managed, non-streamed text path now captures client-side
monotonic end-to-end latency plus optional valid usage counts and
server-reported predicted_per_second. Models shows the last successful
receipt for the current healthy model revision; stop or revision change
invalidates it. Missing and malformed fields remain absent. No prompts,
response content or credentials are added to telemetry. Streaming, media,
tool calls, peer requests, VRAM and GPU execution time are outside this
receipt's scope. No automatic model switching or resource reservation.

RED: dispatch regression failed to compile before the receipt existed.
GREEN: complete configured native build and 25/25 CTests passed (33.24s);
fixture receipt, missing/invalid fields, recovery and stop invalidation
verified. Evidence /tmp/soma-cost-{red,green,full}.log.
Actual CPU Bonsai 2B / llama-prism b10787 probe attempted the managed
Synapse request, but the selected server exited (6, crash) before
authenticated readiness. No real inference-cost value was obtained;
temporary probe /tmp/soma-cost-real.tX1JqD. This is not a model speed
benchmark or proof of GPU scheduling.

### Actual managed profiling control and reusable local probe

Independent direct launch of the existing Bonsai 2B / llama-prism
b10787 reproduced the startup abort in the Qwen3.5 recurrent graph:
`GGML_ASSERT(ggml_is_padded_1d(a))` in ggml_scale. Explicit `--fit off`
also aborted. This is not caused by the Soma cost receipt; do not
silently change the selected model or runtime. Logs:
`/tmp/soma-prism-debug.gweUgT/server.log`,
`/tmp/soma-fit-off.BSKhd7/server.log`.

Separate positive control: existing Gemma 4 E2B IT Q4_0 and upstream
llama-server b13016 through the real Synapse managed chat lane. A single
request returned 220 ms, 16 input tokens, 3 output tokens, 23.2 tok/s
server-reported decode. The new reusable probe (no automatic launch)
uses three fixed prompts, each limited to 64 output tokens and reasoning
off; startup is measured through authenticated readiness.

    build_x86_64/soma-dispatch-test --profile-local /absolute/path/to/llama-server /absolute/path/to/model.gguf 0 1024 2

On Ryzen 7 7700, zero requested GPU layers, context 1024, two threads,
startup 1690 ms; the three samples (ms, input, output, server decode tok/s):
211 / 16 / 3 / 23.60; 2458 / 24 / 55 / 23.27;
2868 / 26 / 61 / 22.06. JSON receipt /tmp/soma-profile-gemma.json.
No assertion about actual device placement, peak memory or model quality.
The probe exits on early server death, validates explicit resource
settings, does not persist profiles, and shuts down its owned process.
Focused soma-dispatch CTest passed; invalid numeric CLI argument refused.
No production scheduling changes in this checkpoint.

### Actual NVIDIA process-memory qualification

The explicitly invoked profile command now polls nvidia-smi asynchronously
at a 250 ms requested cadence for its owned server PID. Only reported
compute allocations for that PID on distinct devices are summed.
Missing rows, unavailable fields, duplicate device rows and failed queries
do not become zero measurements. The JSON includes successful/observed
query counts and the sampled maximum when available. No sampler executes
inside OBS; no production admission thresholds changed.

Same Gemma 4 E2B IT Q4_0 model (2841481184 bytes), llama-limn d7fe2c6
CUDA 12.9 Turing build, context 1024, two threads, three fixed prompts:
0 requested GPU layers: 186 MiB sampled peak, 38/38 observed queries,
15.89/16.04/15.92 server decode tok/s; 1484 ms startup.
99 requested GPU layers: 1728 MiB sampled peak, 10/10 observed queries,
102.47/113.57/117.87 server decode tok/s; 1441 ms startup.
Raw receipts and hardware identity are preserved in
`docs/qualification/gemma-e2b-compute-memory-sm75-20261206.json`.

These are single-run observations, not a sustained broadcast benchmark,
guaranteed physical peak, aggregate device memory, exact layer placement
or resource reservation. In particular, zero requested layers did not
mean zero GPU memory with this CUDA runtime. A 250 ms poll may miss
transient peaks; AMD/Intel reporting and child-process allocation tracking
are not implemented. No additional binaries/models downloaded.

### Calibrated model-start memory check (2026-12-06)

The explicit local profiler now attaches an admission binding when a
single NVIDIA device is identifiable through NVML. It includes canonical
file paths, sizes and modification times of the selected executable and
weights, context, requested layers, threads, GPU UUID/driver/capacity
and a digest of selected inherited backend environment variables.
Bindings are rechecked after profiling. This is a metadata identity,
not full content hashing or validation of transitive runtime libraries.

Select the exact model settings (text generation, reasoning disabled,
no projector or draft), then use Models > Advanced > Import measured
GPU profile to import the JSON produced by the profiler:

    build_x86_64/soma-dispatch-test --profile-local SERVER GGUF 99 1024 2 > receipt.json

Use real absolute SERVER/GGUF paths. The single retained calibration
is written atomically alongside model-profiles.json, with explicit
replacement and clearing controls. When the real Synapse startManaged
entry point finds a matching calibration, it queries current single-GPU
free memory with NVML and refuses startup if free memory is below the
sampled process maximum. Unmatched, missing or unsupported telemetry
does not fabricate a gate or change existing uncalibrated startup
behavior. This is a point-in-time lower-bound check, not a reservation,
safe headroom policy, multi-GPU scheduler or automatic fallback. The
query is on explicit model start/import, not the render/audio hot path.

RED: new gate/constructor regression did not compile before implementation.
GREEN: native build and 25/25 CTests (33.91s); injected 1000 MiB free
against 1728 MiB observed denies before launch, adequate capacity allows
the check, context/device mismatch and unknown capacity do not match,
import validates, clear removes. Actual GPU reprofile of Gemma E2B Q4_0
at 99 requested layers/1024 context/two threads via llama-limn d7fe2c6:
1728 MiB sampled over 11/11 queries. Independent real NVML check matched
the receipt with 5735 MiB free of 8192 MiB, passed the gate; context
change did not match. Actual low-memory condition was not induced.
Device-bound raw receipt preserved privately under the user's local
state directory, not copied into OBS configuration or committed.
UI controls compiled; interactive import dialog was not exercised.
Other in-progress Soma UI changes were preserved.

### Protected GPU headroom (2026-12-06)

Matching calibrated starts now reserve an additional 1024 MiB of free
GPU capacity, separate from the recorded sampled model allocation.
This provisional policy is not an empirical confidence bound or an
allocator reservation. It neither changes existing uncalibrated
starts nor silently changes models. The refusal message distinguishes
sampled memory, protected headroom and current free capacity. For the
1728 MiB Gemma receipt, 2751 MiB free is refused; 2752 MiB passes the
memory check. Zero and invalid reserve values are tested independently.
The new regression failed to compile before the gate accepted a reserve.

Nsight Systems 2025.1.3 was already installed; an isolated application
trace of the actual owned Gemma E2B CUDA server completed with memory
tracing enabled, 99 requested layers, context 1024 and two threads.
The NVML-derived process sampler reported 1756 MiB over 10 observed
queries (11 successful queries), rather than the earlier 1728 MiB.
However, Nsight explicitly reported installed CUDA driver version 13.5
unsupported by its build (CUPTI 12.9 fallback), "Not all CUDA events
might have been collected", only five runtime events, and no allocation
event table in the SQLite export. This is not a usable CUDA allocation
peak trace. Tracing overhead and configuration differences also prevent
treating that run as an uninstrumented performance comparison. No driver,
profiler, runtime or installed plugin modifications were required.
No device-specific trace or environment contents committed.

Independent representative runs (not samples within a run) are required
for statistical claims. For an IID continuous distribution, the maximum
of n reliably measured run peaks covers at least fraction p with
confidence 1-p^n; for p=0.95 and confidence=0.95 this requires 59 runs.
The current sample receipts cannot establish this coverage, especially
with unobserved transient allocations.

### Persistent calibration library (2026-12-06)

The previous single-receipt model-cost-profile.json remains readable;
successful addition of another configuration atomically migrates the
file to a versioned library. Models > Advanced > Import measured GPU
profile now adds distinct exact bindings rather than replacing the
previous calibration. A repeat import retains the whole receipt with
the highest observed allocation for that binding. Counts refer to
retained configurations, not independent statistical runs. The library
is limited to 32 records, each at most 64 KiB compact JSON, with a
bounded read and serialized writes under a nonblocking QLockFile.
Invalid existing data is preserved on import. Explicit "Clear all GPU
calibrations" confirms deletion of the entire library. No individual
record management UI yet. A missing, invalid or unmatched library
does not establish memory availability and retains the existing
uncalibrated startup behavior.

Tests use the real persistent library and Synapse start entry point
with injected capacity: legacy reading/migration, two distinct context
bindings, reopen, both refusals, smaller and larger repeat receipts,
32-record capacity, excess rejection, held lock refusal, clear and
corrupt-file preservation. The actual previously captured Gemma
receipt was imported/reopened in a scratch library on this host;
live NVML free capacity 5860 MiB, exact binding matched and the
protected-headroom gate passed; changed context did not match.
OBS was running, so no new model workload was launched and no live
configuration changed. Scratch probe files were removed.

### Measured alternative selection (2026-12-07)

Models now offers "Find measured alternatives" for a stopped generation
model with a calibration library. Only a currently denied exact
configuration produces alternatives. Candidates preserve the selected
weights, executable, threads, reasoning policy and other supported
binding fields, and reduce context and/or requested GPU layers. Each
candidate independently matches the actual GPU/driver/artifact binding
and fits the current free-memory sample plus 1024 MiB headroom.
A running owned GPU embedding model excludes positive-layer candidates.
Ordering prefers preserved context, then requested offload; it is not
an inferred throughput or quality ranking. Choosing a candidate loads
fields only; explicit Start rechecks admission. No automatic model or
backend substitution, model restart, or saved-profile mutation.

The regression initially failed to compile before the alternative
API existed. It then passed with exact-bound fixture profiles, ranking,
exclusion of different model, thread count and larger context,
insufficient free memory, no pressure and device mismatch. A real
local Gemma E2B Q4_0 profile with llama-limn d7fe2c6, 0 requested
GPU layers, 1024 context and 2 threads completed on the actual host:
186 MiB sampled peak over 38/38 queries, startup 1459 ms, server
reported decode rates 15.74/15.86/15.72 tok/s.
The previous actual 99-layer receipt observed 1728 MiB. Both receipts
were successfully imported and reopened in a scratch library with
real NVML identity/capacity (5902 MiB free). Substituting only the
capacity value of 2400 MiB denied 99 layers and returned exactly the
0-layer configuration as a measured alternative (1210 MiB required
including reserve). No GPU exhaustion was induced. Both raw device-
bound receipts remain privately in the local Soma state profiling
directory, not in the live OBS configuration. No interactive dialog
exercise or sustained broadcast qualification; no automatic quality
switching. Scratch probe artifacts were cleaned up.

### Serialized calibrated cold-start admission (2026-12-07)

The measured capacity check previously preceded acquisition of the
existing Linux cross-plugin GPU initialization lease. This allowed
a cooperating Sight/Sound loader to start or complete between the
capacity read and Soma's own lease acquisition. ManagedModel now
accepts a synchronous capacity check invoked after cold admission and
before the owned process launch. A denial releases the lease immediately;
accepted starts retain it until authenticated readiness or exit.
A calibrated zero-requested-layer configuration with a positive GPU
memory observation also joins cold admission; uncalibrated CPU starts
remain independent. The preliminary zero-layer match only determines
whether to join the lease, not admission capacity. The actual gate
rereads capacity inside the lease. Other platform behavior is unchanged.

Regression red: the new callback overload did not exist. The tests
exercise the real Linux flock inode and the existing managed-server
fixture: a competing holder prevents the callback, a competing lease
cannot enter during the callback, a denial starts no process and releases
the lease, zero-layer coordinated denial releases it too. Synapse's
calibrated start also refuses while a competing loader owns the lease.
The three existing consumer headers in Sight, Sound and Soma remain
byte-identical. No new lock, polling service, device allocation or
shared dependency introduced. This closes the cold-start check/launch
race between participating loaders, not steady-state GPU contention,
true byte reservations, unknown zero-layer allocations, third-party
applications or Renderloom/HyperShader graphics allocations.

### Retro Effects inspection interoperability (2026-12-12)

Optional native provider projection of retro_get_telemetry version 1.
The fixture regression failed before the reader existed and passed after
integration. Malformed, oversized and unsupported-version JSON are rejected;
unknown/private fields are excluded. The same inspection reader was exercised
against the actual Retro Effects module built from 17c8dc2: CPU diffusion
worker consumed frames and reported positive processing time; a detached
filter identity was rejected. Run the optional probe with:

    xvfb-run -a <build>/soma-inspection-test <retro-module.so> <retro-data-dir>

Fresh Linux configuration, full build, 27/27 CTests, private stage and
staged-module registration/locale check passed. Build/stage on NTFS;
initial three runtime tests failed with NTFS TMPDIR because GPU admission
requires private POSIX permissions. Runtime fixture on tmpfs passed and
full rerun passed with tmpfs TMPDIR; no admission checks changed.
Real codec telemetry through Soma, action dispatch, actual live dock
use and external websocket integration are not qualified here.

## Installed unified-runtime qualification

Qualification date: 2026-12-13.

Consumer source checkpoint: Soma 981ff7f.
Runtime experiment checkpoint: GGUF Specialists 37a4927.

Detailed source, model and experiment evidence:

Internal experiment record (not part of the public source distribution).

This is an opt-in local installation on the qualified Linux
workstation, not a bundled Soma runtime or cross-platform release.
The eight saved profiles, existing engines and last-used selections
were preserved during qualification.

### Profile selection

| Saved profile | Role |
|---|---|
| LFM Static (experimental) | Existing Siphon language option |
| LFM Static - Unified (experimental) | Alternative unified language engine |
| VisionPsy2 490M - Unified (experimental) | Original vision warmup |
| VisionPsy2 490M - Unified Low VRAM (experimental) | Preferred tested compact scene-analysis option |
| Gemma 4 E2B - Unified media (experimental) | Experimental image/audio understanding |

In Models, select the desired saved profile, click Load, then Start.
Use the managed provider in Copilot. Stop the owned model process
when finished.

Loading a profile must not implicitly start the model.

The installed alternatives are bound to existing local artifacts.
Cloning Soma or GGUF Specialists does not install these profiles.

### Managed configuration contract

The unified language profile uses the original LFM GGUF, 20 GPU
layers, 4096 context, eight CPU threads, reasoning enabled and
no projector or draft. Five selected expert layers are explicitly
resident. The original tensor layout is validated.

The VisionPsy2 and Gemma media profiles use a bound model/projector
pair, 99 requested GPU layers, context 2048, eight CPU threads,
reasoning disabled, and no MTP draft.

The separate low-VRAM launcher adds deferred warmup without imposing
an image-token cap. It preserves the ordinary profile for comparison
and rollback.

The media launcher validates the selected executable, model and
projector digests, checks runtime revision and rejects incompatible
managed arguments. It replaces itself with the owned engine process.

The current launchers require one NVIDIA GPU and at least 4600 MiB
free at startup. This is a conservative point-in-time admission
check, not a guaranteed memory reservation or a runtime VRAM ceiling.

Do not lower it solely because a smaller sampled process peak was
observed on synthetic captures.

The runtime uses authenticated local chat, explicit offline operation,
and disabled agent tools, Web UI and MCP proxy. Do not infer that
every discovery endpoint requires authentication.

### Measured vision allocation

VisionPsy2 490M on the unified ed5b2bb runtime, RTX 2070 SUPER,
CUDA 12.9 build:

| Measurement | Normal warmup | Deferred warmup |
|---|---:|---:|
| Correct answers, 640x360 | 24/32 | 24/32 |
| Projector reserve, 640x360 | 3453.09 MiB | 53.51 MiB |
| Correct answers, 1280x720 | 26/32 | 26/32 |
| Projector reserve, 1280x720 | 3453.09 MiB | 695.45 MiB |
| Repeated OBS capture answers | 12/12 | 12/12 |
| Sampled OBS AI process peak | 4124 MiB | 670 MiB |

Answer strings and finish reasons matched across all 32 cases at
each tested image size. The larger fixtures reuse the earlier
synthetic scene content; they are not an independent quality holdout.

The projector uses a large fixed dummy warmup in the ordinary
configuration. Input-token limits did not remove that reservation.
Deferred warmup allocates for actual input and may grow with later
images. Component buffer reservations and whole-process peaks are
different measurements.

The tested Soma scene-capture path bounds its image to 256 pixels
on the longest edge. Do not generalize its memory result to full
resolution arbitrary media.

### Actual OBS consumer and recording checks

The installed module was exercised inside disposable OBS 32.2 hosts.

Verified:

- saved-profile Load without automatic startup;
- actual managed Start and expected engine process identity;
- correct visible Copilot language response;
- native rendered scene capture, pixel checks and fresh answers;
- repeated scene analysis with the installed low-VRAM profile;
- local x264 and NVENC H.264 recording;
- Stop, process retirement and clean module unload.

| Low-VRAM recording workload | CPU encoding | NVENC |
|---|---:|---:|
| Correct scene answers | 12/12 | 12/12 |
| Active render counter rate | 29.98 fps | 29.99 fps |
| Reported render-lag frames | 0 | 0 |
| Reported encoding-skipped frames | 0 | 0 |
| Sampled AI process peak | 674 MiB | 674 MiB |
| Independently decoded duration | 30.655 s | 31.033 s |

Recordings were local 720p30 synthetic scenes with a silent AAC
track. FFmpeg independently confirmed decodable media and both
expected scene colors.

NVIDIA driver observations confirmed an actual H.264 hardware
encoding session. Software GL in the isolated host resulted in
NVENC's non-texture input path. This does not qualify direct GPU
texture sharing.

The GGUF Specialists regression suite passed 248/248 at its
documentation checkpoint. This is not a new Soma native CTest count.

### Reproduce the bounded installed-host test

The existing cross-project harness is machine-specific to the
qualified Loam workstation. Inspect its current source and available
GPU headroom before execution. Do not use it to interrupt a live
streaming or recording session.

From the existing GGUF Specialists checkout:

    cd <local-gguf-specialists-checkout>
    root=<local-model-storage>/benchmarks/llama.cpp
    findmnt -T "$root"

    testdir=$(mktemp -d "$root/soma-unified-nvenc.XXXXXX")
    bash experiments/gguf-quantizer/verify_soma_obs_host.sh \
      "$testdir" vision-low-vram-nvenc-soak
    python3 -B experiments/gguf-quantizer/obs_record_report.py \
      "$testdir" nvenc

Use `vision-low-vram-record-soak` for CPU encoding, omitting the
`nvenc` expectation from the report command.

The harness uses an isolated display, private configuration,
synthetic scenes, copied installed module/data and read-only local
runtime dependencies. Large output artifacts stay on mounted storage.

For an NVENC qualification claim, independently observe the hardware
encoder session during the recording. An encoder identifier in the
receipt is not sufficient on its own.

### Troubleshooting

| Symptom | Verified diagnostic or remedy |
|---|---|
| Startup refuses GPU/audio-pressure lock | Inspect runtime directory ownership/modes. NTFS may expose 0777 despite chmod. Use a private Linux runtime directory and preserve the existing shared lock inodes. |
| Image-token cap does not reduce initial VRAM | Inspect projector warmup reservation independently from preprocessing limits. |
| Successful HTTP response has empty final content | Inspect reasoning fields and completion reason. The tested compact vision direct-answer configuration disables reasoning; do not apply this globally. |
| Candidate configuration appears unchanged | Inspect effective owned process arguments and backend diagnostics before interpreting results. |
| Scene-capture test cannot observe an image | Verify current scene selection, dock visibility and rendered pixels in the isolated host. |
| Recording muxer refuses video-only startup | The tested isolated muxer path succeeded after adding its silent AAC encoder. Do not enable physical audio sources. |
| NVENC reports non-texture input | Confirm hardware activity independently; record input-path limitation rather than claiming software encoding or texture sharing. |

Do not disable the underlying admission controls or bypass managed
process ownership to work around test-environment failures.

### Open questions / needs verification

- Reliable repeated Gemma joint image/audio responses.
- Automatic model media-capability declaration.
- Encoded video and temporal reasoning.
- Lower startup memory admission thresholds.
- Arbitrary high-resolution inputs and worst-case allocations.
- Direct NVIDIA texture sharing.
- Demanding real scene/effect stacks and long-running broadcasts.

These limitations do not invalidate the bounded results above.
They must not be represented as already implemented or qualified.

## CLI-inclusive native and staged-package qualification

December 15, 2026 — source checkpoint `41d59ac`. Linux x86_64,
RelWithDebInfo, local libobs CMake SDK reports 32.0.1, Qt6,
`ENABLE_TESTS=ON`, `SOMA_ENABLE_OPENCV=ON`, `SOMA_BUILD_CLI=ON`,
`STARTER_SHARED_PACKAGE=OFF`. Incremental rebuild completed before
CTest in isolated XDG directories under Xvfb/software OpenGL.
All 29 registered cases passed, zero skipped or failed (39.93 seconds).
This includes native module loading, visual watchers, Qt widgets,
managed subprocesses, GPU admission, dispatch and the CLI contract.

The separate standalone CLI build and its subprocess contract passed;
linkage includes Qt Core/Network but not Widgets or libobs. Resource
layout (2/2), buildspec (3/3), dependency cache (7/7) and CPack
synthetic-private-canary (1/1) checks passed. The ordinary native
install stage contained exactly one module and the four expected
runtime resources, including three license notices. Resource bytes
matched source; module exports and dynamic dependencies were checked.
A fresh isolated libobs process loaded that staged module and
verified registration/locale before unloading.

This stage is the local OpenCV-enabled build, not a shared CI
distribution or an independent OBS 32.2/33 SDK qualification.
No fresh shared-package build, live OBS installation, hardware GPU
timing, model profiling, Windows/macOS execution or publication.
The source-archive test verifies explicit synthetic exclusion canaries,
not a comprehensive secret scan.

## SoloSpec-inspired inference receipts and MCP draft carry

December 18, 2026. Extracted transferable mechanisms from the
SoloSpec paper (arXiv:2612.23239) without integrating a new runtime:
server-reported MTP draft acceptance parsing in the managed cost
receipt, a configurable 1–64 MTP draft token budget (default 3)
persisted as optional profile field mtp_draft_max, and bounded MCP
revision carry for edited same-tool argument drafts. No paper algorithm
was reimplemented in Soma; LoRA self-drafting remains a runtime concern.
The inspected llama.cpp speculative documentation lists draft-mtp,
draft-simple, draft-eagle3, draft-dflash, draft-dspark and n-gram modes,
not a SoloSpec-style LoRA self-draft runtime flag, so no such flag was
invented or passed.

Draft acceptance parsing accepts only paired integral timings.draft_n
and timings.draft_n_accepted with draft_n > 0 and accepted <= generated;
malformed, partial, negative, fractional or inverted values are absent.
The last managed status adds accepted/generated and percentage when
valid. Existing profile JSON without mtp_draft_max loads with default 3;
malformed or out-of-range saved values are rejected without rewriting.
Managed launch rejects a budget outside 1–64 and passes the configured
--spec-draft-n-max to the separate draft-mtp drafter. Models exposes the
control only outside running/embedding roles, preserves it in role drafts,
and CLI save/list/schema expose mtp_draft_max.

MCP per-tool argument drafting carries previous_draft and
reviewed_arguments only when both are bounded JSON objects, differ, stay
within 12,000 compact bytes, and belong to the same selected tool. The
revision context is labeled untrusted reviewer feedback; invalid,
unchanged, oversized or cross-tool drafts do not carry. Tool, endpoint,
provider, model, question or connection changes clear the carry; edits
to arguments keep it. Assistant proposal review similarly captures the
rejected validated action recipe and prior question when discarded or
when the question changes during review; bounded revision_context is
added to the next JSON/native action prompt, cleared on successful new
proposal preparation and on mode/provider/external-target changes, and
dropped if it would exceed the existing 12,000-byte catalog budget.

A generation-only self-speculation option selects the compatible runtime's
built-in ngram-simple mode with no separate draft model and passes the
draft budget as --spec-ngram-simple-size-m. It is mutually exclusive with
MTP drafter and embedding roles; profile field self_spec defaults false
for old profiles. MTP drafter remains draft-mtp with --spec-draft-n-max.

Native build and full CTest 29/29 passed (41.23 seconds, zero skips),
including new profile backward-compatibility/bounds/conflict, managed
launch argument/budget/self-spec/conflict, cost receipt parsing/status,
MCP and Assistant carry prompt/widget and dock role-preservation/profile-save
assertions. CLI contract passed. Custom isolated OBS assistant-host
qualification (/tmp/soma-assistant-host.g4xhFZ) passed with receipt
`PASS` and host.log line `MCP revision carry: edited arguments seeded
bounded revision context, no invocation PASS`. Upstream llama.cpp
server-common/server-task source confirmed timings.draft_n and
timings.draft_n_accepted are emitted inside the response timings object
and common/speculative.cpp maps ngram-simple draft length to
ngram_simple.size_m; local strace execve logs (/tmp/soma-mtp-strace.log,
/tmp/soma-spec-strace.log) confirmed managed children receive
`--spec-draft-n-max 5` for draft-mtp and `--spec-type ngram-simple
--spec-ngram-simple-size-m 16` for self-spec. Layout 2/2, buildspec 3/3,
dependency cache 7/7 and source-package checks passed. Evidence uses
the deterministic loopback fixture, not a real MTP/n-gram runtime
measurement or GPU benchmark. User-authorized installation into the
Linux user OBS plugin directory replaced only the module (previous
SHA-256 68b2ef60709bdf27b6854d865362714dd93efdceae5146b3844e50c9196c84f7
backed up outside the plugin path), locale and license notices with
exact stage bytes; installed module SHA-256 is
ec0e1b47ac704338380a02f37fb225ab867158bfcf923d79731cb373ff7baa78.
ldd resolution, module registration/locale against installed bytes and
all stage/installed byte comparisons passed. OBS was running, so that
process keeps the previous module until restart; stale data/effects
files and user profiles were left untouched.
