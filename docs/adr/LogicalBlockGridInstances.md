# Logical BlockGrid display identity

The world camera/visual-policy owner may admit render-only scenery from logical
content. Its descriptors reuse the BlockGrid mesh domain and ordinary material,
texture, lifetime and GPU-resource owners. They are not Instances, authoritative
cells, collision providers or query coverage.

`RenderObjectCreate.LogicalInstance` is a nonzero, native globally allocated
64-bit display identity for this subset. Zero retains ordinary object/page
semantics. BlockGrid draw closures contain strictly mesh-ordered legacy pages
first (existing4096cap), followed by strictly identity-ordered logical instances
(65536cap). Logical instances may share immutable descriptor meshes; they cannot
carry page-LOD variants or enter ordinary Instance creates or Terrain draws.
Publication validation is atomic. Removing a descriptor still referenced by a
logical instance is rejected. Source reset, audience/world lifetime replacement
and explicit visual withdrawal remove logical slots through ordinary publication.

The public ObjectId remains the source template shell and is never forged or
repurposed as a display identity. Renderer instance caches use a separate logical
namespace. Mesh sharing preserves exact authored descriptor geometry, materials
and face UV phase; near certified region coverage clips far recipes independently
of collision demand. This extension alone does not qualify authored/procedural
generation, distant coverage or GPU instancing; those gates are recorded by the
integrating campaign.

Qualification scope (2026-12-01): the introduction checkpoint left native
projection execution pending. Later integrating-campaign receipts qualify their
exact source/runtime identities and exercised workloads; the historical ADR is
not a pending-test ledger or independent proof of current distant coverage,
performance, installed gameplay or foreground qualification. Public source Ready
also remains distinct from copied renderer Required/Held coverage observations.
