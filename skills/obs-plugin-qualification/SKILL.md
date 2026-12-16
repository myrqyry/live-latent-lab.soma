---
name: obs-plugin-qualification
description: Use when building, testing, staging or packaging a starter-derived OBS module, diagnosing SDK/CI failures, changing installers or migrating shared workflow pins. Not for feature-specific GPU, audio or GUI behavior alone.
---

# Qualify the OBS plugin

Read the actual README, CMake options, workflow and caller scripts.
Use docs/ENGINEERING_GUIDE.md for build/distribution boundaries.

1. Record module vs package identity, supported OBS versions/platforms,
   features, SDK path and shared workflow revision. Inspect CI step
   evidence before blaming source. Existing support and special drivers
   stay until replacement coverage exists.
2. Use the pinned obs-plugin-ci engine for SDK, cache and package audit;
   do not clone its implementation. Compiled cache keys must bind recipe,
   compiler/system dependencies, prefix and verified installed tree.
   Reject or quarantine invalid restores.
3. On the Soma Linux path run, from the repo root:

       python3 tests/test_soma_layout.py
       python3 tests/test_source_package.py
       cmake --preset ubuntu-x86_64 -DENABLE_TESTS=ON
       cmake --build --preset ubuntu-x86_64
       xvfb-run -a ctest --test-dir build_x86_64 --output-on-failure --no-tests=error

   With the ordinary full Linux configuration the CLI contributes one
   additional CTest; shared packaging excludes that target. Check the
   actual registered suite, not a historical test count. OpenCV is opt-in;
   do not treat a local OpenCV-enabled stage as the shared distribution.
   First inspect README/presets for changed options. If selecting a different
   SDK, set libobs_DIR for configure and OBS_TEMPLATE_LIBOBS_DIR for the
   source-package test; resolve required runtime dependencies without
   changing system libraries. Use a separate build tree for differing SDKs.
4. Stage using the actual caller and a disposable directory. Verify exact
   module/data/license layout, archive checksum and native format/exports,
   then actual libobs initialization. Require the meaningful feature tests;
   no empty or skipped required tests. Source archive canaries must exclude
   private state while retaining public source. A known exclusion list is
   not a complete secret audit.
5. For installer changes test owned-file replacement and preservation of
   unrelated presets in an isolated destination on the intended OS. No
   overwrite of mapped live binaries. Check installed binary/data hashes,
   loaded path and safe restart only when authorized.
6. Report exact revision/SDK/runner, tests, runtime, package receipts,
   and gaps. Check hosted runner eligibility before authorized hosted
   runs; local or synthetic evidence does not prove hosted/platform results.

Completion: only tested matrix rows and actual feature behavior are
qualified. No automatic publish, tag, release or live install.


For the shared Windows/macOS adapter, use the pinned engine's native SDK
and exact package paths. Never silently rebuild a different OBS version.
The native portable CTest and archive layout check do not replace full
OBS runtime or frontend qualification. Keep legacy builds until actual
native pilot evidence establishes the replacement contract.
