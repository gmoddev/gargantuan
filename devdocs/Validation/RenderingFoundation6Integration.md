---
status: integration-candidate
owner: rendering
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `097160ddd81f03acdd4e5b2a814d862f15ed8bb12e5c1ee7f154112707704a37`.


# Rendering Foundation 6 integration handoff

The candidate lives on `Foundation/Rendering6-20261202`, based on `9139dec79`.
This source boundary contains the production inputs recovered for Groundwork
Native47, including the later Terrain material/palette and publication
contracts. Do not transplant the whole frozen Terrain branch onto another
baseline or treat its separate coverage/exploration failures as resolved.
Reconcile those contracts explicitly when integrating a newer Terrain revision.
Nothing is merged, deployed or published by this handoff.

The compiled renderer source is `a45413124`, frozen as `NativeCandidate05`.
Its locally reviewable runtime closure is
`[retained private locator]`; the
Engine hash is `17e2c2e3a56890a589094e8dadad9d78725ea7c9584a5a9a4383ff63bc050e9a`.
Keep the adjacent runtime, shaders and DLLs together. The later capture-wrapper
field correction and final evidence documentation do not change compiled inputs.
Qualification05 passes 15 native cases; final feature binaries pass both GPU
vendors. See [measured costs](RenderingFoundation6Costs.md), including residual
disabled overhead and the limits of the representative captures.

## Groundwork and Landscape

The effects default disabled and color grading defaults to identity. Ordinary
projects retain existing Lighting, Sky, material, shadow, exposure and FXAA
semantics. Opt in through the running Lighting schema. Existing authored Sky
keeps visible-background precedence; atmosphere can still affect geometry.
New height fog is analytic and independent of the existing linear fog.
Atmosphere does not create IBL. AO modulates indirect light, contacts modulate
sunlight, and neither replaces ordinary direct lighting or shadow maps.

Use a copied project with fresh PlayData for review. The recovered frozen
Groundwork startup procedure and its readiness limits are in
[the recovery record](Rendering6GroundworkRecovery.md). Its asynchronous
geometry identity is not proven across sessions; its images cannot certify
Terrain acceptance. The frozen original Landscape and the later approved
Detailed palette are distinct input identities. A visual A/B must use the same
snapshot in both arms. Discrete imported MeshPart material boundaries do not
prove a native Terrain blend defect.

Delivered Landscape constraints remain 1024 image dimension, 8 MiB per source
file and 32 MiB aggregate SourceMount content. The existing default material
sampler uses prepared mipmaps and 4x anisotropy when both min/mag are default.
Explicit mip filters retain their selected policy; explicit nearest/linear
filters disable mip selection. This candidate does not raise asset admission
limits or add a showcase-specific sampling workaround.

The public creator guide is [rendering effects](../../docs/src/content/docs/developing/rendering-effects.mdx).
The example and reusable Application settings module are in
`samples/RenderingFoundation6`. Use restrained bloom, tune fog to the actual
world scale, and inspect reduced-resolution AO on foliage in motion. Remaining
foliage aliasing, repeating authored textures and shadow-acne observations need
focused evidence before attributing them to a renderer defect. Legacy primitive
material semantics are preserved.

## Studio and standalone applications

Discover Lighting properties, types, ranges, categories and validation through
the actual host schema. ColorBalance is a Vector3 of linear RGB gains, each
0..2; its identity is (1,1,1). It deliberately preserves gains above one without
changing Color3's existing normalized-color contract. Submit ordinary validated
property mutations. Save/replication behavior follows the existing schema;
there is no special renderer object or backend resource in the DataModel.

Discover `ViewportEffectsQualityV1` in the host handshake before supplying
ConfigureViewport's optional EffectsQuality object. Local policy changes do not
dirty the document, create history, mutate Lighting or change authoritative Play
state. Omission preserves the current viewport policy; unknown keys or invalid
values reject the whole request. Runtime and EditorViewport own independent
effect resources/history. GUI ViewportFrame remains its existing opaque SDR view.

Standalone Application menus use ApplicationService's existing local settings
and preference CAS APIs. RenderQuality offers Off/Low/Medium/High/Ultra/Custom;
effect overrides have their documented natural domains. Presets change actual
pass/sample/resolution work. Active AO/contact work shares the higher required
budget; inactive authored effects do not raise it. RenderQuality policy remains
available even when hardware cannot create directional shadow arrays. Native
format/resource failures degrade independently. There is no account, network or
new preference-store dependency.

## Review and qualification boundary

See [composition](../CurrentArchitecture/RenderingFoundation6.md),
[qualification](RenderingFoundation6Qualification.md),
[independent composition review](RenderingFoundation6Review.md) and
[AO review](RenderingFoundation6OcclusionReview.md). Reproduce the retained
native/scene cases with `tools/rendering-foundation6`; keep binary, shader,
project and camera identities with the results. Distinguish deterministic
feature controls from representative game captures and whole-frame fence clocks
from unavailable isolated GPU timestamps.

Shadowed volumetric lighting, TAA/motion vectors, dynamic GI, point-light cube
shadows, LUT-asset grading and atmosphere-derived IBL remain follow-ups. Their
architecture/resource requirements were assessed; they are not implemented or
performance-qualified here. Existing bounded cascades, spotlight caching and
display-space FXAA remain the production paths. This handoff is a reviewable
integration candidate, not a release or whole-game acceptance declaration.
