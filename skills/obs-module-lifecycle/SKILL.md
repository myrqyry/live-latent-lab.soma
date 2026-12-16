---
name: obs-module-lifecycle
description: Use when creating or changing native OBS module registration, source types, settings, localization, reference ownership, signals, or load/unload failures. For GPU rendering, real-time workers, Qt docks or packaging, use their narrower local skills.
---

# Native module lifecycle

Read the module and registration code, relevant tests, and the matching SDK
headers; use docs/ENGINEERING_GUIDE.md for ownership and settings details.
All repository paths are relative to the project root.

1. Record target OBS API major/minor and the selected SDK. Inspect the
   actual OBS log for the loaded module path, missing exports, incompatible
   version or dependency errors. A newer SDK cannot prove older API support.
2. Trace module load -> registration -> instance create/update/destroy ->
   unload. Preserve source IDs and saved settings keys. Use module-relative
   asset resolution and locale data. Check API signatures in the SDK.
3. Establish ownership at every boundary (borrowed vs acquired).
   Prefer SDK obs.hpp wrappers in C++; do not invent a duplicate refcount
   system. Pair signals/callbacks with removal. Stop new work, invalidate
   stale results and ensure all callers have left before freeing context.
   Graphics objects and Qt widgets require their own thread/context rules.
   For scene-item operations, identify the exact owner scene/group and item
   ID (not source UUID alone). Retain both owner and item for the whole
   callback, including exceptions. Validate a complete grouped transform
   before writing; preserve unrelated fields, use one info update or OBS
   deferred info/crop update as appropriate, and check actual SDK readback
   precision. Deferred updates are not cross-thread atomic.
4. Set defaults with obs_data_set_default_*; explicitly migrate only
   recognized invalid persisted settings. Use unique property IDs; return
   layout-refresh status from modified callbacks rather than value status.
5. Reproduce the fault or write a contract test before changing behavior.
   Build the actual module. Exercise initialization, instance creation,
   customized/fresh/legacy settings as applicable, teardown and repeated
   creation in an isolated matching libobs or OBS host.

Completion: the intended registered callback and user-visible behavior run,
ownership and teardown are checked, and load/ABI evidence is distinguished
from compile-only success. The generic module's three CTests do not prove
an added feature; extend tests rather than weakening them.
