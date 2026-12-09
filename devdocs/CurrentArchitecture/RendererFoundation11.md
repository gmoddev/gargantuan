---
status: current
owner: rendering
last_verified: 2026-12-08
---

# Rendering Foundation 11 disposition

Foundation11 closed as a supported negative research result. It adds no production
renderer feature. Two bounded current-frame diffuse estimators failed the locked
native accuracy gate; useful causal and resource findings did not override that
failure. The experiment is preserved as an exact source overlay and evidence
packet, with all production files restored to accepted F10
`7e82bfd17d465b147114962d6ebb8126641d9de8`.

Current ownership,31-shader package closure, local/global probe behavior, screen
AO/contacts, settings and temporal state remain those documented in
[Foundation10](RendererFoundation10.md). There is no delivered
`IndirectLightingQuality` API,44-shader closure, screen-diffuse resource owner or
GI-specific TAA policy. F9 LOD and F10 TAA defaults remain unchanged. Existing
adverse camera/resize findings and TAA softening remain open at their original
evidence scope.

[Research findings](../Research/Rendering11/README.md),
[reproduction/disposition](../Research/Rendering11/Reproduction.md),
[Terrain/Foundation12 handoffs](../Research/Rendering11/Handoffs.md) and the
[rejected ADR](../../docs/adr/Rendering11ScreenDiffuse.md) delimit the actual
attempt, measurements, unexecuted gates and future decision boundary. This record
does not imply a new F11 binary, package or independently qualified integration.
