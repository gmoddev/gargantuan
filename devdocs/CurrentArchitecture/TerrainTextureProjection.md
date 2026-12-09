---
status: implementation candidate
owner: world-scalability campaign
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `5bc133c2c6fd8857fde35a0722b853641508c56e27fbd1395dab93fdde398542`.


# Opt-in Terrain texture projection

The candidate extends each existing serialized `Workspace.TerrainMaterialBindings`
row with optional `TextureScale`. Omission or zero retains the exact tint-only
startup path. A finite positive value up to 16 selects world-space triplanar
projection in the SDL opaque renderer, in texture repetitions per world unit.
For example, `0.5` repeats the authored material every two world units:

```json
[{"Id":1,"Asset":"00000000000000000000000000001804","TextureScale":0.5}]
```

Bindings still require opaque imported Material assets, canonical AssetIds and
unique nonzero scalar-field IDs. The existing 64-binding palette and four
selected mapped materials per chunk remain bounded. Exact IDs stay in the
field. Triangles whose vertices disagree, unbound IDs and excess chunk materials
retain interpolated tint fallback; this is not continuous multi-material texture
blending. Existing tint-only projects do not activate per-material ranges.

Selected assets reuse AssetService's normal texture identities, sampler policy,
base-color/PBR factors, normal scale and texture lifecycle. Renderer-neutral
material snapshots carry a validated `WorldTextureScale` (zero means authored UV).
SDL's opaque fragment path projects all three signed world planes, blends by
the fourth power of geometric normal components, decodes color through the
existing color-space path, and reorients normal perturbations into world axes.
A neutral normal map leaves the geometric normal unchanged. Metallic/roughness,
emissive and occlusion use the same projection weights. Up to three samples per
enabled channel are used; there is no unbounded material loop or per-cell draw.

World position makes texture phase independent of chunk-local vertex indices,
mesh regeneration and visual triangle reduction. It also means projection is
anchored in rendered world space: moving/rotating independent domains and far
floating-point coordinate precision need separate qualification. No new field,
scene, package or network serialization format is introduced. The optional
attribute is ordinary existing project state, not a private native switch.

The explicit editor preview consumes the same immutable resolved palette after
project assets hydrate. Its unbound RenderStage selects `PrimitivePbr` when the
palette has textured bindings and retains Tint otherwise. This scalar-field
path does not require `MaterialBlending`; blended surface preparation remains a
separate policy. Detached owner binding, the 32 MiB render budget, source-page
and contour reopen limits, texture residency validation and retirement remain
unchanged. Invalid/unavailable project bindings keep the logged built-in tint
fallback instead of adding an editor-open denial. Edit runtime initialization
passes the project snapshot onward for later brush and domain publications.

`gargantuan_terrainrendertests --preview-materials` is a focused CPU control for
default tint parity, zero-scale project tint, textured preview surface/resource
retention and field immutability. It also checks empty preview allocation and
rejects premature texture retirement. The same cases run in the ordinary CPU
test path; adding them is not an execution or GPU qualification claim.

This is an SDL implementation candidate, not yet a graphical qualification
claim. Four opaque shader variants passed shaderc compilation without diagnostics;
the exact source/compiler receipt is TerrainShaderCompile.json (original private evidence retained outside this public source snapshot).
GPU rendering, seams, caves, slope normals, paint/edit
regeneration, mixed LOD, texture budgets and ordinary Workspace performance must
pass before production promotion. Filament/world-space parity is not qualified.
The tint fallback remains the efficient supported compatibility path.

## Initialization-only continuous material opt-in

The ordinary saved bool attribute `TerrainMaterialBlending=true` on a Workspace
or other WorldRoot opts that owner into the existing continuous `BlendedPbr`
profile before initial TerrainRuntime geometry admission. This attribute uses
normal Instance attribute/GAS persistence; it adds no reflected property,
serializer field, blend model or resource limit. Absent, false and non-bool
values retain the previous scalar primitive-PBR/tint selection.

An explicit runtime WorldVisualPolicy takes precedence: effective blending is
`Enabled && MaterialBlending`, including an explicit disabled policy overriding
the attribute. Only when no policy exists does successful initial admission
install the normal policy defaults with `Enabled=true, MaterialBlending=true`.
It enables neither TerrainLod nor hierarchy. This preserves the existing policy
through local visual-distance updates. Failed admission installs no seeded
policy. Later attribute changes persist for the next initialization; they do
not reconfigure admitted geometry. ConfigureVisuals retains its existing rule
that material mode cannot change after terrain work/geometry admission.

Editor OpenProject/OpenGasPlace previews read the same owner intent after asset
hydration. The preview opt-in selects both `BlendedPbr` conversion and capture
of the canonical halo material samples; selecting a render mode alone would
leave the mixed-ID texture weights unavailable. The existing 32 MiB budget,
palette completeness/texture residency requirements, cohort admission, field
authority and default tint behavior remain unchanged. Owner attributes do not
implicitly propagate into separate SpatialRegions; each owner selects its own
intent, while the existing project material palette remains shared.

The focused `--preview-materials` CPU/native controls additionally exercise a
mixed-ID preview's exact halo/half-weight seam, default false parity, typed
startup attribute and explicit-policy precedence, failed-admission policy
rollback, and native headless visual-distance preservation. These source tests
are qualification entry points, not a claim that a build or GPU run passed.

`gargantuan_terrainrendertests --texture-probe <existing-output-directory>`
captures matched tint/project-tint/triplanar-PBR rolling and cave views with an
8x8 checker material and explicit texture residency. The default CPU test path
also checks binding bounds, texture identity retention and rejection of missing
or prematurely retired Terrain texture resources. These probes are authored
qualification entry points; they do not themselves establish a passed GPU run.
