---
status: current
owner: physics
last_verified: 2026-12-17
related_code:
  - assets/classes/WaterBody.luau
  - assets/classes/WorldRoot.luau
  - include/gargantuan/water/Surface.hpp
  - src/water/Surface.cpp
  - src/water/Bed.cpp
  - src/water/Wake.cpp
  - src/terrain/Field.cpp
  - src/physics/FluidForces.cpp
  - src/classes/WorldRoot.cpp
  - src/classes/WorldRootFluid.cpp
  - src/classes/WorldRootWater.cpp
  - src/physics/WaterFluidProvider.cpp
  - src/render/RenderPublisher.cpp
  - src/render/RenderProjection.cpp
  - src/render/sdl/SDLWaterSurface.cpp
  - assets/shaders/water-depth.glsl
  - assets/shaders/water.vert
  - assets/shaders/water.frag
  - tests/WaterDepthTests.cpp
  - tests/terrain/SourceBindingTests.cpp
  - tests/WaterSurfaceTests.cpp
  - tests/WaterSurfaceGpuTests.cpp
related_adrs:
  - docs/adr/WaterSurface.md
---

# Water surfaces

**The surface you sample is the one that moves the boat.** A headless world,
Luau and the SDL renderer use the same phase and shape at the same boundary.
Ripples, hull reflections and wake foam affect only shading. For a running example, put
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
| `WaveLength`, `ChopLength` | [8, 2048]. Both trains use world gravity and the selected dispersion model. |
| `WaveDirection`, `ChopDirection`, `WavePhase`, `ChopPhase` | Degrees in [−360, 360]. Zero direction travels toward +X in still water and 90 toward +Z. Zero phase starts at a crest at the body center. |
| `WaveSpread` | [0, 1]. Each active train can contribute two additional oblique components. They affect every consumer. |
| `WaterColor`, `Transparency`, `RippleStrength` | Linear RGB in [0, 1], transmission control in [0, 0.9] and shading ripple strength in [0, 1]. Ripples leave geometric height and normal unchanged. |
| `DepthMode`, `FixedDepth` | `Unbounded` by default, `Fixed` or `Terrain`. Fixed depth is measured below mean Y. Default 4, range [0.01, 4096]. |
| `TerrainDepthLimit` | Search below mean Y, [1, 128], default 32. |
| `WaveAttenuationDepth` | Fade wave displacement toward shallow water over [0, 128]. Zero disables the fade by default. |
| `ShallowColor`, `ShallowDepth` | Linear RGB near the bed. Tint range [0, 128], default 6. Zero disables it. |
| `ShoreFoam`, `WakeStrength` | Surface-only intensities in [0, 1], default 0.45 and 0 respectively. |

## Choose a bottom

```luau
Pool.FixedDepth = 4
Pool.DepthMode = Enum.WaterDepthMode.Fixed

Cove.TerrainDepthLimit = 9
Cove.WaveAttenuationDepth = 6
Cove.DepthMode = Enum.WaterDepthMode.Terrain

Sea.DepthMode = Enum.WaterDepthMode.Unbounded
```

A fixed bed follows the mean level. With `Center.Y = 10` and `FixedDepth = 4`,
the floor stays at Y = 6 while a wave moves the surface between 9 and 11.
Moving the center translates the floor too. A fixed bed limits displacement
without creating a collider. Author a solid floor separately for grounding.

A terrain body uses the owning world's committed terrain field. Pick a
`TerrainDepthLimit` that reaches into solid ground below the intended bed.
For example, with a mean level of 0 and a continuous foundation from −10
to −6, a limit of 9 works. A limit of 12 sees a void under that slab and
rejects the column. One open, exposed floor per horizontal lattice point is
supported. Arbitrary Parts and meshes do not participate in this test.

A probe at Y = 5 below a pool floor at 6 can still ask for the waterline.
With surface Y = 11 it gets a signed immersion of 6, a column depth of 5 and
`IsSubmerged = false`. Use bed elevation to estimate keel clearance.

```luau
local function MinimumGap(World, KeelPoints)
    local Batch = World:SampleWaterBatch(KeelPoints)
    local Gap = math.huge
    for Index, Column in Batch.Samples do
        if Column.Status ~= "Ready" or Column.BedHeight == nil then
            return nil, Column.Reason or Column.BedStatus or Column.Status
        end
        Gap = math.min(Gap, KeelPoints[Index].Y - Column.BedHeight)
    end
    return Gap, "Known"
end
```

This estimate covers only the sampled points. It cannot guarantee that a
swept hull clears a ridge, dock, other boat or the terrain collision mesh.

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
  order, including duplicates. A ready batch may contain dry and locally unavailable
  columns. A globally unavailable batch has one unavailable entry per input.

Ready samples include `BodyId`, `BodyKind` (`Still`, `Waves` or `LegacyFlat`),
`BodyRevision`, `Density`, `BaseHeight`, `SurfaceHeight`, the upward unit
`SurfaceNormal` and `SignedImmersion = SurfaceHeight - Position.Y`.
`IsSubmerged` requires positive immersion and, for a known bed, a position
strictly above it. Both exact boundaries are outside. `BedStatus = "Unbounded"`
omits all bed numbers. `BedStatus = "Known"` supplies `BedHeight`,
`BaseDepth = max(0, BaseHeight − BedHeight)` and
`ColumnDepth = SurfaceHeight − BedHeight`. These are independent of probe Y.
`CurrentVelocity` is the uniform background.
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
description, membership, gravity and any captured bed content and coverage.
Phase advancement changes time while preserving the revision. An edit can change the revision within a step. Compare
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
5. Terrain readiness is local. A known floor touching or crossing the
   instantaneous surface yields `Dry`. Missing or ambiguous columns yield
   `Unavailable`, omit all numeric water fields and contribute no fragment.
   A ready batch still has an ordered answer for every point. A native hull
   with any unavailable station gets no partial lift or drag. It increments
   `UnavailableBodies` once. Other validated hulls keep their response.
   A malformed external batch still fails as a whole.

| Local reason | Recovery |
| --- | --- |
| `NoTerrain` | Place the body in a world with an owned live terrain field. |
| `BedLimit` | Reduce the footprint or scan range, or use a fixed or unbounded bottom. |
| `TerrainCoverage` | Wait for source or replica readiness across the required samples. |
| `MissingBed` | Supply continuous ground within the configured search interval. |
| `UnsupportedColumn` | Remove the ambiguous layer or use a separate explicit volume where a single floor suffices. |

## Terrain capture and limits

The terrain owner retains all authority over the 3D density field and solid
collision. A Main-only cache belongs to the WorldRoot water membership.
It has no serialized identity. Capture checks the field lifetime, footprint
in tiles and vertical sample limits. A resident hit at unchanged field
revision reuses the immutable bed. On an edit it compares each tile's stack
of geometry versions. Painting without changing density and out-of-footprint
edits reuse the same tiles. A replacement field, a different tile footprint
or a change in either vertical lattice bound forces a new capture. This
includes a wave amplitude change that moves the upper scan bound across
a lattice layer. Switching away from Terrain releases its active cache.
Coverage is checked again on each source-backed or guarded capture even
when the logical content revision has stayed the same. A previously missing
tile also disqualifies the resident fast path when a guard is removed.
The version map and replacement tiles publish together. An interrupted
refresh cannot stamp old heights with the new geometry version.

The cache reads bounded immutable terrain snapshots synchronously on Main.
There are no terrain queries from a boat station, shader callback, background
water task or GPU readback. Each stack holds at most 11 chunk keys.
A density-only brick read has the same signed values and order as a complete
terrain sample. The cache drops the temporary snapshot after baking a tile.
Only changed tile payloads are replaced. Published frames share immutable
tiles and keep their captured time, availability and heights across edits,
unload, removal and world teardown.

- A tile has 32 × 32 float heights at terrain spacing 0.5, 1 or 2. Bounds
  include the upper bilinear neighbor. A missing tile marks unavailable
  coverage. Two exact out-of-domain values encode no floor and ambiguous
  topology. They never participate in a weighted height.
- The shared limits per captured field are 1,024 tiles, 1,048,576 height
  samples and 33,554,432 potential density visits, including padding.
  Active bodies reserve this budget in membership order. The height payload
  is at most 4 MiB for one live version. The tile directory, chunk versions,
  retained older publications and GPU resources are additional. At unit
  spacing the centered 640 × 640 fixture uses 441 tiles and 1,806,336 bytes
  of heights. Publication estimates reserve all tile slots including missing
  ones. First capture and large replacements cost more than a hit. Load
  large fields before time-critical gameplay. See the [cold and eviction
  measurements](../Validation/WaterDepth20261217.md#tile-budget-and-invalidation).
- The vertical scan runs from one lattice point above the rounded-up highest
  possible crest through the rounded-down search limit. Negative density is
  solid and zero is air. Interpolate the first sign crossing. Solid at the
  upper boundary is high land. Any air below solid within that interval
  invalidates the lattice column. No solid gives an unknown bottom.
- CPU and GPU require four valid neighbors, interpolate bilinearly and apply
  the exact depth limit. The CPU also derives the local bed tangent. A
  single invalid corner excludes that stencil, even at zero weight. Expect
  a conservative margin at a missing tile. A verified dry island inside
  a calm two-triangle surface needs no extra wave cells.
- This is a sampled exterior height model. It cannot classify caves entirely
  outside the scan interval, detail below lattice resolution, hydraulic
  connectivity, enclosed air pockets between samples or multiple stacked
  water intervals. A disconnected exposed depression within the footprint
  can contain water. A terrain body creates no streaming demand. Existing
  terrain readiness and simulation gates still apply, including the
  [restrictions on moving rigid bodies in source worlds](SourceBackedTerrain.md).
  Loss of a water column does not suspend gravity or fabricate ground.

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

For a fixed bed of depth `h`, use `σ = sqrt(g k tanh(k h))`. With `b` the
height above the bed clamped to [0,h], the horizontal and vertical orbital
multipliers are `cosh(k b) / sinh(k h)` and `sinh(k b) / sinh(k h)`.
The implementation uses negative exponents and `expm1` for small arguments.
The vertical component vanishes at the bed. A below-bed probe reports the
boundary velocity with `IsSubmerged = false`.

Changing `DepthMode` or `FixedDepth` recomputes phase at the current
simulation time. A change in frequency can move the waterline abruptly.
For a live transition between two dispersion laws, reduce both amplitudes
to zero before changing the bed, then restore the sea. The Water Harbor
panel does this in its script. Direct property edits remain immediate.

Terrain uses the same coherent phase as unbounded water. A frequency varying
with X/Z inside a global time phase would grow a spurious slope over time.
For terrain the horizontal orbital factor retains exponential falloff.
The vertical factor tapers to zero at the bed using the local reference
depth. The uniform current is unchanged. This approximation omits wave
refraction, run-up, currents deflected by the shore and breaking dynamics.

With attenuation depth `D > 0`, multiply displacement by
`smoothstep(0, D, max(0, mean − bed))`. Fixed mode applies this once at
preparation. A moving terrain surface uses at least one cell per two units
on each axis within the shared cell cap. The vertex stage reads the bed
at each node, with zero amplitude at an invalid node. The sampler locates
the same three strip vertices, including the diagonal choice, and interpolates
their modal displacement, rates and orbital components. The contact normal
comes from the actual triangle. Lighting differentiates the amplitude
envelope at the vertices for a smoother appearance. The unattenuated
cosine error proof below applies only to the analytic surface.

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
glints, fog and instantaneous crest highlights. The primary `WaveDirection`
orients the fine ripples and foam noise even at zero amplitude. A publication
carries this heading independently of its active wave list. The renderer
computes the ripple axis once per draw and keeps the drift on simulation time.
A calm surface therefore keeps its texture coordinates with zero displacement
modes and just two triangles. Changing `ChopDirection` changes the chop
without rotating the ripple field. Blended transmission has no scene-depth
refraction. Transparent sorting uses one depth per body. Water
cannot provide general underwater optics, displaced wakes or
order-independent transparency.

## Bed uploads and vessel trails

The world pass packs immutable bed tiles into R32F textures with up to
32 tiles per row. It transfers changed tiles in a copy pass and invalidates
staged upload records on aborted submission. Padded transfer rows use
256 bytes each, or 8 KiB per changed tile. The renderer releases replaced
textures and the nearest sampler with their owner. No terrain texture is
needed for fixed or unbounded water. `WaterBedTileUploads` and
`WaterBedUploadBytes` count transfer work including row padding.

Bed visibility is tested per fragment. Close to wet/dry contact the analytic
path evaluates the cosine sum directly. Coastal triangles use interpolated
height. Vertical column thickness controls shallow color and foam. It does
not measure optical path length along a refracted ray.

With `WakeStrength > 0` the fixed fluid stage reuses the existing valid hull
samples. Up to four surface contacts contribute their generation-safe object
IDs for one completed step. At draw time SDL resolves those keys in the
same render projection and uses its visible opaque primitive blocks. Local
box intersections tint short reflected rays out to eight units and reduce
lighting immediately beside the hull. A removed or invisible block leaves
no contribution. The approximation omits the sails, fittings, arbitrary
meshes, multi-bounce reflections and intervening scenery. It reads no live
Instance or physics state.

Foam has a separate lifetime. A dynamic, accepted, displaced Box meeting the surface can emit
foam above 0.5 units/s relative to the mean current. At most 16 emitters
and 16 recent stroke segments per body are retained. Segments grow for up
to 0.2 s and expire three simulation seconds after their last contact.
Rigid generations, consecutive steps and a distance check prevent joins
across reuse or teleportation. The current advects old foam. Motion can
leave a short-lived trail after removal. An immutable snapshot carries the
positions and ages and `WaterWakeSegments` counts submitted segments.
The GPU shades two widening arms and a fading central wash. Contact
lighting and foam add no displacement, force, extra clock or
persistent save data. Dense traffic shares the bounded visual history.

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

Unbounded and fixed modes ignore terrain. Only Terrain mode uses the
single-floor model above. Swimming, flooding, river connectivity and
an infinite surface remain outside this implementation.
Authored properties use the ordinary schema and save paths. Phase, epoch,
membership IDs and history are local runtime state. This milestone supplies
no synchronized network clock, late-join ocean reconciliation or historical
presentation query. See the [depth qualification](../Validation/WaterDepth20261217.md).
