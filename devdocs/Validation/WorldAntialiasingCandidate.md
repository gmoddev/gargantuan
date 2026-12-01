# World antialiasing candidate — November 30, 2026

Source-only implementation checkpoint; native execution/visual acceptance pending.

## Implementation decision

Reuse the existing SDL SceneResolve before GUI. Off remains the default and its
old exact single-texel branch remains unchanged. FXAA performs local contrast,
orientation, four-step two-direction endpoint searches and subpixel blending.
This is an explicitly bounded FXAA-style implementation, not a claim of matching
NVIDIA quality presets. There is no temporal history or motion reconstruction.

The primary [NVIDIA FXAA whitepaper](https://developer.download.nvidia.com/assets/gamedev/files/sdk/11/FXAA_WhitePaper.pdf)
requires filtering perceptually encoded low-dynamic-range color before HUD/UI.
The existing world scene target is linear HDR. Consequently each fetched HDR
texel is tone mapped/encoded before manual bilinear interpolation. Sampling HDR
bilinearly then tone mapping would give the wrong result at bright edges. This
initial prototype avoids another target/pass but costs up to45HDR samples and
tone-map/encoding evaluations at a filtered pixel. GPU cost is a required gate.
Nonedges read five texels; Off retains one. No temporal shimmer claim follows
from a stationary screenshot, and fine-texture blur remains a quality tradeoff.

An encoded LDR intermediate plus a conventional filtered resolve would reduce
repeat conversion arithmetic, but needs an additional target/pass and transactional
allocation/configuration behavior. It remains a concrete alternative if the
single-resolve GPU cost is unacceptable. No extra target cost is imposed on the
disabled default.

## Recovered native seams and alternatives

SDL gitlink `f87239e71e42da91ca317a12eefb82cfbf3393eb`, local matching checkout,
headers3.4.12. Pinned SDL_gpu.h SHA256:
`9913f17e36230f4c9115a11e614f51ff9c6c2dd90a5e3db3be3c4751f9364481`.
That header has format/sample queries, multisample targets/pipelines and resolve
operations; actual worker header/cache and DLL identity require root verification.

MSAA is viable research, but requires matching multisample color/depth targets,
Sky/Opaque and separate instancing pipelines, preserve/resolve across world passes,
resize and resource failure transactions. Shadow and GUI remain1x. At1920×1080,
HDR4xcolor alone is about66MB and D32depth about33MB, in addition to a1xresolved
texture. Device support must be queried per format/sample count. Ordinary cutout
discard is not automatically alpha-to-coverage or a solution for texture shimmer.
TAA requires a currently absent motion-vector/jitter/history/reprojection and
disocclusion invalidation foundation, especially for edits/LOD changes/teleports.
Neither alternative should be claimed implemented by this prototype.

## Public behavior and prepared checks

Existing application-lifetime PlayerSettings owns the request. Closed Off/FXAA,
capability checks, unknown value denial and a renderer-derived effective value
extend ApplicationService rather than adding another registry. Non-HDR/headless
providers explicitly reject FXAA before display mutation. Accepted and renderer-
applied values are distinct; neither is proof that a frame reached the monitor.
Game preference integration uses existing scalar application preferences; effective
state must not be persisted. Renderer resources and world authority remain separate.

Prepared `PlayerSettingsTests` checks unknown/unsupported/mixed-request denial,
Off recovery, accepted versus effective state and effective Off after capability
loss. RendererDepth's existing primitive-instancing fixture exercises actual
resolve enabled/disabled counters and explicit no-HDR rejection on the GPU.
These counters prove execution only, not image improvement.

Final root qualification compiled the candidate shaders and passed native player
settings and actual Vulkan offscreen resolve checks, including enabled/disabled
execution, unsupported no-HDR rejection and world/UI pass separation. These prove
the native path executes; they do not prove improved motion quality. The complete
Hybrid settings integration and relocated headless package also passed their
recorded scopes. No new installed foreground pass is claimed.

Remaining acceptance includes physical settings/profile interaction, the complete
HDR/sRGB/UNORM and resize/quality matrix, exact text-quality comparison, textured
slopes/cutout vegetation/LOD transitions in motion, temporal shimmer/ghosting,
GPU duration and practical foreground frame-time impact. CPU resolve recording
is not GPU duration. TAA and MSAA remain alternatives, not implemented features.
