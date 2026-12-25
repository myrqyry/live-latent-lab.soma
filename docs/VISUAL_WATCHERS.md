# Visual watchers v1

Use Context & Tools → Perception → Visual. Apply the exact source and
capture dimensions, drag a region, enter a name, select thresholds and
confirmation count, then Save color or Save pattern. Saving a baseline
requires a fresh live frame and an unfrozen preview. Disarm and use Edit
to change name, thresholds, confirmation count or nominal search size
without changing the UUID. Remove and recreate to change the stored
reference, region or source. Arm explicitly to monitor all saved rules in the collection. Rules with
the same exact source UUID and capture dimensions share one lane.
Up to four independent lanes sample at 10 Hz, with a combined logical
capture budget of 2,073,600 pixels (1920 × 1080). The inspector remains
a separate capture with its own cadence; changing the preview does not
change armed watcher bindings. Select smaller capture dimensions and
recreate oversized rules to fit the budget. No silent downscaling or
partial arming occurs.

Color compares center-of-cell sampled mean RGB. Pattern compares RGB
samples on a spatial grid (up to 32 × 32). Both use normalized mean
absolute RGB difference, not semantic image recognition. Template-based
patterns optionally mask reference samples, as described below. A stored pattern contains small RGB samples
in collection JSON; do not save private regions you do not want stored.
Four rules, each at most 1024 sampled pixels, with 2–10 distinct confirmed
frames, separate enter/release thresholds, and a 32-event ring. Values
between thresholds retain the last confirmed state and reset an incomplete
transition. Arming establishes a baseline without emitting an event.
All lanes must publish fresh frames within three seconds of arming.
Once established, loss of a fresh frame (1.5 second age bound), source
disablement/removal or identity change disarms all lanes and clears
the shared event epoch/history. A fresh frame arriving after a large
publication gap also resets the baseline. No synthetic lost edge is emitted. A certified unchanged producer is sampled
again periodically while armed (at least when the configured cadence
allows, after a 500 ms freshness interval). No new model calls or
automated actions. Watchers evaluate on the GUI/control lane, not the
video callback. Capture still uses the configured render cadence.

## Local A/B inspection (independent of watchers)

In the Visual inspector, choose **Capture A** on an available displayed
full-frame snapshot, change the source or filter, then **Compare B** at
the same sampled resolution. The independent 8-bit RGBA copies support
up to 3840 × 2160. The comparison dialog provides **A/B wipe** and
**Difference heatmap**, which displays maximum absolute channel difference.
Hover for matching coordinates and per-channel values/differences.
Fit and 2×/4×/8× fit zoom share nearest-neighbor scaling and pan.
**Clear A** or changing the scene collection releases the reference.
Capturing a replacement A closes the old comparison. These are
session-only, unsynchronized snapshots, not an HDR or perceptual metric,
not a change to watcher bindings, and never submitted to Stagehand.

## Reference templates and mask authoring

In Reference templates, enter a unique template name and choose Save crop
or Import PNG. Save crop uses the selected displayed frame and exact ROI,
not a different live frame; a frozen preview remains eligible only while
its capture identity is current. Import accepts local PNGs up to 16 MiB,
3840 × 2160 and 4 Mi pixels; decoding runs synchronously on the control
thread. Both paths sample the crop/image on a center-of-cell grid up to
32 × 32. Eight templates are retained in collection-local
soma_visual_references_v1 (version 1 envelope, at most 64 KiB).
Invalid or unknown data is preserved and its editing controls disabled.

Edit mask displays the sampled pixel grid. Click or drag to include or
exclude cells; crossed cells are ignored. Include all and Restore are
available before Save. Cancel changes nothing, and an entirely excluded
mask cannot be saved. PNG alpha >=128 initially marks included samples.
Masks are binary, not fractional alpha weights.

Select a fresh live region, enter a watcher name and thresholds, and
choose Create watcher from template. The selected template is nearest-
neighbor resampled into the region's bounded sample grid, stretching to
fit the ROI. It does not search for a moving or differently scaled icon
outside that region. Matching computes RGB mean absolute difference
over included samples only; masked samples do not affect the denominator.
The watcher stores its own target RGB bytes and binary mask, independent
of the library. Editing or removing the template does not modify any
existing watcher. Remove and recreate a watcher deliberately to change
its target (this creates a new watcher UUID, so reselect it in Timeline).

Unmasked watcher rows retain their existing representation. Template
watchers add an optional canonical mask field; older readers that do not
understand that field preserve the unreadable watcher document rather
than treating it as an unmasked rule. The public event mode is still
pattern, with no reference image data in event receipts or Stagehand calls.

## GPU region readback

For each independent source/size lane, the planner computes the smallest
axis-aligned rectangle enclosing its watched regions. The source is still
rendered at the saved logical dimensions, preserving reference sampling
coordinates and normal source/filter behavior. The graphics lane copies
only the enclosing rectangle to a matching GPU texture and stages that
texture; CPU storage contains cropped RGBA pixels and logical origin/size
metadata. Individual watchers map their sample coordinates into that
immutable crop. A full-canvas union uses the normal full-frame staging
path. Distant regions can produce a large union; this is not disjoint-tile
packing. Full source render cost remains, and cropped lanes do not use
the direct borrowed-texture shortcut. The inspector/Lua capture stays
full-frame. Logical render budget is unchanged.

For local diagnostics, call `void soma_visual_capture_stats_v1(out string
json)` on the GUI/control thread. It returns an array of active lane
source UUIDs, logical_width/height, crop x/y/width/height, cumulative
mapped_bytes and publications (decimal strings, per fixed lane lifetime),
and current snapshot_bytes. No pixel data. Counters can advance between
reads; use deltas over stable configurations. Mapped bytes count actual
valid RGBA row copies, not physical PCIe traffic.

The isolated Linux OBS/OpenGL software-renderer probe used a 128×72
asymmetric image and a 26×13 crop at (19,7). Its template scored 1.0
against the cropped capture, changed/restored edges were confirmed,
and actual snapshot storage was 1,352 versus 36,864 bytes (96.3% less);
mapped byte deltas agreed with cropped publication counts. Physical GPU
throughput, timing impact and other graphics backends are not qualified.

## Optional OpenCV moving-template search

Build with `-DSOMA_ENABLE_OPENCV=ON` (requires OpenCV 4 core, imgproc, features2d, calib3d and video;
qualified locally with system OpenCV 4.6.0). The default remains off:
there is no automatic dependency download or bundling. The enabled
module links to the selected OpenCV runtime; a distributable build
needs its own compatible dependency packaging and license review.

Save or import a reference, edit its mask if desired, select a larger
live search region, name the watcher and choose Find template in region.
By default, nominal dimensions equal the sampled template size (2–32
pixels per side), not the original unsampled crop dimensions. Edit can
set the nominal dimensions independently to 2–128 logical pixels per
side, within the saved search region. The original samples and mask
remain unchanged; Use sampled size resets to the default. Search regions
are capped at 256 × 256. Matching tests four discrete scales in order
100%, 75%, 125%, 150%; scales that cannot fit are skipped. The ROI is
not stretched to the template. OpenCV masked TM_SQDIFF minimizes
squared RGB error; the reported similarity is one minus normalized
root-mean-square error over included RGB channels (not a probability,
and not identical to fixed watcher's MAE score). RGB and binary mask
are nearest-neighbor resampled. Best location is reported in logical
capture coordinates. Thresholds and distinct-publication confirmation
remain in force; movement alone within a matched region is not a
match/lost edge. This is repeated detection, not optical flow,
identity tracking, rotation invariance or an exhaustive scale search.

While any search watcher is armed, one bounded CPU evaluation batch
may be in flight. It retains immutable cropped snapshots and copies
of the rule definitions; never calls OBS or Qt widgets from its worker.
The control lane accepts completed results only for the current arm
generation, exact capture identities and fresh frames. It discards stale
work, disarms on failed search evaluation, and never queues unbounded
batches. Shutdown joins outstanding work. The live preview draws latest
confirmed search boxes only for its matching source/dimensions, and
does not overlay a frozen frame. Boxes can lag the displayed frame by
the sampling/evaluation interval. No raw image leaves the process.

A search watcher stores an optional search field [sample width,sample height]
alongside its own RGB/mask copy, and optional search_base [nominal width,
nominal height] when overriding sampled dimensions. Existing rules retain
their original representation when no override is present. Builds without OpenCV preserve the saved
rules but refuse to arm any collection containing an OpenCV detector; remove that rule
or enable OpenCV deliberately. Existing fixed rules retain their
representation. The public mode is still pattern; matched search rows
may additionally contain box [x,y,width,height]. Existing edge fields
are unchanged. An old reader that cannot decode search rules preserves
the unreadable watcher document.

Qualification: `SOMA_TEST_OPENCV=1 tests/native/run-visual.sh <module>`.
The pure regression also runs without the optional dependency. The real
OBS fixture creates an asymmetric 8×8 crop, masks its first column,
finds it at (21,17), then at (35,25) with size 12×12 and a changed
masked background while the tab is hidden. It observes disappearance
and reappearance as edges and verifies explicit disarm clears history.
No hardware performance measurement or other OS qualification.

## Optional HSV connected-color detection

With the same OpenCV option, select a live region (up to 256 × 256),
enter a name and select Find color in region. The initial suggested RGB
is the region's sampled mean; set the actual target explicitly in
#RRGGBB notation. Hue tolerance uses circular degrees (0–180, accounting
for the red wrap); saturation and brightness tolerances are absolute
8-bit differences (0–255). Target connected area is 1 to the selected
region's pixel count. OpenCV converts the crop to HSV and labels
8-connected matching components. The largest component determines
score = min(1, component pixel area / target area), not a probability
or the percentage of the whole ROI that matches. Match/release
thresholds and distinct-frame confirmation apply to this score.
Separate specks never sum to one object; ties use the first component
in scan order. Confirmed bounding boxes are in logical capture
coordinates. This is repeated color segmentation, not object identity
tracking or semantic recognition. Choose an optional Contour shape
(Rectangle, Circle, Triangle) to filter the connected regions before
selecting the largest one. Convex polygon approximation and circularity
are heuristic; thin outlines, tiny shapes and heavily hollow components
are rejected. Rectangle requires four approximately right angles; circle
requires a near-square bounding box and sufficient circularity. Shape
selection is editable with the same UUID, and persists as an optional
shape field. Existing HSV rules default to any connected color.

The color detector shares the bounded worker, cropped snapshots and
generation/freshness checks of template search. It persists the RGB
target plus optional hsv [hue degrees, saturation tolerance, value
tolerance, target area] field. Public mode remains color, with optional
box on confirmed matches. Older readers preserve unreadable definitions;
builds without OpenCV preserve definitions but refuse arming. Edit
changes HSV parameters explicitly while disarmed, preserves UUID and
binding and resets history. This is intentionally different from fixed
mean-RGB color matching.

## Learned ORB feature detection and geometric verification

Select a textured crop 32–128 pixels per side and use Learn feature crop.
The bounded one-time authoring step extracts up to 64 ORB keypoints with
32-byte descriptors and 2-byte crop coordinates. At least eight features
and spatial coverage are required. Select the search region (32–256 pixels
per side) on the same capture identity, name the watcher and use Find
learned features. The pending learned crop is session-only; the saved
rule stores descriptors and crop dimensions, not raw image data. Treat
descriptors as derived visual data. No external model is involved.

The existing worker extracts up to approximately 384 scene features,
applies Hamming distance, ratio and mutual-match checks, then estimates
a bounded RANSAC homography. Minimum eight geometrically consistent,
spatially distributed inliers, convex projected corners, reasonable
projected area and angles, and ROI bounds are required. The score is
min(1, inliers / 12), not a probability. The output is an axis-aligned
logical bounding box, not a rectified image. Translation and mild
perspective change were verified; arbitrary viewpoint, lighting,
occlusion, symmetry, and texture-poor targets are not guaranteed.
Optional optical flow tracking is described below.

Rule JSON uses optional feature_size [width,height] and the bounded
descriptor bytes in target. Native mode stays pattern. Builds without
OpenCV preserve the definition and refuse arming. Editing metadata
retains UUID and learned descriptors. Native Timeline qualification
8f98d65 VIS_FEATURE=1 VIS_EDIT=1 passed 30/30 initial/restart.

## Optical flow between verified feature matches

New learned-feature watchers default to Track between feature matches;
use Edit while disarmed to enable or disable it without changing UUID.
Existing feature rules default off. Once a feature match is confirmed,
sparse pyramidal Lucas–Kanade estimates translation of the last verified
box from up to 48 points, with forward/backward consistency, residual,
minimum point count, time gap and bounds checks. At most two estimated
publications are accepted before full feature detection is required.
On flow failure, immediately run ORB again. Rotation/scale/perspective
are handled by full detections, not the translation estimator. No
predictions are used before an actual confirmed match. A predicted box
has an optional tracking=true receipt field and tracking overlay label;
the last verified score is retained. Predictions cannot confirm either
edge, contribute to confirmation counters or emit automation events.
A disappearance can take up to the additional two estimated
publications to reverify; failure usually forces immediate detection.
Worker state is bounded, session-only, and cleared on disarm or
capture/collection identity change. Saved rules store only an optional
optical_flow=true flag, not optical-flow frames or points.

Timeline d2f9128 VIS_FEATURE=1 VIS_EDIT=1 VIS_FLOW=1 passed 32/32
initial/restart native checks, including no action for an estimate
and real action for a verified lost edge.

## Reviewed Stagehand authoring

Apply a live capture, select a region (at most 262,144 logical pixels)
and enable Allow Stagehand to read selected region statistics. With
Stagehand action tools enabled, a text request to create a watcher can
offer create_visual_watcher for the selected ROI only. The model sees
source name, capture dimensions, ROI, available modes, sampled mean
RGB and, where applicable, the selected template name or count of
already learned features. It does not see raw pixels, descriptor
bytes, internal identity tokens or arbitrary source selection controls.

Available modes are color, pattern, template, search and features;
the last three require the relevant local reference or learned feature
and supported dimensions/backend. The model proposes a name, mode,
match/release percentages and confirmation count. No multi-action
workflow or saved recipe can include this operation. HSV/contour
parameter proposals are not supported yet; use the native editor.
The local baseline/target is captured when the request is submitted,
not when the model responds or the user clicks Apply.

The existing 30-second review card describes the selected source/ROI,
mode and thresholds. Dismiss or expiry changes nothing. Apply checks
collection, capture identity, explicit grant, selection/reference
revision, available capacity and watcher registry epoch again, validates
the chosen mode/parameters and saves the local draft disarmed. Revoke
and restore the grant still invalidates an old proposal. A changing
pixel value in the same capture does not replace the frozen draft.
The operator must arm explicitly; the proposal cannot create a
Timeline action. No model is needed for subsequent detection.

## Native read contract

Call the global OBS procedure on the GUI/control thread:
`void soma_visual_watchers_v1(out string json)`.
The JSON object contains version=1, available (bool), armed (bool),
epoch (canonical UUID), sequence (decimal string), watchers (array),
and events (array). When unavailable, other fields may be absent.
Watcher rows: id (stable UUID), name, source_uuid, mode (color/pattern),
armed, state (unknown/matched/lost/disarmed), score (-1 unavailable,
otherwise 0–1). Event rows: sequence (decimal string), watcher_id, edge
(matched/lost), score (0–1), age_ms (nonnegative). No target sample bytes
are returned. This is a polling snapshot, not a destructive queue.

Consumer requirements:
- Bind to the exact saved watcher UUID in the current scene collection.
- On first read, unavailable/disarmed state, epoch change, or collection
  change, discard historical events and establish a cursor at the latest
  sequence. Never replay the initial baseline or a previous collection.
- Process newer events only, in increasing sequence order. A gap beyond
  the retained ring means missed events: advance cursor without replay.
- Reject malformed, unknown-version, stale or mismatched data. Check
  watcher still armed and collection unchanged immediately before dispatch.
- Only the explicitly configured consumer should execute actions.
  No actions are performed by the producer itself.

Rule definitions use scene-collection key soma_visual_watchers_v1
(version 1 envelope); unknown/invalid bytes are retained and the watcher
controls disabled. Definitions survive restart; arm, cursor, match state
and events never persist. Existing FrameBridge procedures are unchanged.

## Timeline integration

Timeline checkpoint 33daa68 implements this consumer. In Tools → Timeline
Automation Triggers, select Soma visual watcher, exact saved watcher and
matched/lost edge, and configure an existing action. Both plugins must be
loaded in the same OBS process. The native two-module probe passed 27/27
initial/restart checks, including actual color change → visibility action,
editor/Studio Mode pause and no replay. Other action types use the existing
dispatcher but have not been separately qualified for this trigger.

Template-based Timeline native probe: 563f539, 28/28 initial/restart
checks including actual visibility action, editor/Studio Mode pause
and no replay.

OpenCV search event qualification: Timeline 76caab7 with VIS_SEARCH=1
passed 28/28 initial/restart checks and actual native visibility action.

Stable-ID edits are transactional and disallowed while armed. Cancel,
duplicate names, invalid thresholds or dimensions, and collection changes
leave the saved rule unchanged. Successful edits reset event history and
require explicit rearming. Timeline 4db5862 qualified a rename after
binding with actual native visibility actions before/after restart (30/30).

HSV color event qualification: Timeline 14ec50c with VIS_HSV=1 VIS_EDIT=1
passed 30/30 initial/restart checks and actual native visibility action.

Contour qualification: Timeline 826d73a VIS_HSV=1 VIS_SHAPE=1
VIS_EDIT=1 passed 30/30 native initial/restart checks.
