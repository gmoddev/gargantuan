---
status: implemented candidate
owner: physics
date: 2026-12-17
---

# A queryable water surface at the fixed simulation boundary

## Decision

A WorldRoot owns its water membership and fixed clock. The resident graph
describes still or moving rectangular water through ordinary WaterBody instances.
One bounded value type carries a field at a particular world epoch, completed
step and revision. Luau, the rigid force sampler and the SDL publication path
all evaluate that field. Main owns capture. Rendering can retain a complete
published value without retaining the graph.

All vertical displacement that changes the waterline belongs to the field.
Changes to shading normals, reflections, fog and surface highlights are
presentation choices. A graphics preference must preserve coverage, wave
coefficients, time and native forces. An unavailable field never acquires a
substitute height from a shader, scene depth, a raycast or the old flat level.

## Why this boundary

A boat at one world X/Z needs an immediate height even when its deck is above
the water, its owner is off camera or it runs on a headless server. A visual
clock, delayed GPU readback or a second Luau wave implementation can each
produce a different answer. Horizontal Gerstner displacement also requires an
inverse map to answer queries at a world coordinate. A vertical graph with
advected, dispersive components keeps the mapping unique, makes derivatives
analytic and lets us bound interpolation error before submitting a draw.

## Consequences

There are two response layouts under the same provider contract. Existing
boxes keep their volume cells. A buoyant Box can opt into
`BasePart.UseBuoyancyColumns`, a persisted and replicated property that
defaults to false. Eight weighted stations integrate the wet portion of
local-Y columns and apply lift at their centroids. This preserves the one
batch and eight-sample limit while improving waterplane moments. The native
tests include the two-wavelength failure of the four distinct horizontal
locations used by the original upright box. The new rule still approximates
clipped or curved water. No new solver, force authority or time source is
introduced.

- The fixed-step force uses the starting field. A completed pose and a fresh
  publication use the completed field. A held publication retains its own time.
- The existing provider interface, body limits, mutation authority, persistence
  and graph replication paths remain in place. A trusted opaque override owns
  the native force path exclusively.
- Resident rectangles have an explicit budget and reject ambiguous membership.
  A mask, bed, overhang, streamed coverage, network presentation timestamp or
  two-way wake would require its own validity rules. Terrain occupancy stays
  under the existing terrain owner.
- A field is local to one world lifetime. The revision identifies content for
  comparison. It grants no authority or permission to replay an old request.

The [contract](../../devdocs/CurrentArchitecture/WaterSurface.md) gives the
math, API, bounds and failure policy. The
[qualification record](../../devdocs/Validation/WaterSurface20261217.md)
distinguishes measured fixtures from future work.
