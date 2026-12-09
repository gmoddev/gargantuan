---
status: current-qualified-scope
owner: rendering
related_code:
  - src/render/InstanceGpuCache.cpp
  - src/render/passes/OpaquePass.cpp
  - tests/RendererDepthTests.cpp
related_adrs: []
---

# Foundation 7 retained compatible instance preparation

This implementation extends the existing optional instance system. It
retains the prepared ordinary/logical actions, batches and already-submitted
visible-slot buffer for unchanged eligible frames. Instancing remains opt-in;
the ordinary draw path and all compatibility/order proofs remain available.
No new batching system, material order or instance-record format is introduced.

The instance resource owner advances a backend-local preparation revision for
object, mesh, pose and Terrain/BlockGrid binding changes. Full resync always
invalidates, as does the first incremental delta: the projection's first
reservation normalization can change legacy unordered-map order even when the
delta has no objects. Later empty deltas do not reconstruct unchanged grouping.
The counter saturates; exhausted counters disable reuse instead of aliasing.

The reuse key also requires the same projection and instance owner, exact
camera view/projection matrices, viewport dimensions and traversal/instancing
order options. Shared mesh owners retain ordinary preparation because another
view can change their resources independently. Camera movement rebuilds all
groups. The unchanged-key path remains coarse retained preparation, not
arbitrary per-object incremental group maintenance.

## Foundation 7B bounded current-value validation

The isolated continuation separates structure invalidation from object-value changes.
Full resync, the first incremental reservation normalization, object cardinality,
mesh/pose resources and Terrain/BlockGrid publication invalidate the structure.
Object updates still advance the ordinary preparation revision and update the
existing instance record owner. No update-domain bit is accepted as evidence
that current material, mesh binding or visibility stayed compatible.

With the same camera, dimensions, owners, traversal options and structure, the
optional contiguous Vulkan path may validate existing groups. Indexed discovery
must return exactly the same candidate ordinals in the same order. Every retained
member is checked against current camera contribution, exact frustum membership,
mesh identity or built-in geometry, primitive range, untextured opaque eligibility,
double-sided state and shading class. Current record values supply transforms and
supported material values. Retained ordinary draws remain barriers and resolve
their current state through the ordinary draw path. A culled member must remain
culled. A changed candidate list, eligibility, range or visible membership falls
back to the existing complete builder. Proof-mode coverage is rebuilt on updates.

The cache retains no object pointer. Indexed candidate ordinals add at most one
`size_t` per candidate; per-batch compatibility values and their actual vector
capacities are included in `InstancePreparationCapacityBytes`. Saturated revision
counters, shared mesh owners, disabled instancing and aborted frames retain the
existing denial behavior. Visible-slot indirection remains submitted-state-only;
validation creates no GPU upload, submission or resource-retirement shortcut.

`InstancePreparationRevalidations` counts successful value-change validation as a
subset of `InstancePreparationReuses`; `InstancePreparationRevalidationMisses`
counts attempted validations that rebuild. Successful validation time is included
in `LastInstanceCandidateNanoseconds`; a failed attempt is included there alongside
the subsequent complete builder. The overall preparation clock includes both.
Unchanged exact-key hits keep their zero candidate-work path. Revalidation remains
O(candidate count); it avoids repeated GPU mesh/slot lookups, compatibility assembly
and visible-list reconstruction, rather than claiming zero dynamic maintenance.
Four native map/compact and Linear/Indexed configurations pass current-value,
denial, exact-pixel/picking and abort/retry controls. Matched actual Engine
measurements remain scoped to their exact runtime and workload; revalidation
does not imply a universal total-time benefit. See the
[Foundation 7B contract](RenderingFoundation7B.md) and its qualification record.

The pass invalidates on skipped/disabled instancing and aborted recording.
Existing upload acknowledgement remains successful-submit-only. No GPU resource
is freed or declared retired by a CPU reuse decision. Per-object data still
updates through the existing bounded 131072-record owner and dirty upload
ranges. Static reuse performs no candidate classification or slot lookup.

`InstancePreparationBuilds`/`InstancePreparationReuses` are cumulative structural
counters. `InstancePreparationCapacityBytes` describes retained vector capacity
for actions, batches and indexed candidate ordinals: it excludes hash-map nodes, visible-index vectors,
instance records, SDL/device/driver allocations and allocator overhead. It is
not aggregate memory or VRAM. Existing nested CPU timings remain nonadditive.
`ReuseInstancePreparation` and benchmark `--sdl-instance-reuse=on|off` isolate
the change without changing creator-facing policy.

Focused native ordering controls include first empty normalization, repeated
unchanged capture, camera invalidation, visibility, material eligibility,
generation replacement, late insertion/rehash, full resync and recreation.
Integrated FinalNative02 controls passed for ordering, contiguous preparation,
combined visibility/instancing, first normalization and camera/material/
generation/full-resync/recreation invalidation. Static measured arms reuse
preparation with matched draw counts; changing arms rebuild. This qualifies the
bounded optional cache, not universal speedup or default instancing. Exact
runtime closures and raw matched measurements define each performance scope.

Original Foundation 7 actual 10K-object controls measure static preparation at 2.48025ms without
reuse and 0.00080ms with reuse, with unchanged recorded work. Every 1%/100%
mutation frame rebuilds; differences in those arms cannot be credited to reuse.
Ordinary versus instanced submission reduces 10,661 recorded draws to 830 per
frame and improves the static total, while the fully changing total regresses.
These are actual counters rather than idealized batch counts. See the
[qualification record](../Validation/RenderingFoundation7Qualification.md).
