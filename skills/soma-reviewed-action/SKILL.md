---
name: soma-reviewed-action
description: Use when changing reviewed Copilot/Assistant native mutations, proposal validation, saved workflows or scene-entry automation. Not for read-only inspection or standalone MCP calls.
---

# Reviewed Soma actions

Read the current action catalog and decoders in `src/soma/native-action-tools.hpp`,
`obs-actions.hpp`, `llama-client.hpp`, and the relevant proposal-specific
headers. Read `tests/soma-actions.cpp`, `tests/soma-llama.cpp`, and the
applicable Copilot/Assistant widget and host probe before changing behavior.

1. Keep the closed native mutation allowlist distinct from single-action
   scene/layer/shader/property/filter/watcher construction. Do not export
   single-action proposals as saved recipes. Preserve the current 12,000-byte
   action catalog and 16,000-byte tool-schema limits; validate exact schema,
   finite/ranged values and reject unknown keys.
2. Decode native function calls only from the expected assistant tool-call
   response; never reinterpret prose as authority. Read-dependent proposals
   must remain grounded in the exact authorized read result. Preserve explicit
   consent, snapshot-derived target identities and private-source exclusions.
3. On the GUI/control thread, bind target UUID, owner-local item ID when
   applicable, collection, expected prior state and review expiry. Reject
   unintended no-ops. Revalidate against live OBS immediately before Apply.
   Consume review before mutation; never auto-retry after partial failure or
   synchronous frontend callbacks. Distinguish submitted from verified
   readback. Stop a stale workflow with receipts, not automatic rollback.
4. Retire pending proposals on relevant context/provider/collection or grant
   changes. Scene-entry automation is a separate explicitly armed session
   grant for saved recipes, never permission for arbitrary model actions.
   Inspect current validators before expanding that allowlist.
5. Add positive, malformed, stale, duplicate/no-op and reentrancy cases to
   affected native tests. Build the relevant targets and run CTest
   soma-obs-actions, soma-llama-client and dock-widget. For real UI or
   frontend execution, stage and use scripts/verify-assistant-host.sh with
   matching module/data/fixture paths and isolated OBS. Verify no mutation
   before approval and actual readback after approval. A fixture is not
   live-model or live-production qualification.
