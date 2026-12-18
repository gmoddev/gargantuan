---
status: current
owner: physics
last_verified: 2026-12-17
related_code:
  - assets/classes/WaterBody.luau
  - assets/classes/WorldRoot.luau
  - include/gargantuan/water/Surface.hpp
  - src/water/Surface.cpp
  - src/classes/WorldRoot.cpp
  - src/classes/WorldRootFluid.cpp
  - src/classes/WorldRootWater.cpp
  - src/physics/WaterFluidProvider.cpp
  - src/render/RenderPublisher.cpp
  - src/render/RenderProjection.cpp
  - src/render/sdl/SDLWaterSurface.cpp
  - assets/shaders/water.vert
  - assets/shaders/water.frag
  - tests/WaterSurfaceTests.cpp
  - tests/WaterSurfaceGpuTests.cpp
related_adrs:
  - docs/adr/WaterSurface.md
---

# Water surfaces

**The surface you sample is the one that moves the boat.** A headless world,
Luau and the SDL renderer use the same phase and shape at the same boundary.
Only shading adds smaller ripples. For a running example, put
[water-harbor.luau](../../assets/examples/water-harbor.luau) into one server
or offline Script in an empty place. It sets its own gravity, lighting and
fluid response. The hull moves under native forces after launch.
See [Water Harbor](../../samples/WaterHarbor/README.md) to save an editable
project and build a standalone player.

## Author a lake or a sea

```luau
local World = game:GetService("Workspace")
local Lake = Instance.new("WaterBody")
Lake.Center = Vector3.new(0, 12, 0)
Lake.Width = 320
Lake.Length = 240
Lake.Parent = World

local Height, Status = World:GetWaterHeight(Vector3.new(15, 50, 15))
assert(Status == "Ready" and Height == 12)

Lake.WaveAmplitude = 1.25
Lake.WaveLength = 88
Lake.WaveDirection = 20
Lake.ChopAmplitude = 0.2
Lake.ChopLength = 32
Lake.ChopDirection = -49
Lake.WaveSpread = 0.85
Lake.CurrentX = 0.25
World.FluidEnabled = true
```

Set `BuoyancyEnabled` on an unanchored dynamic Box for native lift and drag.
Use `World:GetFluidStepInfo()` to inspect actual work. A default bare Box with
density 0.7 in density 1 still water displaces about 70% of its volume at
equilibrium with normal gravity scaling. Welded fittings add mass. The sample
uses one buoyant hull with `Hull.UseBuoyancyColumns = true` and light fittings.
Do not add a second lift force from script when using native response.

All distances are in world units, time in simulation seconds, velocity in
world units per second and density in mass per cubic world unit. The schema
declares the editable defaults and ranges. Configure related properties before
parenting to avoid observing a partially authored field.

| Input | Contract |
| --- | --- |
| `Center`, `Width`, `Length` | Mean level at Center.Y. Each center component lies in [−30,000, 30,000]. Full X/Z spans lie in [1, 4096]. Bounds include both endpoints after world-space float rounding. |
| `Enabled` | A disabled member reserves its slot and suppresses the implicit flat fallback. Its own rectangle is dry. |
| `Density`, `CurrentX`, `CurrentZ` | Positive [0.000001, 1000] and horizontal flow in [−100, 100] per component. Uniform throughout one body. |
| `WaveAmplitude`, `ChopAmplitude` | Zero gives a still surface when both are zero. Peak amplitude limits are 16 and 4. The name Chop denotes a second wave train with vertical displacement. |
| `WaveLength`, `ChopLength` | [8, 2048]. Both trains use deep-water dispersion with the world's gravity. |
| `WaveDirection`, `ChopDirection`, `WavePhase`, `ChopPhase` | Degrees in [−360, 360]. Zero direction travels toward +X in still water and 90 toward +Z. Zero phase starts at a crest at the body center. |
| `WaveSpread` | [0, 1]. Each active train can contribute two additional oblique components. They affect every consumer. |
| `WaterColor`, `Transparency`, `RippleStrength` | Linear RGB in [0, 1], transmission control in [0, 0.9] and shading ripple strength in [0, 1]. Ripples leave geometric height and normal unchanged. |

## Read a column or a batch

The three methods on WorldRoot require `ReadDataModel` on Main. They work
without a camera or GPU. Each position must be a finite world Vector3 of
length at most 1,000,000. A raycast still addresses rigid collision.

- `GetWaterHeight(Position)` returns a number and `"Ready"` for a covered
  column at any queried Y. The other results are `nil, "Dry"` or
  `nil, "Unavailable"`.
- `SampleWater(Position)` returns a frozen table. `Status` reports coverage.
  `WorldEpoch` and `WaterRevision` are opaque strings. `Step` and
  `SimulationTime` identify the completed simulation boundary and `TimeKind`
  is `"Simulation"`. These stamps are present on dry and unavailable results.
- `SampleWaterBatch(Positions)` accepts a plain dense array of 1–128 positions.
  It validates every raw key and value before creating results. Holes, extra
  keys, metatables, oversized requests and invalid positions raise errors.
  The frozen result has a shared header and a frozen `Samples` array in input
  order, including duplicates. A ready batch may contain dry columns. An
  unavailable batch has one unavailable entry per valid input.

Ready samples include `BodyId`, `BodyKind` (`Still`, `Waves` or `LegacyFlat`),
`BodyRevision`, `Density`, `BaseHeight`, `SurfaceHeight`, the upward unit
`SurfaceNormal` and `SignedImmersion = SurfaceHeight - Position.Y`.
`IsSubmerged` requires a strictly positive value. `BedStatus = "Unbounded"`
means there is no bed measurement. Immersion gives distance below the interface,
never a riverbed depth. `CurrentVelocity` is the uniform background.
`FluidVelocity` already includes that current and local orbital motion.
`SurfaceVerticalRate` is the height derivative at **fixed world X/Z**
for the sampled parameters. It excludes any additional change from
a script editing wave amplitudes, current or other authored properties.

```luau
local Pose = Hull.CFrame
local Batch = World:SampleWaterBatch({
    Pose:PointToWorldSpace(Vector3.new(-3, 0, -1.5)),
    Pose:PointToWorldSpace(Vector3.new(-3, 0,  1.5)),
    Pose:PointToWorldSpace(Vector3.new( 3, 0, -1.5)),
    Pose:PointToWorldSpace(Vector3.new( 3, 0,  1.5)),
})
for Index, Sample in Batch.Samples do
    if Sample.Status == "Ready" then
        print("[Boat:Waterline]", Index, Sample.SignedImmersion, Sample.FluidVelocity)
    end
end
```

## Authority, lifetime and failure

WorldRoot tracks weak membership by generation-safe object identity using its
existing spatial admission and removal path. Membership serials are scoped to a
world lifetime. A restored world gets a new epoch. IDs and content stamps are
strings in Luau to preserve 64-bit values. A revision hashes the authored
description, membership and gravity. Phase advancement changes time while
preserving the revision. An edit can change the revision within a step. Compare
the epoch, step, time **and** revision when correlating captures. Revisions can
repeat after undo and are unsuitable as ordering or authorization tokens.

Main prepares a copied field before the rigid fixed step. Native forces use
that starting time. After each completed step WorldRoot increments the step
and adds its existing float fixed interval to the double simulation clock.
Queries and subsequent full and incremental publications read that completed
boundary, even without a dirty mesh. Zero steps preserve phase. Catch-up can
complete up to four steps. Disabling force response leaves time running.
Pausing presentation alone has no effect on the simulation clock.

1. An inactive world yields `Unavailable` with `Reason = "InactiveWorld"`.
   A trusted installed `IFluidProvider` owns the force path. Script and render
   capture report no authored field. Detailed reads give `ExternalProvider`.
   Clearing the override restores normal selection.
2. With zero members and `FluidEnabled`, the original invisible flat response
   covers inclusive [−100000, 100000] X/Z with authored level, density and
   velocity. With zero members and response off, all columns are dry.
3. Explicit membership replaces that fallback. At most eight members are
   admitted including disabled members. Active rectangles must be disjoint,
   including touching edges, irrespective of Y. An empty enabled set is dry.
   Queries and rendering remain available with `FluidEnabled = false`.
4. `TooManyBodies`, `InvalidDescription`, `Overlap`, `Steepness` or `GridLimit`
   reject the complete field. There is no partial selection. Detailed queries
   explain the failure, publication omits the draw and records a diagnostic.
   A requested native batch fails before applying any water forces. Correcting
   authoring recovers at the next capture.

## Field evaluation

For spread `s` the named wave gets weight `1 − s/2`. Two sides get `s/4`
each and wavelength scales 1.31 and 0.83. Offsets are +19° and −25° for
swell, +36° and −48° for chop. Zero amplitudes and unused sides are omitted.
This gives at most six components and a crest bound equal to the sum of
authored amplitudes. Active waves require gravity in [0.000001, 1000000] and
the sum of `a k` over components must be at most 0.45.

For local horizontal displacement `r` from the center, unit travel direction
`d`, angular wave number `k = 2π / wavelength` and current `U`, compute

```text
K = k d                       σ = sqrt(g k)
Ω = σ + K · U                 θ = K · r + remainder(phase − Ω t, 2π)
H = base + Σ a cos θ          rate = Σ Ω a sin θ
q = Σ K a sin θ               normal = normalize(q.x, 1, q.z)
z = min(0, min(point.Y, H) − base)
velocity = U + Σ σ a exp(k z) (d.x cos θ, sin θ, d.z cos θ)
```

The time phase and advection use double precision before reduction. The CPU
and vertex shader consume identical reduced float coefficients in local
coordinates. The depth approximation clamps orbital speed at mean level
and samples the actual interface for air points, including troughs. It
approximates linear wave motion. It does not solve a nonlinear free surface.

## Rendering cost and contact error

The [publication boundary](RenderExtraction.md) carries a shared immutable
field. RenderProjection validates its extent, active mode data and cell count
before accepting it. SDL culls the full displacement envelope and merges water
with the existing transparent depth order. The lazy pipeline draws one strip
per visible body with two degenerate endpoints per row. It uses
`min(Nx, Nz) × (2 max(Nx, Nz) + 4)` submitted vertices, no per-frame mesh
upload and two nondegenerate triangles per cell. Up to 262,144 cells are
allowed across the world. A flat lake needs one cell. `WaterDraws`,
`WaterVertices` and `WaterTriangles` count submitted work. The temporal
history path tracks old and new transparent footprints.

For each component form `G = Σ a K Kᵀ`. The cell diagonal is oriented so its
mixed term is nonpositive. Let `ρ = |Gxz| / sqrt(Gxx Gzz)`, using 1 for a zero
axis, and `L = sqrt(4 × 0.009 × (1 + ρ))`. Choose
`Nx = max(1, ceil(Width × sqrt(Gxx) / L))` and analogously for Z.
For projected cell sides `p, q ≤ L` and barycentric weights `u, v` at the
two axial endpoints, Taylor's theorem bounds the absolute height error by

```text
½ [p² u(1−u) + q² v(1−v) − 2ρ p q u v]
```

The cosine remainder is bounded by half the squared phase difference.
Summing those differences gives the expression above. It is convex separately
in p and q, so check the corners of [0,L]². A single side gives at most
`L²/8`. With both equal to L the maximum occurs at
`u = v = 1 / (2 (1 + ρ))` and equals `L² / (4 (1 + ρ))`.
The opposite triangle is symmetric. This bounds interpolation in exact
arithmetic. Floating-point coordinates and rasterization have separate error.
See the [measured tests](../Validation/WaterSurface20261217.md).

The fragment stage uses the world atmosphere or environment fallback,
directional shadows, Fresnel reflection, directional filtered slopes, sun
glints, fog and instantaneous crest highlights. Blended transmission has no
scene-depth refraction. Transparent sorting uses one depth per body. Water
cannot provide general underwater optics, persistent foam, displaced wakes
or order-independent transparency.

## Limits for boats and terrain

[Native response](FluidForcesFoundation.md) defaults to eight local volume
cells per dynamic Box. A level box has just **four distinct X/Z points**.
Two wavelengths down a hull can place every point in the same trough,
giving incorrect lift even with a perfect query.

For a rectangular boat, enable `BuoyancyEnabled`, set
`UseBuoyancyColumns = true` on the hull and orient its local Y upward.
This spreads the eight samples over four stations along the longer side and
two across the beam. Lift acts at each wet column's centroid. The same
fixed-step provider, capacity and drag settings apply. It improves roll
torque and avoids that particular alias. A short enough wave can still
fool all the stations. Use a higher-resolution reference when qualifying a
specific hull and sea state. The rectangular proxy omits the shape of a
keel, compartments, flooding, planing and hull-generated waves.

The field has no terrain occupancy test. Solid geometry can occlude it while
a query inside the solid still sees the column. There is no cave, flood,
river connectivity, swimming, infinite ocean or streamed coverage model.
Authored properties use the ordinary schema and save paths. Phase, epoch,
membership IDs and history are local runtime state. This milestone supplies
no synchronized network clock, late-join ocean reconciliation or historical
presentation query.
