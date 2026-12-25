# Soma product and architecture direction

## Ownership

Soma owns language inference, embeddings, semantic retrieval, knowledge,
agent context, policy, planning and orchestration. Stagehand's actual
application and workflows are the starting point, not an unrelated rewrite.
Soma Stagehand is the conversational copilot workspace; Synapse is the
implemented internal inference service, not a separate plugin.

Sight owns visual inference, tracking, OCR, depth, segmentation, avatar
retargeting and supported image/latent generation. Sound owns STT, TTS,
classification, music/audio diffusion, voice conversion and other audio
processing. HyperShader owns shader execution and its editor; Soma may
supply language-model generation and reasoning. Chatbus owns normalized
social events; Overlay Kit owns overlay rendering. All integrations optional.

## Existing Stagehand migration inventory

Source inspection: Stagehand 44978a9; React/TypeScript browser dock,
optional FastAPI backend, C++ module scaffold only. Existing feature
implementations are not all live-qualified.

| Area | Preserve or migrate |
| --- | --- |
| Assistant and providers | Existing Lil Local, Ollama, OpenAI-compatible and Gemini paths; consolidate model selection with explicit local/remote choices |
| Agent skills and MCP | Preserve opt-in scopes, tool validation, confirmation and verified execution distinctions |
| Memory and knowledge | Conversation memory, preferences, knowledge files, semantic search, fact extraction, knowledge graphs |
| OBS operations | WebSocket and optional Streamer.bot, custom controls, scenes, source/filter/audio widgets, analytics, automation |
| Create | Image/edit/video/speech/music interfaces; delegate supported native operations and retain existing provider options |
| Streaming | Chatbus/Twitch, Overlay Kit, emote wall, asset discovery and templates |
| Existing UI | Preserve functional browser dock; migrate incrementally, retain user settings and remote capability |

## Perception and action contracts

Use Sight's sight_tracking_list_v1/read_v1, existing object/OCR/motion
and tensor procedures where suitable; Sound's sound_signal_list_v1,
sound_signal_read_v1 and sound_tts_enqueue_v1. Verify actual producer
contracts rather than infer capability from module names. Discovery
must not start inference, send text, mutate a scene or load weights.

Original migration stages: Stage 1, read-only configured inventory. Stage 2: bounded
snapshot adapters, sequence/age/identity, final transcripts, classification
and tracking observations. Sight OCR
rectangle snapshots are not recognized text; investigate text output and
image captioning separately. Stage 3: local model provider and semantic
memory interfaces. Stage 4: bridge to preserved Stagehand UI, generation
delegation and authorized actions. Stage 5: native outputs and semantic
filters with a single shared runtime.

Stages 1–3 are implemented. See [Stagehand parity](STAGEHAND_PARITY.md) for
the current migration scope and [verification](VERIFICATION.md) for isolated
real-provider evidence and its limits.

Use bounded queues and cancellation; never infer on OBS audio/render
callbacks. Separate discovery, readiness, accepted work, completion and
verified OBS effect. Do not silently choose another model or send local
observations to remote providers. User-controlled source subscriptions,
per-agent privacy and explicit action permissions are required. Treat
transcripts, OCR, chat and retrieved documents as untrusted content.

Potential native sources: Agent Output, Character, Semantic Visualizer,
Dynamic Information and Generated Overlay. Potential filters: semantic
processor, context observer and semantic automation. These are proposed,
not registered.

## Verification boundaries

Do not remove Stagehand code until equivalent delegated behavior,
configuration and real OBS outcomes are verified. Do not publish or
install a live module just because compilation or a fixture passes.

## Initial language provider

The first adapter uses the llama.cpp-compatible loopback chat API,
rather than linking GGML into the OBS process. The user explicitly selects
model/port/key; no cloud fallback. The client is single-turn and
owned by Synapse, which exposes a bounded native request interface.
Chimera 0.9.0 is a qualified optional memory backend, not a qualified
generation backend. See CHIMERA_QUALIFICATION.md.

## Native memory adapter checkpoint

The current MemoryClient uses an independent loopback JSON transport
instance, with a mandatory explicit key, restricted collection identifier,
bounded payload and response, validated result shapes, no redirects or
proxies, and no automatic retries. The same transport implementation
underlies the existing generation client. Embeddings and hybrid
retrieval are explicit operations. Synapse owns the clients independently
of the dock. No observation or retrieved content
is automatically inserted into prompts or persisted. User-selected
collection names are not an agent access-control boundary.

## Context ingestion

A bounded ContextWindow stores only new producer sequences as textual
observations with local monotonic receipt time. One explicitly selected
Sight channel and one Sound transcript or classification channel are
polled on the control thread. No model calls or I/O in render/audio
callbacks. Unavailable samples and sequence reset purge affected context.
Synapse owns the window and its timer; the dock controls an explicit
subscription and displays the runtime state. Sound's v1 uses UUIDs; Sight's named channels do not expose a
stable producer UUID in this contract. First available sequence is
baseline only, sampling may skip intermediate publications, and receipt
time is not claimed to be producer event time. No automatic durable
ingestion, retrieval injection, or authorization to execute actions.

## Context-aware generation checkpoint

The Generate workspace explicitly prepares a request from selected
recent perception and/or question-specific hybrid memory retrieval.
It uses the Memory workspace's configured local target, not an
implicit default store. Preparation shows the exact prompt, expires
after 15 seconds and is single-use. Perception records are at most
15 seconds old when prepared; the preview lifetime keeps their local
receipt age below the 30-second context retention policy at submission.
Relevant settings changes, disconnect/reset and collection change
invalidate preparation. The 12 KiB UTF-8 limit alternates ranked
records without splitting them, and reports omitted counts.
These are data framing and consent mechanisms, not adversarial prompt
isolation. Generation has no action tools yet. The real native RAG
smoke verifies document-to-answer flow; live multimodal producer-to-
model qualification remains outstanding; isolated desktop integration
with HyperShader has passed using a deterministic HTTP fixture.

## Independent Synapse service

The module owns a shared Synapse instance on the Qt control thread,
created before registering the dock. Views hold lifetime references
but do not own the context window or the transport clients.
The perception timer runs independently of the views, with explicitly
selected endpoints and bounded retention. View callbacks are guarded
by QPointer. A recreated view restores the selected channel and
status from the service. UI-originated pending network operations
are cancelled when the corresponding view is destroyed; observation
collection deliberately continues until Stop, collection change or
shutdown.

Generation, question-specific retrieval and manual memory operations
have separate single-in-flight lanes. The peer lane shares admission with manual chat. This is not a GPU
resource scheduler or per-agent authorization boundary.
Frontend collection-change events clear perception and cancel
generation/retrieval; explicit shutdown disables further admission,
clears context, detaches view callbacks and cancels all lanes before
removing the dock. All service methods are control-thread only.

The implemented consumer interface provides explicit opt-in, ticket
identity, bounded admission and result lifetime, cancellation and
session-owned model configuration. No internal C++ objects or credentials
are exposed to peers.
The independent service was tested using QCoreApplication and actual
authenticated Bonsai generation, and the dock recreation contract
was tested using Qt widgets. Isolated OBS 32.2 desktop fixture
qualification passed; live producer testing remains outstanding.

## Native consumer ABI

See SYNAPSE_INFERENCE_V1.md. Shared inference is a separately configured
session opt-in using the same local transport. The external lane and
manual generation are mutually exclusive while inference is active.
A random bearer ticket identifies one external request; only its holder
can read, cancel or release the result. Results expire after 60 seconds.
No user memory, perception or credentials are made available through
the peer API. Explicit sharing does not grant authority to apply shader
drafts or execute actions.

The first cooperating plugin is HyperShader, which resolves the symbol
on each control-thread call and polls asynchronously. Its normal
generator remains available. A successful peer answer becomes an
ordinary recoverable draft, not an automatic live effect. Actual OBS
desktop fixture qualification and separate actual model inference have
both passed; they are distinct from model-generated shader quality.

## Managed models and streaming checkpoint

Synapse owns QProcess-based ManagedModel services independently of the
dock. Models validates the chosen executable, GGUF signature and bounded
resource controls before an explicit launch. The selected executable is
trusted user input; no shell, download, process enumeration or automatic
provider fallback. It binds a requested loopback-only port and uses a
random per-session key file. Readiness requires a successful authenticated
model inventory containing the requested alias. Port reservation is
best-effort (not isolation from another local process); never treat
this as a security boundary against malicious code on the host.

The managed endpoint is resolved at admission time, and its lifecycle
revision invalidates reviewed context when the selected session changes.
Stop or child exit clears readiness, cancels managed inference and
revokes managed peer sharing. Runtime shutdown terminates the owned
child, with bounded kill escalation and teardown wait. No automatic restart, detached process-tree management or shared
GPU residency scheduler. External configured endpoints remain supported.

StreamClient accepts bounded, fragmented SSE events and publishes
cumulative content, not the separate reasoning field. Malformed JSON,
missing terminal marker, unsupported finish reason or transport failure
are reported as failures. Streaming, non-streaming manual generation
and active peer inference are mutually exclusive; memory and retrieval
retain independent lanes. Admission refusal is explicit, not an unbounded
queue or a guarantee of physical GPU availability.

## Model profiles and embedding role

Profiles are explicit versioned local settings, stored under the OBS
module configuration directory with atomic replacement and a cooperative
file lock. Each writer compares the current bounded file against the
snapshot it loaded; stale or malformed state is preserved. No credentials,
permission or automatic startup state are serialized. Profile changes
are not a launch action. Folder discovery is a bounded non-recursive
magic-byte scan, not compatibility or architecture detection. Empty
model/projector picker paths and the initial GGUF scan directory use
the plugin-owned writable models/ directory; the empty executable
picker uses runtimes/. Existing selections and profiles take precedence.
Directories are created on demand; no model or runtime is downloaded.

A second ManagedModel owns the dedicated embedding child, independent of
generation. It requests the embedding-only server mode and mean pooling,
with its own authenticated loopback target and bounded MemoryClient
embedding lane. Loss of that child cancels its outstanding embedding
operation. The generation peer ABI cannot access it. Chimera retrieval
and ingestion continue to use the explicitly configured Chimera endpoint;
the standalone embedding test never silently changes the vector store.

Before either managed child starts, Synapse rejects a nonzero-GPU-layer
request if the other child is still running with nonzero requested
layers. Zero-layer requests may coexist. This conservative admission
policy is not a physical VRAM reservation, device selection mechanism
or cross-plugin scheduler. Sight and Sound share a worker-side GPU
initialization lock (see their common/gpu-init-admission.hpp). Soma
participates in this cold-start protocol on Linux managed GPU starts
and automatic-suggestion pressure checks; see the
[shared Linux model initialization admission](#shared-linux-model-initialization-admission) section.

## Stagehand migration: reviewed native assistant

The first native action path adapts the proposal/validation/review/
execution distinction from Stagehand's browserObsToolCalling,
actionSafety and obsActionExecutor. Stagehand itself is unchanged.
The Assistant view submits a single bounded question/catalog prompt
through the existing managed generation lane. Its short target IDs
are bound to the exact captured catalog, not resolved against a new
model-facing ordering after generation. The view holds a single-use
review with monotonic expiry and generation/model revision guards.
Private sources are excluded by public enumeration. No model-facing
UUID lookup or arbitrary native RPC is permitted.

Only three allowlisted actions are accepted: switch existing program
scene (not Studio Mode), mute/unmute existing audio input, and set
linear volume within unity. The parser requires an object with exactly
op,target,value and correct types. No-op proposals are rejected. Apply
rechecks live catalog membership, UUID/name/type and expected state,
then attempts a native mutation on the GUI thread and reads state back.
This is not a transaction or an atomic compare-and-swap with every
possible concurrent OBS controller. An unverified submission is never
automatically retried. Collection change clears the review before old
targets can be reused. Discard prevents execution of late results but
does not promise to stop model computation. No context ingestion or
peer inference request grants action permission.

Actual Bonsai inference initially confused the mute boolean. Explicit
parameter semantics and no-op rejection resolved the tested fixture;
that is not a general intent-quality or prompt-injection guarantee.
The user must review the proposed effect. The desktop qualification
uses an actual isolated OBS frontend and deterministic child, while the
real model qualification exercises a synthetic libobs audio input.

## Expanded native catalog and stepwise workflows

The Assistant catalogs scene items and attached filters as well as
audio inputs and scenes. Item identity is (scene UUID, item ID, source
UUID); filter identity is (public parent UUID, filter UUID). The exact
captured names and state are checked again at application. Item and
filter references are retained only during the native mutation;
no provider pointers are stored in reviews. Names are treated as data;
control/format characters are escaped in review labels. Discovery is
bounded to 64 entries per category and a 12 KiB catalog budget; no
recursive group traversal, raw settings or private unattached filter
enumeration. A large catalog may be refused rather than silently
send an oversized prompt.

Single-action remains the default. Workflow mode requests a bounded
JSON array of up to four independent actions. The full proposal is
validated before display, duplicate properties and repeated program
switches rejected. Each step requires a distinct confirmation within
the original review window. Every remaining step is checked against
a newly captured inventory before applying the next one; a stale or
unverified result retires the remaining workflow. A verified prior
step is not undone. This is a sequential review mechanism, not a
transaction, event scheduler or autonomous agent. Receipts are bounded
to 32 text blocks in the current dock session. No persistent action
history or automatic retries.

## Creative delegation

Create is an explicit review and routing surface, not an additional
inference engine. Discovery is limited to existing public TTS and Sight
generator source types; identity and manifest are re-resolved at each
operation. No provider pointers survive a request. Drafting shares the
managed language lane and never submits automatically. Collection changes
invalidate pending drafts and selection; stale completions cannot update
a new request.

Sound's optional local-route and local-enqueue v1 procedures enforce
local backend admission atomically under its existing configuration
mutex. The old enqueue is deliberately never called by Soma. Backend
changes clear queued work; provider status counters remain aggregate.
Sight uses the existing parameter-free start/stop manifest and stats
procedures; it owns settings, GPU resources and inference. No new Sight
ABI or prompt mutation. Source status and command admission are distinct
from generated media delivery. This is cooperative in-process interop,
not isolation from arbitrary native plugins.

## One-shot image and audio prompts

Create also discovers the exact Sound audio diffusion source type.
Both Sight and Sound provide separate versioned prompt route/enqueue
procedures, rather than extending the parameter-free source action ABI.
The user opts in per source; the provider owns admission and the local
worker snapshot, refuses busy work, validates plain bounded UTF-8,
and does not persist the supplied prompt into OBS source settings.
Soma does not set model paths, device or sampling parameters, and does
not retry accepted requests. It can draft a prompt through the managed
language lane, but sending requires an explicit confirmation. Provider
epochs identify admission; source-wide status does not establish
per-request completion. Image/music/speech synthesis remain owned by
their respective plugins, not Synapse. No autonomous dispatch.

## Persistent assistant profiles and bounded event reasoning

AgentProfiles is a separate version-1 local JSON store, with UUID identity,
bounded record count and UTF-8 fields, QLockFile cooperating-writer
exclusion, compare-before-write and QSaveFile atomic commits. An invalid
or externally changed file is not automatically overwritten. No secret
storage or encryption. The user explicitly authors/approves the saved
persona and notes. A name or note is not an execution permission.

Agents is a dedicated conversational view, independent of the strict
Assistant action proposal parser. The managed chat transport accepts
a bounded system/user/assistant message array, with role ordering
validated before transport; no tool roles or tool fields. Existing
single-message consumers use the same path without receiving agent
notes. The view retains at most four complete temporary turn pairs,
invalidates stale responses through generation and model revisions,
and clears conversation on selection, edit or scene collection change.
The store does not persist conversations or automatically ingest
perception, chat or retrieved documents.

Native frontend program-scene change events can drive a session-only,
visible-view, opt-in suggestion lane. The current scene label is the
baseline. New labels replace one pending label, expire after 30 seconds,
and admit at most one request per 15 seconds when the managed lane is
available. An in-flight older suggestion is discarded if another scene
arrives. Hiding the tab revokes permission synchronously. Scene labels
are model data, not instructions; no tool execution path is connected.
This is a first event-to-language path, not a background scheduler,
autonomous action engine, independent model per agent or private
semantic-memory tenancy.

## UUID-scoped agent recall and sensory suggestions

AgentMemory uses the existing authenticated local MemoryClient with an
agent-<UUID> collection and unique soma-agent://<UUID>/note/<UUID>
provenance per explicit note. The general Memory tab supplies endpoint
credentials, not the collection. A distinct bounded client owns the
agent memory request, and the entire result is rejected if any hit
has foreign or invalid provenance. This is routing validation, not
server-side authorization. No background ingestion or automatic
collection deletion on profile removal.

Recall preparation freezes the structured chat messages and presents
the exact user message containing retrieved data. A single-use
60-second review binds the agent, question, endpoint revision and
managed model revision. Changes or failed retrieval require a fresh
review or explicitly disabling recall. The ordinary temporary history
records the question and answer rather than raw retrieved documents.
The current user message is capped at 10240 UTF-8 bytes and total
conversation context uses the existing conservative 24576-byte budget.

AgentSignalGate reads already-admitted fresh perception summaries
(latest-first, at most two selected endpoints) and compares successive
sequence/signature pairs, ignoring confidence score formatting. Initial,
stale or reset observations establish no new trigger. It admits Sight
tracking summaries and Sound classification only, never transcripts.
Scene and sensor events share a latest-only slot and 15-second
admission interval. The existing context revision retires sensory
suggestions on provider invalidation. Events are text-only, independent
of conversation and semantic recall, and never dispatch tools.

## Scoped audience event ingestion

AudienceInbox subscribes to the existing Chatterino native
chatterino7_chat_event_v1 signal using the global signal observer only
while the user explicitly enables it for a single Twitch/Kick room.
This permits late provider registration without taking ownership of
the provider's signal definition. The callback filters the signal name
and exact scope, copies bounded data into a latest-only mailbox, and
does not wait for a busy reader. Lock contention conservatively
invalidates pending suggestions. Stop disconnects the callback and
clears the mailbox and bounded deduplication cache.

The control-thread reader checks live origin, consistent envelope
type/platform/room, message ID and bounded text. It projects a minimal
event type and scope, with optional public message text only; no sender
identity or provider raw metadata reaches inference. Moderation/reset
controls advance a revision and retire stale results. The Agents view
owns the visible-only subscription and uses the existing managed
suggestion lane. No Chatbus transport duplication, provider credentials,
chat send, action subscription or automatic ingestion. Consumer policy
cannot replace the provider's own sharing/ignore/moderation permissions.
No cross-module ABI changes.

The isolated real-provider probe compiles Soma's actual Synapse and
read_selected consumer independently against libobs. Sight face
discovery, positive landmark receipt and withdrawal passed. The
previous strict no-subject transition failure was resolved in Sight
commit dd276bf: its receiver wrapped an upstream filter's rendering
in a default-effect loop. Reusing the existing analysis-capture helper
preserves nested drawing; the same actual Soma probe admits
478 -> 0 -> 478 through AgentSignalGate with the overlay enabled.
Sound actual Whisper final transcript and withdrawal passed; the
event gate excludes transcript text. Actual CPU YAMNet also
produces Silence -> Speech -> Silence through the same gate.

## Read-only OBS inspection

InspectionCatalog enumerates public inputs/scenes and attached filters,
with bounded identities and a 128-target limit. Selected identities
are resolved again by UUID, parent identity, type and name; detached
or renamed targets fail closed. inspect_target copies a bounded
point-in-time snapshot of native source metadata, attached filters,
top-level item IDs/visibility and explicitly requested visible property
schemas (64 per family, property groups to depth four). It does not
retrieve raw obs_data settings or expose password, hidden or list
values. Provider get_properties is cooperative code; declarations
can contain provider-defined labels and are untrusted model data.

The distinct Inspect view can capture locally without a model. Prepare
constructs a bounded 12000-byte JSON payload with the user's question,
source snapshot and frontend output flags. It presents the exact
request for a single-use 30-second review, bound to target/question/
selected provider revision/visible tab. Explicit external selection reuses
the existing Connections target, with no sharing or fallback. No mutation tools are attached. In-flight
responses are retired on invalidation, not guaranteed server-side
cancelled. No persistent logs, group recursion or continuous inspection.

## Shared Linux model initialization admission

Soma managed generation/embedding joins the existing Sight/Sound
flock protocol using the identical pinned header. A nonzero GPU-layer
request checks shared audio pressure and tries the exclusive cold
initialization inode without waiting, before launching the owned
server. Busy or unavailable admission rejects the request explicitly;
Uncalibrated zero-layer requests remain independent; a matching
measured GPU allocation joins the same cold-start protocol even with
zero requested layers. Release the short shared pressure
observer before launch so audio can report subsequent pressure.
Hold the cold lease through authenticated readiness, failed start,
startup timeout or process exit; cancellation retires the target but
does not prematurely release a still-starting child's lease. All
checks run on explicit model-start control paths, never render or
audio callbacks. Non-Linux builds retain the existing within-Soma
GPU role exclusion; no claim of platform-wide coordination there.
This is cooperative startup admission, not a reservation of VRAM,
steady-state scheduling, real-time priority or preemption.

The audience and sensory prompt helpers are shared between the
actual Agents view and independent qualification probes. Audience
suggestions explicitly request concrete subject-specific advice
and no action execution. Real Chatterino Channel/ChatBridge
publication reaches the actual AudienceInbox with provider privacy
filters and native signal copying; the optional model probe passes
that same projection through Synapse and AgentConversation. This
uses synthetic public messages in an isolated real provider
application, not an authenticated Twitch/Kick session. No provider
implementation linked into the shipped Soma module.

## Measured managed-model admission and cost receipts

Synapse owns the last successful non-streamed managed text cost receipt
for the current healthy generation revision. It exposes elapsed latency,
optional server token counts, optional server-reported decode rate and
optional server-reported draft acceptance counts from timings.draft_n and
timings.draft_n_accepted, only when both are valid integers and accepted
does not exceed generated, to Models. These are not stream timing or
whole-system benchmarks.

The explicit profiling mode of soma-dispatch-test runs three bounded
text requests against a trusted local executable and GGUF with reasoning
disabled. The sampled NVIDIA process-allocation peak is a lower bound.
An importable receipt binds the exact executable/model file identity,
requested layers, context, threads, single-GPU UUID, driver, total memory
and relevant environment fingerprint; projector, MTP, embedding and
nondefault image-token configurations are outside this calibration.
The versioned model-cost-profile.json library holds at most 32 exact
configurations and preserves the largest observed peak on repeat import.
File identity stamps are compatibility evidence, not content attestation.

Matching starts check fresh NVML free memory plus the provisional 1024 MiB
broadcast headroom inside Linux cold-start coordination. Missing capacity
or an unmatched binding does not establish calibrated admission; ordinary
admission rules apply. Measured alternatives only load eligible settings
for the same model/runtime; explicit Start remains necessary. No eviction,
automatic fallback or steady-state reservation. See [managed models](../README.md#managed-local-models)
for the operator procedure and [qualification](VERIFICATION.md) for evidence.

## Standalone command-line boundary

The Qt Core/Network-only CLI reuses the model/agent/skill/workflow domain
stores, diagnostics, local HTTP/MCP discovery and pure overlay contract.
It has no OBS mutation or workflow execution authority, never launches
a model, and does not invoke MCP tools. Explicit local text chat is allowed.
Dry-run serializes against the loaded snapshot without writing or taking
a store lock; actual writes retain domain validation, atomic replacement
and compare-before-write protection. There is no automatic live dock
synchronization. The ordinary build includes the CLI target by default;
shared OBS packages exclude it. The standalone build supplies its own
install target. See [CLI contract](SOMA_CLI.md).

## Priority-aware generation dispatch

Synapse retains its existing single active client generation lane and
peer slot. Automatic agent suggestions use suggestManagedMessages
(maximum 128 tokens) rather than interactive chatManagedMessages.
canInteract distinguishes an interruptible suggestion from a busy
foreground lane; canSuggest requires an idle generation/peer lane,
ready managed model and available suggestion resources. Valid ordinary,
streaming, managed or explicitly authorized peer admissions retire
the automatic transport only. Shared validation precedes retirement;
invalid requests cannot displace work. The retired callback is delivered
on a later control-thread turn, and widget request/observation epochs
prevent stale output publication. No transparent provider substitution,
additional queue, cross-module callbacks or execution authority.
The Generate view associates Stop/destruction with its own accepted
chat revision instead of blindly cancelling another workspace's request.

Linux managed GPU suggestions use the shared pressure observer at
admission and at 250 ms intervals while active. The observer releases
immediately so it does not block future Sound pressure publication.
Pressure or unavailable lock defers or retires only automatic requests.
The UI reports idle/foreground/peer/automatic/deferred state.
HTTP abort is not evidence of server-side cancellation or kernel
preemption. No guarantee about latency, steady-state GPU capacity or
simultaneous provider performance. CPU requests and non-Linux builds
retain their existing independent resource behavior.

The optional actual sensory-model probe uses actual provider events,
AgentSignalGate, the shared sensory prompt, AgentConversation and the
new managed suggestion admission, with an explicitly selected existing
CPU model. It verifies topic relevance, not advice correctness, under
isolated OBS and synthetic input. The separate actual desktop fixture
covers manual priority and stale suggestion suppression in the Agents UI.

## Expanded native relationships and live diagnostics

Inspect retains exact source/attached-filter identity revalidation.
A bounded group walk reads public source placements and their owner
and root UUIDs, owner-local item IDs, group path, lock and visibility,
and finite owner-local visual transforms. Reverse placement discovery
scans public scene roots (128 roots, 512 visits, 64 results); nested
groups stop at depth four and nested scene references are direct edges.
A nonpublic or omitted item marks the snapshot potentially truncated.
Audio-only or uninitialized-video transforms are omitted. Group-chain
visibility is only the conjunction of item and enclosing group flags,
not effective program visibility. Filter indices describe native
enumeration, not arbitrary shader/data dependencies; immediate target
is an observed native edge. Numeric audio routing/monitoring metadata
and property choice count/format supplement the existing schema.
No saved source values, list labels/values or mutations are exposed.

Native frontend snapshots include host video/audio configuration and
cumulative render/video counters plus owned-reference stream/record
output status/counters. The opt-in visible-only monitor refreshes
these lightweight reads on a one-second Qt timer, separate from
property enumeration and immutable reviewed model prompts. Hiding
Inspect or collection reset disables the monitor. No GPU/CPU
attribution, bitrate calculation, live output control or realtime
callback changes. Actual output provider getters are cooperative
native code; absence/inactivity is distinct from observed counters.

## Managed lifecycle completion and role drafts

ManagedModel retains its authenticated loopback model-list probe
after first readiness, at a two-second interval. Synapse supplies
idle predicates for generation/peer and embeddings. A sample is
discarded if the lane is busy when it completes. Three failed idle
checks withdraw the target and advance its revision; the existing
onLost path revokes managed peer consent and retires managed requests.
A later valid alias response restores readiness on the same owned
child and advances revision again. Peer sharing must be explicitly
reapplied. The startup timeout reason survives child termination.
There is no auto-restart, provider substitution or active-inference
watchdog; the probe is a bounded authenticated endpoint check, not
an inference performance measurement.

Models maintains separate unsaved generation and embedding form
drafts. Role switching preserves explicit paths and resource settings
per role; saved profiles remain the persistent mechanism. File
browsing is disabled for the running role. Create rejects empty or
oversize drafting instructions and invalid one-shot prompt tags
before enabling submission, preserves admission receipts for unchanged
destination refresh, and distinguishes a missing request ID from an
actual ID. Per-source counters still cannot establish per-request
creative completion. Agents labels listening as waiting for eligible
provider events, not a claim of verified live login.

## Ticketed speech admission

Create prefers sound_tts_enqueue_local_ticket_v1 and reads
sound_tts_request_status_v1 using the same resolved public source
identity. Fallback to the legacy local-only procedure occurs only
when the optional ticket procedure is absent, never on refusal.
Sound associates a unique positive source-local ID with each queued
phrase, separately from its cancellation generation. A bounded
16-entry ledger stores states, not text. The worker reports terminal
audio_submitted only after all spoken chunks finish the clocked
submission path. Stop, disable, deactivation and incompatible settings
changes retire active and queued tickets. Failed synthesis or playback
reports failed; already terminal outcomes remain immutable. Cancelled
or failed can mean some earlier chunks were already submitted.
The latest Create receipt remains session-only, not a persistent
history or proof of audience audibility.

## Provider diagnostic projection and host interval counters

Inspect revalidates selected public source or attached filter identity
against the bounded catalog, obtains an owned OBS reference, and calls
only known cooperative read-only provider procedures. Supported
contracts include Sight inference status and generator stats, Sound
STT v2, YAMNet device, RVC, DDSP, DAC, TTS and diffusion status, and
Streaming Media playback/audio health v1. Provider strings are restricted
to known categorical phase/health/status values. Raw transcript, error,
backend path, title, prompt, and media URL are not projected. Integer
and float fields follow each producer ABI explicitly (libobs calldata
storage cannot distinguish same-size numeric types). Unsupported,
removed and stale observations are distinct. STT transcript_available
is not a readiness signal. The media phase is unknown without a
nonnegative sample age of at most 2000 ms; queue and overflow counters
are separate observations. Streaming Media may also expose the optional
`streaming_media_buffering_health_v1` extension. The consumer independently
validates its integer fields and sample age (0–2000 ms), exposes a nested
`buffering` object with contract and observation status, and omits numeric
values for unavailable or malformed observations. A missing procedure leaves
the extension absent, not zero. A valid `currentMs=-1` means no current
observed episode; the current duration is omitted. Counts and sampled
durations apply to the producer's current load/recovery/seek epoch, not a
network throughput measurement, and are not atomic with the separate playback
phase sample. Visible Diagnostics presents observed durations and freshness;
reviewed inspection JSON carries the same bounded data. No restart, seek,
action or auto-recovery.

The existing visible-only diagnostics timer samples host counters and
the selected provider without inspecting property schemas or sending
a model request. PerformanceDelta uses monotonic elapsed time, skips
the first sample, and refuses an interval across observed counter
rollback, configuration changes or a gap over five seconds. Output
stream/record counters remain cumulative. Host render and video
intervals are not per-source attribution, and counter resets between
samples may not be observable. Provider health can be included in an
explicitly reviewed immutable inspection snapshot, not implicitly
added to background agent context.

## Managed multimodal embedding boundary

EmbeddingGemma 2 is the preferred checkpoint for future omni memory
as requested by the user. ManagedModel accepts an optional local GGUF
projector for either model role, validates its independent path
and header, and passes it via --mmproj; explicit CPU selection also
disables projector offload. Saved version-one model profiles have an
optional backward-compatible projector string. Generation and
embedding drafts remain separate. No automatic model download,
process launch, or replacement of an existing profile.

Synapse keeps text and explicit media embedding requests on the same
single managed embedding lane. Media requires a configured projector
on the ready owned server and accepts bounded PNG/JPEG/WAV bytes,
encoded in the server's documented nested input/content schema.
No remote media URL, filesystem path sent to the server, implicit
fallback, live capture or auto-ingestion. The existing authenticated
loopback transport and 256 KiB request limit apply; media is limited
to 180000 raw bytes. Vector validation rejects nonfinite and zero-norm
outputs. A configured projector alone does not prove multimodal
capability; actual semantic input sensitivity is required. The test
button is explicitly a standalone embedding test, not memory storage.

Future durable index: use an explicit embedding-space identity
(checkpoint/hash, quantization/projector, task-prefix contract and
dimension), modality and source/time provenance; incompatible
vectors must not be searched together. Preserve the existing Chimera
path until the managed index is actually qualified.


## Multimodal-first generation

Mat requested multimodal LLMs as a priority, not merely text generation
over extracted metadata. Preserve distinct model roles: a lightweight
visual observation candidate (LFM2.5-VL), a deliberate multimodal
reasoning candidate (upstream Gemma 4 E2B Instruct Q4_0 and matching
Q8_0 projector, qualified for basic visual and spoken-word reasoning
with b11457), and EmbeddingGemma 2 for retrieval. These are distinct
candidate roles, not automatic routing policy. The existing finetuned
E4B passed visual tests but failed audio semantics even with a
replacement chat template; do not promote it to an audio route.
Text-only models remain usable. The managed projector configuration is
optional for either role, independently saved in each draft/profile.

The explicit local-media encoder is shared by generation and embedding
clients. It admits bounded caller-owned PNG/JPEG/WAV bytes only, creates
inline base64 content parts, and does not accept URLs or server paths.
LlamaClient keeps the existing generic string-message interface strict;
the dedicated chatMedia API constructs one user message with question
and media. Synapse requires an owned ready generation target with a
configured projector, validates the request before retiring background
suggestions, and uses its existing interactive lane, revision, model
loss and cancellation semantics. No peer/background media grants.

Generate has a distinct one-shot media action for a ready managed
model. Non-streaming only; no prepared memory/perception context
silently omitted. The file picker is explicit, and model revision,
question and token budget must remain unchanged across it. No automatic
retry if the media request fails. A projector is configuration, not
modality capability proof. Actual visual and audio semantic tests
must qualify a model/runtime pair separately. Future live evidence
must be bounded, consented, timestamped and source-specific, with no
generation on the render/audio callback threads.


## Gemma 4 joint media, capability negotiation and tuning

LocalMedia carries caller-owned typed bytes; the dedicated batch builder
validates at most four items, 180000 aggregate bytes, 8192 question bytes
and the actual encoded 256 KiB JSON payload before retiring a suggestion.
It preserves ordering within modalities and emits images, question,
audio per Gemma guidance. Generic text messages remain text-only.
The generation file picker supports multiple explicitly selected files,
revalidates model revision and question/token settings, and refuses the
whole selection on an invalid member; no partial submission. Existing
single-media APIs wrap the batch path. No video URL/file path is sent.

Authenticated managed /v1/models reads parse the matching alias's
architecture.input_modalities, with bounded string arrays and explicit
text membership. Older or malformed metadata is unknown, not an
unsupported declaration. A ready target with a projector plus a declared
negative image/audio modality refuses that input before dispatch; the
embedding media path shares the check. The Models status distinguishes
runtime declaration from absent metadata, not model semantic ability.
No extra network polling, provider substitution or automatic routing.

Managed speech output requires an explicit bounded `architecture.output_modalities`
audio declaration independently of input audio. LocalSpeechClient posts only
to the authenticated owned loopback server's `/v1/audio/speech` endpoint,
with a fixed 4 MiB response cap, deadline, redirect rejection and PCM16 RIFF
validation. It participates in Synapse's existing interactive admission,
revision, cancellation and managed-loss lifecycle. Stagehand's explicit WAV
export checks the selected destination across synthesis and uses an atomic
file save; it never routes audio to OBS or automatically plays it. Ordinary
Sound Read aloud remains independent. The dedicated Generate transcription
request sends one bounded WAV with the ASR system prompt and greedy text
sampling, using the same native media request lane. Generic multimodal
questions preserve their existing ordering and behavior.

Optional generation MTP drafter has a separate absolute readable GGUF
path distinct from model/projector, no embedding role, a configurable
draft budget from 1 to 64 (default three), and draft GPU layers equal
the explicit target selection. Alternatively an explicit self-speculation
flag selects the compatible runtime's built-in ngram-simple mode with no
separate drafter and passes the same budget as its maximum draft m-gram
length; it is generation-only and mutually exclusive with an MTP drafter.
Image token limit defaults to zero (model default); explicit 70–1120
requires a projector. Version-one profile JSON stores optional fields
mtp_draft, mtp_draft_max, self_spec and image_max_tokens; old profiles
read with empty/zero/false defaults and draft budget three. Resource
settings remain explicit, no silent CPU fallback.
The b13016 prerelease is qualified separately; older selected servers
may reject new options and report startup failure. No MTP performance
guarantee or native tool dispatch.


## Explicit source evidence capture

Evidence is a separate local workspace, not a background agent grant.
It resolves a selected public top-level OBS source identity (UUID,
type, name) through the existing bounded inspection catalog. Attached
filters, private sources and removed sources are not capture targets.
No source activation, unmute, scene switch, or persistent setting
mutation is performed by the production capture path.

VideoEvidence owns one source reference and a one-shot main-render
callback. Width and height are sampled before admission; changed
geometry, hidden/disabled/removed sources refuse. A dedicated
aspect-preserving <=256x256 RGBA texrender and stagesurface are created
and destroyed on the graphics lane. Projection, matrix and blend
state are paired around the source draw. Custom draw sources render
directly; ordinary sources use the base Draw effect loop, following
Sight's existing source capture distinction. The map copies validated
active rows into fixed caller-owned storage before unmap. The atomic
terminal state publishes the completed copy; callback removal drains
access before GUI QImage copying/JPEG encoding. No recurring readback,
no zero-copy or nonblocking guarantee. A second source draw can be
expensive or produce a different frame than the program composition.

AudioEvidence owns one source reference and a source audio callback,
preallocates 32000 int16 samples and publishes completion atomically.
Libobs callback serialization is assumed for this source. No file
I/O, allocations, model calls or explicit blocking lock in the receiver.
Global OBS audio rate/layout is captured at admission and checked
at completion. First one/two planar float channels are averaged,
clamped and box-filtered using a rational accumulator to 16 kHz.
Reject muted packets, invalid frame counts, missing first plane,
timestamp deviations >100 ms, and incomplete/disabled/removed
captures; no silence padding. After removal drains callback access,
the GUI encodes a 64044-byte little-endian two-second mono WAV.
Both capture buffers are bounded and cleared on stop; not a guarantee
of secure memory erasure. Audio is source-level, not output mix.

GUI owns admissions, timers and payloads, with separate 3s frame/4s
audio deadlines and 30s review lifetime. Source identities are
revalidated during capture/review and at send. Capture labels contain
UTC completion observations, not synchronized producer time. Send
passes only selected bytes and explicit question to the existing
managed multi-media path, which enforces modality and size limits.
A submitted request consumes the review; cancellation affects only
the owning chat revision. On source selection, collection transition,
hide, refresh or destruction, retire both callbacks and clear evidence.
No automatic generation, persistence, broadcast, cloud fallback,
provider raw media export, or real-time capture promise.


## Persistent managed semantic index

LocalIndexBinding is owned by Synapse, beside the managed embedding
model and independently of Chimera. At managed embedding launch, the
selected executable, weights and optional projector are recorded as
absolute path, canonical path, size and modification time. Explicit
bind hashes the complete file bytes in a QThread, checking the recorded
stamps before/after and interruption between 1 MiB chunks. The ordered
artifact digests and fixed raw-v1/mean-pooling protocol, context,
GPU layer, CPU thread and image-cap settings form the versioned
SHA-256 space identity. Binding is only usable for the same ready
managed revision with unchanged stamps. No index migration across
different runtimes/settings or model aliases alone. It does not
fingerprint dynamic runtime libraries or protect against hostile file
replacement that preserves all observed metadata. Worker shutdown
requests interruption and joins; a blocked disk read can delay teardown.

VectorIndex owns a bounded version-one JSON file per space. A put or
delete acquires a nonblocking QLockFile, reloads and validates the
current bounded file, then commits QSaveFile with owner-only permissions.
No corruption overwrite, implicit eviction, or cross-space vector
comparison. Rows carry UUID, MIME, source, user note, UTC insertion
time and numeric vector. Vectors must be finite, nonzero-norm and
at most 2048 dimensions; dimensions agree among existing rows and
queries. Exact cosine ranks at most 128 rows and returns five hits;
8 MiB cap and all writes are explicit. Empty spaces contain no vector
dimension evidence. This deliberately modest index runs on the control
lane, not an audio/render callback. Disk write latency has not been
benchmarked. The persistent data contains no media bytes or credentials
from managed endpoints; user notes/labels are still sensitive data.

Synapse storeLocal/searchLocal share the existing owned embedding
lane, capture model revision and space at admission, and verify both
before committing or searching a response. Text embeds the raw note;
media embeds the caller-owned bytes and stores the authored description
as metadata, not a generated caption. Raw-v1 is the explicitly
qualified fixed encoding contract; task-specific prefix optimization
would require a separate space and new qualification. Cancellation
before response processing discards the callback; already committed
writes remain. No automatic memory insertion from chat or sensory events.

Local memory uses explicit bind, store, query, record refresh and
confirmed single-record deletion. Polling is visible-only. Evidence
can remember a selected reviewed modality with an authored description
and source UUID/name plus completion time. The explicit write may
finish after hide, while review state is cleared and obsolete UI
callbacks are suppressed. Stored vectors are not raw frame/audio
archives. Reviewed shared Local memory recall is available; no automatic
retrieval or autonomous provider grants. Keep existing Chimera and per-agent
collection boundaries unchanged.


## Reviewed shared memory recall

LocalRecall consumes an internal search receipt containing the space,
binding revision and at most five records. It rejects empty, malformed,
duplicate or foreign/stale results, including nonfinite/out-of-range
cosine scores. The record UUID, MIME, source, note and UTC timestamp
must match the selected current VectorIndex. Its evidence serialization
contains only the reviewed metadata, explicit shared-local scope,
embedding-space identity and raw_media_available=false, not vectors
or media bytes. Before submission the same binding and exact reviewed
records are checked again. A removed or changed note is invalidated;
an unrelated insert does not revoke previously reviewed evidence.
Similarity scores are retrieval scores, not confidence.

Every explicit bind increments the binding revision, even when
artifact hashes are unchanged. Pending store/search callbacks verify
that revision as well as model revision and space identity before
mutating/querying storage. Generation and agent recall use the shared
embedding lane, independent of the generator. View-owned epochs and
QPointer guards retire late responses on edits, scope changes, hide,
model/binding changes and destruction without cancelling another
view's work. Pending shared embedding may finish after review
retirement; no automatic model dispatch follows.

Generate selects either shared Local memory or Chimera, with optional
perception; the shared route requires the owned managed generator.
Existing bounded prompt composition preserves evidence as JSON data,
and rejects a shared-recall preparation if no memory record fits.
The existing 15-second exact-prompt review applies. Agents select
shared-local recall separately from their per-agent Chimera collection;
shared selection disables private collection writes and resets on
assistant selection. The same 60-second reviewed user-message and
conversation budget apply; over-budget evidence is refused. Agent
background suggestions continue to use only their existing explicit
event context, never shared retrieval. No implicit memory ingestion,
raw-media recovery, cross-agent private collection access or new
execution authority. Both view paths consume the review on accepted
submission. Revalidation is a control-thread check, not a filesystem
transaction spanning model inference.


## Sparse temporal source evidence

TemporalEvidence is a control-lane accumulator for exactly three
JPEG samples from an explicitly selected public video source.
Admission bounds each retained sample to 38000 bytes and requires
monotonic relative completion observations at least 1000 ms apart,
within a 7000 ms overall deadline. Evidence schedules successive
existing one-shot VideoEvidence captures, never a continuous
per-frame recording. It revalidates source identity, cancels on the
existing review lifecycle, and refuses partial sequences. A smaller
192-pixel image may be encoded when a 256-pixel sample exceeds its
byte budget. The final 576x224 JPEG sheet has numbered left-to-right
panels with aspect-preserving 192px image slots. It is built on the
control lane and limited to 100000 bytes. The separate optional
64044-byte audio window is still independent and unsynchronized.

The temporal prompt identifies left/center/right order and relative
completion observations; these are GUI observations, not producer
timestamps. The request is the contact-sheet image, explicit question
and optional independently captured audio, through the same owned
authenticated media path. It does not change the general multi-image
API or interpret sampled frames as native video. The contact sheet
was chosen after actual E2B returned the wrong order for correctly
ordered separate image parts. A three-panel sheet passed the two
contrasting color fixtures, without changing model or runtime.
No automatic capture, model routing, persistence or temporal
embedding. Existing single-frame Remember remains separate. There
is no graphics performance or producer-clock synchronization claim.


## Native structured action proposals

The opt-in Assistant route uses a fixed six-function vocabulary and
snapshot-specific target enums. No empty categories are advertised.
The bounded catalog is placed in the system message alongside the
proposal policy; the user question is a separate message. The owned
managed endpoint receives tools, auto tool_choice, temperature zero
and nonstreaming request through the existing LocalJsonClient.
Synapse admits the request on the existing interactive generation
lane, retires only a background suggestion, and uses the established
chat revision, cancellation and managed loss callback.

The decoder accepts exactly one assistant choice finishing with
tool_calls, one call in single mode or up to four in workflow mode,
nonempty bounded distinct IDs, the fixed allowlist, and JSON string
arguments with exactly target/value. Target must be in the advertised
enum, values must match boolean or finite [0,1] linear volume, and
scene switching requires true. Calls become canonical op/target/value
proposals, not execution. Existing WorkflowReview applies independent
property, identity, no-op, expiry, exact expected state and native
readback checks; no additional mutation authority is introduced.
No call result is sent back for recursive tool execution. No native
tool exposure through ordinary chat, agents, peer inference or
memory. Free text and malformed native outputs are not silently
retried as JSON proposals. Discarding a reviewed proposal or editing
the question while a review is pending retains its validated actions
and prior question as bounded revision_context in the next prompt;
provider, native/JSON mode, workflow mode, perception-context mode and
external-target changes clear it, and oversized revision context is
dropped rather than blocking an otherwise valid prompt. Prompt policy
is not a security boundary; actual model misinterpretations require
human review.


## Stagehand domain guidance

DomainSkills is a control-thread-owned catalog of four native-adapted
Stagehand workflows and up to twelve explicit imported text skills.
Built-ins are enabled by default; imports start disabled and match
only exact enabled names. The deterministic selector scores explicit
names first, then built-in topic patterns against the original user
question (never recalled evidence or event text). Stable selection
is capped at three entries and 4096 UTF-8 bytes; no partial body.
Import supports a deliberately small name/description frontmatter
subset, UTF-8 and 4000-byte bodies, without following references or
executing code. Duplicate built-in/import names are refused.

Version-one agent-skills.json stores disabled built-ins and imported
records. QLockFile, snapshot comparison and owner-only QSaveFile
prevent accidental lost updates; malformed files are preserved and
disable selection until reload. No configured path means read-only
bundled defaults. Every successful mutation/reload advances revision.

Assistant adds guidance to its JSON proposal prompt or native
system policy; the exact user question is still separate for native
function calls. The action catalog, schema, review and execution
authority are unchanged. Pending proposals bind skill revision.
Foreground AgentConversation includes the guidance in its system
message within existing context budgets; reviewed recall displays
the selected guidance and binds revision. No automatic selection
for background suggestions, generic Generate, peer calls or media
requests. Skill text is guidance, not a security boundary, and
cannot create new execution authority.


## Native scene placement transforms

The sixth action is set_scene_item_transform. Each eligible top-level
scene item carries a transform snapshot including position, scale,
rotation, crop, alignment, bounds state, source dimensions and canvas.
The tool schema enumerates only eligible IDs; video must be initialized,
source dimensions positive, the item unlocked, not a group and
OBS_BOUNDS_NONE. The JSON/native paths share the same strict value
validator: x/y and scale_x/scale_y pairs are complete, rotation may
be independent, alignment is one of nine OBS anchor flags, and optional
crop is an absolute four-integer [left, top, right, bottom] array in
source pixels with at least two pixels remaining on each axis. Keys are closed and finite values bounded. One
combined transform is one workflow property. No-op and duplicate
transform actions are rejected.

The review binds owner/source identity, owner-local scene item ID,
and exact prior placement state. Before mutation the current snapshot
and actual native item are revalidated. obs_sceneitem_set_info2
receives the current transform with requested coordinates/scale/rotation/alignment changed; explicit crop
uses obs_sceneitem_set_crop. Unrequested crop and other state are preserved. Exact readback compares
the expected float-representable state, not the model response. A
nonmatching readback stops the workflow, without automatic rollback.
Coordinates use the resulting alignment anchor; changing just the anchor
preserves numeric coordinates but can move visible pixels. This is not an
automatic layout solver, group traversal or broad property editor.


## Persistent reviewed workflow recipes

SavedWorkflows stores a version-one local JSON library next to managed
model profiles. Each recipe has a generated ID, bounded name, exact
collection name and one to four independent allowlisted actions.
ActionReview exports the target UUID/name, owner UUID/name and
owner-local item ID where appropriate, together with the desired
value. No transient catalog index or old expected value is persisted.
The bounded 32-entry/256 KiB library rejects duplicate names in a
collection, invalid operations, malformed values and duplicate
property identities. QLockFile, snapshot comparison and owner-only
QSaveFile preserve corrupt/conflicting files rather than overwrite.

WorkflowReview rebinds a saved recipe to the current catalog by exact
identity and collection, requiring one match. Normal model proposals
still reject no-ops. Saved preparation explicitly recognizes satisfied
steps and retains their current-state guards. All remaining steps
and initially satisfied guards are checked again before each
confirmation. A completed action is consumed before mutation as
before; already-executed steps are not rolled back or continuously
enforced. All-satisfied preparation has no executable step.
The normal native executor still revalidates the actual target and
reads back the result. A fresh review is limited to 30 seconds.

The Assistant's saved-review path is independent of managed model
readiness and skill revision; it binds the library revision and
collection instead. A model-generated review continues to bind the
managed revision and skill revision. Saving pending steps requires a
current review, but performs no OBS mutation. Collection change,
discard and stale state retire the review. No scheduler, autonomous
grant or event handler is introduced.


## Session-scoped scene-entry automation

SceneAutomation owns a copy of one authorized SavedWorkflow, its
library revision, collection, exact trigger scene UUID/name, last
observed program scene, monotonic cooldown and a pending epoch.
The Assistant presents the exact authorized operations in a separate
plain-text confirmation; default Cancel. After confirmation it
revalidates the current catalog and library revision before arming.
No immediate execution and no persisted authorization. Scene-switch
operations are not admissible. Automatic recipes use the same
six-operation validation and exact native executor, excluding scene
switching, without any model or peer inference call.

Outside Studio Mode, native frontend scene-change observations
feed the gate. Only a transition from another observed program
scene to the trigger scene admits a ticket; duplicates are ignored.
A control-lane zero-delay callback consumes the ticket, rechecks
current program/collection/library, then prepares a fresh
WorkflowReview. Stale tickets are not executed after leaving the
scene. The original four-action limit, initially-satisfied guards,
native preflight and per-step readback remain. An overlapping
manual review is retired before automatic mutation. No automatic
rollback, retry or scene chaining. Failed preflight/readback
disarms. Entries during the five-second monotonic cooldown are
discarded. Collection and scene-list changes, Studio Mode entry,
library revision changes and shutdown revoke the session grant.
A QObject-owned deferred callback is destroyed with the dock.
There is no polling of scene contents on render or audio threads,
no durable automation rule store or general automation scheduler.


## Overlay Kit composition

OverlayDraft is a flat bounded JSON appearance object, independently
validated against a 57-option subset of the producer's public
OPTION_DEFINITIONS at f6e7f17 (factual keys/types/constraints, not
renderer code). The managed model receives only the chosen view's
appearance catalog and existing draft. The parsed patch is merged
and revalidated; no model-provided URL, origin, channel, script or
arbitrary option reaches OBS. Model readiness and epoch bind draft
completion. Manual editing remains available without inference.

Soma constructs source and Studio URLs using the actual canonical
query mapping and fixed local/hosted origins. Studio handoff is a
separate explicitly confirmed browser action because the real Studio
imports and persists settings and may use existing connections.
Standalone preview=1&live=0 does not seed samples on its own;
Studio's sample controls provide the actual preview. No duplicate
rendering, transport implementation or silent hosted fallback.

New source installation requires an explicit validated room and
fresh collection/scene UUID/name, visible confirmation of URL and
destination, actual browser_source registration and no existing
source of the canonical name. The native executor creates the
source and scene item and checks settings and placement; no retry on
uncertain readback. The local relay's actual active rooms remain
producer-owned; URL channel is not a scope guarantee. Existing
source settings are never overwritten. No automatic installation,
agent mutation grant or automation rule is introduced.


### In-place overlay updates

Existing overlay discovery uses public Browser Source inputs and
recognizes the exact local/hosted/Pages Chat and Wall paths. It reads
a bounded original URL, validates the supported appearance subset,
rejects ambiguous controlled keys, preview and dynamic profile links,
and keeps the rest of the URL opaque. No connection fragments or
unsupported values enter model prompts or the appearance editor.
Patching replaces only changed supported query fields in their
original position or appends new fields, without re-serializing
unrelated fields, repeated room selections or fragments. An empty
or unchanged patch is a no-op. The Studio handoff is separately
derived from merged supported appearance fields, with all opaque
connection fields removed and the original recognized origin/path
prefix retained.

The UI binds the loaded snapshot to the current collection and
an edit epoch. Update confirmation shows the exact changed
appearance values and warns that all placements share the source.
After confirmation the executor enumerates public sources again,
requiring exact UUID, name, Browser Source type, non-file mode
and original URL. Only the URL delta is passed to obs_source_update;
readback verifies the same identity and updated URL. No placement
or other settings mutation, no retry after uncertain result. A
stale edit is retained but disabled until explicit reload; changing
collection retires the edit. Source discovery is bounded to 512
visits and 64 matches; no live provider reachability guarantee.


## Local MCP client and reviewed arguments

McpClient is a control-thread Qt Network owner of one explicit
loopback Streamable HTTP session. It negotiates the classic protocol
(2025-03-26 through 2025-11-25), verifies the tools capability,
sends notifications/initialized, retains a bounded printable session
ID and sends the negotiated protocol version on subsequent POSTs.
The original endpoint is fixed; cookies/auth reuse and redirects
are disabled, proxy is bypassed, no OAuth or credentials. No
server subprocess or automatic connection.

Each request has a distinct JSON-RPC ID and a bounded 15-second
deadline (60 seconds for tools/call), with response bytes capped
at 256 KiB. Completed JSON and SSE POST responses are parsed as
matching JSON-RPC objects. Unsupported server requests,
list-changed notifications during a response, malformed/oversized
catalogs, repeated cursors and mismatched response IDs fail closed.
No SSE resumption or independent GET stream; no protocol-era
fallback. Catalog max64 definitions/max4 pages, exact definition
comparison before each reviewed call, no app-level retry.
A network failure after invocation is an unconfirmed outcome,
not proof that no external action ran.

SomaMcpWidget owns the connection and selected tool. Local model
drafting supplies a selected definition and explicit question only;
returned JSON object is editable, never dispatched automatically.
For repeated per-tool argument drafting after a same-tool model draft,
edited arguments produce a bounded revision context containing the
previous draft and reviewed arguments as untrusted feedback; invalid,
oversized, unchanged or cross-tool drafts do not carry. This foreground
path alone requests JSON-object response format and temperature zero;
ordinary chat defaults and native OBS function calling are unchanged.
Epoch, client revision and selected provider revision bind completion.
The shared foreground provider control selects the managed or existing
Connections model without changing the MCP endpoint. External drafting
uses the same Synapse foreground lane and JSON-object response format;
no automatic retry or provider fallback. Review uses a
plain-text modal with exact endpoint, tool and arguments. A fresh
tools/list must still include the exact descriptor. No local full
JSON Schema validation, no use of server annotations as authority,
no automatic model continuation with results. The tool server
remains responsible for validating and executing the request.
Collection change/disconnect retires the connection and draft;
explicit disconnect requests best-effort session DELETE. Client
destruction aborts owned network activity; no guarantee of remote
cancellation. UI status is refreshed even when the dock is hidden
on request completion or revision change.

## Proactive musical structure suggestions

Inspired by Prosophor's separation of detection from agent execution
(https://github.com/Swair/prosophor), Soma extends its existing visible
Agents suggestion lane rather than adding a second agent engine or
running external trigger scripts. No Prosophor code or dependencies
are linked.

The "Suggest on musical structure changes" source reads the optional
Timeline music-intent v1 snapshot on the existing 200 ms GUI timer.
It uses the byte-identical shared wire header from Renderloom. No
provider is queried before OBS initialization; absent or malformed
snapshots fail closed. Four structural lanes are eligible: chorus
power, breakdown relief, transition fill and silence tension. Beat,
accent, vocal-phrase and lyric lanes never trigger inference here.
A rising normalized level of .65 arms a latched cue; release at .15
or less permits another onset. If simultaneous, the strongest newly
crossing lane wins. Initial, stale, repeated, frozen and discontinuous
observations establish baselines rather than emitting backlog.
Discontinuity uses position/time deltas (a gap over 750 ms, non-forward
position or deviation over 500 ms). Small seeks indistinguishable
from ordinary clock motion and short cues missed by sampling are
not guaranteed to be recognized.

The latest music proposal has a 3-second pending lifetime, shares
the existing 15-second automatic admission cadence and yields to
other pending/in-flight nonmusic suggestions and foreground work.
Loss of the music context retires its pending/in-flight/displayed
suggestion. Only cue kind, strength and position are supplied in a
bounded text prompt; no raw audio or lyric content. The current saved
profile and managed local model are used with existing render/GPU
pressure guards. No tools, mutation, new background process, cloud
fallback, or automatic memory writes. Hiding the view, resetting the
profile or changing the managed model disarms the source. This is an
additional concrete trigger family, not a general autonomous agent,
persistent scheduler or independent session per companion.

Qualification: deterministic gate tests, full 25/25 CTests, and
isolated real Timeline/Soma OBS host using a deterministic authenticated
local model endpoint. Authored chorus produced the specific fixture
response; beat ignored, scene and transcript unchanged, pause retired
the result, seek re-baselined, cleared provider unavailable and hide
revoked selection. Initial dock-only test crashed in obs_get_module
before OBS initialization (confirmed by backtrace); initialization
guard fixes it and all tests passed again. Real model response quality,
live production timing and persistent background behavior not qualified.


### Foreground provider selection

Media and Agents reuse the MCP/Inspect foreground provider control and
the existing Connections target. Synapse accepts bounded structured
messages from explicitly selected loopback providers in the existing
interactive lane. No duplicate runtime, sharing, fallback or automatic
external background inference. Media retains the draft editor and the
separate Sight/Sound submission path; provider revisions retire pending
text inference without discarding completed drafts. Agent provider
revisions bind the temporary conversation, recall review and reply
lifetime; changing them clears the temporary context and disarms
suggestions. Managed-only event suggestions retain resource admission.
