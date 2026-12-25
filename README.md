# Live Latent Lab: Soma (lll.soma)

Local-first language, memory, perception and agent orchestration for OBS.
Soma Stagehand is the conversational copilot workspace within Soma. The
original Stagehand application remains intact until replacement workflows
are verified.

## Start here

Open **Docks → Soma (AI Copilot)** in OBS. If it is not listed, confirm
that the module is installed for your OBS build. The [Linux build
instructions](#build-and-verification) produce a staging folder, not a
live installation. Use a disposable OBS profile when testing a staged development build.
Treat CI test artifacts as qualification builds, not released installers.

Choose the path that fits what you already have:

| Goal | Start here |
| --- | --- |
| Look around without a model | In **Stagehand**, choose **Inspect** to see the current program scene locally. Quick inspection is unavailable in Studio Mode. Existing recipes also run without a model in **Workflows → Assistant → Saved workflows**. |
| Let Soma run a local model | In **Setup → Models**, select a trusted **llama-server executable** and your **GGUF model**. Leave the role on **Generation**. Choose **CPU only** for a first check if you are unsure about GPU support, then **Start local model**. When it says **Local model ready**, return to **Stagehand** with **Managed local model** selected. |
| Use a server that is already running | In **Stagehand**, choose **Use local server** to open **Setup → Connections**. Choose the loopback port or a preset, then **Discover local models**, select an ID, and click **Use selected model**. Enter the ID yourself if needed. Click **Test model** to confirm the model can answer. **Use external model in Stagehand** selects that provider and returns to Stagehand. An API key is only required if your server expects one. |

Soma does not bundle models, install a local server, or switch to cloud
inference. The managed path starts the executable for you. It does not
need a separately running server or an API key you supply. Text chat
does not need an embedding model or image projector.

For a first chat, try “Reply with hello.” Asking Soma to change an OBS
source is a separate path: proposals wait for explicit **Apply**. Typing
a prompt or navigating to a tool does not apply an action.

### If first setup stalls

- **Start fails on a managed model:** check that OBS can execute the
  selected llama-server and read the GGUF. The PATH shortcut uses OBS's
  environment, not necessarily your terminal's. A CPU-only run can help
  separate a runtime/model issue from a GPU admission issue.
- **Discover local models is disabled:** if **Configure external server**
  is shown, click it to leave managed mode. Discovery checks model IDs,
  not whether the selected model will generate an answer.
- **External model returns no answer:** click **Test model** in Connections.
  It sends one short text prompt to `/v1/chat/completions` without scene or
  chat data. A pass confirms plain text generation, not Stagehand's tool support.
- **Settings are gone after reopening OBS:** save a named profile in
  **Setup → Models → Saved profiles**, then explicitly load and start it.
  External connection fields and API keys are session-only.

See [managed models](#managed-local-models) for advanced settings and
[local inference](#local-language-inference) for the external server contract.

## Current implementation (0.1.0 development)

| Workspace / service | Implemented |
| --- | --- |
| Agents | Persistent named personalities, approved notes, UUID-scoped semantic recall, temporary chat, opt-in scene, non-transcript sensory, musical structure and scoped audience suggestions |
| Assistant | Six native OBS mutation operations, JSON or opt-in native function proposals, up to four reviewed steps, per-step confirmation and readback |
| Inspect | Public source placements, group-local transforms, filter chains, audio routing, declared property schemas, live OBS and selected-provider diagnostics, reviewed local questions |
| Generate | Single-turn local language inference, optional streaming and adjustable output cap; reviewed sensory context and retrieval-augmented generation |
| Models | Saved local profiles, scoped GGUF discovery, independent generation/embedding servers, independent role drafts, CPU/GPU layer, context and thread settings; authenticated idle health, validated streamed and non-streamed text cost receipts, measured GPU memory calibration and shared Linux cold-start admission |
| Memory | Explicit Chimera collection creation, ingestion and hybrid retrieval; separate persistent managed [Local memory](#persistent-managed-local-memory) with reviewed recall |
| Perception | Optional Sight tracking and Sound transcripts/classifications, plus native FrameBridge visual region inspection and consented Stagehand numeric evidence |
| Synapse | Plugin-owned runtime, bounded foreground/peer and automatic-suggestion priority, Linux audio-pressure admission, session-only shared inference |
| Create | Reviewed speech, image and music/SFX delegation to local Sound/Sight sources; reviewed [Overlay Kit](#overlay-kit-composer) creation and editing |
| Workflows | [Saved recipe](#saved-workflows) replay without a generation model and one explicitly armed, session-scoped [scene-entry rule](#scene-entry-automation) |
| MCP | One [local Streamable HTTP connection](#local-mcp-tools) with bounded discovery, optional argument drafting and separately reviewed invocation |
| HyperShader | Optional native shader generation and repair-prompt consumer |
| CLI | Standalone Qt Core/Network-only `soma-cli` for headless store management, dry-run validation, diagnostics, overlay URL composition and explicit loopback model chat / MCP discovery |

All named plugin integrations are optional. Soma does not schedule GPU workloads
or apply new model proposals autonomously. Stagehand migration remains partial.

The dock has five top-level workspaces. Use the secondary selector to
switch between views within a workspace. **Go to** in Stagehand opens a
searchable list of Soma views; **Ctrl+K** (**Cmd+K** on macOS) opens it
whenever the Soma dock has focus. Type a view or workspace name, use
the arrow keys and **Enter**, or press **Esc** to dismiss. Navigation
does not run a tool, apply a proposal, or send the composer draft.

Inspect, Generate context and
agent recall show readable reviews first; Show exact data / request exposes
the original snapshot, prepared prompt or complete prepared message array.
Both views share the same captured context and expiry, with explicit copy
controls. No additional capture or inference occurs when switching the review
representation.

In **Stagehand**, reviewed OBS changes appear inline. Program scene,
mute, volume, visibility, and filter changes show **Current** and
**Proposed** values captured for that review. Transform and creation
proposals display the affected fields or setup details. For several
changes, the card shows one numbered step at a time. **Apply** checks the
live target before changing it and confirms the result by reading it
back. **Dismiss** leaves the pending step unapplied.

The **Inspect** button in the Stagehand header captures the current program
scene and up to 12 public source placements, with their visibility and
group paths. The snapshot stays in the dock: it is not attached, put in
model history, or sent to a provider. Click **Inspect** again for a fresh
snapshot. Quick program inspection is unavailable in Studio Mode.

| Workspace | Views |
| --- | --- |
| Stagehand (default) | Soma Stagehand copilot conversation |
| Workflows | Assistant action editor, workflows, scene-entry automation, skills |
| Create | Overlay Kit, Media, Highlights, Audio graphs, Datamosh |
| Context & Tools | Generate, Agents, Memory, Local memory, Perception, Evidence, Inspect, MCP |
| Setup | Models, Connections |

### Native visual inspector (FrameBridge)

Under **Context & Tools → Perception → Visual**, choose a source or
scene, resolution and capture cadence, then Apply. The embedded
FrameBridge engine supports live pixels, RGB/luma inspection, drag ROI,
Copy ROI, freeze, mapped-byte and pool-drop diagnostics, UUID selection,
bounded reference scaling and alpha-masked comparison. It needs neither a
vision model nor a second plugin. Applied settings persist in Soma's own
scene-collection key; existing standalone FrameBridge settings are not
overwritten or automatically imported.

For a local A/B comparison, select **Capture A**, change a filter or apply a
different capture source, then choose **Compare B**. Drag the wipe slider
between the two images. Both are independent copies of displayed snapshots
at the same sampled resolution; they are not synchronized source frames or
an HDR-grade comparison. **Clear A** releases the reference. Comparisons
are session-only, cleared on collection changes, and are never submitted to
Stagehand. The comparison does not change capture settings or broadcast output.

Switch to **Difference heatmap** to visualize the maximum absolute change
across the four captured 8-bit RGBA channels (black through red and yellow
to white). Hover to read matching pixel coordinates, A and B values, and
absolute per-channel differences. Choose Fit or 2×, 4×, 8× fit zoom; drag
the enlarged image to pan both snapshots together. Zoomed pixels use
nearest-neighbor display. This is a sample-space diagnostic, not a
perceptual quality score or linear-light/HDR measurement.

Soma registers `soma_framebuffer_*` procedures after all plugins load.
If standalone FrameBridge (or an existing legacy readiness procedure) is
present, it retains the original `framebuffer_*` names; otherwise Soma
also registers the compatible legacy aliases. Both captures are independent
when both plugins are enabled. Prefer only one active capture per target.
The upstream/local FrameBridge repository is preserved. See
[src/framebridge/ORIGIN.md](src/framebridge/ORIGIN.md) and bundled MIT/stb
notices under `data/licenses`.

To give Stagehand numeric visual evidence, drag a region in Visual and
enable **Allow Stagehand to read selected region statistics**. With OBS
tools enabled, Stagehand can call `read_perception` with family `Visual`
on demand. The existing `Both` choice still means Sight and Sound.
Only source identity, capture dimensions, ROI, sequence/age, mean RGB
and luma are returned. No screenshots, raw pixels, automatic inference,
memory ingestion or actions are triggered by enabling the grant.
The configured loopback model receives the numeric receipt only on a
tool-enabled chat request. It is not general image recognition.
The session grant survives navigating away from Visual but not changing
the region, capture identity, collection or restarting OBS. Uncheck it
to revoke. Frozen preview does not freeze the evidence reader: only a
live published frame at most 1.5 seconds old is eligible. A region over
262,144 pixels is refused instead of doing an unbounded scan.
The same read-only, GUI-thread receipt is available locally through
`soma_framebuffer_observation_v1` (out string `json`).

**Visual watchers:** Select a live region, enter a unique name and save
a color or pattern watcher. Color compares sampled mean RGB; pattern
compares the arrangement of RGB samples on a grid up to 32 × 32.
Patterns are small stored pixel samples, not full screenshots. Choose
match and release similarity thresholds (release must be lower), plus
2–10 distinct confirming frames. Up to four watchers per collection.
Arm explicitly to establish independent baselines for all saved source/size pairs; only subsequent confirmed changes
produce matched/lost events. Watchers continue while the tab is hidden.
Capture loss, source/size changes, collection switches and restart cannot
generate synthetic lost events. Rules persist; arming does not.
**Reference templates:** Save a selected preview crop (including a frozen
preview of the same capture identity), or import a local transparent PNG.
Templates retain up to 32 × 32 RGBA samples and can be reused with a new
live selected region. Edit mask lets you click or drag to exclude changing
background pixels, restore the original mask, or include all samples.
Create watcher from template uses the watcher name and thresholds above.
Each watcher owns its sampled template and mask: later template editing
or removal cannot change an existing automation rule. Eight templates per
collection; no full screenshots or external image paths are persisted.
The native read-only event interface is documented in
[Visual watchers](docs/VISUAL_WATCHERS.md).

Timeline consumes matched/lost watcher edges through its Automation
Triggers editor when both modules are loaded. Configure the exact watcher
and desired action in Timeline, then arm in Soma. Watchers monitor all saved source/size pairs independently at 10 Hz, sharing
a total 1920 × 1080 capture-pixel budget. Change the preview freely while
armed. A missing/stale or changed capture disarms all watchers and clears
old edges. Watcher lanes stage only the GPU rectangle enclosing their
selected regions; the inspector retains full-frame capture and existing
Lua behavior.

**Optional OpenCV visual search:** configure with
`-DSOMA_ENABLE_OPENCV=ON` and an installed OpenCV 4 development package
(core, imgproc, features2d, calib3d and video). In Visual, choose a saved reference, select a
search region up to 256 × 256 pixels, name the watcher and select
**Find template in region**. This searches for the reference at 75%,
100%, 125% and 150% of its nominal dimensions, honoring its binary mask.
Disarm and use Edit to change the saved name, thresholds, confirmation
count or nominal search size (2–128 pixels per side) without changing
the watcher UUID, saved reference or Timeline binding.
Matched locations are drawn over the live preview and share existing
Timeline match/lost events. The search runs in bounded CPU work outside
the OBS render and GUI lanes. No OpenCV download, GPU acceleration or
model is required. The option defaults off for release compatibility;
saved search rules are retained but refuse arming without the backend.
See [Visual watchers](docs/VISUAL_WATCHERS.md) for limits and validation.
**HSV color detection** (same optional OpenCV backend) locates the
largest connected region of a selected color rather than comparing
the whole region's mean RGB. Select an ROI, name a watcher and choose
**Find color in region**. Set the RGB target, hue/saturation/brightness
tolerances and target connected area. The score is relative to that
area; small separated specks do not add together. Optional rectangle,
circle and triangle contour filters select the largest matching shape. Confirmed location
boxes and Timeline match/lost events use the existing contract. Disarm
and use Edit to change HSV settings without changing watcher identity.
**Learned feature detection:** select a textured 32–128 pixel crop and
choose Learn feature crop; then select a larger search region, name
the watcher and choose Find learned features. ORB descriptors and
geometric homography verification locate translated or moderately
perspective-warped targets. No full reference image is persisted.
Track between feature matches uses short-lived sparse optical flow
to update the location between verified detections. Estimates never
confirm automation events.

**Stagehand watcher authoring:** select a fresh live region, enable
the session-only selected-region sharing grant, and ask Stagehand to
create a watcher with action tools enabled. It can propose fixed
color/pattern, selected-reference template/search, or already-learned
feature watchers when available. Apply explicitly saves the frozen local
draft, disarmed; no raw pixels/descriptors go to the model. Changed
selection, source, grant, collection or watcher catalog invalidates the
proposal. Arm manually when ready. HSV/shape authoring remains available
through the Visual editor rather than chat.

Stagehand opens directly into the copilot conversation, with a scrollable
message area and bottom multiline composer. Enter sends; Shift+Enter
adds a line. When no model is configured, the chat offers direct
**Set up model…** and **Use local server** routes. Models lets you select
a trusted llama-server executable and local GGUF; saved profiles are
collapsed on first run. Connections lets you discover or enter a model ID
for an existing loopback server (including Ollama). **Use external model
in Stagehand** selects that configured provider and returns to Stagehand;
it does not start a server, send an inference request, or prove the server
is reachable. Other workspaces retain their independent provider choices.
Model opens a compact provider/tools panel with navigation to either
setup view. Ordinary questions
receive text replies; compatible native tool-call responses become
inline reviewed proposals with Apply/Dismiss controls. The same request
carries a fresh bounded OBS action catalog and up to three recent
complete conversation pairs. Text is never interpreted as an action.
In the copilot, ask Soma to build a new scene or add layers to an
existing scene. A construction proposal can create up to four native
layers in bottom-to-top order: solid-color sources, text sources using
the host's installed native text plugin, or references to existing
public inputs. Layers use canvas-pixel position and optional uniform
scale. Applying the plan checks the collection, names, source identity
and installed source types, creates the actual sources and verifies
settings and placements. Creating a scene does not switch program.
These are one-shot construction operations, not replayable recipes.
The registered Browser Source and Streaming Media Source types are
discovered on each chat request. When available, a construction plan
can create a browser layer (HTTPS URL and dimensions) or a streaming
media layer (exact YouTube video URL). YouTube short/watch/embed links
are normalized to a watch URL for Streaming Media Source and an
autoplay embed URL for Browser Source. With either provider registered
and an existing yt-dlp executable available, the copilot also exposes
a YouTube title/description search tool. It prefers the installed
Streaming Media Source bundled extractor, otherwise searches PATH.
An explicit search request sends only a bounded search phrase to
YouTube, using a cancellable process without downloads, user extractor
configuration or plugins. Up to five actual video titles, channels,
durations (if available) and canonical URLs return to the same model
turn. Search is read-only; source creation still needs Apply. A media
creation proposal following that search must use a returned video URL.
One search round per turn; no inferred video IDs, or automatic search
fallback if the extractor is absent. URL validation is syntactic, not
a guarantee of public DNS or safe remote page content. Source placement
and settings readback are verified, not network playback.

When a registered ShaderFilter or HyperShader filter is available,
Soma can author a native shader for a scene item's source (affects
all placements of the shared source). The installed choices and
their distinct authoring conventions are exposed to the model.
ShaderFilter uses its inline mainImage template. HyperShader uses a
complete OBS effect saved under its own managed builder-applied
revision contract. Reviewed code is limited to 3000 bytes and no
includes; native graphics preflight must compile before attachment.
Filter identity/settings are read back; asynchronous plugin
compilation/render is not claimed by the attachment receipt.
The copilot also discovers registered native filter types and their
display names from the running OBS instance. Ask it to add a filter
to an existing input; only registered, nondeprecated, enabled types
compatible with the input's audio/video capabilities are admitted.
The reviewed proposal uses the plugin's own default settings and
verifies filter identity and attachment to the existing shared input.
Subsequent chat turns can inspect and edit its supported properties.
The advertised type list is bounded by the request budget, and
attachment verification is not proof of the filter's runtime effect.
No arbitrary filesystem paths or unknown plugin creation. The copilot can also inspect and change supported properties on
existing sources and filters using their live native OBS property
descriptors. It reads only the requested target and returns up to 32
visible, enabled boolean/integer/float controls, numeric/boolean and
closed string list choices, color pickers and native rendered-text values,
including normal and enabled checkable groups. Current
values, ranges and available choices are included. A one-property
proposal must follow that read, using the exact observed target, key
and current value. Before Apply, the native plan rechecks source
identity, collection, property descriptor and current value; the
update patches only the requested key. Settings readback is distinct
from the plugin's eventual runtime effect (video updates may be
deferred). These edits affect the shared source/filter instance, not
just one scene placement. Colors use uppercase #RRGGBB or #RRGGBBAA
as declared by the native picker. Existing native FreeType/GDI+ text
sources support bounded manual text editing; file-backed text remains
excluded. Closed string dropdowns/radio lists expose bounded listed
values and labels only, excluding path/URL/device-like keys and values;
the current value must also be listed. Editable string lists, arbitrary
strings, paths, fonts, buttons,
hidden/disabled controls and complex custom UI state are not supported
by this generic editing path. Obvious credential-related
property names/labels are excluded; this is not a universal plugin
security audit. No new recipe or trigger.

Explicitly disable OBS tools for models without function calling.
Proposals expire, bind collection and selected provider and verify native
state at apply time; applying successive steps requires confirmation.
New messages retire the previous proposal. A live countdown shows the
remaining review time. Provider or model changes retire pending work,
clear model-bound context and attachments, and preserve the visible
transcript and unsent input. A notice distinguishes the fresh model
context from the retained transcript; old turns are not automatically
sent to the new endpoint. Conversation is session-only. Use Attach
beside the composer for transcripts, saved highlights or OBS log diagnostics, or Scene to
capture a single
low-resolution snapshot of the current program scene (outside Studio
Mode) with a compatible vision model. The removable thumbnail appears
before Send; no image is sent merely by capturing it. Image turns
include recent conversation as bounded text context and receive an
analysis response, without action tools. The sent thumbnail remains in
the session history, but subsequent turns do not resend its raw pixels.
No continuous capture or automatic fallback. The new-conversation
control explicitly clears the session transcript.
### Voice in Stagehand

Open **Voice** in the chat header, discover sources, and select an
existing Sound STT filter and/or TTS source. Engine, model and voice
configuration remain in Sound; Soma does not start another runtime for those sources.
Start dictation baselines the selected STT final sequence. Speak into
the existing input, wait for new finalized words, and choose Insert
dictation to append them to the editable composer. Nothing is sent
automatically. The window is limited to 60 seconds and 2048 UTF-8
bytes; missing segments, sequence resets or unavailable providers
invalidate the capture. The latest-value STT interface is not a
microphone capture gate: existing STT keeps operating, recognition
may finalize after the window, and an utterance already in flight
when dictation begins can be included.

Successful textual replies expose **Read aloud** and **Speak on OBS…**
when a compatible Sound speech source is present. Without one, Voice
explains the missing prerequisite rather than presenting unusable reply
buttons. Read aloud requires an enabled, unmuted local Sound TTS source
configured for Monitor Only and zero mixer tracks at submission.
Optional automatic replies use that same admission check while Voice
is visible; errors and native action proposals are not automatically
spoken. Monitor-only is not a privacy guarantee: desktop-audio
capture, external routing or later mixer changes can still rebroadcast
speech. Speak on OBS explicitly confirms a possibly broadcast
submission to the chosen source. No cloud fallback, automatic source
creation, mixer mutation or automatic on-air speech. Sound admission
is not evidence of audible playback. Hiding Voice or resetting the
conversation ends dictation and disarms automatic reading; already
queued Sound jobs are not cancelled. True push-to-talk capture,
hands-free turn detection and scoped speech interruption remain
separate work.

A managed model that explicitly declares audio output exposes **Save model
voice…** on short Stagehand replies (up to 1024 UTF-8 bytes). It synthesizes
through the same authenticated local generation server and saves a validated
PCM16 WAV at an explicitly selected location. No additional runtime, local
playback, OBS audio routing or automatic speech is performed. Stop cancels
the current request, and a changed model or destination prevents stale
output from being saved. Sound remains responsible for Read aloud and Speak
on OBS.

Sight and Sound are native read-only copilot tools, not chat attachments.
With a tool-capable model and OBS tools enabled, Soma can request
`read_perception` when the question needs sensory evidence. It discovers
the existing enabled, unambiguous producer channels and reads their
published observations; an already selected Perception channel restricts
that family, otherwise it discovers compatible channels on demand.
No separate Soma collector or manual attachment is required. The first
model request contains no sensory samples. A validated read returns
bounded observations as a tool result to the same conversational turn,
then the model answers or proposes supported changes for review.
One sensory read round per turn (Sight, Sound or Both); no new capture,
model startup, storage or automatic OBS changes. Sight tracking reports
producer-accepted freshness; Sound's latest value has unknown age.
Unavailable readings are not evidence of silence or absence. Dedicated
media/transcript/highlight attachment turns retain their existing
specialized request paths. The optional Perception collector still
supports continuous context for other workspaces.

Attach → Transcript file in the chat header attaches a local UTF-8 TXT, Markdown,
SRT or VTT file up to 1 MiB. Adapted from Creator's Insight Engine's
caption normalization and keyword retrieval, it preserves supplied
whole-second cue timestamps and selects up to four bounded excerpts per
question. The attachment remains for follow-up questions until removed,
replaced or conversation reset; no raw file path is sent. Transcript
turns use text inference without action tools. No full-recording
coverage, semantic retrieval, transcription or verified timestamp
generation is implied. Audio and other file attachments, inline MCP,
creative, recall and streaming responses remain to be integrated;
existing specialized workspaces remain available.

**Attach → OBS log diagnostics…** selects a bounded local OBS log file
using the same analyzer as Inspect. **Review** shows the exact categories,
counts and frame-loss summaries locally before sending. The next Send
submits only the question and typed historical findings to the selected
model, without OBS action tools or earlier conversation context. No raw
log lines, filename or path are sent. The attachment is consumed by that
accepted request, and the diagnostic question and answer remain visible
but are not replayed to subsequent model requests. Reattach to ask another
diagnostic question; the remove control or model/conversation change
discards an unsent attachment. The adjacent Latest saved OBS log and Previous
saved OBS log actions use the same review/send path without a file dialog.
No background log reading or repair.

**Attach → OBS crash diagnostics…** imports a saved Windows OBS crash
report using the same single-use, removable review path. It sends a distinct
`historical_crash` object rather than an ordinary log report. No raw stack,
addresses, thread names, module filenames, file paths or symbols are sent.


Outside Stagehand, the header's saved-generation-profile shortcut starts/stops
only the owned generation runtime. Configure external loopback server
settings and explicit plugin sharing under Setup → Connections.
Switching views does not implicitly start a model, capture evidence,
or execute an action.


Sight discovery requires a configured tracking receiver exposing
sight_tracking_list_v1; Sound requires a compatible STT, YAMNet, TTS,
or [Micro VAD](docs/MICRO_VAD_INTEROP.md) producer exposing
sound_signal_list_v1. Discovery is metadata, not proof
of live observations or model readiness. Perception is explicitly enabled,
bounded in memory, and never automatically stored or submitted.

## Build and verification

Soma is a dedicated native dock plugin derived from Loam OBS starter
`4d5db92e1dc5cbf63d683331fe2a683bf6aa0a28`. Unused media demos, generator, shaders and
feature-matrix tests are not distributed. Shared SDK, packaging,
logging and validation contracts remain. Requires CMake, a matching
libobs/obs-frontend-api SDK, Qt6 Widgets and Network, and a C/C++ toolchain.
No model SDK or weights are needed to compile.

    cmake --preset ubuntu-x86_64 -DENABLE_TESTS=ON
    cmake --build --preset ubuntu-x86_64 --parallel 2
    xvfb-run -a ctest --test-dir build_x86_64 --output-on-failure --no-tests=error
    cmake --install build_x86_64 --prefix "$PWD/build_x86_64/stage"

The ordinary build includes `soma-cli` (`SOMA_BUILD_CLI=ON` by default;
pass `-DSOMA_BUILD_CLI=OFF` to omit it). `STARTER_SHARED_PACKAGE=ON`
excludes it from shared OBS module packages. Install the standalone CLI
from its separate build as described in [Soma CLI](docs/SOMA_CLI.md).
The private stage does not install into the live OBS profile.

| Qualification | Evidence |
| --- | --- |
| Linux test inventory | 31 registered in the default full Linux test configuration (30 native/module tests plus `soma-cli`); 30 with the CLI disabled |
| Linux native tests | 31/31 at the [unified source qualification](docs/VERIFICATION.md#unified-source-qualification); 29/29 at the [CLI-inclusive native and staged-package checkpoint](docs/VERIFICATION.md#cli-inclusive-native-and-staged-package-qualification); 28/28 at the recorded native checkpoint (see [installed unified-runtime qualification](docs/VERIFICATION.md#installed-unified-runtime-qualification)); 22/22 at the earlier [native MCP checkpoint](docs/VERIFICATION.md#native-mcp-local-client) |
| Shared CI adapter / buildspec | 7/7 and 3/3 |
| Dedicated source/package checks | 2/2 layout, 1/1 CPack privacy, 7/7 dependency cache |
| Module loading | Real libobs, staged binary |
| Local generation | Existing Bonsai 2B, llama-prism, authenticated loopback; CPU, real streaming, and managed GPU-enabled process |
| Memory and RAG | Chimera 0.9.0 + Nomic embeddings; persistence and document-to-answer test |
| Agents | Actual Chimera/Nomic separate collections and authenticated Bonsai 2B recall answers; isolated OBS desktop recall, scene and audience signal fixtures; real Sight detection-loss/recovery and Sound YAMNet class transitions through the agent gate, actual final transcript reads; real Chatterino bridge and real Sight/Sound event-to-Qwen 3.5 4B responses |
| Assistant | Real Bonsai 2B mute proposal applied to a synthetic libobs input; isolated OBS desktop two-step scene switch and item visibility workflow with deterministic child |
| Inspect | Actual Bonsai 2B correctly interpreted a muted fixture; real OBS desktop inspection/review, visual position and diagnostics lifecycle fixture |
| Request dispatch | Delayed fixture and real isolated OBS desktop: manual/peer priority, stale suggestion suppression, Linux audio-pressure retirement |
| Shared GPU admission | Cross-process contention, CPU independence, audio pressure, release, actual RTX 2070 SUPER Bonsai response |
| Managed embeddings | Existing Nomic Embed Text GGUF through llama-prism, 768 dimensions |
| Creative delegation | Actual Piper audio, two distinct Sight CPU image renders and Stable Audio 3 CUDA music playback; isolated desktop confirmation fixtures |
| Shared provider | Real authenticated Bonsai response |
| Desktop integration | Isolated OBS 32.2.0, actual Soma and HyperShader modules, deterministic HTTP fixture and private native compiler |

These results do not establish live camera/microphone or authenticated chat
qualification, concurrent GPU performance, model-authored shader quality, visual
correctness or Windows/macOS support. See [qualification details](docs/VERIFICATION.md).

Read [architecture](docs/SOMA_ARCHITECTURE.md), [native inference ABI](docs/SYNAPSE_INFERENCE_V1.md),
[settings ledger ABI](docs/SOMA_SETTINGS_LEDGER_V1.md),
and the [engineering guide](docs/ENGINEERING_GUIDE.md)
and [skills](skills/README.md). Combined distribution: GPL-3.0; original
starter source grants remain intact.

## Standalone Soma CLI

Build or run the optional Qt Core/Network-only command-line interface
without the OBS SDK or dock. It supports headless store management,
validated dry runs, saved diagnostics, overlay URL composition and
explicit loopback model chat / MCP discovery. The CLI never executes
OBS actions. See [Soma CLI usage and robot-mode contract](docs/SOMA_CLI.md).
The CLI has its own install target outside the shared OBS package.

In **Context & Tools → Inspect**, **Capture settings baseline** stores a redacted
local settings snapshot. **Check settings drift** compares the live state with
the last passing canary, not an unverified capture. The CLI ledger commands
inspect, validate, capture and compare these snapshots without starting or
stopping a recording. See the [settings ledger ABI](docs/SOMA_SETTINGS_LEDGER_V1.md).

For local diagnostics, add `--metrics` to `soma-cli server chat` to see
elapsed milliseconds and any server-reported token counts, decode rate,
or draft acceptance. Works with or without `--stream`. Streaming JSON
keeps metrics in the final result; human output puts metrics on stderr.

## Local language inference

Start a compatible llama.cpp server outside OBS using an existing model:

    llama-server --host 127.0.0.1 --port 8080 -m /path/to/model.gguf --alias soma --api-key-file /path/to/private-key-file

Use a private key and restrict the server to loopback; do not expose the port
to the LAN. In the Soma dock enter the port, model alias, key and prompt.
Generate submits a single bounded chat request (1–2048 output tokens,
default 256). Stream response explicitly selects the SSE transport.
Cancel aborts the client
request, not a guarantee of immediate server-side computation cancellation.
No automatic connection, downloads, proxy, redirects or cloud fallback.
The API key is held in the widget and, when sharing is enabled, in the
plugin-owned session runtime; it is not persisted or intentionally logged.

Soma intentionally keeps the model in a separate process to isolate GPU
allocations and failures from OBS. The first smoke test used an existing
llama.cpp-derived Prism runtime and a local Bonsai 2B ternary GGUF on CPU
(10.89 generated tokens/s; 130 tokens, 12.9 s total; response Hello!).
Authenticated real inference and the shared provider have since passed.
See [Gemma 4 runtime and tuning options](#gemma-4-runtime-and-tuning-options)
for qualified upstream runtime/model combinations. GPU performance depends
on the runtime and workload. The managed path supports explicit local loading
and SSE streaming. Compatible managed models can draft [reviewed native
function calls](#native-reviewed-function-calls) in Assistant.

Chimera (https://github.com/shakfu/chimera) is a potential optional backend
and reference for shared GGML, SQLite and sqlite-vec/RAG. Its OpenAI-style
chat endpoint is a candidate for the same adapter; compatibility has not
been tested. Do not duplicate Sight and Sound's modality implementations.

Chimera memory retrieval passes real CPU CLI/HTTP and persistence
qualification on release 0.9.0, while its generation path is blocked by
an ISA mismatch. See [qualification findings](docs/CHIMERA_QUALIFICATION.md).
The optional qualification script does not install a runtime or use
real user observations.

## Assistant: reviewed OBS actions

Start a managed generation model in Models, or configure an already-running
OpenAI-compatible loopback server in Setup → Connections, then open
Assistant and select its provider. Managed local model remains the default.
External model from Connections reuses the exact port, model ID and
optional key without enabling plugin sharing or launching a managed
process. For example, choose Ollama's 11434 preset, discover installed
models and explicitly select one. The external server controls its own
model loading, resource use and routing; Soma sends only to 127.0.0.1,
does not download models, and never retries on another provider.
Both JSON and native function-call proposal modes are available;
native function calls require a compatible model/server, not an API key.
External proposals allow 1536 completion tokens (2048 for workflows) to
accommodate server-counted reasoning tokens; truncated native tool calls
remain invalid. No automatic retry or reasoning-mode change.
Changing the provider, port, model ID or key retires pending external
proposals and reviewed context. Inspect available tools and targets shows
the current bounded catalog locally.
Enter a request and click Propose action. The selected local model receives
the question and a bounded catalog of eligible public targets and their
current action state, identified by short catalog IDs. No memory, API keys
or raw source settings are included. Perception is excluded by default.

To include recent selected Sight/Sound observations (including a transcript
only if that endpoint was explicitly selected), start the existing Perception
session, enable Include selected perception summaries in Assistant and
choose Review context before proposing. Inspect the frozen question,
catalog, guidance and observations, then click Propose action before the
oldest included observation reaches 15 seconds of local receipt age.
No new capture, model load or memory write occurs. Both native function
and JSON proposal modes use the reviewed context as untrusted evidence,
not instructions. Changes to the subscription, question, proposal mode,
model or skills invalidate the prepared input. Subscription revocation
also retires pending contextual proposals. A proposed action still
requires separate confirmation and fresh native target validation;
observations are not continuous proof of the current state.

The assistant accepts one JSON proposal by default, or up to four independent action objects when Allow a workflow is selected. The allowlist is:

- set_current_program_scene: existing program scene, outside Studio Mode.
- set_input_mute: true = muted, false = unmuted.
- set_input_volume: linear multiplier from 0 to 1 (no gain above unity).
- set_scene_item_enabled: top-level non-group scene item, true = visible.
- set_source_filter_enabled: attached filter on a public input or listed scene, true = enabled.
- set_scene_item_transform: reviewed position, scale, rotation, alignment anchor or crop on an [eligible scene item](#reviewed-native-scene-composition).

A proposal is not execution. The review displays the concrete target and
change; Confirm and apply is a distinct, single-use action with a 30-second
deadline. Discarding a proposal or replacing the question after review
carries the rejected validated actions and prior question as bounded,
untrusted revision context into the next proposal request within the same
mode/provider context. Unsupported, malformed, no-op and stale proposals are rejected.
Targets are resolved by UUID and live inventory. Scene items additionally
require their owning scene and exact item ID; filters require their
attached parent and filter UUID. Each reviewed state is rechecked before
mutation. Duplicate source instances are distinct targets. Scene-collection
changes and selected-provider replacement invalidate review. Readback is
reported separately from submission, with no automatic retry.

Discard invalidates the pending proposal/result; an in-flight model
request may continue until transport completion. The model cannot
execute arbitrary native commands, delete sources or start/stop outputs.
Workflow mode shows the remaining ordered changes and requires a separate
confirmation for each. All remaining steps must match their captured
state before any next step is applied. Duplicate property operations,
multiple scene switches, invalid steps and no-ops are refused. A stale
or unverified step stops the rest; previous verified changes are not
rolled back. Session-only receipts report per-step outcomes. This is not
a transaction, and a verified enabled/visible property is not proof of
rendered pixels or filter processing.

Scene/group traversal is limited to top-level non-group items in listed
scenes; scene switching and scene-item discovery are disabled in Studio
Mode. Nested filters are not supported. Model proposals need confirmation;
[scene-entry automation](#scene-entry-automation) is a separate, explicitly
armed path for saved recipes. The model can misunderstand intent, so review
the actual change, particularly for live output. See [Stagehand parity](docs/STAGEHAND_PARITY.md)
for the remaining migration scope.

## Inspect: read-only OBS understanding

Open Inspect and Discover public sources. Select a source, scene or
attached filter, then Inspect selected. The snapshot includes source
type, enabled/active/showing state, video dimensions, audio mute,
linear volume, audio track mask, sync offset in nanoseconds and
monitoring enum. Attached filters include enumeration indices and
a selected filter's immediate target. Scene/group items and reverse
source placements include owner/root identities, local item ID,
group path, visibility, enclosing group visibility and lock state.
Video placements include owner-local position, scale, rotation,
bounds, alignment and crop when a video context and source dimensions
are available. They are not flattened canvas coordinates or proof
of on-air visibility. Nested scene references are direct edges;
the inspector does not recursively expand the nested scene graph.

Direct root-scene video placements also include canvas coverage: the
fraction of the native OBS selection quadrilateral lying inside the base
canvas, classified as inside, partly outside, outside or degenerate.
The calculation accounts for the native transformed box, including
rotation, rather than comparing axis-aligned bounds. Group boxes and
group-local placements report unknown; audio-only sources report not
video. This is framing evidence even for hidden placements, not visible
pixel area, alpha, occlusion, or a claim that an intentional off-canvas
composition is incorrect. No frame capture, model request or scene
mutation is required.

Declared visible property descriptors include numeric limits and
choice count/format, not choice labels or values. No raw source
settings, encoder secrets, service settings, list values or file-path
values are read. Password and hidden descriptors are skipped.
Property labels are provider-defined data; review them before sending.

For an attached Retro Effects filter, Inspect optionally reads the provider's
version-1 `retro_get_telemetry` procedure. The snapshot includes action state,
VHS transport or codec keyframe confirmation when relevant, and an optional
codec/CPU diffusion worker sample. The monitor displays sampled job counts,
drops, errors, queue occupancy, last processing time and relevant bitrate or
stale-result counts. These are per-worker observations, not host-wide
performance attribution or a guarantee of freshness. No arbitrary provider
JSON is forwarded: only bounded, typed, known fields are projected. An older
Retro Effects build without the procedure remains inspectable without those
diagnostics. This read-only integration does not execute filter actions.


The frontend supplies program scene, Studio Mode and active
stream/record/replay/virtual-camera flags. Inspect also includes
configured and active FPS, average render time, canvas/output size,
render lag and video skipped-frame totals, sample rate, and available
active stream/record output counters. Live OBS diagnostics is a
session-only opt-in, sampling once per second while Inspect is
visible. Hiding it or changing scene collections switches monitoring
off. The monitor displays host render/video deltas between valid adjacent
samples, using measured elapsed time and resetting the baseline on
a long sampling gap, configuration change or backwards counter.
Stream/record output counters remain cumulative. No per-source
attribution, bandwidth, GPU utilization or proof of output health.

Selected-source diagnostics optionally read documented Sight inference,
Sound STT/YAMNet/audio-processing/creative, and Streaming Media Source
playback/audio-health procedures. Missing contracts are explicit.
Only allowlisted phase/health/status labels, typed bounded counters,
and relevant booleans enter the display or reviewed snapshot. No
transcript text, arbitrary error strings, model paths or prompts are
included. STT transcript availability is distinct from model readiness.
A provider-reported slow inference is not proof of a stall. A decoder
phase without a fresh sample is unknown. Compatible Streaming Media providers also expose sampled buffering episode counts and durations for the current playback epoch; unavailable or stale data is not zero, and these observations do not measure network throughput. No model request, recovery
action or property enumeration occurs on the live timer.

**Capture production preflight** provides a model-free, point-in-time
broadcast checklist without selecting a source. It reads the current
program scene, Studio Mode, stream/record/replay/virtual-camera activity,
available stream and recording output counters, canvas/output dimensions,
configured and observed FPS, average render time versus the configured
frame budget, sample rate and up to 64 public audio inputs (mute and
linear gain). Missing values are reported as unknown, not inactive.
The existing summary and exact JSON views show the same captured data;
nothing starts, stops, changes or sends a model request. Hiding Inspect,
changing its selection or resetting the scene collection clears the
report. This is not a readiness certification: preview content, audio
routing/audibility, disk space, encoder configuration and network delivery
require their own checks. No source settings, secrets or file paths are read.

Choose **Whole production** (the first target entry) to ask about the
entire production instead of one source. Enter a question such as
"Why are frames lagging?", choose Prepare question and review the
fresh captured preflight and exact request before submitting. The model
receives the bounded broadcast snapshot and public audio inventory, plus
explicitly attached historical log findings (if any);
it is asked to distinguish measurements, possible causes and missing
checks. This does not diagnose a specific encoder or establish readiness,
and no action tools are attached. The model-free preflight button is
still available independently.

**Paste OBS log…** analyzes up to 262,144 characters of a historical OBS
log excerpt locally. The nine fixed diagnostic categories recognize selected
module, encoder, audio-device, graphics, connection, source, write, shutdown
and allocation failure signatures in timestamped lines. The summary includes
matching-line counts, the first pasted line number and suggested checks. No
raw log line, path, module name or credential is copied into the findings.
A match is a heuristic observation, not proof of a specific cause; zero
matches do not establish health. The findings are included in whole-production
preflight and reviewed questions until **Clear log**, leaving Inspect, or
resetting the scene collection. The source-level inspection path does not
include them. No log is read automatically, no report is uploaded and no
settings or outputs are changed. Some diagnostic signatures were adapted
from [OBS Helper](https://github.com/YYRMMAYO/OBS_Helper_Plugin) under the
[MIT license](data/third-party/OBS-Helper-LICENSE.txt).

**Open log…** explicitly selects a regular local log file (up to 1 MiB
encoded and 262,144 decoded characters). The picker starts in the host's logs folder when resolved from its module
configuration path. **Latest saved log** and **Previous saved log** select the
first and second most recent valid OBS session filenames respectively, not
file modification dates. Only an explicit click reads the selected file;
no log is monitored in the background. The public frontend API does not
identify the active log file, so these are on-disk selections, not verified
running-session identity. Missing/oversized logs or an unknown config layout
do not silently fall back to another profile; manual selection remains available.
Both paste and file import recognize OBS output-stop rendering lag and
connection-drop summaries, and video-stop encoding-lag summaries. For each
category the highest reported percentage retains its associated count, line
number and number of matching summaries; encoding also retains its explicit
total frame count. Multiple outputs/sessions are not summed. Inconsistent
recognized numeric reports are ignored and counted. Missing metrics are not
zero; historical observations do not establish a present bottleneck. The
selected filename, output names and raw text do not enter the report.

Whole-production preflight and reviewed whole-production questions also
capture recording filesystem health through OBS's public frontend APIs:
configured destination existence/type, reported writability, available and
total volume bytes when available, and last recording file existence,
byte size, reported readability and a recognized extension. Last-file checks
are deferred while recording is active. Nothing is created, opened for media
decoding, written, repaired, or started; filenames and paths are excluded.
Unknown/missing/empty are distinct states. This is metadata only, not a
write test, container validation, playback verification or proof of a completed
recording. Capture is explicit; the live performance monitor does not query
the filesystem. Slow or remote storage may still delay the explicit capture.

**Probe last recording** uses the latest recording path supplied by OBS;
**Probe file…** selects a completed recording explicitly. Both use an
optional locally installed `ffprobe` on the executable search path, with
file-only protocol and selected demuxers (MKV/WebM, MP4/MOV, FLV, TS).
A single asynchronous child process has a 15-second deadline and 64 KiB
retained JSON limit. The report includes recognized container, reported
duration, stream counts, known codec names, dimensions and audio channel
counts. Missing duration remains unknown. Probe failures do not prove
corruption. Neither tags, paths nor raw errors enter the report. File size
and modification time are checked before/after probing, not a content hash.
The result describes that selected file at capture time, not necessarily
the current last recording; it is shown independently of filesystem health
in reviewed whole-production snapshots. **Cancel probe / Clear probe**,
leaving Inspect, collection reset or starting a recording retires it.
No automatic probing, media repair, recording or model submission. Header
inspection is not a full decode, playback check or proof of complete media.
Local filesystem metadata can still block on slow or mounted storage.

**Open crash report…** reads a saved OBS Windows text crash report
(up to 1 MiB encoded / 262,144 decoded characters) after explicit selection.
The parser recognizes the exception header, libobs version marker, reported
fault location and explicitly marked crashed thread. It classifies only known
exception/component categories, counts recognized stack rows, and ignores
other threads. Unknown modules stay unknown; stack presence is not culpability.
The report replaces the selected historical log in Inspect and is included
under `historical_crash` in whole-production review until cleared or retired.
Linux core dumps and macOS crash reports are not supported. No automatic
crash collection, raw report upload, or repair. See the public OBS report
format example in [OBS issue #3542](https://github.com/obsproject/obs-studio/issues/3542).

No model is needed for inspection itself.
To ask a question, choose the managed model or **External model from
Connections**, enter the question and Prepare question. Review the exact
captured request and send within 30 seconds. The external choice reuses
the existing session-only loopback port, model ID and optional key.
Editing the question, changing the target, provider or selected model
configuration, hiding the tab or changing scene collections retires the review. A renamed, detached or removed
target is refused. An already submitted request may finish locally;
discarded replies do not update the view. The snapshot is point-in-time,
not continuously refreshed, and cannot establish subsequent render
or output health.

The catalog is capped at 128 public targets; each snapshot includes
up to 64 attached filters, scene/group items, reverse placements and
property descriptors, with depth-four group traversal and a 512-item
visit budget per walk; reverse discovery is limited to 128 roots.
Nonpublic items are omitted. Partial snapshots are marked and large
model prompts are refused at the existing 12000-byte budget. The provider's native get_properties
implementation runs when explicitly requested; Soma itself invokes
no property-modified/button callback or source update. Read-only
answers are not actions or guaranteed accurate interpretations;
use Assistant separately for supported reviewed changes.

## Agents: personalities, semantic memory and event suggestions

Select New assistant, enter a name, role/personality, and any approved
long-term notes, then Save profile. Choose an existing profile to edit
or chat. Profiles have stable UUIDs and are stored in the module's
agent-profiles.json, separate from model profiles. Up to 16 profiles,
128-byte names, 4096-byte personalities and 8192-byte notes; saved notes
are plaintext local configuration, not encrypted or a security boundary.
Avoid credentials or sensitive information. Writes are atomic, guarded
against cooperating concurrent edits, and invalid files are preserved
rather than overwritten. Delete requires confirmation.

Start a compatible managed chat model in Models or configure an existing
OpenAI-compatible loopback model in Connections. In Agents, choose the
provider, select a saved agent and Send. Explicit external selection
supports foreground conversation and reviewed recall using the existing
Connections settings. Automatic scene, perception, music and audience
suggestions remain managed-only because the external server does not
provide the managed runtime's resource admission. Switching providers or
editing its selected configuration clears the temporary conversation and
recall, retires pending replies and disarms suggestions. Saved profiles
are unchanged. The personality and approved notes are included in the system
message, with up to four recent complete user/assistant turn pairs and
the new user message. Conversation input is bounded to 2048 UTF-8 bytes,
context to a conservative byte budget (not a tokenizer guarantee).
Older pairs drop out of the model context. The displayed conversation is
temporary and is not automatically saved. Selection, editing, clearing,
model changes and collection changes retire the conversation; unsaved
profile edits require confirmation when switching or reloading.
Use the no-thinking managed setting for small reasoning models if
the response budget otherwise yields no final text.

### Agent semantic recall

Configure the existing authenticated local Chimera endpoint in Memory.
In Agents, select a saved profile and expand Semantic memory. Each
agent uses a collection named agent-<profile UUID>, independent of its
display name and of the general Memory tab's collection selection.
Create the collection explicitly, then enter and index approved notes.
Each note receives a unique agent-scoped source URI. There is no
automatic conversation, observation or chat ingestion.

To consult these notes, enable Use reviewed recall, enter a question,
and Prepare recall. The local hybrid search returns at most five hits;
foreign or malformed provenance rejects the entire response. Review
the exact recalled user message, then Send within 60 seconds. A
question, profile, model or endpoint change, hidden tab, new write or
consumed review invalidates the prepared message. Recall is not
silently bypassed on failure; disable it to ask without memory.
The preview includes retrieved notes as data rather than system
instructions. Oversized context is refused, not silently truncated.
The existing temporary turn history is retained, but raw retrieved
notes are not copied into it.

UUID routing and provenance checks prevent accidental cross-agent
mixing, not unauthorized access by another client of the same database.
Collections are not encrypted by Soma. Deleting an agent profile leaves
its external vector collection intact; manage those documents separately
through the memory provider. A cancelled or failed submitted write can
have completed remotely on the local server; inspect before retrying.

### Scene and sensory suggestions

Scene, sensory and musical structure suggestions are off by default, session-only, and active
only while Agents is visible. Scene suggestions baseline the current
program scene, then react to changed scene labels (excluding Studio
Mode). Sensory suggestions sample the existing explicitly selected
Perception endpoints; they do not start a new model or subscription.
They baseline the newest fresh tracking or sound-class summaries,
ignore confidence-only jitter, and react to changed summaries.
Transcript text is excluded. Provider observations are data, not
instructions or identity/emotion evidence.

**Musical structure suggestions** (optional Timeline integration):
Enable **Suggest on musical structure changes** to read the optional
Timeline `timeline_music_intent_v1` snapshot on the Agents GUI timer.
Four structural lanes are eligible: chorus power, breakdown relief,
transition fill and silence tension. Beat, accent, vocal-phrase and
lyric lanes do not trigger inference. An unlatched lane triggers at
a normalized level of 0.65 or higher and releases at 0.15 or below.
Initial, stale, paused or discontinuous observations re-establish a
baseline without replaying backlog. Pending musical suggestions expire
after three seconds, yield to foreground and non-music suggestions,
and require the managed provider. No raw audio or lyrics are sent.

Scene, sensory, audience and musical structure inputs share a
latest-only pending suggestion slot and at most one admission per
15 seconds. Pending expiry is 30 seconds for non-music events and
three seconds for music. A
perception revision change retires queued/in-flight suggestions and
re-baselines. Suggestions use the saved persona and approved notes,
not semantic recall or the temporary conversation. They share the
managed lane, never interrupt foreground requests, never execute actions,
and do not write memory. Hiding the tab or changing the profile,
collection or model retires the suggestions. No autonomous tool
dispatch, background scheduler, automatic stream-chat indexing or per-agent
database access control is implied.

### Inference priority and broadcast pressure

Automatic suggestions use a distinct low-priority admission path
with a maximum of 128 generated tokens. Valid interactive requests
(including streaming and explicitly authorized peer requests) retire
an active suggestion before submitting their own request. Invalid
requests do not retire suggestions. Competing foreground requests are
still refused: there is no hidden foreground queue or extra model
instance. Cancellation retires the local response and aborts its HTTP
transport; it does not prove that the server or GPU kernel has stopped.
The Agents view displays current inference admission state.

Automatic requests on either CPU or GPU also defer when OBS reports an
average render time of at least 90% of the configured video frame period.
The existing 250 ms suggestion poll retires an active automatic request
when that pressure is observed. Missing or zero video timing does not
invent a pressure signal. Agents displays the reason; manual and peer
inference retain their existing priority. This threshold is provisional:
OBS average rendering time is not instantaneous GPU utilization, audio
latency or encoder headroom. The cancellation caveat above still applies.

On Linux, automatic requests for a managed GPU model also check the
shared audio-pressure lease used by Sound and Sight. They defer while
pressure is active or the lock is unavailable, and an active automatic
request is retired when pressure is observed on a 250 ms control-thread
poll. GPU suggestions also observe the existing shared cold-initialization lock.
They defer or retire when another model is loading or the lock is unavailable.
The observer releases immediately; this is not a reservation.
CPU suggestions do not consult either GPU lease. Foreground requests
retain explicit priority; this is cooperative admission, not real-time
GPU preemption, VRAM reservation or a latency guarantee. The existing
15-second suggestion cadence and event-specific pending expiry still apply.
Hiding Agents and changing its event scope retire suggestions only.
No additional provider model, background thread, network connection or
automatic CPU fallback is introduced.

### Audience suggestions (optional Chatterino bridge)

Enable native event sharing for an explicitly shared room in the
Chatterino OBS plugin. In Agents, select a saved profile, expand
Audience events, choose Twitch or Kick and enter the exact shared
channel. Enable listening while the Agents tab is visible. No new
chat connection, token, HTTP server, Node companion or write/action
signal is used. Missing providers simply deliver no events; listening
does not prove provider health.

The listener accepts bounded live Chatbus-format events from the
existing chatterino7_chat_event_v1 native signal for the selected
platform/room. It supports ordinary messages, subscriptions, gifts,
cheers, raids, follows and reward redemptions where emitted by the
provider. Message text is excluded from inference by default; a
separate explicit checkbox permits up to 1024 UTF-8 bytes of public
message text. Sender identity, raw metadata and emotes are not passed
to the model. The callback briefly copies the bounded native payload
into a one-slot mailbox even in metadata-only mode. No disk history,
memory indexing, replay, automatic chat send or tool execution.

Recent IDs are deduplicated within a bounded session cache. Moderation
controls invalidate pending and in-flight suggestions conservatively;
this cannot undo an already submitted inference. The audience path
shares the existing suggestion lane, latest-only pending slot and
cooldown. Changing scope or text permission revokes listening;
hiding the tab, profile/model/collection changes and shutdown retire
it. This is optional cooperative native interop, not a security
boundary between loaded plugins. Actual Chatterino Channel/ChatBridge to Soma inbox and local agent
model verified using isolated synthetic chat messages, without provider
login. Live authenticated Twitch/Kick delivery remains unqualified.

## Create: highlights

For a conversational editing plan, choose **Attach → Saved highlights**
in Stagehand. This attaches a frozen snapshot of up to eight checked clips
(or the latest eight if none are checked). Ask Soma to suggest a
montage order or answer questions about the notes. Only filenames,
operator notes, save times and availability are sent to the selected
local model, not the recording contents or file paths. A valid ordered
selection appears as an inline plan with **Save montage…**. The user
chooses the output filename; the existing local renderer checks
current clip identity, stream compatibility and destination space
before stream-copying whole clips. No inference-generated paths,
automatic export, cuts, content analysis or re-encoding. Changed or
missing clips invalidate the plan; reattach to refresh.

Open **Create → Highlights** to save an active OBS replay buffer, keep a
persistent local journal of completed clips, annotate them and export a local JSON
manifest. Native replay saves also appear in the journal. No new recording
engine, automatic recording or publishing. Notes survive restarting OBS.
Tick compatible clips to assemble a local MKV montage without re-encoding.
See [replay highlights and qualification](docs/HIGHLIGHTS.md).

## Create: optional creative delegation

Refresh creative destinations, then select an existing public Sound TTS,
Sight image generator or Sound audio diffusion source. No destination is selected automatically.
Sound must expose the local-only procedure extension documented
in its sound-signal-interop-v1.md, active and enabled, configured for
Other plugin input and a local backend. Older providers and cloud routes
are explicitly unavailable; there is no fallback to cloud-capable enqueue.

Type a phrase or optionally draft speech using the selected managed
model or External model from Connections. The same provider choice
also drafts image and music/SFX prompts. External text inference does
not change the actual Sight/Sound generation backend, automatically
submit media, start a managed process or enable shared inference.
Provider changes retire in-flight drafts while preserving editor text
and existing submission receipts.
The draft is editable and only Send reviewed speech locally submits it.
An accepted draft cannot be sent again without editing it. Source-wide
completed/failed counters are displayed separately from admission;
they are not proof that a particular message was played. Sound owns
voices, models, queues and cancellation on backend changes.

For image or music/SFX generation, enable Allow one-shot prompts from
other native plugins on a compatible updated provider source, select it,
and type or draft a prompt. Review the exact text and confirm generation.
The provider snapshots its configured model and controls, substitutes only
the job's primary prompt, and refuses busy or unavailable destinations.
Sight's external route requires one-shot mode without frame export or
active feedback guidance. The saved OBS prompt remains unchanged.
Plain UTF-8 prompt budgets are 8192 bytes for Sight and 7500 for Sound;
angle-bracket tags are refused. No model downloads or automatic provider
fallback. Selection changes clear the draft.

Sight's existing generator start/restart and stop source actions remain
available independently. Sound music/SFX uses the existing Stable Audio 3
source and its configured variant/duration. The source status display and
admission request ID are not per-request completion receipts. No autonomous
creative dispatch or shared VRAM reservation yet. Scene collection changes
clear creative selection and draft. See provider repositories for the
versioned route/submit procedures.

### Native HyperDSP graph composer

In **Create → Audio graphs**, select an existing enabled HyperDSP Graph
filter, then load its current graph. Read the installed HyperDSP effect
catalog (the matching packaged `hyperdsp-effects` executable) or import
its `--format native --json` export. Select up to eight eligible native
effects/utilities and describe the desired sound. Compose with the
selected managed model or External model from Connections, or edit the draft directly.
The graph review lists node names, parameter values, inputs and output.
Validation uses HyperDSP's actual `hyperdsp_graph_apply_v1` procedure
without changing live audio. Apply is separate, requires the validated
unchanged draft and target settings, and checks the provider's readback.

This first composer replaces the complete static schema-1 graph. It
does not preserve existing macros/routes or author external/LADSPA nodes;
use HyperDSP's own builder for those. Missing providers, model failures,
changed targets, collection changes and rejected drafts cannot silently
apply a different graph. The existing loopback Connections configuration
is reused for external drafts; no new runtime or cloud fallback. See [verification](docs/VERIFICATION.md#hyperdsp-graph-authoring).

### Native Framerot instrument composer

In **Create → Datamosh**, select an enabled Framerot filter already in
Instrument mode and load its settings. Describe a datamosh look with
the selected managed model or External model from Connections, then review the proposed control changes.
The provider supplies its own typed schema, current values and validation
rules. Validate and Apply are distinct; a changed draft, collection or
target invalidates the prior review. Only the changed instrument effect
controls are applied; codec format, mix, alpha and audio routing are
preserved. The JSON draft remains editable. Older Framerot builds
without the authoring procedure are not available as targets.
See [verification](docs/VERIFICATION.md#framerot-instrument-authoring).

## Managed local models

On first browse, the model and projector pickers open the writable OBS plugin configuration `models/` folder; the server executable picker opens `runtimes/`. Existing selections and saved profiles are preserved. No weights are installed automatically.

In Models, select a trusted local llama-server executable and an existing
GGUF file, choose the GPU layer count (0 = CPU), context length and CPU
thread count, select Generation or Embeddings, then Start local model.
Soma starts one owned child process per role
on an available loopback port with a generated per-session authentication
key file. The server receives explicit resource flags, and inherited
LLAMA_ARG_* variables are removed. No model download or shell invocation
takes place. The optional Disable reasoning checkbox uses explicit
llama-server reasoning flags, which require a compatible binary.

After authenticated model discovery succeeds, select Use managed model in
Generate. Streaming and ordinary requests use the live session target;
the key is never copied into visible fields. To let HyperShader use it,
also enable and apply shared inference. Stop or unexpected child exit
invalidates the managed target and revokes managed peer access. Restart
requires explicit Start and a new shared-inference opt-in. The runtime
owns the server across dock destruction; plugin shutdown stops it.
Named profiles may be saved, loaded, deleted and reloaded explicitly.
They store executable/model paths, role and resource settings in
model-profiles.json under the OBS module configuration directory.
The file is versioned, bounded to 32 profiles and written atomically;
a corrupt file or stale writer is refused rather than silently
overwritten. No API keys, prompts, sharing permission or auto-start
flags are saved. Loading a profile never starts a server. Generation
and Embeddings keep separate unsaved form drafts within the view;
switching roles never implicitly copies paths or resource settings.
Browse controls are disabled for the running role. Save explicitly
to retain changes across sessions.

The Models setup page offers a PATH shortcut for a discovered trusted
llama-server (explicit selection only), CPU-only / all-layer GPU offload
(999 requested layers) / custom-layer presets, and collapsible advanced
runtime settings. Find GGUF checks up to 2,048 entries in an explicitly
selected non-recursive directory, returning up to 128 readable .gguf
candidates with matching magic bytes. The visible list shows filename and
individual file size, hides later split-file shards and separates likely
projectors and MTP drafters using filename hints. A unique normalized
filename-family match is offered as a companion; choosing it explicitly
fills an empty field, never replaces an existing choice or starts a model.
The file categories and matches are not model-architecture validation.
The scan is synchronous and intended for a local directory. Manual paths
remain supported for models with unusual names. The page explains the
existing Connections and model-free saved-workflow routes, with direct
navigation buttons. Opening saved workflows expands the Assistant panel;
it does not prepare, arm or execute a workflow. Explicitly loading a
saved profile remembers its name for its role. The quick generation
selector also remembers a profile when its explicit start is accepted,
and restores that selection on dock creation without starting the model.
Use Load last-used profile for this role to restore settings explicitly.
References are optional fields in the existing atomic profile file and
are retired on removal or role changes. Manual unsaved configurations
are not remembered as named profiles.

Setup → Connections has llama-server (8080), Ollama (11434) and custom
loopback port presets. Discover local models explicitly issues GET
/v1/models at 127.0.0.1 using the optional current API key, with no
proxy or redirects. Select a returned model ID and click Use selected
model, or enter it manually. Discovery is bounded, asynchronous, and
does not start servers, generate, load weights, download models or grant
plugin sharing. **Test model** separately sends one short prompt to confirm
a text reply without exposing OBS data or enabling sharing. Editing the
port, key, model, or mode cancels the test and clears its result.
Port/key/managed-mode changes retire the catalog; changing
preset ports also clears the previous model ID and API key. The existing
managed/external selection and explicit peer-sharing controls remain
independent. The shared nonstreaming JSON transport distinguishes
authentication, missing endpoint, connection refusal, timeout, redirect
and response-size errors without displaying remote error bodies. Streaming
and managed-server health have separate transports.

Generation and embedding servers may coexist. Soma refuses a second
managed server requesting nonzero GPU layers until the first is stopped.
It does not automatically evict, move or downgrade a model. This gate
only covers Soma-owned servers, not other plugins or processes.

On Linux, both managed roles also use the same cold initialization
lease as Sight and Sound (lll-gpu-init-v1.lock in the private per-user
runtime directory). A nonzero GPU request is refused while another
participant holds the lock or audio pressure is active at admission.
Retry explicitly; uncalibrated zero-layer starts do not consult the lease.
A matching calibrated GPU allocation participates even with zero requested
GPU layers. The initialization
lease is held until authenticated model readiness or child exit,
including startup failure and cancellation. The audio-pressure check
is momentary; it does not prevent subsequent audio pressure or
preempt a running model. No automatic fallback, process eviction,
resident-memory reservation, or steady-state scheduler. Other OSes
retain the existing within-Soma admission behavior.

For non-streamed managed text requests, Models can display the last
completed request's end-to-end latency, optional server-reported token
counts and decode rate for the current healthy model revision.

**Measured GPU memory calibration:** In Advanced runtime settings,
use **Import measured GPU profile** to import a JSON receipt generated by
`soma-dispatch-test --profile-local SERVER GGUF GPU_LAYERS CONTEXT THREADS`.
This is an explicit pre-stream profiling command that starts a local
model and runs three bounded text requests; ordinary tests and the plugin
do not launch it automatically. Redirect its JSON output to a receipt file.
Calibration requires a matching single-NVIDIA-GPU configuration, text
generation with reasoning disabled, no projector, no MTP draft and the
default image token cap. The binding includes model/runtime file identity,
resource settings, GPU identity, driver and relevant environment fingerprint.
Receipts are stored in `model-cost-profile.json` beside
`model-profiles.json` (up to 32 exact configurations; repeat imports
retain the highest observed allocation).

On Linux, admission checks fresh NVML free memory inside the shared
cold-start lease for a matching calibrated configuration, including
zero requested GPU layers if that configuration has a measured GPU
allocation. Startup is refused when free memory is below the sampled
peak plus 1024 MiB protected broadcast headroom. **Find measured
alternatives** offers compatible calibrated lower-context or lower-offload
settings for the same weights and runtime within the current budget;
loading fields does not start a server. **Clear all GPU calibrations**
removes the saved library after confirmation.

The sampled peak is a lower bound and the headroom is a provisional
admission policy, not a VRAM reservation or proven safety margin.
Unmatched configurations or unavailable capacity data are not covered
by the calibrated-memory gate; existing admission rules still apply.

A GPU layer setting is a request to the selected executable, not a GPU
memory reservation or proof of offload. A compatible GPU-enabled build
and sufficient resources are required. Soma does not silently retry on
CPU or switch providers. Startup has a bounded timeout; process exit
and state are shown without exposing raw server logs. After authenticated
readiness, a bounded /v1/models probe runs every two seconds while
the managed lane is idle. Three failed idle checks withdraw readiness
and revoke the managed peer capability. A later successful authenticated
check restores local availability on the same owned server; sharing
requires explicit reauthorization. No automatic restart or CPU/cloud
fallback. This is endpoint availability, not proof of generation
quality, GPU performance or an active request's progress. Only the directly
owned child is controlled; choose a trustworthy executable which does
not spawn detached workers. See [verification](docs/VERIFICATION.md).

Streaming accepts OpenAI-style text/event-stream responses, displays
incremental content deltas, excludes separate reasoning_content fields,
and requires a valid terminal event and finish reason. A truncated or
malformed stream is an error, not an ordinary successful result.
A length-limited completion can still be partial prose. The same
single-active-generation admission gate covers streaming, ordinary
chat and peer requests; valid foreground requests retire automatic
suggestions first. No automatic streaming fallback.

## Semantic memory workspace

Context & Tools → Memory accepts a local Chimera port (default 9931), API key and
collection name. Create a collection explicitly; Store submits the
entered text and source label to that collection; Search returns up to
five hybrid retrieval hits with their source labels. These operations
never run automatically. Use a dedicated test database until the exact
server build's authentication and browser isolation are qualified.

Select Embeddings in Models to start a separate dedicated GGUF
embedding server with the profile's explicit pooling (Mean, Last token,
or CLS token). Select the mode documented by the embedding model; BitNet
text embeddings use Last token. In Memory, Test managed embedding uses the
entered text and shows the returned dimensionality and first eight values.
This test does not index the text or change Chimera's embedding model.
A different pooling mode changes the local memory space fingerprint. See [BitNet model choices and CPU qualification](docs/BITNET.md). Generation,
standalone embeddings and Chimera memory endpoints remain independent. No keys or document text are persisted by
the dock itself. Stored documents are persisted by the server; cancel
does not guarantee rollback. No collection deletion UI is exposed yet.

To qualify the actual native adapter with an existing Chimera binary
and Nomic Embed Text GGUF:

    python3 scripts/verify-chimera-memory.py --chimera /path/to/chimera \
        --embedding-model /path/to/embedding.gguf \
        --native-client build_x86_64/soma-memory-test

Use explicit authentication for Chimera 0.9.0; its environment-only
key path failed qualification. No live stream data is required.

## Perception workspace

Select an available Sight tracking channel and/or Sound transcript or
classification channel, then explicitly start perception. Synapse reads
the existing v1 procedures once per second on the OBS control thread.
Sight tracking snapshots must be at most 750 ms old; Sound determines
its own availability. The first available sequence is a baseline, not a
new observation. Subsequent sequences populate a bounded local context
window of at most 32 entries, expiring after 30 seconds of local receipt
time. Sequence resets and unavailable channels clear affected context.
Stop and clear, collection changes and plugin shutdown clear the window.
An explicitly started session continues while the dock is hidden or
destroyed; a recreated dock attaches to the existing session.

This is sampled/latest-value delivery, not a complete transcript log or
an inference engine. Sound uses UUID channels; Sight v1 uses configured
channel names, not stable publisher IDs. A reused Sight name cannot
always be distinguished from the original publisher. Do not use this
preview as an agent authorization or recording boundary. No observations
are automatically sent to an LLM, persisted in Chimera, or used to
perform actions. No images, raw microphone audio or raw landmark
coordinates are retained by this context window.

Qualification covers libobs procedure fixtures, Qt lifecycle behavior and
[real Sight/Sound producer checks](docs/VERIFICATION.md#priority-aware-dispatch-and-actual-sensory-to-model-suggestions)
in isolated OBS. The focused [Micro VAD check](docs/MICRO_VAD_INTEROP.md)
uses a real Sound module and a speech fixture; it does not establish live
camera or microphone readiness.

## Context-aware generation

In Generate, optionally select Include recent perception and/or Retrieve
from Memory collection. Configure the local memory endpoint in Memory
and start the desired channels in Perception first. Prepare context
retrieves up to five ranked memory hits for the entered question and/or
samples recent observations. Review the exact prompt preview and press
Generate within 15 seconds. Preparation is not generation; only the
explicit Generate action submits the prepared text. The preview is
single-use, invalidated on relevant configuration changes and perception
reset/disconnect, and never saved by Soma. Selected context must be
available before preparation succeeds. Records exceeding the 12 KiB
UTF-8 prompt budget are omitted whole and omission counts are shown.
This is a byte bound, not a model-specific tokenizer/context limit.

The evidence is labeled untrusted and serialized separately from the
question in JSON; this is not a prompt-injection security boundary.
No tools or OBS actions are triggered by model output.

Real RAG qualification uses the existing Chimera 0.9.0 embedding-only
server and Bonsai 2B llama-prism server, with separate local ports.
The native memory client retrieves a synthetic project codename and
the generation client answers from that context. Set
SOMA_TEST_GENERATION_PORT to the test llama-server port (alias soma-smoke)
when running verify-chimera-memory.py with --native-client. The tested
Bonsai runtime needs explicit --reasoning off --reasoning-budget 0 for
this short-answer fixture: automatic thinking exhausted the current
256-token output cap without a final answer. These options are test
server settings, not silently imposed by Soma. Use a dedicated test
server and synthetic data; production use should configure local
authentication. No additional model download is required.

## Independent Synapse runtime

The native module creates Synapse on the OBS GUI/control thread before
registering the dock. Synapse owns the local generation client, memory
operations and retrieval clients, and the perception subscription timer
and context. Each request lane permits one in-flight operation; there
is no unbounded queue. Destroying the UI cancels its pending network
requests but does not stop an explicitly enabled perception session.
Reopening a recreated dock restores its subscription and recent preview.
Collection changes invalidate sensory context and cancel generation and
retrieval; module shutdown stops polling, clears context and cancels all
requests. No models are automatically loaded, no perception context is automatically
submitted, and cancellation does not guarantee server-side rollback.

Synapse exposes the optional native inference ABI described below. It is
not a headless OBS service and has no persistent agent scheduler. An independent
QCoreApplication test exercises actual authenticated local generation
without constructing a widget:

    SOMA_TEST_GENERATION_KEY=... build_x86_64/soma-runtime-test PORT MODEL_ALIAS

Use an explicitly configured test llama-server; do not include real
credentials in shared logs. The native test suite exercises service
shutdown and view recreation without live OBS or private data.

## Optional shared inference for other OBS plugins

In Setup → Connections, choose a ready managed model or configure an
authenticated local model endpoint, check
Allow other OBS plugins to generate text, and click Apply shared model
settings. This is a session-only opt-in, disabled by default; the key is
not exposed to consumers or persisted. Uncheck to revoke. Changes to
model/port/key revoke the existing permission. Peer requests use the
same configured backend with a 1024-token output cap and cannot run
concurrently with manual chat. No memory, perception, remote fallback,
or automatic OBS actions are included in peer requests.

HyperShader's Generate with Soma button is the first optional consumer.
See [Synapse inference v1](docs/SYNAPSE_INFERENCE_V1.md) for the native
contract. The real OBS 32.2 desktop integration test has passed using
a deterministic authenticated HTTP fixture, including a delivered draft,
private native shader compilation and revocation. Actual shared-provider
generation also passed with an existing Bonsai 2B model. The fixture
shader is not evidence that an arbitrary model will author a valid shader.

### One-shot creative receipts

Create tracks the latest positive speech, image or music/SFX request ID through
optional native receipt procedures on the same source instance. Each
provider retains 16 in-memory outcomes. Image published is not proof of
on-air rendering; audio submitted is not proof of audience audibility.
Older providers explicitly report unsupported, and missing/expired
receipts are unknown. Speech uses the optional ticketed local-only procedure, with legacy
local-only admission explicitly untracked if the new procedure is absent.
A refusal never falls back or retries. Collection changes
clear the displayed receipt. No automatic retry or dispatch.


### EmbeddingGemma 2 (preferred multimodal memory model)

Use the official [EmbeddingGemma 2 GGUF](https://huggingface.co/ggml-org/embeddinggemma-2-GGUF)
text weights and matching multimodal projector from the same release.
Both Models roles support an optional separate multimodal projector path.
Existing text-only profiles need no change. Start remains explicit.
For the qualified runtime use llama.cpp b13016, b11457 or another independently
verified compatible build. The older tested llama-tq v2026.10.31
loads the weights but does not accept the required multimodal
embedding request shape.

Memory's local media embedding test accepts explicitly selected PNG,
JPEG or WAV bytes up to 180000 bytes, never a URL or server-side
filename. This is a standalone vector test, not a persistent insert.
The native smoke script qualifies text-to-image retrieval and distinct
audio inputs with actual weights and the managed authenticated server:

```sh
scripts/verify-omni-embedding.sh build_x86_64/soma-managed-test   /path/to/llama-server /path/to/embeddinggemma-2-Q8_0.gguf   /path/to/mmproj-embeddinggemma-2-Q8_0.gguf
```

The smoke explicitly selects CPU to avoid disturbing a live GPU
workload. GPU layers and projector offloading remain explicit model
settings, not a silent CPU fallback. Persistent memory must bind the
vector index to the checkpoint, quantization, projector, task
prefix and dimension; do not reuse Nomic vectors in a Gemma index
merely because both have 768 dimensions. Native video embedding and automatic live media ingestion are not yet
implemented. The separate Local memory workspace provides durable
managed-vector indexing. See the verification record for actual evidence.


### Multimodal generation

Multimodal reasoning is a primary Soma capability, alongside multimodal
retrieval. Load a compatible local generation GGUF and its matching
projector in Models. In Generate, choose Use managed model, enter a
question, and click Generate with local media… to select up to four PNG,
JPEG or WAV files (at most 180000 bytes combined). Selection explicitly
submits the media and question to the owned authenticated loopback server. The media
path is non-streaming and currently separate from prepared memory and
perception context. No image/audio upload to an external service,
text-only fallback, live capture or automatic agent media admission.

**Transcribe local WAV…** is a dedicated audio-only action for a managed
projector whose runtime declares audio input. It uses the transcription
system template and greedy text output, not an ordinary question about the
clip. It accepts one WAV within the same byte budget, detects language, and
returns editable-copyable text without sending it to Stagehand automatically.

The [LFM3 Omni 2B GGUF](https://huggingface.co/LiquidAI/LFM3-Omni-2B-GGUF)
Q8_0 checkpoint and matching Q8_0 projector run with llama.cpp b13024,
4096 context, four threads, GPU layers 99 and thinking disabled. On an RTX
2070 Super, both contrasting image and spoken-word fixtures passed through
Synapse; the dedicated ASR and native speech WAV path also passed. The
separate joint image-and-audio probe misrecognized one out of two spoken
words even at Q8, so combined media interpretations require corroboration.
The model is a selectable local profile, not an automatic replacement for
existing STT/TTS, memory or vision engines. See [verification](docs/VERIFICATION.md)
for qualification scope.

The existing local LFM2.5-VL-450M Q4_K_M and Gemma 4 E4B finetuned
GGUF/projector pairs answered two contrasting color fixtures correctly
using llama.cpp b11457. This is a narrow actual visual smoke, not a
general vision benchmark. The existing E4B checkpoint did not correctly
transcribe two short WAV fixtures and is not audio-qualified. A model
with a configured projector does not necessarily support every modality.
The upstream [Gemma 4 E2B Instruct GGUF](https://huggingface.co/ggml-org/gemma-4-E2B-it-GGUF)
Q4_0 checkpoint with its matching Q8_0 projector and llama.cpp b11457
is the preferred qualified local multimodal reasoner. It passed both
contrasting image and spoken-word fixtures through actual Synapse
generation. This does not establish general audio accuracy, GPU
throughput or simultaneous media reasoning. LFM is the lightweight
visual candidate; Bonsai and other text-only models remain optional.

For the qualified E2B configuration, use Generation in Models,
select the existing b11457 executable, E2B Q4_0 GGUF and matching
Q8_0 projector, 2048 context, four threads, and disable thinking.
The smoke uses zero GPU layers explicitly (not an automatic fallback).
Start and select the managed model in Generate. The image/WAV action
requires explicit media and a question; the existing aggregate 180000-byte
media budget applies. The local artifacts and exact hashes are
recorded in docs/VERIFICATION.md.

The next priorities are provider-owned sensory snapshots, temporal
video qualification, and broader retrieval quality evaluation for the durable
EmbeddingGemma 2 index, then reviewed cross-modal recall into generation.
No automatic model selection or simultaneous inference claim.


### Gemma 4 runtime and tuning options

The pinned upstream llama.cpp b13016 build (fac2b1567) is qualified
for joint image/audio generation and EmbeddingGemma 2 retrieval.
The independently qualified b11457 executable remains a usable
alternative. No runtime is downloaded or selected implicitly.

Prefer the [official Google E2B QAT GGUF](https://huggingface.co/google/gemma-4-E2B-it-qat-q4_0-gguf)
with its matching projector when memory allows; the smaller
ggml-org E2B Q4_0 + Q8_0 projector remains a qualified option.
Both pairs passed independent image, spoken-word and combined
image/audio fixtures with b13016. QAT files are larger; these
fixtures do not establish superior accuracy.

The managed model list reports runtime-declared modalities when
available. Explicitly unsupported image or audio inputs are refused
before dispatch; older runtimes without architecture metadata retain
the explicit projector path, with capabilities marked unreported.
A declaration is not semantic qualification. The native media
client currently accepts PNG/JPEG/WAV, not encoded video.
Gemma input ordering follows the official guidance: images before
the question, audio after it. Up to four media items, with one
aggregate 180000-byte raw budget and 256 KiB encoded JSON limit.

Models also exposes optional MTP drafter GGUF, speculative draft token
budget, built-in n-gram self-speculation and dynamic image token cap
settings. Leave the drafter blank for standard decoding. Use the matching
MTP checkpoint and a compatible runtime; Soma passes draft-mtp, the
configured 1–64 draft budget (default three) and the explicit selected GPU
layer setting to the drafter. Alternatively enable self-speculation with
no separate drafter; Soma passes ngram-simple with the draft budget as the
maximum draft m-gram length on a compatible runtime. The two speculative
modes are mutually exclusive and are generation-only. No fallback or
automatic retry. Completed non-streamed managed receipts show
server-reported draft acceptance when the runtime reports it. Image cap 0
uses the model default, or choose 70–1120 tokens with a compatible
projector. These fields are stored per role/profile.
The real native E2B Q4_0 + Q8_0 projector + Q8_0 MTP drafter test
passed with 280 image tokens on b13016. MTP was slower in one longer
CPU text measurement and faster in one short mixed-media measurement;
it remains opt-in. GPU speed, native video decoding and function
calling are not qualified by this work.

See [Gemma best practices](https://gemma.ai/get-started/best-practices/),
[Gemma llama.cpp deployment](https://gemma.ai/deployment/llamacpp/)
and [llama.cpp speculative decoding](https://github.com/ggml-org/llama.cpp/blob/master/docs/speculative.md).


### Direct OBS source evidence

The **Evidence** workspace lets you refresh the public source catalog,
select a showing video source and/or an unmuted audio source, capture a
frame, a three-frame sequence, or a two-second audio window, review the visual evidence and capture labels,
and explicitly send the selected evidence with a question to a ready
managed multimodal generation model or the selected External model from
Connections. External vision supports inline JPEG frames/contact sheets
through a compatible OpenAI-style endpoint on loopback, with an optional
key and 1536-token completion budget. Choose the provider before
capturing. External model capability and downstream routing are the
server's responsibility; select a trusted local vision server. Audio
and mixed image/audio requests remain managed-only; audio is never
silently removed from an external request. Capture for local memory
remains separate. Select both sources before capturing;
changing either selection discards pending evidence. Capture never starts
generation by itself. Capture by itself does not index or save media. The separate Remember actions explicitly store vectors and user notes, not raw media.

Video is a one-shot source render with aspect-preserving maximum 256
pixels per side, copied on the OBS graphics lane and JPEG-encoded on
the GUI lane. It is not a program-output screenshot, exact HDR capture,
or zero-overhead readback: an additional draw/staging map may wait on
the GPU. No continuous capture. Audio is a bounded 16 kHz mono PCM WAV
from the first one or two channels of the selected source's native
audio capture callback, using a lightweight averaging downsample.
It is not the final OBS mix or high-fidelity resampling. Muted or
disabled sources, detected timestamp discontinuities and incomplete
windows are refused. The two captures are separate and not synchronized.

The review displays source names and UTC completion times (not original
producer timestamps). A 30-second review lifetime starts with the
first capture. Hide, selection change, collection change, refresh or
Discard retires pending capture and clears the review. Source identity
is revalidated before send. A successful submission consumes the captured
media; no automatic retry. The selected provider/configuration is bound
to the capture and reply: changing it discards retained media and
retires pending inference. Only the explicitly selected managed or
external loopback endpoint receives the generation request. Source labels
and timestamps remain local UI
metadata rather than implicit model prompt instructions for single-frame capture.
Sequence prompts explicitly include relative completion observations.

The real native OBS desktop regression uses synthetic color and audio
sources, checks captured pixels, exact WAV sample content, one combined
request to the authenticated deterministic test server, and retirement
on tab hide. A separate actual-model OBS desktop qualification also exercises captured
color frames and spoken audio together through the real Gemma 4 E2B
managed server. Only synthetic sources were used; no user stream was captured. Automatic Sight/Sound
provider capture, timestamp-synchronized windows,
real-time performance and cross-platform qualification remain future work.


### Persistent managed Local memory

Context & Tools → Local memory is independent of the existing Chimera Memory
workspace. Choose a saved embedding profile and explicitly Start from
the Local memory page, or use Configure embedding models to open the
embedding role in Models (the qualified EmbeddingGemma 2 Q8_0 pair with
b13016 is preferred). The independent quick controls remember the last
used embedding profile on a subsequent dock creation and Stop only the
owned embedding server. Once ready, click Bind current embedding space.
Starting a model never implicitly binds an index. A joined worker hashes the launch
executable, GGUF weights and optional projector in full; a hash of
those artifacts plus the raw-v1 task protocol, mean pooling, context,
GPU layer setting, thread count and image-token cap selects a separate
index. File identity/size/mtime and the managed model revision are
revalidated at admission and completion. A restart requires explicit
rebind; unchanged artifacts/settings reopen the existing space.
External shared libraries, driver versions and adversarial in-place
file edits with preserved metadata are not covered by the fingerprint.
A new runtime or configuration deliberately creates another space.

The editable source/provenance field starts with Manual entry. Enter a note
and optionally a more specific source label, then choose Remember text
or Remember media… for an explicit bounded PNG/JPEG/WAV file. Text
vectors encode the note; media vectors encode the selected media and
retain the note separately, without embedding it as a substitute for
the media. Search embeds a text query in the same raw-v1 space and
returns at most five exact cosine neighbors with modality, source,
note, UTC record time and score. Cosine similarity is not confidence
or a calibrated relevance threshold. Refresh lists records; selected
records can be deleted with confirmation. The same ready model must
be rebound to manage its index. Generate and Agents support explicit
reviewed shared Local memory recall; the Chimera integration remains separate.

Evidence also has Remember frame and Remember audio actions. Bind
the embedding model before capturing; enter a description and select
the modality to remember. A stored source label contains the OBS UUID
and the captured source name and UTC completion label. The capture
review remains available for explicit reasoning until consumed or
expired. Once an explicit Remember request is accepted it can finish
even if the user switches tabs; no capture itself writes automatically.
Only vectors and labels/notes are stored, not raw images or WAV files.
A user can cancel in Memory's existing Cancel embedding action before
completion; a completed atomic write is not undone by cancellation.

Storage under the module config directory uses managed-memory/<space>.json,
with a maximum 128 records, 2048 vector dimensions, and 8 MiB file per
space. Invalid data is preserved and refuses access, writes use an
interprocess lock and atomic owner-only replacement, and there is no
automatic eviction. Different spaces are never searched together.
No encryption-at-rest or secure-erasure claim; embeddings and notes
can be sensitive. The current index is small, exact and synchronous
on the control lane for reads/ranking/writes; only artifact hashing
and inference are asynchronous. This is not a production-scale ANN
database or a continuous recording/indexing service.

Real repeatable qualification:

```sh
scripts/verify-local-memory.sh /path/to/llama-server \
  /path/to/embeddinggemma-2-Q8_0.gguf /path/to/mmproj-embeddinggemma-2-Q8_0.gguf
```

The script uses an isolated temporary index and explicit CPU models,
stores text and contrasting synthetic images/audio, stops and
recreates the managed runtime, rebinds and searches the persisted
vectors. See docs/VERIFICATION.md for the actual receipt.


### Reviewed shared Local memory recall

Start a managed generation model and bind the managed embedding space
in Local memory. In Generate, enable **Retrieve shared Local memory
(managed model)**, enter a question and select Prepare context. This
selection is mutually exclusive with the Chimera Memory collection
option, but can be combined with recent perception. Inspect the
actual prepared prompt and select Generate within 15 seconds. Both
streaming and ordinary text generation use the reviewed prompt.
Shared local recall is restricted to the owned managed generator,
not the manually configured server or peer inference interface.

In Agents, select a saved assistant, expand Semantic memory, choose
**Recall shared Local memory instead of private collection**, enable
Use reviewed recall, enter a question and Prepare recall. The shared
route is read-only; private agent collection create/store controls are
disabled while it is selected. Review the retrieved user message,
then Send within 60 seconds. Switching agents clears that selection
and review. Ordinary private Chimera recall and writes remain
unchanged. Automatic scene, sensory and audience suggestions never
retrieve the shared index.

Each recalled record includes its ID, embedding-space identity, shared
scope, modality, authored note, source URI, stored UTC time, cosine
similarity and raw_media_available=false. The original image or audio
is not reconstructed. These are untrusted evidence, not tool requests
or verified facts. Before sending, the selected binding and exact
reviewed record metadata are revalidated against persistent storage.
Deleting or changing a reviewed record retires the request; a rebind,
model change, question change, scope change or expiry also retires it.
Switching away from a workspace discards its pending review. Retiring a
pending shared retrieval suppresses its eventual response; it does not
cancel unrelated operations in the shared embedding lane. No silent
fallback if recall is empty, invalid or exceeds the prompt budget.

To qualify actual retrieval-to-generation as well as storage/restart,
run scripts/verify-local-memory.sh with the same three arguments as
above, and set SOMA_RECALL_MODEL and SOMA_RECALL_PROJECTOR to the
existing matching local Gemma 4 generation files. Both reasoning
and embedding servers use explicitly selected CPU in that probe.
The test stores a synthetic visual note with a codename, reopens the
index after restart, retrieves it and checks the generated answer
through both ordinary and agent message paths.


### Sparse temporal source evidence

In Evidence, select a showing video source and click **Capture sequence
(3 frames)**. Soma collects three one-shot source frames with at least
one second between observed completions, within a seven-second
sequence deadline. Review the three-panel preview; no inference starts
until you explicitly send. The final JPEG contact sheet has numbered
left-to-right panels, a 576 x 224 pixel canvas, and an accompanying
prompt that identifies the chronological order and relative completion
times. The optional two-second audio window is still collected
separately; it is not synchronized with the visual sequence.

Each retained frame is bounded to 38000 bytes (with a smaller
192-pixel retry if the 256-pixel capture exceeds the budget). The
contact sheet is bounded to 100000 bytes and the optional PCM WAV
to 64044 bytes, within the existing managed request limit. An
incomplete or oversized sequence is discarded; switching source,
collection, hiding the tab, refreshing, expiration or explicit
discard retires it. The original single-frame and audio Remember
actions are unchanged. Sequence frames are not automatically
embedded or persisted.

The contact-sheet representation is deliberate: a real Gemma 4 E2B
test with three separate image parts returned the wrong chronological
order despite correct captured frames. The spatially ordered sheet
passed both contrasting actual OBS color orders. This is qualification
of sparse sampled evidence, not native encoded-video input, tracking
accuracy, temporal reasoning across arbitrary scenes or zero-overhead
capture. Multiple one-shot graphics readbacks can affect frame time.

To reproduce the actual isolated OBS model qualification using
already downloaded artifacts:

```sh
SOMA_REAL_RUNTIME=/path/to/llama-server \
SOMA_REAL_MODEL=/path/to/gemma-4-E2B-it-Q4_0.gguf \
SOMA_REAL_PROJECTOR=/path/to/mmproj-gemma-4-E2B-it-Q8_0.gguf \
scripts/verify-assistant-host.sh /path/to/staged/module.so \
  /path/to/staged/data build_x86_64/soma-managed-test
```

The optional real-model mode selects CPU explicitly, disables reasoning,
generates synthetic speech with espeak-ng/ffmpeg and drives the native
OBS Evidence controls. The original fixture-only mode remains the default.
The actual-model mode does not change the user's profile or live OBS.


### Native reviewed function calls

In Assistant, enable **Native function calls (compatible local models)**
to request OpenAI-compatible structured function proposals from the
selected managed or external loopback generation server. The original JSON proposal mode
remains the default for models without native tool support. The catalog
is bounded and only exposes existing supported operations: mute,
linear volume, program scene, scene-item visibility, filter enabled
state and scene-item transforms. Each function's target enum is drawn from the current snapshot;
unavailable categories are omitted. The user question is separate from
the system policy and catalog. Ordinary questions may return text,
which is not treated as an action proposal.

Native tool calls are translated into the existing reviewed action
format; there is no direct function executor, arbitrary tool selection,
command execution, or automatic continuation loop. An unsupported or
malformed response, missing/duplicate call ID, nonterminal finish
reason, invalid argument type, unknown target or excess number of calls
is rejected. In workflow mode at most four independent actions may be
reviewed; the original review rejects repeated properties and no-ops.
The exact target and prior state are checked before each confirmation,
and the OBS readback records the actual result. No automatic fallback
to the old JSON route. Tool support is not assumed from model identity.

Actual native function qualification uses the existing E2B Q4_0
checkpoint with b13016, CPU and reasoning disabled:

```sh
build_x86_64/soma-actions-test /path/to/llama-server /path/to/model.gguf native
```

Mute and unmute are qualified on synthetic native libobs sources.
The first combined-prompt test also produced an unwanted volume
proposal for an unrelated question; the separated system/user prompt
passed that specific test on repeat. Model intent recognition is
not guaranteed, so review and confirmation remain mandatory.


### Agent domain skills

Assistant's collapsible **Agent skills** panel exposes four bundled
workflows adapted from Stagehand's OBS domain SKILL.md files:
Scene Director, Audio Engineer, Show Operator and Overlay Designer.
They are enabled by default, selected deterministically from the
original explicit question, and shown by name in Assistant and Agents.
Only relevant guidance is included, at most three skills and 4096
UTF-8 bytes in total. No model, network or backend is used for routing.
The native tool catalog remains authoritative; guidance cannot add operations,
bypass confirmation, control outputs or invoke the separate Overlay Kit composer.

Review a skill's description and body, enable/disable individual
skills, or import a local Markdown file with simple name/description
frontmatter and a text body. Imports start disabled; after enabling,
invoke the exact name in the question. Up to twelve imported skills,
4000 UTF-8 bytes per body, no duplicate names or bundled overrides.
No script execution, resource loading, package installation, arbitrary
tools or backend skill discovery. Settings persist in agent-skills.json
beside the managed model profiles with locked atomic replacement.
Reload explicitly after a conflicting file change.

Both Assistant proposal modes and foreground Agent chat use the
selected guidance. Reviewed agent recall includes it in the preparation
preview; changing skill settings retires pending reviews. Background
scene/sensory/audience suggestions, Generate's generic chat, peer
inference and embedding requests do not load skills automatically.
Agent chat is still text-only; Assistant retains its existing native
confirmation and readback safeguards.

See [Stagehand parity](docs/STAGEHAND_PARITY.md) for the migration scope.


### Reviewed native scene composition

Assistant accepts absolute position x/y in canvas pixels, scale_x/scale_y
as positive multipliers, rotation in degrees, alignment anchor and absolute crop in source pixels via
set_scene_item_transform. Specify both members of each changed pair;
omit fields that should remain unchanged. For example: move the named
source in the named scene to x=320, y=180, scale to 0.5 on both axes
and rotate 15 degrees. The review displays the exact scene/item and
old/new values before confirmation. Both native function and JSON
proposal modes share the same executor. To crop, request all four sides
(left, top, right, bottom) as nonnegative integer source pixels, leaving
at least two pixels of width and height. Unspecified transform fields
are preserved. The manual reviewed recipe builder exposes the same
four crop fields and nine named anchor choices; Cue Deck can store the resulting typed recipe.

Only unlocked top-level video placements with nonzero dimensions,
initialized video and no configured bounds are eligible. Group contents,
bounded transforms, source creation, ordering
and automatic fit-to-canvas are not implemented by this operation.
Position refers to the selected alignment anchor, not necessarily the
upper-left corner. For example, request a bottom-right anchor and x/y
at the intended canvas corner. Changing the anchor alone keeps the
numeric coordinates fixed and may move the visible source. Crop and
alignment are preserved unless explicitly requested; unrelated state is retained.
A change to the reviewed transform, source dimensions, canvas or lock
status invalidates the proposal. Numeric limits: position ±32768,
scale 0.01–16, rotation ±360, crop sides 0–32768 subject to source dimensions. The full action catalog retains its
12,000-byte limit; very large collections may exceed it.

The isolated host qualification can exercise the actual Gemma model
through the same review UI by setting SOMA_REAL_TRANSFORM=1 along
with the existing SOMA_REAL_RUNTIME, SOMA_REAL_MODEL and
SOMA_REAL_PROJECTOR variables. No live collection changes.


### Saved workflows

In Assistant, prepare a supported single action or up to four actions,
review the pending changes, expand **Saved workflows**, enter a name
and choose **Save pending steps**. Saving does not apply anything.
The recipe contains the exact remaining target identities and requested
values, not model prompts or transient catalog IDs. To reuse it, select
the recipe and **Prepare saved**. The managed generation model need
not be running. The current scene collection and exact target identities
must match. Soma takes a fresh state snapshot, skips already-satisfied
steps, and reviews the rest for separate confirmation. It checks
all remaining steps and initially satisfied guards before each mutation.
A stale or unavailable target stops execution; there is no automatic
rollback. If all steps are already satisfied, nothing is executed.
Saved recipes do not grant permission to run in the background.

The local workflows.json library holds up to 32 named recipes, scoped
to the exact scene collection name, with at most four independent
actions per recipe. Duplicate names within a collection are refused.
Renaming a collection or target requires a fresh recipe; no fuzzy
target remapping is attempted. Remove a recipe explicitly or reload
settings after an external change. Saving after a partial execution
saves only the still-pending changes, not completed steps. The library
uses bounded, locked atomic replacement and refuses corrupt files.
The separate scene-entry automation below can explicitly authorize a saved
recipe for automatic execution.

**Aftermarket Cue Deck is the shared sequence editor and playback owner.**
Use **Open Aftermarket Cue Deck** to navigate to its existing editor when
the active plugin exposes the native action. This opens UI only; no cue
runs. Timed waits, hotkeys, layouts and Action Strip playback belong there.
Existing Soma recipes remain separate, bounded desired-state actions for
explicit review and verified readback, including deployments without
Aftermarket. No automatic recipe migration or cue execution is provided.
With compatible Aftermarket, enter a name and click **Save pending steps as
Aftermarket cue** during a current review. This freezes the remaining exact
desired actions in a single Cue Deck block and selects it without applying
anything or creating a local Soma recipe. **Copy selected recipe to Cue Deck**
explicitly copies an existing saved recipe without deleting it. The existing
Cue Deck editor owns ordering, waits and playback. The provider reuses
WorkflowReview validation, fresh preflight and native mutation readback;
the model can be stopped. Manual playback only, no rhythm-trigger authority,
no Studio Mode execution, no rollback on partial failure. The native typed
block is versioned and independent of the original saved recipe or model.

For a typed desired-state action recipe, expand **Build reviewed action recipe**
inside Saved workflows.
No generation server is required. Refresh the public action catalog,
choose an operation and exact target, enter the desired value, and add
up to four independent steps. Move steps up/down or remove them before
saving a new named recipe. All six allowlisted operations are supported,
including independently selected position pairs, scale pairs and rotation.
Already-satisfied desired states may be saved. Duplicate action identities
and stale or unavailable targets are refused; the draft clears on scene
collection changes. Save selects the new recipe but does not prepare,
apply or arm it. Prepare saved uses the existing fresh-state, separately
confirmed review path. Editing an existing saved recipe in place, branching,
loops and additional actions are not provided by this builder.


### Scene-entry automation

Save a workflow containing the desired audio, visibility, transform
or filter settings (no scene-switch step). In Assistant, select that
saved workflow, expand **Scene-entry automation**, refresh/select the
trigger scene, then choose **Review and arm selected workflow…**.
The confirmation lists the target scene and exact authorized operations
and values. Arming establishes a baseline without executing the recipe,
even if you are already in the trigger scene. Leaving and entering
that scene again runs the recipe without inference or per-step
confirmation. Already-satisfied steps are skipped; native readback
and stale-target checks remain in force. A five-second cooldown
drops rapid repeat entries, rather than queueing them for later.
The armed rule and its outcome remain visible in Assistant, along
with the Disarm automation control and session action receipts.

Only one rule can be armed at once. It is session-scoped, runs even
when the dock is hidden, and is not restored on restart. Scene list
or collection changes, entering Studio Mode, modifying/reloading
the workflow library, and failed preflight/readback disarm it.
Scene-switch actions are deliberately refused in automatic recipes
to avoid feedback loops. No recording/streaming commands or
arbitrary script execution. General trigger conditions, multiple
simultaneous rules, persistent trigger bindings and scheduling are
future work; manual saved workflow replay is unchanged.


### Overlay Kit composer

In Create, select **Overlay Kit**, then choose Chat or Emote Wall.
Describe a design or refinement and choose Compose with local model,
using the selected managed model or External model from Connections,
or use the native grouped appearance controls. All 57 selected options
pinned from Overlay Kit public f6e7f17 use the same manifest for choices,
types and numeric ranges/steps. Expand a category to edit its settings;
the category count shows how many overrides are set. Choose Unspecified
or clear Set to omit a field, retaining the service default for a new
draft or the original value for an existing source. Numeric controls
snap to the supported increment. Advanced JSON shows the exact editable
canonical draft and synchronizes with native controls and model patches.
Invalid JSON or unsupported fields produce inline errors and block
preview, composition and installation/update until corrected. A validated
model patch merges into the current draft, preserving unchanged settings.
All appearance changes remain drafts until the existing explicit review
and confirmation path is completed.

Local Overlay Kit (127.0.0.1:5219) is the default; it must already
be running. Hosted Overlay Kit is an explicit alternate origin.
**Open in Overlay Kit Studio** asks before importing the appearance
into the existing editor. Studio owns its saved settings, connected
channels and attached profiles; importing may replace the selected
view's settings or sync an attached profile. Use Studio's sample
buttons to preview. Soma does not create a second renderer or
automatically open a browser.

To install a new Browser Source, explicitly enter a Twitch or Kick
room, refresh/select the destination scene, then confirm the complete
URL and destination. The local relay uses its existing configured
sources; a channel parameter does not establish or isolate a local
relay connection. Configure its rooms in Overlay Kit itself. The
hosted path requests the selected public room. Soma creates a visible
1920x1080 Browser Source and verifies URL, dimensions and membership.
A duplicate source name is refused rather than overwritten.
Readback is not proof of a rendered frame or live message delivery.
Avatar/events, full option coverage, saved drafts and conversational
tool-call integration remain open.


#### Refine an existing overlay

Refresh existing overlays in the composer, select a compatible
Browser Source and load its appearance. The source must use a
recognized Chat or Wall URL at the local relay (port 5219),
Overlay Kit Vercel deployment or GitHub Pages. Dynamic profile links,
synthetic previews, local files and ambiguous/invalid appearance
parameters are not editable here. Up to 64 compatible sources are
listed from the first 512 public sources. Load captures the exact
UUID, name, collection and existing URL without displaying the raw
connection URL or passing it to the model.

Refine the appearance with the local model or edit the canonical
JSON. Omitted keys retain existing values. Studio handoff previews
only supported appearance fields and never forwards existing room,
opaque parameters or URL fragments. It still imports into Studio's
editor, so review the warning about existing settings/profiles.

Review and update applies only changed supported URL parameters to
the existing source. It preserves untouched URL segments, including
repeated channels, unknown keys and fragments, and does not alter
other OBS properties or scene placements. The browser page may
reload; all placements share the source's appearance. Rendering
dependencies (such as inherited timing) remain Overlay Kit-owned.
A changed collection, source identity or URL refuses the update.
Failed or uncertain readback requires reload; the draft stays in
editing mode and cannot accidentally become a new source.
Start new overlay draft explicitly to return to creation.


### Local MCP tools

The MCP workspace connects to one explicitly selected trusted
Streamable HTTP server at a time. Enter an already-running loopback
endpoint such as http://127.0.0.1:3000/mcp, connect and discover
tools. Recent endpoints lists up to eight successful loopback connections
in the current dock session; choosing one only fills the address. No
endpoint history is persisted. Select a tool to read its description,
inspect the exact returned definition, and edit simple scalar arguments
with native fields. Set includes a field; clearing it omits the key.
Required fields are marked and missing keys are reported. Nested objects,
arrays, complex schemas and additional keys remain editable in Advanced
arguments JSON. The exact JSON object is authoritative and synchronizes
with native fields and local model drafts. Unfinished numeric edits
block calls; the server still validates its complete schema. No tool
runs merely because the model drafts arguments. **Find tool and draft
arguments** accepts a natural-language request and lets the selected local
model choose one exact tool from the connected catalog and fill its
argument editor. Both drafting modes support the managed model or the
explicit External model from Connections choice. They reuse the same
loopback model configuration, not the MCP server address. Managed remains
the default. The external draft requests JSON-object response format
with a bounded 1536-token completion budget; the server must support
that request. Changing the provider or its configuration retires
pending replies without deleting manual arguments. No model is needed
to connect, edit arguments or explicitly call a tool. The whole catalog and request must fit a 12,000-byte
JSON budget; if not, select a tool and use the existing per-tool drafting
path. Unknown tool names, malformed drafts and no-match responses leave
the existing selection and arguments unchanged. Editing the request or
draft, changing the selected tool, refreshing/disconnecting the server,
or changing the model retires a pending draft. When arguments were
edited after a same-tool model draft, the next per-tool argument draft
includes a bounded JSON revision context with the previous draft and
the edited arguments as untrusted reviewer feedback; tool definitions
remain untrusted data, not authorization. A successful draft
still requires explicit Review and call. Review and call displays the endpoint, exact tool name,
and argument object; Cancel is the default. The client re-lists
the catalog and requires the same reviewed definition before
sending tools/call. The server validates its own schema and controls
execution. The returned result/error shows plain text and structured
content, with a separate bounded raw JSON view and copy controls.
Non-text blocks are identified but not rendered or dereferenced.
Nothing is automatically fed back into any model or agent.

The client supports the classic 2025-03-26, 2025-06-18
and 2025-11-25 MCP Streamable HTTP lifecycle used by Stagehand's
installed SDK 1.27.1. JSON and completed SSE POST responses,
session headers, paginated discovery and best-effort explicit
session deletion are supported. Endpoints must be literal loopback
HTTP addresses with explicit ports and no query, fragment or user
information. No ambient authentication, cookies, proxy or redirects.
No new server process is launched by Soma, and no endpoint is saved
or automatically connected. The collection change retires the
connection and draft. Disconnect does not promise server-side
cancellation, and failed tool requests are not automatically retried.

The catalog is limited to 64 tools across four pages; individual
definitions to 16 KiB, arguments to 8 KiB and responses to 256 KiB.
Drafting is bounded to an 8 KiB definition and a 2 KiB request.
Result display is capped and labeled when truncated.
Full JSON Schema validation, stdio, remote HTTPS/auth/OAuth,
persistent multi-server configuration, 2026 stateless MCP,
server-initiated requests, subscriptions/resumable streams,
automatic tool selection across Assistant/Agents and native MCP server
export remain open. Connect only to servers you trust; loopback
alone is not proof of trust or confinement.
