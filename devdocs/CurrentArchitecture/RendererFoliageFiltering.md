---
status: current
owner: renderer
last_verified: 2026-12-03
related_code:
  - src/render/TextureProvider.cpp
  - src/render/sdl/SDLTextureCache.hpp
  - src/render/sdl/SDLAlphaCoverageMips.hpp
  - src/render/sdl/SDLMaterialSamplers.hpp
  - src/render/passes/OpaquePass.cpp
  - src/render/passes/ShadowPass.cpp
  - src/render/Renderer.cpp
  - src/editor/EditorViewport.cpp
  - include/gargantuan/render/PlayerEffectsQuality.hpp
related_adrs: []
---

# Alpha-mask filtering and bounded coverage views

## Scope and ownership

FoliageFiltering is an independent local PlayerGraphicsSettings preference:
Authored (default) or Off. GetPlayerEffectsQuality maps it to MaskMipmaps without
a RenderQuality ceiling, including when RenderQuality is Off. Application/menu
settings retain their existing authority and RenderingEffects capability checks;
EditorHost accepts the corresponding local preview policy. No Lighting property,
material asset, saved geometry, canonical image or world serialization changes.
See [Native player settings](NativePlayerSettings.md) and
[EditorHost protocol](EditorHostProtocol.md).

Each SDLRenderer and EditorViewportRenderer owns its own SDLTextureCache and
native views. The cache consumes immutable RenderPublication texture residency
and owns private material-purpose representations. Ordinary linear/sRGB views
retain their original two slots; four additional slots hold mask variants. This
does not introduce another authoritative texture provider, temporal history, new
transparency pass, AA architecture, normal-map representation or Terrain owner.

## Keys, admission and fallback

FindMaskedMaterialTexture uses the source's generation-safe RenderTextureIdentity
and current revision, plus a private SDLAlphaCoverageKey: exact float bits of the
authored cutoff and final constant alpha factor, color-space decision, WrapU and
WrapV. Source identity/revision belongs to the enclosing cache entry/preparation,
not an independently serialized material key. Min/mag modes remain authored
sampler policy; explicit Nearest/Linear min filters opt out of mip admission.

Eligible inputs are RGBA8 sources, finite cutoff in (0,1], finite constant factor
in (0,1] with factor >= cutoff, supported wrapping and proven unit vertex alpha.
GpuMesh counts nonopaque vertex-alpha values at creation and maintains that count
on vertex updates. Current callers conservatively require the whole mesh count
to be zero; nonunit constant or varying vertex alpha uses the fallback. Mask
eligibility can therefore be more conservative than one primitive's used vertices.

The getter records fixed-size CPU demand only. GPU admission, slot reassignment,
eviction and preparation occur during ApplyPublication before draw recording.
There are at most four mask slots and four pending demand intents per source;
excess simultaneous variants use the fallback. Reusable slots are selected from
unused or sufficiently old variants, preserving recently drawn demand.

Every uint8 mask fallback binds the current raw source, NativeSrgb=false and
HasMipmaps=false, including Off, sampler opt-outs, invalid/unsupported eligibility,
pending preparation, admission failure and source-revision replacement. Ordinary
FindMaterialTexture still records its baseline demand, but an old ordinary view
is never exposed as mask alpha. The existing shader fallback decodes sRGB before
interpolation. RGBA32Float sources retain their already-linear decode bypass and
do not acquire coverage views. This prevents ordinary-view completion from
silently changing cached mask shadows without a mask-generation transition.

## Two clocks and bounded lifecycle

MaterialEpoch advances for each ApplyPublication and retains ordinary material
LRU/source policies. MaskDrawEpoch is separate: BeginMaskDraw advances it once at
the start of actual SDLRenderer::Draw or EditorViewportRenderer::CaptureBgra,
before publication application. Resource-only ApplyPublication calls do not age
mask draw demand. Play can apply several publications between actual captures;
using MaterialEpoch for mask cancellation previously starved incremental jobs.

Getters record LastMaskDrawEpoch/DrawEpoch. QueueMaskedDemands cancels pending
work and expires requests older than the immediately preceding actual draw;
four-slot replacement uses the same draw age. Complete promotion preserves the
demand timestamp. Ordinary LastUsedEpoch/MaterialEpoch eviction is unchanged.
Source revision changes cancel stale candidates; remove, unproven full resync and
teardown release source, candidate and ready state. Retention/rehydration follows existing
source-cache rules. Missing source or optional capability failure keeps raw masks.

Off stops new coverage demand, rather than disabling ordinary material views.
Previously admitted work can survive the immediately preceding draw, then retires
when genuinely unused. Ready optional views can remain cached until reuse,
budget eviction, full resync or teardown. Turning Off is not an immediate cache
purge. Fresh-process Off arms allocate no optional mask variants.

## Preparation and validated mip prefix

The existing ordinary mip builder first constructs a complete candidate CPU
chain. Base-level RGBA and every RGB channel remain unchanged. Lower-level alpha
is independently adjusted from that ordinary chain: a 256-bin histogram chooses
the closest attainable level-zero threshold coverage under the exact constant
factor/cutoff. Scales use finite integer Q16 arithmetic. Equal coverage-error
ties prefer lower passing coverage, then a scale nearer identity. Zero alpha
cannot become nonzero. Adjusted alpha is not recursively filtered into later mips.

Texel-count preservation alone lost visible atlas-card coverage in Native02.
The current helper additionally samples a level-zero bilinear reference using at
most 128x128 deterministic strata (16,384 samples). Small references use a dense
4x4 subtexel grid per texel. Adjusted levels no larger than 32x32 are validated
with that dense grid and authored wrapping. Each level must remain within both
0.03 absolute coverage error and 20% relative error; nonzero-reference collapse
to zero is invalid. A finite reference that misses nonzero base support selects
base-only fallback conservatively.

The valid texture stops before its first invalid level, even if a later level
could pass. Native texture num_levels is exactly this contiguous prefix, so
ordinary hardware LOD clamping excludes its rejected tail without a shader or
sampler approximation. A base-only prefix allocates no coverage GPU backing.
Default authored sampling uses the existing trilinear/4x anisotropic policy
where supported; explicit authored mip modes retain their existing semantics.

Limits remain whole-texture and finite-sample limits: individual atlas islands,
trilinear/anisotropic footprints and subpixel geometry are not guaranteed equal
coverage. The coarse prefix can retain more high-frequency content than a full
chain. Sparse source geometry remains sparse; this is not temporal AA or a
general cure for foliage shimmer.

## Proven complete-source reuse at full resync

A full publication still replaces authoritative projection/mesh state. The
texture cache can preserve existing GPU source images and private derivatives
only after proving that its complete TextureCreates set is exactly the resident
texture set: unique identities, matching revisions/dimensions/formats, existing
native backing and equal complete raw pixel bytes. The whole proof is preflighted
to at most64MiB of compared bytes. Changed/missing/added identity, changed metadata
or bytes, missing/expired complete CPU witness, over-cap proof or allocation failure
retains the original DestroyResident/recreate path. It is not IDs-only reuse.

RetainSource records a weak immutable SourceBacking witness for all formats,
including HDR Float, before its format-specific retention gate. Strong CPU source
retention, rehydration and MaterialSourceBytes remain RGBA8-only. A complete Float
upload refreshes the weak witness; a partial Float update cannot reconstruct full
CPU pixels and clears that proof. Current retained/patched RGBA8 source bytes can
prove equality. The checker never rehydrates/evicts source data to make a proof.
After a complete successful proof, weak witnesses refresh to the incoming vectors
without adding strong retention or changing byte ledgers.

Proven reuse skips base GPU recreation/upload and preserves ResidencyGeneration,
mask views/generation and bounded palette state. Normal object/material demands,
mesh-create palette lookups and optional preparation continue. Mesh cache full
resync behavior is unchanged. An immutable new/different palette is not forced
onto old palette backing: existing pointer/revision keys continue to decide reuse.
Any later failure follows the existing resident-clear/recovery path.

This avoids an unnecessary global source-generation change invalidating all
otherwise-ready local probe preprocessing when exact sources are unchanged.
There is no general world token in RenderPublication; equality of all actual
source bytes, rather than recycled identities, is the proof of GPU image reuse.
Object/mesh/probe-world identity validation remains with its existing owner.
Unproven resyncs can still trigger bounded multi-frame probe rebuilding. The
focused two-probe fixture and actual Architecture motion are separate acceptance
gates; this optimization is not a guarantee of zero-pop recovery for every resync.

## Budgets, publication and shadow consistency

Mask views share the existing material-view ledger, capped at 128MiB for ready
and candidate GPU mip payloads. Full material CPU candidate chains share a 16MiB
allocation cap. Each source chain is constrained by the existing 8MiB chain
limit. These counters/bounds exclude driver padding and are not total VRAM or
process-memory guarantees.

Preparation consumes the existing optional visual opportunity: at most 32,768
texel visits, 2MiB uploads and two resource admissions. Histogram scans and alpha
application charge each visit. Each reference/validation bilinear sample charges
four texel reads and can pause between them, including a one-visit opportunity.
Fixed histogram selection has bounded per-level ALU. The mask path remains
incremental even for legacy otherwise-unbounded publications, using its own
bounded opportunity in that compatibility case.

MaterialPreparation.Layout records the full allocated CPU chain. UploadLayout
records only the validated GPU prefix. Coverage GPU allocation waits for CPU
validation. Cancellation/commit subtracts full Layout.Bytes from CPU preparation;
GPU release/promotion uses UploadLayout.Bytes. The old complete ready backing
survives until a replacement's complete upload submission succeeds. Partial or
failed submissions cannot publish a candidate; cancellation releases its held
resources and permits bounded retry. No draw-time allocation changes bindings
already recorded for another pass.

OpaquePass ordinary/logical MASK paths and ShadowPass call the same getter with
matching source, cutoff, factor, wrapping, eligibility and PBR sRGB decision. Even
though shadows read alpha only, sharing that color-space key avoids divergent
readiness and duplicate variants. Material binding reuse resets on mesh changes
because vertex-alpha eligibility is mesh-dependent.

GetMaskViewGeneration changes on complete ready-view promotion and ready-view
release/eviction, not every lookup or CPU preparation step. Immediately after
texture ApplyPublication, Runtime and Editor compare it and invalidate both
directional shadow cache and spot atlas before cached reuse. Existing source/
material publication invalidation remains required. Private mask variants do not
advance IBL ResidencyGeneration and cause unrelated environment preprocessing.

## Tests and recorded qualification

RendererAlphaCoverageMipTests covers histogram targets/ties, base/RGB immutability,
zero-alpha preservation, cutoff/factor/wrap identity, filtered error bounds,
valid-prefix rejection and deterministic one-visit incremental sampling.
RendererAlphaCoverageCacheGpuTests covers partial upload visibility, variant cap,
linear/sRGB separation, current-source opt-out fallback, revision/removal/resync,
multiple resource-only publications between draws, unused-draw cancellation,
delayed GPU allocation, truncated backing and full-CPU/prefix-GPU ledger cleanup.
It also checks exact RGBA8/HDR complete-set reuse with distinct equal vectors,
weak witness refresh/full Float update without strong CPU retention, raw/private
pointer and epoch/counter preservation, and rejection for changed bytes, revision,
dimensions/format, added/removed sources, expired HDR proof and partial Float
updates. These new resync controls require execution after the source correction;
the older Native05 receipts below do not qualify this later change.
The CMake/CTest targets are gargantuan_renderer_alpha_coverage_mip_tests /
gargantuan_renderer_alpha_coverage_mips and
gargantuan_renderer_alpha_coverage_cache_gpu_tests /
gargantuan_renderer_alpha_coverage_cache_gpu. PlayerSettingsTests and
PlayerGraphicsOverlayTests cover the public local-policy bounds/defaults.

Campaign evidence is external to the Engine checkout under
ShowcaseSuite/Maturity. FocusedQualification05/Receipt.json records exit0 for
AlphaCpu, AlphaCache and HdrViewport; their exact binary hashes are retained.
These are focused implementation/capture checks, not visual acceptance alone.

Motion03 records eight successful fresh hosts on RX7900XT/Vulkan, 32 poses each
and 256 verified 1024x640 images in unchanged Alpine/Woodland scenes. It includes
original/candidate and same-binary Off/Authored pairs. The validated prefix
restores the gross distant-crown loss found in retained Native02 failures.
Whole-atlas density differences, sparse fir geometry and the need for independent
ordinary-distance temporal/shadow review remain explicit limits.

MeasurementsCandidate05 retains actual-project Off/Authored arms at 1024x640,
180 timed frames each. MaterialViewBytes changes 16,777,176 -> 20,270,680 Alpine
and 17,825,748 -> 21,319,252 Woodland: +3,493,504 bytes and four texture creations
per world. Preparation/staging are zero after warmup; recorded deferred uploads
and material fallbacks are zero during measurement. Corresponding whole-frame
fence-inclusive draw p50 values are 4.7212 -> 3.9170ms Alpine and
9.7304 -> 8.3711ms Woodland. These sequential signed results are not isolated GPU
effect timestamps or a universal speedup. CSVs/distributions, cold preparation,
sampling variance and final composed review belong to the campaign ledger.

Explicit Play capture and GetViewportPresentationState use the same renderer
consuming Play publications. Presentation Mode/session fields can remain stale
mailbox metadata, and a separate diagnostic query can observe a later publication
than its preceding image. Motion03's sampled preparation maxima are therefore
not exact per-image or physical-memory peaks. The native workload resource
counters likewise exclude uninstrumented driver allocation. No capture FPS,
isolated GPU time or asset-quality repair is implied by this qualification.
