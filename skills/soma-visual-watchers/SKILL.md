---
name: soma-visual-watchers
description: Use when changing embedded FrameBridge pixel capture, reference templates, visual watchers, GPU ROI staging, OpenCV detection/flow or Perception Visual UI. Not for Sight/Sound polling or one-shot Evidence capture.
---

# Embedded FrameBridge and watchers

Read docs/VISUAL_WATCHERS.md, src/framebridge/frame-capture.hpp,
visual-watchers.hpp, inspection-dock.cpp and the affected detector/reference
headers. Preserve standalone FrameBridge compatibility and license notices.

1. Keep render-thread capture bounded and GUI/control-thread decisions
   separate. Snapshot configuration before entering graphics; do not hold
   cfg_mutex_ across graphics operations or enumerate filters in graphics.
   Preserve three-slot PixelSnapshots, drop under pressure rather than
   waiting for readers; hidden previews release their pinned frame.
2. WatcherCapturePool owns independent bounded capture lanes (four, aggregate
   1920*1080 logical pixels). Crop enclosing GPU ROI, preserve canvas size
   and origin, and keep full-frame preview/Lua capture independent. Worker
   batches are bounded by arm generation; discard stale results.
3. Keep versioned soma_visual_watchers_v1 contract, epoch, decimal sequence,
   watcher UUIDs and event semantics. Disarm/invalidate on stale frames,
   source removal or collection changes without synthetic lost edges.
   Optical-flow predictions update boxes only; verified detection alone
   advances confirmation and emits edges. Preserve reference ownership,
   explicit arming and reviewed Copilot drafts saved disarmed.
4. Keep SOMA_ENABLE_OPENCV default OFF. No-OpenCV builds preserve supported
   persisted rule definitions but refuse unavailable detector arming.
   In post-load, always register soma_framebuffer_*; legacy framebuffer_*
   aliases require standalone FrameBridge absent and procedure unclaimed.
   Stop callbacks before graphics destruction.
5. A/B inspection owns bounded full-frame copies, requires matching sample
   dimensions and capture identity, and clears the reference on collection
   changes. Keep comparison pixels out of watcher state and model prompts.
   Check wipe, heatmap, shared zoom/pan and coordinate readout in the
   native visual probe when changing this surface.
6. Build soma-visual-watchers-test and the module; run ctest -R
   visual-watchers. Use separate build trees for OpenCV on/off as applicable.
   Run tests/native/run-visual.sh with the matching staged module,
   SOMA_TEST_OPENCV=1 for enabled detectors; check initial and restart
   launches and Timeline integration when event ABI is affected. Verify
   actual ROI/edges and privacy, not only compilation.
