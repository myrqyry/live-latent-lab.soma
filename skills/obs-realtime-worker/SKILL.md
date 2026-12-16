---
name: obs-realtime-worker
description: Use when adding or changing audio DSP, inference, media decoding, subprocesses, asynchronous worker handoff, queue overflow, latency or recovery in a native OBS plugin. For GPU draw ownership or Qt widget lifetime use their dedicated skills.
---

# Real-time and worker boundaries

Read the relevant Audio, workers and clocks section of
docs/ENGINEERING_GUIDE.md, current callback and worker code, and SDK
buffer lifetime contract. Determine the actual producer, consumer and
mutation owner rather than assuming all OBS callbacks share a thread.

1. Describe payload, capacity, latency policy, generation/seek epoch,
   ownership and shutdown order. Keep I/O, codec/model loading and
   unbounded waits off real-time callbacks. Allocate working buffers
   outside steady-state work when feasible.
2. Inspect the canonical Loam OBS starter for matching portable primitives and tests;
   keep scalar atomics where sufficient. Choose the handoff by semantics: SPSC samples drop new data and retain
   exclusive head/tail ownership; a safely protected live packet queue may
   drop old packets and bound both bytes and time; latest-result mailboxes
   may discard stale frames; small diagnostics may skip a publication.
   Do not substitute one policy for another without consumer evidence.
   For video slots, separate writing, published and reader-leased
   ownership. Resize/stop must retire or drain leases before freeing them.
   For dynamic video geometry, FrameStorage may resize only the currently
   private mailbox slot, not pending or reader-leased storage. Use
   try_publish to reject allocation failures; test growth and shrink
   during a blocked lease. First-use/resize allocation can stall;
   keep hard real-time audio storage preallocated.
   For native multi-plane video, carry format/geometry and compatible
   range/transfer/color metadata with the exact-frame ticket. Validate
   plane array length, pointer and stride; copy only active rows. Test
   native planar, semiplanar and packed layouts plus same-size format
   changes and exact missed-deadline fallback. Avoid RGB conversion
   only where the operation has a valid native-plane interpretation.
   Do not treat triple buffering or a mutex-protected index alone as proof.
3. Keep controls and result generations coherent; reject obsolete outputs
   after seek/model/config changes. Reset an SPSC queue only with both lanes
   stopped. Deliver cross-source work outside decoder/queue locks.
4. Use monotonic deadlines and bounded retry/cancellation. Expose actual
   provider and fresh work status, not just initialization. Only healthy
   work replenishes recovery budget; a decoder clock stall is not network
   loss. Never silently replace a requested local backend with cloud work.
   Distinguish no-progress startup from a previously advancing clock stall;
   only count continuous fresh observations while advancement is expected.
   A wake without an updated cancel predicate is not a stop mechanism.
   For video/control use the libobs-backed WorkerWake when OS signaling
   is acceptable. Publish before notify; one coalesced token survives
   the sleep boundary. Do not implement an unlocked condition-variable
   predicate with an assumed reliable notification. Keep hard real-time
   audio callbacks free of OS signaling and worker mutexes; adapt idle
   polling if latency requirements allow. Stop/join before destroying
   the semaphore or payload storage.
5. Force a blocked consumer, overflow, reset, stale result, failure/retry
   and shutdown in focused tests. Run relevant Soma native tests, then the real consumer path. For DSP use measurable signals and
   finite/bypass/latency checks; for neural/media exercise the real selected
   model/codec/host callback, not a fixture masquerading as inference.

## Image and other assets

Use the canonical starter's `src/runtime/asset-worker.hpp` for a small fixed set of latest-wins
CPU decoding slots. Its single joined worker coalesces requests and retries
failed decodes twice at monotonic 100/250 ms delays. Request, cancel, take,
and GPU commit are serialized by the owner, not by a generation check alone.
A successful candidate replaces the displayed resource only after GPU upload
succeeds; explicit clear/type change retires the displayed resource.
Never hold graphics or source locks while joining the worker. Decode payloads
must own their input, have finite byte/dimension limits, and have CPU-only
destructors. A fixed slot count bounds object count, not decoder memory.
Use a content-keyed memory-budgeted cache for immutable reusable decoded
pixels when measured reuse justifies it; animated decoder state is not shared.
Limit upload admissions per frame, and distinguish admission from measured
GPU-time guarantees. Qt QImage decoding and painting can run off the GUI
lane; QPixmap and widget publication cannot. Test with real decoded pixels,
failure retention, rapidly replaced settings, explicit clear, and active
destruction.

Completion: queue policy, real processing, and teardown are observed;
latency/performance claims state device, sample rate or workload, backend
and measured results. No blanket lock-free or cross-platform claim.
