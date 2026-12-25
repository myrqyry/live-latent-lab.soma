# Soma — project context

Soma (`lll.soma`) is the local-first native OBS dock for language, semantic
memory, perception and agent orchestration. It is the intended native successor
to the original Stagehand app; keep that app working until replacement workflows are qualified.
Soma Stagehand names the conversational copilot workspace only; the
module ID, other workspaces and persisted settings retain their identities.

## Ownership and invariants

- The Qt dock presents controls; plugin-owned Synapse owns request lifetimes
  independently of the view. Inference runs in a separate local process. Native
  peers use the optional [versioned inference ABI](../docs/SYNAPSE_INFERENCE_V1.md).
- Soma owns its embedded deterministic FrameBridge pixel capture and reference
  engine; it exposes a consented numeric ROI read through Copilot without
  running vision inference. Preserve the separate standalone repository,
  original MIT/stb notices and collision-free legacy procedure ownership.
  Collection-local deterministic color/pattern watchers publish bounded native
  events; Timeline consumes exact UUID-bound matched/lost events through its
  native automation editor. Reusable collection-local sampled RGBA reference
  templates support crop, PNG import and binary mask editing; watchers
  own independent target copies. Watchers use bounded independent
  source/size capture lanes, separate from the inspector, with shared
  fail-closed event epoch and explicit session-only arming. Watcher lanes
  stage the enclosing GPU ROI rectangle while preserving full logical
  sampling coordinates and independent full-frame preview/Lua capture.
  Optional OpenCV core/imgproc search adds bounded masked multi-scale
  detection on a worker, retaining fixed watchers and native event ABI.
  No-OpenCV builds preserve search definitions but refuse their arming.
  Saved watcher metadata and nominal search size are editable while
  disarmed without changing UUID, reference bytes or Timeline binding.
  Optional HSV connected-color detection uses the same worker, ROI and
  color event contract; editable HSV targets preserve UUID. Optional
  convex rectangle/circle/triangle contour filters share that contract.
  Learned ORB descriptors and bounded RANSAC homography locate textured
  references without full-image persistence, sharing pattern events.
  Optional short-lived optical-flow translation estimates update boxes
  only; full detection alone confirms automation edges. Copilot can
  propose selected-region watchers through its existing reviewed
  action path; local target snapshots never enter the model prompt,
  and explicit approval saves disarmed definitions.
- Sight and Sound own sensory processing and media generation; Soma consumes
  optional provider contracts. Overlay Kit owns its relay and Studio contracts;
  Soma composes or edits reviewed OBS sources. Keep source IDs and user settings
  stable. No automatic downloads or cloud fallback.
- Selecting or observing context does not grant permission to submit it or act
  on it. Model proposals are reviewed separately from execution. The bounded
  scene-entry rule is a distinct, explicitly armed, session-only grant for a
  saved recipe; it does not grant model execution authority.
- Current checkout includes the six-operation native Assistant catalog (including
  placement transforms), reviewed native function proposals, saved workflow
  replay, scene-entry automation, and reviewed Overlay Kit creation and updates.
  Local MCP supports one explicitly connected loopback session with separate
  argument drafting and invocation review. Optional Sound Micro VAD discovery
  uses the existing classification contract, including VAD-only setups.

- Managed GPU admission may use exact local measured receipts with a
  provisional 1024 MiB reserve. Unmatched configurations retain ordinary
  admission rules; a calibrated zero-layer allocation participates in
  cold-start coordination. Measured alternatives populate fields only.
  Model/runtime browse directories are plugin-owned and writable, not
  automatic download or startup locations.
- Visual A/B snapshots, heatmap and linked zoom are local session-only
  diagnostics independent of watcher bindings and model evidence.
- Timeline musical-structure suggestions use the existing managed-only
  agent gate, with three-second pending lifetime and no raw audio/lyrics.
- The settings ledger stores redacted immutable snapshots locally and separates
  a current observation from an evidence-bound last-known-good canary. Native
  access is cooperative, control-thread-only and explicitly invoked. The
  ledger neither executes OBS changes nor grants inference authority.
- The standalone Soma CLI reuses the domain stores and pure overlay contract.
  It has no OBS execution authority or automatic cloud fallback. Dry-run
  previews validate and serialize without writing; actual saves retain
  the existing atomic lock/compare-before-write boundary. Keep the CLI
  out of the shared OBS package. See [CLI contract](../docs/SOMA_CLI.md).

## Authorities and verification

- Product usage and Linux build/staging commands: [README](../README.md).
- Architecture, ownership decisions, and rationale: [Soma architecture](../docs/SOMA_ARCHITECTURE.md).
- Agent rules and build/test conventions: [AGENTS.md](../AGENTS.md),
  [engineering guide](../docs/ENGINEERING_GUIDE.md), and [local skills](../skills/README.md).
  `CMakeLists.txt`, `CMakePresets.json`, and `buildspec.json` define build and
  test configuration. Use the documented `ubuntu-x86_64` preset with tests enabled.
- Reusable qualification evidence, including failed probes and their fixes:
  [verification](../docs/VERIFICATION.md),
  [Micro VAD interop](../docs/MICRO_VAD_INTEROP.md), and
  [Chimera qualification](../docs/CHIMERA_QUALIFICATION.md). For native changes,
  check callbacks and the staged module in an isolated test profile. Report fixture,
  real-provider, and live-use evidence separately.
- [Stagehand parity](../docs/STAGEHAND_PARITY.md) owns migration scope and gaps.
  Development checkpoint notes are not part of the public source distribution.

## Open structural uncertainty

- The remaining provider and MCP compatibility scope is tracked in Stagehand
  parity. Isolated checks do not establish live production readiness or broad
  provider compatibility.
