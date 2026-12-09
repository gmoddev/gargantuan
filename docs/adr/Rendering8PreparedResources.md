---
status: accepted-implemented-bounded-qualification
owner: rendering-and-runtime-assets
date: 2026-12-04
---

# Prepared texture resources within the existing asset and renderer owners

Foundation 8 starts from independently qualified Foundation 7B
`9a55706e0efc30b187fd0bc9a26703c03978f48f`. This records the shared implementation
contract. The [qualification record](../../devdocs/Validation/RenderingFoundation8Qualification.md)
delimits implementation, native sampling, authored quality and measured benefit.
The resource slice is locally accepted with retained limitations; the default
latency criterion is mixed, not an unconditional preservation verdict.

## Authority and identity

AssetService remains the canonical catalog, content, import and consumer-resolution
owner. AssetId and canonical GARGAS ContentId retain their existing meanings.
Prepared texture data is disposable derived content, identified through the
existing SHA-256 content infrastructure, stored with existing asset artifacts and
explicitly included in project/runtime/package closure. There is no second asset
registry, canonical store or distributed cache. A package never depends on an
undeclared creator cache.

The derived recipe binds the exact canonical source-content digest (which includes
decoded dimensions, format, pixels and canonical version), semantic interpretation,
codec implementation digest/version, preparation version, quality/settings and
coverage key. Reimport or partial source updates invalidate incompatible variants.
The asset owner checks source binding; the neutral renderer validator checks
structure, lifetime/currentness and bounds. A digest-shaped value alone does not
prove that a lossy codec preserved material quality.

## Neutral representation and fallback

Existing decoded RGBA8/float base publication values and generation-safe texture
identities remain. Create/update may additionally carry an immutable set of at
most six prepared semantic/storage variants. Each variant contains a complete
base-to-1x1 chain with exact dimensions, offsets and byte counts. Compressed small
mips still own a full block. Checked arithmetic rejects invalid enums, truncated,
overlapping, excessive, missing or trailing payload before native allocation.
Prepared payload counts toward the existing publication byte bound.

The initial storage contract supports RGBA8 and BC1/BC3/BC7 in linear and sRGB
forms. Scalar BC7 offline preparation is the first implementation candidate;
admitting a format is distinct from choosing it by default. BC4 needs explicit
single-channel consumption. BC5 cannot replace RGB normal samples without a
separately qualified reconstruction contract and is withheld. HDR retains its
existing float representation; BC6H is an assessment rather than an acceptance.

An image used as color and as data retains separate semantic variants. NormalRgb
preparation retains RGB interpretation and renormalizes the semantic filter.
MASK variants require exact cutoff, constant alpha and wrap interpretation and
decoded coverage qualification. A full-chain requirement must not bypass the
existing coarse-prefix coverage oracle: unsupported masked tails retain the
existing path. Six is a hard cardinality bound, not a promise to retain every
ordinary/normal/mask combination simultaneously.

Native format/type/usage support is queried on the selected device. Unsupported
format, transient preparation or allocation pressure preserves the valid ordinary
resource. Optional replacement becomes selected only under the existing successful
submission/completion ownership rules. Cancellation retains draining ownership.
Canonical availability, prepared bytes, submitted upload, completed device content
and selected quality remain distinct observations.

## Preparation, policy and accounting

Costly cooking occurs through existing import/package worker infrastructure,
outside routine rendering. Renderer service consumes already prepared artifacts
with bounded byte and operation work, retaining progress under denied admission.
Existing SDLTextureCache and material/source budgets remain the residency owners.
No render thread or general task runtime is introduced.

SDL exposes complete texture allocations, not a qualified sparse physical-mip
residency API. Uploading a subset or clamping sampling does not establish VRAM
savings. Any later coarse texture replacement must count old/new overlap and
actual retirement, preserve a valid resource and demonstrate memory/quality value.

Extend existing inventories and the unique immutable backing ledger. Report
canonical/decoded/prepared/backend CPU payload, vector allocation capacity,
staging, device logical allocation, retiring ownership and driver observations
separately. Sharing a backing does not reuse an old publication permit. No
subsystem allowances are automatically enlarged. A 4096 RGBA8 source alone is
64 MiB: renderer format capability does not imply that the current creator or
combined publication limits admit it.

## External boundaries and acceptance

Studio retains creator UX and mutation policy. No active Studio worktree is edited.
Terrain and BlockGrid retain canonical representation, dependency scheduling,
generation, collision, persistence and requested/chosen draw authority. Optional
material refinement never establishes canonical readiness or complete coverage.

Acceptance requires malformed/lifecycle/pressure/stale completion and replacement
controls, native upload/sampling tests, measured preparation/transfer/resource
inventories, matched quality and motion assessment, relocated offline packages,
source reimport and corrupt/missing derived fallback. Physical evidence is scoped
to executed hardware/backend. Foundation 7B execution defaults, exact frame/pick
identity and IndustrialNight repeatability remain regression controls. Reports-only
and matched-image archives are separate final deliveries. No Foundation 9,
main merge, push or publication is authorized by this ADR.

## Foundation 8B bounded service amendment

The existing AssetService batch owner accepts an optional complete material-root
snapshot from trusted authoritative callers, using effective override/primitive
bindings without changing canonical dependency closure. Explicit empty demand
does no optional preparation. Package/tool snapshots include stored templates.
Global normal-role safety remains mandatory. Callers cancel/drain on demand
change; this is not a live-scene scheduler. Warm reuse precedes new-work quotas;
a bounded cursor and weak denial witnesses allow finite feasible eventual service
under continuing calls without owning old source history. Only the current work
source is pinned, and cancellation preserves reservations until worker drain.
Scoped retirement releases service references and publishes ordinary fallback;
it does not establish downstream or physical GPU retirement. Qualification of
this amendment is recorded separately in the Foundation 8B closure report.
