---
status: implementation candidate
owner: world-scalability campaign
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `89080298342b0361e2844e2412e0abaf290bb580e352a780f703654b3ee8c73c`.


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

This is an SDL implementation candidate, not yet a graphical qualification
claim. Four opaque shader variants passed shaderc compilation without diagnostics;
the exact source/compiler receipt is TerrainShaderCompile.json (original private evidence retained outside this public source snapshot).
GPU rendering, seams, caves, slope normals, paint/edit
regeneration, mixed LOD, texture budgets and ordinary Workspace performance must
pass before production promotion. Filament/world-space parity is not qualified.
The tint fallback remains the efficient supported compatibility path.

`gargantuan_terrainrendertests --texture-probe <existing-output-directory>`
captures matched tint/project-tint/triplanar-PBR rolling and cave views with an
8x8 checker material and explicit texture residency. The default CPU test path
also checks binding bounds, texture identity retention and rejection of missing
or prematurely retired Terrain texture resources. These probes are authored
qualification entry points; they do not themselves establish a passed GPU run.
