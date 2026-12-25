# Soma broadcaster UX

Goal: make routine native OBS workflows approachable in a narrow dock, without
changing the local-only runtime or review/authorization boundaries. This is the
UX workstream alongside [Stagehand parity](STAGEHAND_PARITY.md), not a claim that
all parity gaps are closed.

## Layout and everyday ergonomics

- [x] Move the permanently visible endpoint inventory into Perception.
- [x] Compact the scene header and wrap the original eleven views in native
  scroll areas; preserve object names and tab ordering. Native CTest: 22/22;
  regression covers hidden inventory and 320x300 window geometry. Staged
  isolated OBS workflow probe passed (fixtures), including shutdown.
- [x] Quick generation-profile selector, explicit Start/Stop, actual runtime
  state; keep embedding role and admission checks independent. The dock test
  starts a saved generation fixture, excludes embedding profiles, and stops
  the owned server through the bar. CTest 22/22 and staged OBS fixture probe pass.
- [ ] Separate controls from transcript/output panes where useful. Generate
  and Inspect have native vertical review/response splitters and titled
  copy panels; CTest narrow dock checks pass. Other panes and live visual
  qualification remain open.
- [x] Bind Enter to ordinary chat or draft/prepare actions in Generate,
  Assistant, Agents, Inspect, Overlay Kit, MCP, and explicit reviewed evidence
  submission; never confirm OBS actions, invoke tools, or send prepared recall
  automatically. Native key-event regression covers Generate, Agents and
  Assistant; CTest 22/22 and staged OBS fixture probe pass.
- [ ] Expand prerequisite hints: primary actions in those seven views
  have specific tooltips; inline explanations and remaining controls need
  work. Models now names the missing executable or GGUF and disappears once
  both are set; Connections explains the one-prompt, no-OBS/chat-data test
  check and why it is disabled. Other views' inline hints remain.
- [x] Add explicit copy controls for Generate prompt/response, Inspect
  snapshot/response, Agents transcript, workflow receipts, Evidence answer,
  MCP result, both memory results and Perception context. Clipboard regression
  passes in isolated GUI.
- [x] Refresh public Evidence, Inspect and Create target catalogs on view entry,
  frontend readiness/scene list changes and collection changes. Preserve exact
  valid selections; invalidate removed/changed identities. Overlay destination
  scenes remain unselected until explicitly chosen. No automatic capture,
  inference or action. Staged OBS probe covers automatic Evidence/Inspect
  discovery and selection retention. CTest 22/22 passes.
- [x] Review countdowns for Generate, Assistant, Inspect, Evidence and Agent
  recall; explicit expiry/status. Evidence review begins at successful
  completion and expires at the oldest retained modality deadline. Deterministic
  timing tests and staged OBS capture/countdown probe pass.
- [x] Collapse saved agent profile editing and preserve transcripts on unsaved
  edits; chat remains blocked until edits are saved or restored. Saving an
  altered profile or switching assistants still clears the old conversation.
  Native transcript regression and CTest 22/22 pass.

## Native controls and onboarding

- [x] Overlay Kit dedicated creation view with native manifest-driven controls
  for all 57 pinned appearance options, grouped and collapsible; explicit
  overrides, bidirectional advanced JSON and inline validation. Numeric fields
  snap to the manifest step. Preserve omitted existing URL keys; no automatic
  source update or browser handoff. Native all-field round-trip regression,
  CTest 22/22 and isolated OBS fixture install/update/readback pass.
  Live browser rendering and live visual qualification remain separate.
- [x] MCP readable plain-text/structured result plus bounded raw JSON,
  schema-derived scalar fields (including enums), exact advanced arguments,
  required-key hints and unfinished numeric input guard. Eight recent successful
  loopback endpoints per dock session; no credential persistence or auto-connect.
  Complex schema constraints remain server-validated. All 22 CTests and
  isolated OBS MCP native-field, model-draft, stale-definition and confirmed
  echo fixture pass.
- [x] Readable grouped Inspect source/placement/filter/property/provider/broadcast
  snapshot, Generate context and agent recall review. Summaries derive from the
  same captured payload; exact prompt or full prepared agent message array
  remains available via toggle, with independent copy controls and synchronous
  invalidation. Existing review timing and submission unchanged. Native tests
  22/22 and isolated OBS inspection/recall fixture pass; live visual polish open.
- [x] Local GGUF setup: bounded folder browser with primary filename/size
  candidates, later shard exclusion, unique filename-family projector/MTP
  suggestions, explicit PATH executable shortcut, device presets and
  collapsible advanced settings with selected companion summaries. Filename
  hints are not architecture compatibility checks; manual paths remain.
  Native dock and discovery regressions, 25/25 CTests and staged OBS
  discovery/device preset fixture passed. Actual model/GPU performance,
  recursive discovery and live visual qualification not covered.
  Empty initial file pickers use the plugin-owned models/ and runtimes/
  directories; existing selections remain intact.
- [x] Existing local server discovery: llama-server/Ollama/custom loopback
  presets, explicit authenticated GET /v1/models, bounded selectable IDs,
  no implicit model selection or sharing, invalidate on endpoint/key/mode
  changes. Nonstreaming JSON transport actionable errors. Native dock,
  loopback transport, full 25/25 CTests and staged OBS authenticated
  discovery fixture pass. Actual Ollama/llama-server discovery and separate
  streaming/managed health errors remain unqualified.
- [x] First-run routes: Models buttons open Connections or expand saved
  workflows in Assistant without executing anything. Last-used profile
  references per role persist with the existing atomic profile store on
  explicit Load or accepted quick generation Start. Restore quick generation
  selection on dock creation; explicitly load last-used settings by role.
  References retired on removal/role changes; no automatic model start.
  Native dock and profile regressions, full 25/25 CTests and isolated OBS
  navigation fixture pass. Manual unsaved starts are not named profile use.
- [x] Local memory includes an independent saved embedding-profile start/stop
  bar, remembered role selection, direct embedding setup navigation, explicit
  binding and editable Manual entry provenance. Native dock regression, full
  25/25 CTests and isolated OBS embedding-start/bind/evidence fixture pass
  after explicitly rebuilding the native module. No auto-start/bind.
- [x] Manual saved workflow builder: native action/target/value controls
  for all six existing actions, four-step desired-state recipe, reorder/remove,
  duplicate and stale target validation, explicit save and fresh reviewed
  replay without a model. Collection invalidation clears unsaved draft.
  Native dock, full 25/25 CTests and isolated OBS model-free two-step
  composition/reorder/satisfied guard/visibility readback pass. Existing
  recipe editing, general sequencing/branching and additional action types
  remain outside this slice.
- [x] Cross-plugin ownership: Aftermarket Cue Deck is the canonical general
  sequence authoring/playback system. Optional direct UI navigation opens the
  same existing editor without running a cue. Soma's current typed recipes
  remain a compatibility path for reviewed desired-state actions; do not
  grow them into another general sequencer.
- [x] Typed Soma action adapter: direct save of pending reviewed steps into
  Aftermarket, explicit copy of existing recipes without deletion, versioned
  frozen payload, no duplicate Soma recipe on direct save. Aftermarket owns
  sequences, waits and playback; manual runs call Soma's fresh validation
  and readback. No automatic rhythm playback of typed steps, no Studio Mode,
  no rollback. Actual combined isolated OBS scene/visibility replay and
  stale target rejection with model stopped passed. Other action types
  reuse existing validators but were not separately combined-host qualified.
- [x] Measured model setup: import/clear exact GPU receipts, show
  request cost for the healthy managed generation revision, and offer
  calibrated lower-context/offload alternatives without starting a model.
  The 1024 MiB headroom is provisional admission policy, not a guarantee.
  Dispatch and dock regressions are part of the 29-case native checkpoint;
  new hardware profiling is separate.
- [x] Local visual A/B inspector: Capture A, Compare B at the same
  resolution, wipe/heatmap, linked nearest-neighbor zoom and pixel
  inspection; reference cleared on collection changes. No broadcast
  mutation or model submission.
- [x] Opt-in musical structure suggestions in Agents using the managed
  lane and Timeline authored cues; no audio/lyric text submission.
- [x] Capability settings per profile: role/config capability fields
  (reasoning, self-spec, projector, MTP draft, image cap, threads/context)
  persist, validate and round-trip per role.
- [x] Remaining actionable network errors: local media embedding reports the
  specific start blocker (shutdown, missing embedding model/projector, busy,
  unreadable MIME, undeclared media support) or a start failure to check the
  model/server, instead of one combined message.
- [x] Revisit reasoning/streaming/managed generation defaults against
  compatibility and contextual-review contracts; no implicit cloud use.
  Defaults reviewed and retained: 256-token manual output, streaming off,
  reasoning allowed by default for compatible servers, managed CPU/2048
  context/4 threads/model-default image cap. Automatic reasoning-mode change,
  provider/model switching, streaming fallback and cloud use remain
  forbidden; Models and Generate now explain reasoning's effect on the cap
  and streaming's no-fallback rule.

## Task-oriented navigation

- [x] Five top-level workspaces with native, accessible secondary selectors
  and 17 views (16 scroll areas and a dedicated Copilot message-list layout).
  Chat opens on Copilot; Generate and Agents are in Context & Tools. Each
  workspace remembers its selected view during the session. Create exposes
  Overlay Kit separately from Media. Setup owns external server and sharing
  controls; Chat retains the managed/external choice. Existing object names
  and local/review contracts preserved. Native navigation regression, 320x300
  geometry and the earlier 22-CTest isolated OBS fixture checkpoint passed.
  See README and VERIFICATION for later qualification. Guard overlay
  discovery before libobs initialization. Live visual qualification remains open.

## Acceptance boundaries

Preserve explicit model start and reviewed OBS execution/readback; no automatic
downloads, cloud fallback, secret exposure, or automatic context submission.
Keep existing OBS/source identifiers, user settings and dock visibility.
Verify actual widget interaction, narrow geometry and staged isolated OBS;
record fixture, real-provider, and live-use evidence separately. A passing
build or individual test is not evidence of production readiness.
