# Foundation 7 probe-array copies

The qualified source correction
changes only renderer-owned immutable IBL texture transfer, not lighting math,
DataModel state, extracted probe authority or the material/record ABI.

## Probe copy protocol

The Sky pass continues to own local prefilter resources, the two 12-slot cube
arrays and the 112-byte per-probe GPU records. Source preparation remains bounded
to one local source per frame and one in-flight local prefilter. Prepared source
identity/revision/residency generation determines whether a slot needs a copy.
These ownership and invalidation contracts are unchanged.

`SDLReflectionProbes::CopyCube` records one SDL copy pass per source
cube. It copies six 16-square RGBA16F irradiance faces at mip zero and all six
faces of each of seven reflection mips, starting at 64 square. Every copy uses
the exact same source/destination format and subresource extent, depth one,
source face layer and destination layer `Slot*6+Face`. Destination cycling is
explicitly false: a later slot import must preserve all earlier array slots.
No filtering, resampling, extra production submission or completion wait is
introduced. Ordinary source/preparation and global-environment behavior remain
unchanged.

The existing caller records PendingSource/PendingGeneration only after both
cube copies were recorded. On successful frame submission these become the
reusable CopiedSource/CopiedGeneration witness. Cancellation clears pending
witnesses and invalidates record-buffer acknowledgement; a later attempt
therefore records the necessary work again. Failure to begin the copy pass
throws to the ordinary frame-abort boundary. No throwing C++ operations occur
inside the successfully opened pass.

The adapter still releases GPU handles through SDL, which may defer physical
retirement until submitted references complete. Source/destination copy commands
and logical owner release are not complete driver-memory accounting.

## Why this bounded transfer trial exists

The original Foundation 6 IndustrialNight case has two stable fresh-process
image classes with byte-identical authoritative state. Foundation 7 actual-device
Capture24 evidence reproduced both classes with the same inputs/runtime.
Of 615 downloaded raw parts, only six Probe0 irradiance-array faces differ.
The A process contains zero RGB there; B exactly matches the nonzero live source.
Source radiance, prepared/live irradiance/reflection/BRDF, all other array
faces/mips, actual GPU records and submitted CPU world bytes agree.
`Artifacts/Lanes/A/DeviceComparison01.{json,md}` preserves identities,
numeric differences and raw-evidence pins. This is evidence about observed
post-frame device storage, not descriptor internals or every sampling instant.

## SDL scope and unknown mechanism

The inspected vendor header is SDL 3.4.12; the repository gitlink is
`f87239e71e42da91ca317a12eefb82cfbf3393eb`. Official
[texture-copy API documentation](https://wiki.libsdl.org/SDL3/SDL_CopyGPUTextureToTexture)
defines a copy-pass operation on the GPU timeline; the
[blit API](https://wiki.libsdl.org/SDL3/SDL_BlitGPUTexture) records outside a pass
(primary sources accessed 2026-12-03).

Pinned Vulkan source `src/gpu/vulkan/SDL_gpu_vulkan.c:9069-9151` uses
`vkCmdCopyImage`, a defragmentation read lock and both object and allocator
transfer-reference tracking. The old blit route at lines 9321-9445 uses
`vkCmdBlitImage` and tracks texture objects, without the transfer-tracker calls
or lock visible in that function. Both transition the selected subresources and
restore default usage. Lines 2456-2474 describe managed transfer-allocation
references; lines 6075-6115 condition destination cycling on its explicit flag.
The blit function explicitly clears only for CLEAR; **DONT_CARE does not prove a
whole-array clear/discard**. No driver defect, allocation movement or faulty
transition has been established. The exact-copy trial changes multiple SDL-path
properties and cannot identify the underlying vendor/backend mechanism alone.

## Qualification evidence and limits

Actual RX 7900 XT/Vulkan qualification uses the frozen Q01Trial01 closure, built
from integration8 plus the exact recorded two-file patch. Six fresh diagnostic
processes exported 615 raw parts each: all 3,690 parts (34,885,968 bytes) equal
the original source-correct B run. Every prepared/live/source-to-array face/mip,
record and normalized binding graph agrees. Twelve authoritative snapshots equal
the original. All six diagnostic and two ordinary processes produce the same
`c306b791…` image with the unchanged 24-frame policy and 22 identical stable
frames. Four reflection-Off baseline/trial/trial/baseline processes match
`08aef5b3…`. Source/assets/camera/lighting/exposure and all 30 shaders remain
identical. The original A/B failures remain preserved. This establishes a bounded
copy-path correction on the qualified device, not a diagnosis of a vendor bug.

`Q01CopyFixture01` passed four cold device owners through production Prepare:
all live/array faces and mips, unaffected prior slots, warm reuse, source revision
replacement, removal/free-slot reuse, Off/restoration and release after submit
followed by fence completion. The final strengthened test additionally requires
exact copied-slot and array-part counts; its rerun is part of final qualification.
Release may occur while work is pending; the test does not prove the device was
busy at that instant or measure physical driver retirement. Diagnostic fences
perturb the synthetic schedule, which is why the original fresh-process workload
is a separate acceptance fact. Ordinary IBL/probe/cancellation/churn and the full
matched corpus remain separately recorded in the foundation qualification packet.

No shader, lighting quality, reflection disable, warmup increase or broad image
tolerance is a correction. No cross-vendor/backend acceptance or isolated GPU
performance improvement is inferred. Underlying old-blit divergence remains
unidentified below the localized transfer path. See the final Q01 and native
qualification reports for executable hashes, full raw evidence and remaining
hardware coverage.
