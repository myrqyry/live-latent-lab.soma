---
name: obs-gpu-filter
description: Use when implementing or debugging a native OBS video source, filter, transition, effect, texture or GPU pass in a starter-derived plugin. Not for shaderfilter user scripts, neural inference scheduling, or theme files.
---

# Native GPU filter

Read the actual source/effect pair, matching libobs graphics headers, and
the Video and GPU section of docs/ENGINEERING_GUIDE.md.

1. Identify source/filter type, draw contract, color-space/alpha convention,
   target backend and pass topology. Check flags against the algorithm;
   do not add CUSTOM_DRAW or disable direct rendering by habit.
2. For a standard filter, begin -> bind -> end; return immediately if begin
   fails. Use explicit skip/passthrough when an effect cannot render.
   Select the actual technique and color-space-aware path when needed.
3. Define one owner per GPU resource. Create/destroy outside render only
   under the graphics context; video_tick does not imply a held context.
   Preserve the full-HD area budget (2,073,600 pixels, each axis <=1920)
   independently of orientation; validate before allocation or addressing.
   Reuse render targets. Reset feedback on applicable resize/config
   discontinuities; bound GPU readback, frame-time allocation and logging.
   A portable stagesurface map can wait on GPU completion; a later
   render invocation is not a fence. Keep stage/map/unmap on the
   graphics lane, copy validated rows into owned CPU slots, and do
   not let a worker retain the mapped address. Qualify any claimed
   nonblocking or zero-copy path against the actual backend.
   For explicit model-resolution staging, separate source/sample geometry
   and use an independent smaller target, restore graphics state, keep
   a full-resolution option, and document interpolation/alpha changes.
   Do not downsample exact meters or claim transfer-byte savings are
   equivalent to measured latency savings.
   For compact grayscale/alpha transport, tag format and byte size with
   the lease, preserve premultiplied bytes, validate the native texture
   format, reconstruct in byte space before existing color-space-aware
   drawing, and test odd strides and alpha. Measure the extra pass.
   Select explicit model contracts for tensor names/type/rank/layout,
   channel order, normalization, bounded dynamic canvas and output
   interpretation. Retire results on profile changes. Reject specialized
   device kernels for profiles they do not implement. Qualify actual
   model output against an independent reference. Derive allocation
   and transfer size from concrete input/output shapes; never reuse
   a scalar output allocation for NHWC color output. Gate compact
   transport by output semantics, not merely a stored preference.
   Validate multi-output graph metadata and select the intended tensor
   by name; test reordered and missing/unknown outputs. Separate
   runtime API and model IR/opset compatibility.
   For CUDA interop, map/unmap ordering is specific to the supplied
   stream. Establish the interop-to-compute handoff, keep streams alive
   across leases, verify completion before unmap, and quarantine an
   uncertain lease. Test actual output with unrelated stream work pending
   before claiming independent execution. Validate the entire model
   output tensor even when presentation samples only part of it.
   Qualify each profile's device layout, normalization and output
   conversion independently; never generalize stream isolation across graphs.
4. Test at the failing boundary: effect compilation, parameter lookup,
   persisted value, final binding after intervening passes, then rendered
   pixels. Use known input and extreme values, simple diagnostic passes and
   negative controls before changing artistic math.
5. Exercise actual module load, render response, resize/reset, disabled or
   failed effect, and repeated teardown. Record backend, SDK, input and
   output evidence; distinguish software rendering from hardware performance.

Completion: real input/output responds to settings with correct passthrough
and lifecycle. A shader compiling or a setting surviving serialization
does not establish visual behavior. Do not claim other backends were tested.
