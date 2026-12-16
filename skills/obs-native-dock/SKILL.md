---
name: obs-native-dock
description: Use when implementing or repairing native OBS Qt docks, menus, properties presentation, theme-aware controls, geometry, focus or frontend actions, including verification of real managed-inference controls in the installed host. Not for QSS theme authoring, Browser Source HTML, libobs processing, standalone model benchmarking or package-only qualification.
---

# Native dock and UI

Inspect the real host, Qt/frontend SDK, widget ownership, current theme,
existing action and the actual failing geometry/state. Read the Qt, themes
and native docks section of docs/ENGINEERING_GUIDE.md.

1. Choose QWidget content with add_dock_by_id or an existing QDockWidget
   with add_custom_qdock, according to the matching header and ownership
   contract. Register layout-persistent docks before OBS restores its
   saved layout; defer scene-dependent work until FINISHED_LOADING. Provide a
   discoverable reopen action and preserve visibility/layout; do not force
   an optional dock open. Pair callbacks, actions and workers with teardown.
2. Keep widget changes on the GUI thread. Guard queued work against
   destroyed objects; defer rebuild/destruction of menu owners until their
   menu finishes. Re-resolve host controls that OBS replaces. Preserve
   native action identity, keyboard operation and Studio Mode semantics.
   Invalidate queued selections/inspections on scene collection changes.
   For read-only native property introspection, resolve the exact public
   source or attached filter again, bound recursive group/schema traversal,
   omit text, passwords, paths and compound values, and release properties
   and settings. Do not imply write capability from schema discovery.
   Native probes should wait on bounded observed state, not fixed cleanup
   delays that race queued dispatch.
3. Derive geometry from actual available width, text metrics, DPI and
   appearance scale. Keep circular hit targets square, reserve hover
   action slots, and clamp radii to control size. Use the active surface's
   palette/semantic icon classes; preserve native, Colorway and fallback
   themes. Treat transparent palette roles differently from opaque black.
4. Reproduce narrow width, focus/edge popup, selection, theme switch and
   close/reopen behavior as applicable. Use actual Qt widget tests and an
   isolated native window-system display for popup positioning; offscreen
   tests do not prove desktop focus behavior. Do not move the live cursor.
5. Load the staged plugin in isolated OBS and exercise the affected dock
   or action. Capture geometry or pixels where visual behavior matters;
   confirm shutdown and no unintended user setting changes. Use
   `scripts/verify-assistant-host.sh` for the isolated Soma assistant/Copilot,
   Evidence, Inspect, MCP, Overlay Kit, Agents and Create host probe;
   `tests/native/run-visual.sh` for visual inspector/watchers initial and
   restart probes; and `scripts/verify-highlights-host.sh` for replay
   highlights/montage. Inspect each script for the matching SDK/host arguments.
   For managed-inference dock changes, use the
   "Installed unified-runtime qualification" section of
   `docs/VERIFICATION.md` (repository-relative).
   Verify actual profile selection, Load/Start/Stop, owned runtime identity,
   fresh response bubbles and captured pixels where relevant. Preserve
   shared GPU admission lock identity in disposable hosts; never weaken
   permission checks to make an isolated test pass. A standalone Qt or
   HTTP success does not establish actual OBS dock acceptance.

Completion: the observable GUI action, layout and visibility contract work
in the tested host. Static style strings or a headless module load are
not GUI acceptance.
