---
name: obs-optional-interop
description: Use when exposing or consuming an optional native source action, versioned data snapshot, cross-plugin capability, or consented browser/native bridge. Not for generic registration, standalone networking or UI styling.
---

# Optional interoperability

Read the Optional native interoperability section of
docs/ENGINEERING_GUIDE.md and the authoritative provider/consumer contract
at the actual version. The starter does not supply an interoperability
runtime merely by documenting one.

1. Decide between existing producer-owned proc, caller-owned snapshot,
   and an explicitly scoped bridge. Prefer an existing contract over a
   mandatory plugin dependency or new endpoint. Determine provider absent,
   unavailable, stale, unsupported-version and rejected states.
2. For source actions, use the existing mqr_source_actions_v1 discovery
   and mqr_source_action_v1 admission contract only when supported by the
   actual provider. Validate bounded descriptor IDs and UUID/type, reject
   private/removed sources and recheck current source and manifest before
   invoking. Admission is not completion; the provider owns execution
   and mutation thread. No arbitrary arguments or shell commands in v1.
   Attached-filter actions require the exact public parent and attached
   filter UUID/type, revalidated at invocation. Reject detached or
   replaced filters rather than falling back to names. Keep event
   generations, deduplication and cancellation explicit; do not claim
   admission is a completion or seek acknowledgement.
3. For snapshots, check version and size, copy into caller-owned bounded
   buffers, preserve topology/units and coherent sequence/age. Do not
   retain provider pointers or perform network I/O in a read. Resolve
   exports only within the provider module lifetime.
4. For an opt-in local bridge, validate exact scope, trusted origins and
   host, preserve explicit consent, keep provider credentials out of
   exported HTML and do not equate discovery with live health.
   Cooperative in-process sharing is not a security isolation boundary.
5. Test malformed/oversized manifests, missing provider, stale identity,
   denied action, generation change, teardown and a real producer-to-real
   consumer success. Keep fixtures clearly separated from authenticated
   provider behavior.

Completion: optional features degrade explicitly without affecting the
rest of the plugin; evidence distinguishes read, admission, execution
and live data delivery. Do not change an existing ABI silently.
