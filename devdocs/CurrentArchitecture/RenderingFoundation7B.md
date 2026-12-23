---
status: current-qualified-scope
owner: rendering
last_verified: 2026-12-04
related_code:
  - include/gargantuan/render/RenderVisibility.hpp
  - src/render/RenderProjection.cpp
  - src/render/InstanceGpuCache.cpp
  - src/render/passes/OpaquePass.cpp
  - src/editor/EditorHost.cpp
  - src/editor/EditorViewport.cpp
---

# Rendering Foundation 7B dynamic execution and Edit admission

This continuation retains Foundation 7's serial Engine/render owner, immutable
publication boundary, optional ordinary and shadow indexes, existing opt-in
instancing, three native readback slots and separate explicit capture slot.
Linear visibility, ordinary submission and ordinary shadow discovery remain
defaults. No worker runtime, render thread, frame pipeline, shader, quality,
asset, device budget or wire representation changes.

## Retained translated bounds

An already prepared ordinary index may avoid a full transformed-bounds
calculation for an object update. Before replacing the old neutral value, the
projection compares the exact linear matrix columns, affine component and mesh
identity. Same-publication mesh changes and touched poses deny the shortcut.
Update-domain bits alone never establish eligibility. The eligibility scratch
uses one byte per update and is allocated only after indexed preparation.

Each known leaf remembers the translation of its last full bounds calculation
and inward per-axis translation slack inside its existing fat bounds. A finite
replacement translation within the existing absolute 1e6 domain can retain the
leaf only when its displacement from that fixed anchor fits the slack. Successful
small moves never move the anchor, so repeated changes cannot walk out of the
leaf. Full fallback recomputes the anchor/slack, retaining or reinserting the
existing conservative bound as required.

The witness accounts for translation-dependent padding with a 1.0001 Lipschitz
factor, subtracts a conservative double-roundoff allowance and rounds the allowed
radius inward. Unknown/nonaffine/extreme bounds, GPU palette poses, changed
linear/local geometry and failed witnesses retain the complete existing path.
The exact local float frustum oracle and legacy ordinal output are unchanged.
Independent camera and light queries still consume the same current conservative
inventory; a camera result is never a shadow caster list.

`FullBoundsCalculations`, `TranslationAttempts` and `TranslationRetained` are
cumulative operation counters. Full calculations count calls owned by
`UpsertTransformed`; callers supplying precomputed bounds own their own work.
Maintenance time includes the projection's eligibility comparisons as well as
index updates. Added entry payload and scratch capacity are included in the
existing vector/logical container gauges. Those gauges exclude allocator
overhead and are not actual process RAM or VRAM.

Structural insertion/removal still refreshes the legacy ordinal inventory in
O(N). Reinsertion, highly overlapping or fully visible populations can remain
adverse. An already prepared index continues maintenance after a private switch
to Linear, as in Foundation 7. No adaptive crossover threshold is promoted.

## Current-value instance group validation

The existing instance owner now separates structure changes from value updates.
With unchanged owners, structure, camera, dimensions and traversal options, the
optional contiguous path can validate retained compatible groups against current
objects. Exact candidate order, visibility, resource/geometry identity, primitive
range and opaque/material compatibility must still hold. Any miss rebuilds with
the existing builder. Shared mesh owners and proof grouping retain their prior
denials; abort invalidates preparation. The unchanged-revision fast path remains.

This is bounded O(candidate count) validation. It avoids repeated compatibility
assembly, mesh/slot resolution and visible-list reconstruction; it does not
eliminate dynamic maintenance or instance-record uploads. Current transforms and
supported material values still flow through the existing record/upload owner.
No object pointer is retained and no CPU reuse decision retires GPU work.
See [the submission contract](RenderingFoundation7Submission.md) for exact
invalidation and accounting details.

## Edit image admission and command service

The December 22 [scheduling candidate](EditorViewportPresentation2.md#owner-loop-and-frame-identity)
keeps the admission policy below. Follow the [request loop](../../src/editor/EditorHostLoop.cpp)
for turn ordering and the [frame producer](../../src/editor/EditorViewportPresentation.cpp)
for admission and completion. The original measurements retain their source pins.

The actual Host owner loop services one already queued request before advancing
Play and capturing another optional image. This bounds command service per turn
while allowing a queued camera state to reach the next capture. It does not
preempt an executing owner operation or create an input thread.

Routine Edit refresh admits at most one outstanding native image by default.
`EditorViewportPresentationReadiness::Pending` counts actual fenced native slots,
including cancelled slots that have not completed. It is a C++ owner diagnostic,
not a wire field. The private process control `GARGANTUAN_RENDER_EDITOR_IMAGES`
accepts exactly 1, 2 or 3 at Host construction for matched qualification. Native
storage remains three fixed slots; neither this control nor resize grows a ring.
Already fenced Play or retired-generation work can temporarily occupy more than
the Edit admission limit; no new Edit image is admitted until pending work falls
below that limit.

When Edit admission is blocked, the Host returns before extracting another
publication. The authoritative world/camera retains current state and the Edit
publisher retains its native delta base. A later admitted extraction coalesces
the intervening edits into a current publication; the skipped optional refresh
creates no native delta gap and requests no unnecessary full recovery. Existing
ordered journal/history and mutation semantics remain authoritative.

Play keeps the three-slot policy and consumes every ordered semantic CPU delta.
Its existing native-gap full recovery and exact weak mesh witnesses remain.
An available recovering native consumer may accept a queued full publication
only at the current viewport dimensions, then continue its ordered delta chain.
The Host requests another full source only if recovery still needs one and no
current-sized full publication is already awaiting submission. Resize's existing
full request therefore does not trigger a redundant full rebuild on the next
Play step. Busy consumers still drain CPU semantics before any request that
clears the source queue; stale-sized full scenes cannot seed native recovery.
Polling completed work still precedes admission, with the existing interruptible
one-millisecond retry scale. Incomplete GPU fences/download storage are never
released early. Resize/project/session retirement and explicit capture keep their
existing cancellation, completion and independent synchronous-capture behavior.

Every delivered image keeps its captured sequence, generation, camera, session,
Edit epoch and GUI placement. Older valid camera pixels can remain displayable;
they are never retagged current and retired pick witnesses remain denied. Studio
continues to own bitmap presentation and interaction readiness. No consumer edit
or schema change is included.

One-image admission trades overlap and cold readiness for lower outstanding
image age. It can increase small-scene latency or resize time. Camera command to
matching mailbox metadata, observed native completion and Studio bitmap
invalidation are separate clocks; none establishes physical display latency or
isolated GPU execution. Exact raw receipts and the
[qualification record](../Validation/RenderingFoundation7BQualification.md)
define each measured comparison and remaining limits.
