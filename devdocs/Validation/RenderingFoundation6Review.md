---
status: reviewed-scoped-qualified-candidate
owner: rendering-review
---

# Rendering Foundation 6 architecture and correctness review

Reviewed composed Engine `488ddeff3` plus the supervisor's visible local
quality/API/workload changes on 2026-12-02. Subsequent fixes and qualification
results must retain their own source/binary identities. This is an independent
peer review of post-processing, screen occlusion, quality and composition. The
reviewer authored the atmosphere lane; atmospheric findings below are disclosed
self-review rather than an independent atmospheric implementation review.
No native build, hardware pixel test or performance run is claimed by this
source review.

## Architecture and authority check

The implementation keeps canonical Lighting as authored state and uses the
existing schema, validated mutation, persistence/replication metadata, dirty
accumulation and immutable publication boundary. Both compatibility extraction
and incremental publication call the same value extraction helper. Projection
validates effect values before committing its candidate. The new setters derive
from ordinary schema generation; numeric metadata and publication validation
agree on finite bounds, including per-channel color balance. Independent
exposure limits straddle unity, so independent writes cannot invert the interval.

Player settings remain host-local state. They do not write Lighting, journal
world changes, or require an account/network. EditorHost's new closed and
bounded EffectsQuality object is behind the existing ViewportControl capability;
validation precedes quality replacement. The narrowed native SetEffectsQuality
surface accepts effect policy rather than silently accepting unrelated player
display/fog/shadow fields. Runtime and EditorViewport own independent resources.

No backend replacement, RHI, broad render graph, new render thread, resource
handle in Instances, or renderer traversal of mutable DataModel was found.
Terrain/BlockGrid publication, materials, residency and authority contracts stay
at the frozen source boundary; this review does not qualify their independent
acceptance campaign.

## Pass and shader composition check

The dependency order remains scene-linear world shading, optional HDR-derived
effects, fused world resolve and then GUI. Bloom is composited before exposure
and tone mapping. Automatic exposure meters the pre-bloom scene. RGB gains are
linear before tone mapping; saturation/contrast operate after tone mapping.
FXAA sees encoded resolved world color and does not filter GUI.

AO has a geometry depth prepass, reconstructs positions/normals, and modulates
indirect PBR lighting or legacy ambient. Contact shadows only modulate sun.
Emission and local direct lights remain outside AO. Transparent receivers bypass
opaque screen visibility. The depth prepass reuses masked geometry and the same
world/skin/variant/culling contracts; Terrain keeps its material-field pipeline.
The shared world-uniform append order agrees between C++ and GLSL, with explicit
offset/size assertions. Ordinary/portable/instanced/Terrain variants declare the
new visibility slot within the existing bounded sampler budget.

The atmosphere keeps authored Sky precedence and uses no extra sky sampler.
Its LUT uses bounded single scattering, with separately identified analytic
aerial perspective and height fog. There is no shadowed volumetric lighting,
TAA, motion-vector reconstruction, atmosphere IBL or dynamic GI claim.

## Resource, failure and quality check

Bloom, luminance, AO and atmospheric targets are lazy and have bounded logical
size/count. Disabled paths release image intermediates and skip their expensive
passes. Tiny shader/sampler/pipeline/fallback caches may remain. Resize recreates
affected targets. SDL deferred release protects submitted uses. Format and
optional allocation/shader failures retain the ordinary rendering path.

Exposure history is ping-pong. Only successful submission advances the read
index; canceled work writes the alternate target and cannot replace the last
committed exposure. Bloom and screen visibility regenerate every active frame.
The atmosphere's in-place lookup cache invalidates both pending and active keys
on abort because the swapchain Runtime submits partially recorded commands on
recording failure. An explicit direct-resource fixture covers changed-key
partial submission followed by return-to-old-key radiance recovery.

Preset budgets change pass execution, bloom levels, atmospheric integration,
and AO resolution/sampling, rather than only intensity. Reflection suppression
skips expensive global/probe preparation while maintaining valid small fallback
bindings. Local policy support must remain available without HDR, since SDR
atmosphere/reflection paths still need independent suppression.

## Findings and disposition at the initial source review

| Priority | Finding | Disposition at this review |
| --- | --- | --- |
| P1 | Atmosphere OnFrameAborted only cleared PendingKey. Runtime's non-offscreen recording failure submits partial commands, so an in-place LUT could change while ActiveKey still named old contents. | Corrected in `488ddeff3`: invalidate ActiveKey on every abort. Direct GPU fixture actually submits changed-key work, downloads overwritten radiance and requires exact original recovery after returning to old settings. Fixture execution is still pending. |
| P2 | AO bias was declared world-space but subtracted from a normalized directional cosine, while contact bias used world units. | Corrected in `d1bc80e4b`: divide `(dot(Normal, Delta) - Bias)` by distance. |
| P2 | Local Fog Off did not suppress new height fog. | Supervisor's current tree carries a HeightFog policy gate through the ordinary world uniform. |
| P2 | Native SetGraphicsSettings accepted full settings while applying only new effects. | Narrowed to bounded RenderEffectsQuality / SetEffectsQuality. |
| P2 | RenderingEffects capability was incorrectly tied to HDR, preventing independent disabling of SDR atmosphere/reflections. | Supervisor reports and current tree shows policy support separated from HDR availability. |
| P2 | ContactShadowQuality Medium/High/Ultra selected identical work when AO was Off because shared sample/resolution budgets derived only from AO quality. | Supervisor's current tree uses the maximum enabled AO/contact level for shared sample/resolution budgets. |
| Quality | Uniform atmospheric integration undersampled the thin 1.2 km aerosol layer. | Corrected in `e39efcd7a` with quadratic interval placement at unchanged sample counts. Numerical reference is recorded separately from GPU evidence. |
| Evidence | Workload CSV Draws was cumulative since warmup while surrounding clocks were per frame. | Supervisor's current tree records previous-frame difference and guards Windows error modes before SDL initialization. |

The supervisor should add the final local-change commit identity after freezing
the candidate. No uncorrected architectural blocker was found in this reviewed
source scope. This is admission to qualification, not native, hardware or
release acceptance. An execution gap is not converted into a pass by this
document.

## Verification gaps at the initial source review

The atmospheric lane's changed/new fragment shaders compiled with the actual
repository glslc, and its diff passed whitespace validation. This review read
the composed source and generated Lighting metadata; it did not substitute those
checks for native or GPU execution.

Before a qualified integration handoff, the composed binary still needs:

- Native build and affected schema/publication/settings/EditorHost tests.
- Real shader/device creation and feature pixel tests, including disabled
  restoration, odd resize, mutation, abort/recovery and independent views.
- Matched frozen-source versus candidate captures and measured frame-time
  distributions, logical memory/pass/allocation evidence and correctly named
  CPU/submit/fence/presentation timings.
- Motion review for reduced-resolution thin geometry, depth discontinuities,
  camera motion, atmosphere altitude/time changes and exposure adaptation.
- Representative isolated Groundwork/landscape captures where compatible
  frozen builds/scenes exist; synthetic native fixtures alone do not qualify
  representative gameplay performance.

The pinned public SDL API supplies no native GPU timestamp query interface.
CPU recording clocks and whole-frame fence waits must remain labeled as such.
No low/high-end hardware, temporal stability or universal frame budget claim is
established by this source review.

## Final composed source peer review

The supervisor consolidated the implementation into `b3b154519`. Two further
peer reviews inspected its composed source immediately before this freeze.
The post-processing author reviewed AO/atmosphere, publication, local quality
and view ownership. The AO author independently reviewed post/exposure resource
lifecycle, shader semantics, creator validation and public local/EditorHost
settings. Neither counted review of their own implementation lane as independent
review. They made no integration edits or hardware/performance runs.

| Finding | Final source disposition |
| --- | --- |
| RenderQuality capability inherited directional shadow-array format support, preventing effect presets on otherwise supported devices. | Active windowed local policy advertises RenderQuality independently; ShadowQuality retains its own format check. A provider regression accepts Low with shadow support absent. The lightweight native settings target passes after this change. |
| ColorBalance's declared RGB gains reached 2 but Color3 clamps components to 1, including wire decoding. | The unreleased new property now uses Vector3 gains, preserving existing Color3 semantics. Generated reflection keeps finite component bounds 0..2. Publication checks gains above one, excessive-component denial and serialized round-trip. Final native execution of this added control is pending. |
| An authored-disabled AO effect could raise contact-only work because shared budgets resolved only local policy. | Local policy retains separate AO/contact sample/resolution budgets. The actual shared budget uses only authored/local enabled, positive-strength effects and sunlit contacts. The lightweight native overlay target passes inactive-AO/contact-Medium and active-AO shared-budget controls. The GPU fixture additionally checks half/full target residency; refreshed execution is pending. |

Review also corrected two affected fixture setup errors before execution: the
contact-only residency control explicitly enables sunlight, and the copied
Groundwork observer supplies Vector3 for ColorBalance. These were not treated as
production passes. The reviewers found no remaining correctness blocker in their
inspected source scopes after the corrections. Final runtime refresh, broader
legacy qualification, representative images/motion and performance evidence
remain separate acceptance facts, recorded in
[qualification](RenderingFoundation6Qualification.md).

## Final execution and measured-fix review

The final native source is `a45413124`. The independently reviewed contact
correction honors CastShadow while retaining noncasters for AO. Its negative
control, positive sunlit caster control and exact AO parity pass on both GPU
vendors. Shader sign-bit rejection includes negative zero; single-layer depth
still cannot discover hidden eligible casters behind a visible noncaster.

Actual `Performance02` exposed extra disabled FXAA cost. A bounded follow-up
adds a mandatory compact base resolve (one sampler, 16-byte uniforms) and a lazy
effect resolve (three samplers, 48-byte uniforms). The base SPIR-V is byte-identical
to frozen `9139dec79`; the effect SPIR-V is byte-identical to the prior effect
shader. An independent source review found no blocking lifecycle, fallback or
ordering issue: failed optional creation releases partial handles, latches the
ordinary fallback and suppresses upstream bloom/exposure work; submission/abort
history handling remains unchanged. Focused lazy-creation/restoration controls
and the complete 15-case native suite pass. Final exact feature binaries also
pass the RX 7900 XT checks.

The final evidence audit independently recomputes every distribution in all
58 raw performance CSVs, verifies all 58 native still hashes and six disabled
parities, eight Landscape pairs, 15 native receipts, three cross-vendor binary
identities and all 48 delivered runtime files. No discrepancy was found.
Final FXAA medians differ from the frozen baseline by +2.24% at 720p and +1.53%
at 1080p. Pooled disabled medians retain +0.02605/+0.01385 ms respectively;
this is measured residual overhead, not a zero-cost result.

The reviewer accepts only the recorded scope: Groundwork is unmatched and its
far cohort remains incomplete; distant cloth is not close-fidelity qualification;
high-end gameplay throughput and native per-pass GPU timestamps are unavailable.
Normal CMake configure/shader verification is separate from the full-core graph
replay and does not imply a full fresh native/CI build. Earlier failed setups and
the pre-optimization matrix remain retained. No uncorrected source blocker or
evidence-integrity discrepancy remains in the reviewed candidate scope.
