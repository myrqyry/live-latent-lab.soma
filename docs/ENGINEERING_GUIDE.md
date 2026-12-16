# Native OBS engineering guide

> Inherited reference guide: Soma is a dedicated native dock. Media demo
> implementations, generator and feature-matrix examples described below
> belong to the canonical Loam OBS starter, not this repository. Follow
> Soma's README, current CMake and caller scripts for actual qualification.

These are reusable design constraints distilled from the OBS-specific Meristem
skills and actual Loam plugins. They are not a substitute for the installed
SDK, project-specific requirements, or tests. Start with the applicable
profile rather than copying a mature plugin wholesale. The template contains
only the minimal native module today; the profiles below describe how to
extend it, not shipped archetypes.

## All native plugins

**Compatibility and identity.** Choose the supported OBS major/minor before
writing code. A newer libobs API module will be rejected by an older loader.
Build against the oldest compatible API or produce explicitly versioned
packages. Read the matching SDK headers and real OBS logs before accepting
an API review finding. The module identifier, public display name, archive
name, source type ID, instance UUID and bundle ID have different purposes;
keep stable persisted identifiers across display-name changes. Resolve
module-owned files with obs_module_file; release libobs-allocated paths
with bfree. Do not resolve from the working directory.

**Ownership.** Distinguish owned and borrowed references at each API
boundary. A returned obs_data_get_obj/array is owned; scalar/string getters
and obs_sceneitem_get_source return borrowed data. Use the SDK's own
obs.hpp where C++ fits: OBSData::TakeOwnership for an acquired reference,
OBSSource/OBSScene with the appropriate ownership constructor,
OBSProperties for owned properties, OBSWeakSource for delayed work. Inspect
the matching header first. Do not invent another universal refcount wrapper.
Pair every callback registration with removal; disconnect signals before
destroying their context. Stop submissions, invalidate generations, stop
timers/workers, then release callbacks, widgets and owned data in an order
that respects the actual dependency graph. Never let a destructor run while
its callers can still enter it.

**Scoped scene-item operations.** Resolve an exact placement using its
owning scene identity, item ID and expected source UUID. Names are display
labels, not persistent identity. Retain the owner and the scene item across
any caller-supplied visitor, including exceptional exits; a borrowed source
pointer or manual release after the visitor is not sufficient. Test failure
with a throwing visitor and a weak reference that must expire. Batch related
transform fields using a read-modify-write of obs_transform_info through
obs_sceneitem_get_info2/set_info2 where available; preserve untouched fields
and reject an invalid member before submitting the batch. One setter does
not imply atomicity across threads. Respect host coordinate quantization:
OBS 32.2 snaps ordinary scene positions to half pixels.

**Native capability discovery.** Enumerate declared obs_properties rather
than guessing from saved data or parsing widget labels. Re-resolve target
identity at action time, validate filters against their actual owner and
invalidate deferred work when a scene collection changes. Bound recursive
property traversal and output. Read-only introspection should omit sensitive
and compound setting values by default. Expose versioned optional source
actions rather than making another plugin or script runtime mandatory.

**Settings.** Defaults use obs_data_set_default_*; defaults do not migrate
explicit stored values. Use a version or a narrowly recognizable legacy
signature and preserve unrelated customized values. Test fresh defaults,
saved custom settings and legacy migration independently. Modified-property
callbacks return whether layout needs rebuilding, not whether the value
changed; property IDs must be unique.

**Logging.** Use bounded state-change diagnostics; no per-frame spam,
credentials, signed media URLs or unfiltered provider errors. The starter
has a stack fast path and allocation-failure fallback for the log format,
not a hard-real-time guarantee. Log actual selected backend, feature
availability and meaningful failure boundaries.

## Choose the smallest fitting runtime profile

| Profile | Ownership boundary | Required evidence beyond compile |
| --- | --- | --- |
| Deterministic video/filter (HyperShader, EmuLens) | Graphics context owns GPU objects; reusable pass resources | Actual effect compile, binding, pixel response, passthrough/failure and resize/reset |
| Deterministic DSP (HyperDSP) | Audio callback owns bounded processing; diagnostics handed off | Signal response, finite/bounded samples, bypass/latency, actual OBS audio |
| Neural vision/audio (Live Latent Lab) | Worker owns models and inference, bounded handoff across real-time lanes | Real selected model/provider result, generation change, cancellation, unavailable vs degraded |
| Media/codec (Streaming Media, Framerot) | Decoder/codec/network worker owns external I/O | Real playback/codec output, deadline, seek/reset, queue pressure, shutdown |
| Native dock/automation (Aftermarket, Unscene, Timeline) | GUI thread owns widgets and native action dispatch | Actual widget geometry, theme/selection/focus and real OBS action |
| Optional data or event integration (URL Source, native producer/consumer) | Producer owns execution/data, consumer owns read buffer and selection | Provider absent, stale or rejected, real producer and real consumer path |

Avoid mixing these profiles solely to share code. Preserve the deterministic
vs neural split: an inference integration belongs with an explicit provider
boundary, not silently in a DSP or render callback.

### Video and GPU

Use graphics-context guards around resource create/destroy/mutate outside
automatically graphics-safe callbacks. video_tick is not automatically
graphics-safe. On a native filter, begin -> set parameters -> end; when
obs_source_process_filter_begin returns false, return without a second draw.
Use skip_video_filter for a pass that cannot render. Use color-space-aware
begin when appropriate, actual OBS RGBA helpers for color settings, and the
named technique end if it is not Draw. Direct rendering is a bypass contract,
not a ban on neighboring-pixel sampling.

Reuse persistent render targets, allocate optional backing textures on demand
where justified, and assign every GPU resource exactly one owner. Keep
feedback reset semantics explicit on resize/configuration change. Do not use
fixed shader budgets or hardcoded backend assumptions without checking the
target SDK/hardware. A successful setting readback is not proof of the final
GPU binding: inspect bindings after intervening shared passes, then verify
extreme settings change pixels. Use pass bisection and simple diagnostic
effects before changing artistic math. Separate native effect files from
exeldro shaderfilter's injected ABI; verify premultiplied alpha and temporal
feedback against that actual host.

### Audio, workers and clocks

Keep audio callback work bounded and preallocated where practical. Never
do network/file I/O, model loading, codec work or potentially unbounded
synchronization in a real-time callback. Ordinary OBS audio is planar float;
honor actual frame counts, channels, sample rate and replacement-buffer
lifetime. Do not invent an absolute mutex ban: the important constraint is
bounded contention and correct ownership.

Choose the handoff by semantics, not convenience:
- SPSC sample queue: producer owns head, consumer owns tail; full queue
  reports the accepted count and drops new samples. Producer must not
  advance tail while a reader may be copying. Reset only when both stopped.
- Live playback packet handoff: bound bytes/frames AND queued duration;
  a separate worker delivers outside queue locks. A drop-oldest policy
  must have a safe ownership mechanism (e.g. the existing protected packet
  queue); do not graft it onto the SPSC sample queue.
- Diagnostics: a small coherent snapshot with a bounded publish/read
  attempt; dropping a diagnostic frame is preferable to delaying audio.
- Video inference or codec: latest-input/latest-result mailbox when the
  product allows dropping obsolete work; retain generation/sequence and
  discard results belonging to old seek/config/model epochs.
  Slot count alone is not an ownership mechanism. Track writing,
  published/complete and reader-leased slots separately; never publish an
  unfinished payload or overwrite a lease. Reconfiguration and destruction
  must drain or safely retire outstanding leases before freeing storage.
  For GPU resources include fence/completion and graphics-context ownership;
  staging a frame later is not proof of nonblocking or zero-copy access.

Use monotonic deadlines for timeout/retry/backoff. Bound retained process
stdout/stderr, check launch/exit/cancellation, and do not equate terminating
one process with terminating its process tree. Only successful healthy work
should restore a recovery budget. Report initialized vs working vs stale
vs failed separately. A stalled VOD decoder clock is not a measurement of
network RTT, loss, or live stream health. Use real observation freshness and
invalidate on seek, generation change, or clock discontinuity.
A decoder which never makes progress and one which stops after making
progress are distinct observations. Measure a bounded startup grace only
while progress is expected; pause, buffering, seek and stale samples
invalidate that evidence. A wake-up signal without a changed shutdown
predicate is not cancellation. Test cancellation during actual waits and
network requests, not only between calls. Do not infer capture-to-render
latency from network RTT or inference completion age; correlate frames or
calibrate actual audio/video output before applying offsets.

#### Concrete asynchronous video source recipe

The optional async-video source demonstrates single-worker CPU frame
ownership. A reusable vector owns a bounded packed RGBA frame (maximum
1920 pixels per axis, area at most 2,073,600 pixels, requested 1–60 FPS). It calls obs_source_output_video, whose
matching libobs copies the frame synchronously before return. Never
generalize that to another backend, a borrowed capture buffer, or GPU
zero-copy output. No graphics calls occur on this producer thread.
Use a native mailbox/leases only when separate production and consumption
lanes actually require them. One owned vector suffices here.

The host control lane publishes coherent settings, enable and visibility
revisions under a short mutex. The worker does not hold that mutex across
OBS calls, which can interact with the host async cache/filter locks.
A changed revision retires old frames with a null submission before the
next generation; one in-flight old submission can race the change.
This is eventual cache retirement, not an atomic cut on the renderer.
The worker waits for show or resume, uses monotonic OBS timestamps,
skips missed pacing deadlines, and stops/joins before destruction.
Use regular timestamp-buffered output instead of unbuffered mode when
an adapted source must synchronize audio with video.

Native proc starter_async_video_status_v1 provides running, idle, failed
(bool), submissions and age_ms (int). Idle acknowledges that the hidden
or disabled revision was cleared; running reports a current revision
submission, not display confirmation. Age -1 indicates no current
submission. A missing proc is an absent provider; hold the exact source
reference while reading. Use real received-frame tests across visibility,
resolution, timing and teardown, and report graphics-backend diagnostics
separately from normal functional qualification.

#### Optional Rust CPU pixel kernels

Keep libobs and Qt lifecycle, graphics ownership, frame metadata, worker
scheduling and buffer handoff in their existing native integration.
Select the optional Rust kernel library only at the pure packed-byte
processing boundary. The synchronous C ABI requires caller-owned,
accessible, disjoint buffers with bounded lengths; no retained pointer,
unwind across the ABI or allocator ownership exchange. Numeric checks
cannot validate arbitrary address provenance. Use the C++ reference
as the exact behavior oracle, including byte-domain rounding, alpha,
channel order, unaligned input and scalar tails. Run the same native
module tests for the opt-in and the dependency-free default.

The AVX2 dispatch is runtime-detected, with a scalar fallback and
baseline x86-64 build flags. Do not distribute a host-specific CPU
binary. The static Rust library is currently qualified only on native
Linux x86_64 with pinned Rust 1.93.1; hide its symbols and eliminate
unused linker sections. Other platform/ABI support, NEON, Rust-aware
sanitizer instrumentation and distribution license notices need separate
qualification. Do not introduce a new toolchain requirement in an
unselected plugin. Use the checked-in benchmark to measure kernel
performance separately from GPU transfer, mailbox copies and rendering.

#### Image conversion, resize and tensor preparation

The shared pixel-preprocess.hpp interface provides bounded strided
RGBA/BGRA -> canonical RGB24 and fused float32 CHW preprocessing.
Keep the actual model contract explicit: half-pixel edge-clamped Q8
bilinear weights, rounded RGB byte, then per-channel scale and bias.
This is not an exact replacement for all training-framework transforms;
check interpolation domain, antialiasing, padding/letterbox, alpha,
RGB order, layout, normalization and expected shape. No YUV/HDR
color management is implied. Reject invalid sizes, stride, span,
overlap and coefficients before writing. Output may be uninitialized
but padding is untouched; Rust represents writable output as
MaybeUninit rather than assuming initialization. Only accessible
initialized source spans are admitted. No allocation or retained
pointer in processing; stack coordinate table is bounded.

Both scalar C++ and Rust reference paths exist; Rust AVX2 handles
complete eight-pixel groups with exact RGB stores and scalar tails,
and writes the tensor directly into three planes. The test harness
checks scalar/AVX2/C++ equivalence and actual staged OBS readback
processed on a worker after unmap. It does not prove a deployed
model is receiving the right tensor. Integrate at an actual consumer,
not on the graphics lane or merely because a capture happens.
Benchmark separate conversion/resize/normalization against the fused
path at the intended model shape. Keep C++ fallback dependency-free.

#### Rendered-video capture and CPU worker recipe

The gpu-capture archetype is a side-channel native video filter,
not a delayed output processor. Capture renders the immediate
upstream target into an SDR RGBA texrender and draws the captured
texture with the appropriate alpha blend; normal draws bypass.
Use the OBS skip-filter path to select the appropriate upstream
render contract, not an unguarded recursive parent render. Restrict
dimensions and color space; verify transparent as well as opaque
content and test actual upstream filter combinations.

Graphics-context ownership encompasses texrender, staging surface,
stage/map/unmap and destroy. A single pending stage is mapped on a
later render invocation; copy valid rows to an independently owned
CPU mailbox before unmapping. No mapped pointer, GPU resource,
or OBS source pointer belongs to the CPU worker. Observe that OBS's
portable stage API has no success result or readiness fence, and
both GL and D3D map implementations can wait on the driver. Deferred
mapping and a rate limit do not imply asynchronous GPU completion.
A true nonblocking/zero-copy path requires an independently verified
backend-specific completion and lifetime contract.

One render producer, one worker and coherent diagnostic readers.
Use the captured-frame meter's bounded owned mailbox and capture
epoch/age; on graphics resize or unsupported transition, conditional
generation retirement must not adopt a control epoch that raced
with render. Observe allocation/map failure and use bounded retry
without repeatedly logging from render. No capture for unsupported
geometry/color or disabled rate; retire stale results. The status
proc starter_gpu_capture_v1 reports available, sequence, dimensions,
age_ms, RGBA byte means, staged/mapped/failures/superseded and rate.
Submission counts, mapped copies, actual worker completion and
presentation are distinct. Test all relevant boundaries separately.

#### Worker result upload and latest-result presentation

The gpu-worker-filter archetype completes the CPU round trip for
rendered SDR sources. Reuse the capture/draw helpers in rendered-rgba.hpp;
the dynamic texture upload helper validates the destination geometry and
format, maps, copies active packed rows and unmaps on the graphics lane.
A successful mapped write is admission, not verified GPU completion.
Keep the worker's input/output storage independent of graphics resources.
The RenderedFrameProcessor uses separate input/output latest mailboxes
and a capture-time/sequence/epoch/geometry tag. Only the graphics lane
consumes results; revalidate after upload immediately before drawing.
A generation check is not a commit lock against a concurrent control
transition or a means of retracting an already submitted draw.

Reuse the upload texture across compatible frames, retire on observable
target/geometry/control transitions, and use a bounded age policy:
350 ms for this example. Draw the actual live source if no fresh result
is present, including during retry backoff; keep sampling upstream even
while a processed texture is being shown. This is deliberately not the
exact-frame asynchronous filter contract: processed images can repeat,
and the live fallback can alternate with them at low sample rates.
For neural/codec work choose an explicit quality, latency, memory,
failure and clock policy. The capture and upload map operations can
still block on graphics drivers. A model runtime, tensor output format,
hardware transfer and A/V synchronization must be qualified separately.

#### Native ONNX model profile

The optional gpu-worker-filter ONNX edge mode demonstrates actual
worker-owned ORT C API inference using explicit ModelContract
profiles: fixed-shape PiDiNet BGR /255, dynamic MODNet RGB
NCHW normalized to [-1,1], and dynamic AnimeGAN RGB NHWC with
tanh image output, and dynamic IAT RGB NCHW unit-domain enhancement
with three declared outputs. Dynamic profiles use concrete bounded batch-one
canvases. Require explicit trusted local runtime from process
configuration, not scene-provided library paths. Validate model
names, type, rank, shape and output values. BGR CHW /255, Q8
bilinear input, nearest-neighbor edge map and premultiplied alpha
output are a specific model contract, not generic ONNX semantics.
Do not infer normalization/order from a tensor shape alone. Check the
selected contract's actual tensor names/type/rank/shape before binding,
resolve dynamic dimensions only from an explicit bounded canvas,
and validate the runtime output shape and finite values. For MODNet,
the scalar visualization preserves original source alpha; a true
cutout needs a separately defined matte/compositing policy. Direct
CUDA kernels must reject profiles whose preprocessing they do not
implement. NHWC changes the concrete input and output shape, layout,
and output element count; derive host/device allocation and transfer
sizes from the selected contract. A scalar output is not a color
image with fewer bytes: only enable gray+alpha transport for a
scalar contract. Validate finite values before writing any output,
map the declared output domain, and preserve explicit premultiplied
alpha semantics. Test RGB channels independently and compare bound
device execution to an unbound reference. The NHWC C++ implementation
does not imply Rust NHWC SIMD support. Profile changes are model reloads, not just UI toggles.
Test against an independent reference with unequal RGB channels and
nonuniform alpha; do not assume a synthetic non-portrait contains
a large foreground.

Multi-output models require explicit output identity and metadata.
For IAT, require exactly mul/add/enhanced with their declared shapes
and type; select enhanced by name, not array index or matching shape.
Request and bind only the presented tensor. This reduces host-side
transfer/storage requirements relative to copying all outputs, not
necessarily graph computation. Test permutations and malformed
contracts with real local graph variants. Separate runtime API
compatibility from model IR/opset compatibility: an API17 runtime
may still reject a newer graph. Do not rewrite a model or silently
switch providers to make a qualification pass.

Keep model load/run/release off graphics and audio lanes. Bind the
model configuration revision to frame epoch and only publish a
complete successful output. In-flight old work cannot authorize new
configuration presentation. Missing, loading and failed selected
models bypass live input; demo is a separate explicit selection.
Explicit CUDA setup failure is not permission to retry CPU;
provider readiness is not proof that graph kernels ran on GPU.
Profile kernel placement and test actual program output. ORT
allocation and execution may block and worker join may wait; no
hard stop deadline or model memory cap is implied. Linux
RTLD_NODELETE preserves process-global runtime state across session
recreation after observed unload/reload crashes. Release sessions
and buffers nonetheless; qualify repeated load/destroy/reload
and avoid promising arbitrary-runtime coexistence.

#### Model-resolution GPU staging

A fixed-shape neural model does not necessarily need full-resolution
host pixels. The optional reduced mode captures upstream once,
samples into a separate model-sized RGBA8 texrender with the native
linear clamp sampler, and stages only that texture. The GPU lane
restores blend and framebuffer sRGB state. Never apply this policy
to exact full-frame statistics or implicitly replace a model's
qualified input/output contract. This example samples premultiplied
alpha at model resolution and presents a linearly interpolated
texture, which differs from the exact full-resolution alpha and
nearest-neighbor output of the default mode. Expose that choice.
No upsample for a source smaller than the model.

Track sampled and source geometry separately through the CPU
mailbox and final draw, invalidate on geometry/config transitions,
and reject incompatible results even when sample dimensions match.
Reusing a smaller texture and reducing transfer payload do not
prove that a graphics map is asynchronous or that the transfer
latency decreases proportionally. Compare actual patterned RGBA
including alpha, normal program output and model reference. Use
physical hardware for timing; separate the costs of capture,
reduction, staging, inference, upload admission and presentation.
The independent benchmark uses the same model and helpers for both
paths, not a claim about whole-pipeline FPS.

#### Compact grayscale and alpha transport

Do not transfer four repeated RGBA channels when the validated
model output is premultiplied grayscale with alpha. The opt-in
worker emits gray and alpha directly in two-byte interleaved form.
Tag output format together with geometry and generation before
allocating private mailbox output; default grayscale writers must
reject a two-byte destination. Validate exact payload length and
texture format at upload. Expand RG8 by point sampling in byte
space to an independent RGBA8 target, then reuse normal sRGB
presentation. This avoids changing alpha or interpolating encoded
values in a different color space. It is lossless at the selected
sample geometry, not reconstruction of lost reduced-resolution
alpha. Preserve the default path and bypass on failed expansion.
Measure both transfer savings and the added GPU pass; do not claim
a latency improvement from payload size alone.

#### Persistent device tensors and graphics interop

Separate the ORT device binding contract from graphics interoperability.
Allocate fixed tensors from the session's device allocator, verify actual
memory placement/device and bind both input and output. Reuse them for
the session lifetime, serialize mutation and RunWithBinding, synchronize
inputs and outputs explicitly; release binding before tensors/allocator
and session. For CPU-mediated callers, count the remaining host transfers;
I/O binding alone is not zero-copy.

For bound CUDA sessions, create a nonblocking stream in the retained
primary context before session construction. Pass its pointer through
ORT V2 user_compute_stream, check the configured pointer, and keep
the stream alive until all provider objects are released. Use pinned
host buffers for explicit stream-ordered tensor copies; allocate
these lazily only for host-mediated processing. Preserve normal
ORT Run provider synchronization for graph partitions and transfers.
Do not assume that an external producer is synchronized by a
session's own stream. Do not replace a global barrier with a private
stream without first establishing all producer/consumer dependencies.
NVIDIA's map/unmap ordering guarantees apply to the supplied stream,
so the graphics resource set owns an interop stream independent of
model reloads; the worker completes the map handoff before touching
the arrays and completes its compute stream before graphics unmaps.
If completion cannot be established, quarantine rather than free
or reuse resources with an uncertain lease.

Qualify warmed stream isolation by keeping another nonblocking stream
pending during real inference, with a bounded escape for the test.
A private stream handle or removal of an API call alone does not
prove independent execution. The physical probe exercises both
host-mediated and mapped inference and compares actual output.
Do not generalize this to all graphs, provider versions, concurrent
encoders, graphics interop calls or GPU scheduling overhead.

The direct helper implements all four validated profiles rather than
assuming BGR scalar output: PiDiNet BGR CHW, MODNet normalized RGB
CHW, AnimeGAN normalized RGB NHWC and IAT unit-domain RGB CHW.
Output conversion follows the selected tensor layout and domain;
scan the entire output for nonfinite values, including elements not
sampled by nearest-neighbor presentation, before authorizing the
mapped result. Keep model profile in the worker revision contract,
retire leases on profile changes, and compare actual mapped RGB/alpha
pixels against host-mediated output for each model. A private stream
does not establish independence for every graph: the exploratory
MODNet unrelated-stream test failed, while PiDiNet isolation passed.
Do not remove the established PiDiNet isolation regression.

The CUDA/OpenGL helper uses the actual OBS texture object only with the
graphics context held and validates the matching CUDA device and mapped
RGBA8 array extent. Graphics owns registration and map/unmap; compute
owns its session and device work, sees only mapped resources under a
lease, and does not call OBS. Do not hold the graphics context while
waiting for inference. Unmap only after completed/synchronized work,
then render output; never reuse or destroy mapped textures. The direct CUDA GL filter uses one independent capture texrender and
two output textures, one mapped job at a time, and release/acquire
publication of the lease and completion. Only the graphics lane
promotes a completed unmap to display; the worker never acquires the
OBS graphics context. Render polls without waiting for inference;
tick may reclaim a retired completion without promoting it. Generation
changes invalidate the display immediately and defer destruction of
leased resources until completion. Join the worker before final
graphics teardown. Quarantine an uncertain mapping/registration and
bypass live video instead of risking texture reuse; a fatal driver
failure can retain bounded resources until process exit. Synchronization and mapping may stall; no
cross-API fence, overlap, or arbitrary-provider claim. Compare actual
pixel output and serialized transfer costs on physical hardware; software
GL or cross-device failure must not be presented as a successful interop
path. Keep this optional rather than introduce a CUDA toolkit requirement
for every plugin.

#### Exact-frame asynchronous video processing recipe

The async-video-filter archetype demonstrates an attached native
filter with two owned latest-value mailboxes and a raw fallback slot.
It copies incoming pixels before returning from the callback; the
worker never sees host frame pointers. The callback matches the
completed result against the exact pending sequence and control
revision, otherwise returns the prior original pixels. A subsequent
compatible host buffer delivers that exact prior image and original
timestamp. This is a one-input-frame delay, not zero-latency processing
or presentation confirmation. The first input is deferred via the
libobs filter_video null-return/reference-release contract, as verified
against the matching SDK and the actual native callback chain. Do not
retain borrowed host frames across cache changes. Check metadata
compatibility including range, transfer, flip, flags, dimensions,
format, and color data; bypass unsupported/deinterlaced input.
Control and timestamp discontinuities retire pending work, and a last
frame without a successor is not emitted. A cache flush with no visible
discontinuity is not detectable solely from the filter callback.

The worker processes bounded full-range SDR RGBA/BGRA desaturation,
preserving alpha and row padding, or native SDR 8-bit I420, NV12,
I422, I444, YUY2, YVYU and UYVY desaturation with luma unchanged.
Choose an operation that is meaningful in native encoded Y'CbCr;
chroma interpolation toward 128 does not require converting through
RGB or changing range or chroma subsampling. It is not the same
numeric operation as the RGB weighted-gray recipe. Keep color
matrix, range, transfer, flip and flags compatible with the delayed
pixels. Do not reinterpret an equally sized frame of another format.
Compute each plane's active row bytes, row count and packed offset;
validate actual pointer/stride array lengths, nonnull planes, bounded
dimensions and row arithmetic before copying. Caller still owns
readability and nonoverlap of the host planes. Only active bytes
are copied/swapped; current host row padding is left untouched.
Require even subsampled dimensions, reject unsupported alpha,
higher bit depths, transfer functions and deinterlaced inputs.
Use independently owned bounded CPU buffers; never wait for the
worker under host callback locks.
Geometry-fitted slots allocate on first use or size change, and
only the owning lane can resize its private slot.
A more expensive model needs its own measured latency and fallback
policy rather than silently inserting this one-frame recipe. The proc
starter_async_video_filter_v1 reports queued, processed, fallback,
bypassed and current strength as integer diagnostics, not measured
presentation or atomic combined counters. Test both frame identity
and real rendered output; verify forced misses and concurrent
generation changes independently of host scheduling.

#### Coalesced worker wakeups

Use WorkerWake for one waiting video/control worker when the producer
can safely enter the OS. Publish the mailbox payload or revision before
notifying. An atomic pending flag coalesces duplicate publications into
one persistent libobs semaphore token; the consumer clears that flag
after acquiring the token, then reads current work. This closes the
sleep-boundary lost-wakeup race of a condition variable signaled without
a synchronized predicate. It is not a frame-counting queue. The worker
can consume a newer payload than the token originally signaled. No
application mutex is acquired by notify, but the semaphore post can
enter the OS; do not use it on a hard real-time audio callback. Stop
and join before destroying the semaphore. Keep generation and resource
ownership independent of wakeup state. Measure latency rather than
assuming a fixed wake-to-execution time.

#### Concrete asynchronous audio-analysis recipe

The optional audio-analysis archetype is a real production consumer of
the LatestMailbox, RealtimeSnapshot and GenerationToken utilities.
It deliberately uses latest-block semantics: a block meter can drop
obsolete analysis, but a recorder or streaming STT pipeline cannot
silently substitute this for an ordered sample queue. The filter returns
the original OBS buffer immediately after copying bounded owned planes.
The worker measures finite-sample aggregate RMS/peak; readers reject
disabled/retired/stale snapshots. Its 5 ms active cadence backs off to
50 ms when disabled or idle; control-lane enable/shutdown can wake it.
The audio callback performs no OS notification or worker mutex operation.
Measure wake overhead and first-block latency for the actual workload. With a strong reference to the
specific filter, call its starter_audio_analysis_v1 proc from a
non-real-time consumer. The outputs are available (bool), sequence,
frames, channels, age_ms, invalid_samples, superseded, rejected (int),
rms and peak (float/double calldata). Aggregate linear RMS is the square
root of the mean square of finite samples, and peak is the maximum
absolute finite sample. Exclude and count non-finite samples; all-invalid
blocks are unavailable. Values may exceed unity. Age is measured since
capture; at 500 ms the result becomes unavailable with zero RMS/peak.
Age -1 means no current result. Sequence gaps are expected; superseded
and rejected are independent lifetime counters, not snapshot fields.
A missing proc means no provider. Do not interpret unavailable as
silence or as evidence that the source is muted.

OBS 32 source creation sets enabled=true after the create callback;
do not initialize the meter by querying the not-yet-finalized source flag.
Use the default enabled state and subsequent enable signals, and
invalidate on filter_remove. OBS 32 serializes audio filter callbacks
with the parent filter mutex; lifecycle changes use the host control lane.
Do not retain the callback buffer, or join workers under an audio callback.
For C tests that dlopen C++ modules, link the loader with the C++ driver
so UBSan's vptr runtime is available. Exercise audio-only features without
initializing unrelated graphics; preserve actual video tests for video
features.

#### Portable runtime building blocks

The starter's `src/runtime/` contains narrowly scoped C++17 headers:
SpscRing (exact power-of-two capacity, bounded partial/exact writes,
consumer-only discard), RealtimeSnapshot (pinned read leases, one serialized
publisher, possible diagnostic drop), LatestMailbox (one producer and one
consumer with three ownership-separated CPU slots), GenerationToken,
RetryBudget and WorkerHealth. Use scalar/packed atomics where those already
solve the problem; do not force complex snapshots into trivial controls.
A successful generation comparison is not atomic with a later commit:
carry the epoch through the final consumer or serialize the check/commit.
WorkerHealth and RetryBudget are worker-owned, not independently synchronized.
Do not retain pointers outside mailbox/snapshot callbacks or resize an
entire mailbox while a lane is active. For hard-deadline processing,
allocate bounded large slots on a control thread. For video callbacks
where geometry-change allocations are acceptable, FrameStorage fits
only the currently private slot and LatestMailbox::try_publish rejects
a failed fill without superseding a pending payload. Release old storage
before reallocating to bound payload bytes; older leased/pending slots
keep their previous allocation until safely recycled. Test allocation
failure, stride arithmetic, blocked consumers and both growth/shrink.
GPU frame leases additionally need explicit completion/fences and
retirement, not just a CPU mailbox. These mechanisms are not schedulers.

GraphicsScope wraps explicit context entry in creation/destruction paths;
BlendScope and FramebufferSrgbScope restore scoped state within an already
active graphics context. Do not add unnecessary graphics entry inside
video_render. The solid source and dim filter exercise these guards.
The runtime CTests include a real OBS audio capture/worker/result path,
blocked consumer and concurrent ownership stress. For an actual derived
plugin, also qualify its real model/codec/graphics/callback path.

### Qt, themes and native docks

Preserve the OBS native action and setting semantics; use Qt6 and link the
frontend API where actually needed. Widget mutation belongs on the GUI
thread. Use lifetime-safe queued handoffs and weak references for delayed
callbacks. Avoid synchronous rebuilding/deleting a menu's owning widget
from its action callback; preserve action/selection/focus and defer teardown
until the menu is finished. Re-resolve native controls that OBS may replace.

Use the API that matches dock ownership: QWidget content for
obs_frontend_add_dock_by_id, existing QDockWidget for
obs_frontend_add_custom_qdock. Provide discoverable reopen/toggle behavior
and let the user's chosen visibility/layout survive; never force an
optional dock open. For layout-persistent native docks, register during
module load before OBS restores its saved state; defer scene-dependent
work until FINISHED_LOADING. Match ownership to the API: OBS owns QWidget
content after successful add_dock_by_id, not after a rejected registration.
Remove the registration and callbacks at frontend exit before the API is
invalidated. Validate actual
close/reopen/restart, not merely successful registration.

Derive layout from available space, font metrics, and DPI; clamp control
radii to actual geometry. Maintain circle hit targets and stable hover slots;
don't move labels when hover actions appear. Theme foreground belongs to
the actual selected/disabled/hover surface, not a single global accent.
Use semantic native classes or probe the active style before drawing
custom icons, preserve palette fallback, use DPR-aware pixmaps and bounded
caches, and don't treat a transparent palette role as opaque black.
Support ordinary themes and tactile/neumorphic surfaces without special
global settings. Keep native operations accessible via keyboard/context
menus. Use actual XCB/native window probes for popup placement and focus;
offscreen Qt only proves its own backend. Test narrow widths, edge screens,
light/dark themes, high DPI, active/inactive and Studio Mode when relevant.

Theme authoring is separate: modern OBS .obt/.ovt/.oha layers,
semantic OBSThemeVars and theme: asset paths. Neutral .ovt child exposes
the unmodified base when variants exist. Preserve OBS Appearance scaling
and contrast; do not copy QSS assumptions from one theme into every plugin.

## Optional native interoperability

Prefer existing cooperative in-process contracts over a mandatory dependency
or a new network service.

- Source actions: discover the versioned source proc
  mqr_source_actions_v1 and invoke mqr_source_action_v1 only for a listed
  bounded ID. Version 1 is parameter-free and reports admission, not action
  completion. The provider owns validation, mutation thread and queue.
  Resolve stable source UUID/type, reject private/removed sources, validate
  current source/collection and live manifest at invocation. UI confirmation
  and transient selection tokens are consumer policy, not authorization to
  execute arbitrary commands. Preserve missing-provider and refusal states.
- Read snapshots: caller owns the buffer, version/struct size checked,
  bounded copy, no provider pointers retained across calls. Include
  generation/sequence/age when meaningful; query size without partial
  writes for variable-length data. Keep producer's coordinate topology,
  semantics and freshness. Resolve exports/procs only while the module is
  loaded. Missing provider should not disable unrelated plugin features.
- Browser/native bridge: browser-first where possible, optional local
  discovery with explicit scope/consent, least privilege, trusted origin
  and host validation; no provider credentials in a portable HTML file.
  Separate data-provider discovery, capability selection and actual live
  health. Real authenticated provider/CEF behavior needs separate testing.

Do not publish new ABI definitions just because a similar header exists.
Use the authoritative producer ABI and verify a real optional consumer.
Do not copy source/provider-specific constants as universal defaults.

## Build and distribution

Use the existing obs-plugin-ci engine and exact caller contract, rather than
duplicating SDK downloads or package audit code. Immutable revision,
source digest, recipe, compiler/system dependencies, install prefix and
verified installed tree belong to a compiled SDK cache key. Reject or
quarantine invalid entries. Avoid cross-prefix relocation unless tested.
Distinguish source cache from compiled SDK cache.

Qualify the intended OBS version, platform, feature variant and actual
package layout. Static exports and linked libraries are useful but not
runtime loading or ABI proof. Enforce nonzero required tests and reject
skipped required cases. Package only declared module assets and licenses;
inspect the actual downloaded archive. Git ignore rules do not protect
CPack source packages. Exercise synthetic privacy canaries before upload.
Do not mistake known exclusion coverage for a full source privacy audit.
Build source archives from a clean reviewed source snapshot; local
Repomix exports and other untracked working files are not protected
merely because they are absent from Git. For Soma, the standalone CLI
and optional OpenCV build are distinct from shared module packaging.

Test installer upgrade in a disposable destination with unrelated user
presets. Reject ambiguous ownership and replace only known owned files;
verify exact binary/data checksums and keep a rollback. A modern OBS
binary cannot be relabeled as legacy compatible. Avoid replacing a mapped
module in place; restart only the correct OBS process when safe. The generic
starter must not be installed into a live user profile merely to prove it
compiles.

## Verification ladder

1. Inspect SDK and source, reproduce the fault or state the new contract.
2. Run meaningful regression tests with adversarial inputs and negative controls.
3. Compile the actual module and package the exact intended assets.
4. Load/initialize/unload with matching libobs. For UI, GPU, audio, media or
   inference claims, exercise the actual host callback and observable output.
5. Verify installed paths, hashes and the real selected runtime; report
   local vs hosted, hardware vs software, actual provider vs fixtures.
   Preserve blocked platform checks rather than marking them green.

For Linux native diagnostics, the shared engine's
`scripts/sanitized_ctest.py` provides separate ASan/UBSan and TSan Debug
builds, fatal negative controls and strict CTest receipts. Use a matching
SDK in an isolated build directory and keep sanitized binaries out of
release/install paths. The test suite must cover the actual fault mechanism;
uninstrumented dependencies and untested runtime callbacks remain gaps.

A source-text assertion can protect a narrow structural invariant; it does
not prove UI behavior, pixels, audio, provider performance or lifetime.
Do not promote mocked installer tests or synthetic packages into runtime
claims. Record revisions, environment, artifacts and remaining gaps.

### Perceptual SDR color helpers

`src/runtime/perceptual-color.hpp` is a dependency-free C++17
control-lane helper. Use normalized encoded sRGB RGB, explicit straight
alpha RGBA and OKLab/OKLCH (hue degrees). It provides constant-lightness
and hue chroma reduction into sRGB, explicit encoded/linear/OKLab
interpolation, source-over in encoded or linear light, perceptual
distance and WCAG-style relative luminance/contrast. Validated fitting,
mixing and compositing return optional results; low-level conversions
require finite normalized input. Do not pass Qt ARGB packing, HDR,
premultiplied channels or linear RGB to the encoded input API.
Fully transparent source-over returns transparent black. Do not
silently change the transfer function of existing effects or apply
this iterative gamut fit per video pixel on a render/audio callback.

The matrices follow Björn Ottosson's OKLab reference; the gamut fit
matches Colorway's dependency-free JS implementation rather than CSS
local-MINDE. Reuse its tests and preserve widget-specific hierarchy
and contrast constraints when adopting it. GPU shader equivalents
and production plugin integration require their own qualification.


### Orientation-independent frame budgets

The portable frame-geometry.hpp contract is shared by the frame mailboxes,
native YUV layout, pixel preprocessing, model presentation, GPU capture,
dynamic uploads and CUDA/GL interop. Width and height are independently
bounded at 1920; the product must not exceed 1920*1080. Geometry checks
precede byte addressing/allocation; use widened multiplication. Rust's
pixel C ABI enforces the same area and axis limits. Explicit smaller
mailbox template limits remain additional bounds. Do not replace the
memory capacity with 1920 squared when generalizing orientation.
The test-pattern source clamps width first and then reduces height to
the remaining pixel budget. Filters bypass over-budget input rather than
silently resize it. Neural model tensor contracts and their own bounded
canvas sizes remain independent of source orientation.
