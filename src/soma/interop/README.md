# Sight wire ABI

`sight_snapshot_v1.h` mirrors the sibling Sight header at
`src/core/sight_snapshot_v1.h`, with local formatting. The original import
is from Sight development revision `3ff6369`. The same layout is available
in [public Sight](https://github.com/myrqyry/live-latent-lab.sight/blob/main/src/core/sight_snapshot_v1.h).

The upstream repository uses GPL-3.0. Soma's combined distribution
uses GPL-3.0; the original starter's GPL-2.0-or-later source grants
remain intact. No provider implementation is linked or copied.
Keep this fixed wire layout synchronized by comparing the actual
provider header before modifying the ABI. Do not infer a new layout
from documentation or introduce an unversioned C++ dependency.

## Shared GPU initialization admission

gpu-init-admission.hpp is copied byte-for-byte from Sight
src/common/gpu-init-admission.hpp and Sound src/framework/gpu-init-admission.hpp.
GPL-3.0, same license as the combined Soma distribution.
Keep the private-directory, file security, lock filenames and flock
semantics synchronized; no in-place lock unlinking. Linux-only.
The read-only initialization observer uses LOCK_SH on the existing
cold-start inode, allowing multiple momentary readers without changing
the exclusive loader contract. It is not a GPU execution lease.

## Shared OBS render pressure

`render_pressure_v1.hpp` is a byte-identical snapshot of the canonical
Renderloom/Synapse `include/synapse/render_pressure_v1.hpp`. It uses public
OBS timing APIs on the control thread; no Renderloom installation is
required. Update the canonical copy first and verify both consumers.

## Shared authored musical structure

`music_intent_v1.h` is a byte-identical copy of Renderloom/Synapse
`include/synapse/music_intent_v1.h`. The control-thread reader
`music-intent-reader.hpp` discovers the optional Timeline export
`timeline_music_intent_v1` only after libobs initialization.
Validate size, version, timestamp, position and all normalized lanes.
Keep the canonical and consumer layouts synchronized. No new module
dependency or runtime installation. The consumer uses the four structural
lanes in the managed-only Agents suggestion gate; see
[architecture](../../../docs/SOMA_ARCHITECTURE.md#proactive-musical-structure-suggestions).

## Shared typed Cue Deck recipe handoff

`cue_recipe_v1.hpp` is a byte-identical snapshot of the canonical
Renderloom/Synapse include/synapse/cue_recipe_v1.hpp. Optional, versioned
GUI-thread-only native QAction request/result contract; no remote or
background authority, no linked module dependency. Soma validates exact
recipes using WorkflowReview, Aftermarket owns cue storage and sequencing.
See Renderloom docs/synapse-direction.md and the combined OBS probe.

## Shared primary video diagnostics v1

`obs_video_diagnostics_v1.hpp` is a byte-identical snapshot of the canonical
Renderloom/Synapse SDK. The Inspect JSON projection uses this reader for
primary video geometry, FPS, timing and cumulative counters. It preserves
independent audio and output observations. No extra runtime or background
poller is required. Update the canonical header first; check the standalone
copies in Soma and Aftermarket. See Renderloom docs/synapse-direction.md.

## Historical diagnostics SDK (GPL-3.0-only)

Canonical shared implementation lives in historical/ in Soma (GPLv3
combined distribution). The original soma headers forward to explicit
synapse symbols without changing caller behavior or report schemas.
Aftermarket (GPL-3.0-or-later) carries byte-identical snapshots in
src/shared-synapse/historical/. Preserve the OBS Helper MIT attribution in
the source header and both binary packages. This component is separate
from the GPLv2-family Renderloom core SDK: do not silently combine it with
GPLv2-only code or change a consumer's distribution licensing.

Four reusable headers cover historical log signatures and frame-loss
summaries, Windows crash categories, recording filesystem metadata, and
an asynchronous FFprobe metadata worker. No shared runtime, polling,
automatic collection, model submission, or global report store. The
consumer owns file selection, GUI lifecycle, cancellation, and disclosure.
