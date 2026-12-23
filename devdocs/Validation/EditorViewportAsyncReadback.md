# EditorViewport asynchronous readback — Foundation 7

Status: qualified within the recorded native/host scope, 2026-12-04. See the
[Foundation 7 qualification record](RenderingFoundation7Qualification.md).
No current Studio/LUI display-latency acceptance is implied.

The current ownership contract is in
[EditorViewport presentation](../CurrentArchitecture/EditorViewportPresentation2.md#foundation-7-asynchronous-engine-readback-2026-12-03).
Foundation 6 runtime/evidence remains frozen. All native/GPU jobs are scheduled
by the Foundation 7 integration owner; this lane does not run a parallel build.

## EditorHost scheduling candidate

The December 22 Windows development comparison below isolates the
scheduling change. The public integration needs its own qualification.
See the [owner loop contract](../CurrentArchitecture/EditorViewportPresentation2.md#owner-loop-and-frame-identity).
The original Foundation 7 measurements below keep their own pins.

### Reproduce the owner checks

Use the Windows x64 worker with a disposable project and Play root. The
matched builds used Release, MSVC, Ninja, local SQLite on and GNS off.
Keep work tracing off for comparisons. From a configured build, run
the `gargantuan_editor_host_schedule` and `gargantuan_foundation` CTests,
then run the following from the source root with the built Engine and its
adjacent runtime and shaders. Use a new output name for each run.

```powershell
python -B tests/EditorHostLoopChecks.py "$Control/gargantuan.exe" Control.json --control
python -B tests/EditorHostLoopChecks.py "$Candidate/gargantuan.exe" Candidate.json
& "$Candidate/gargantuan_editor_viewport_smoke.exe"
& "$Candidate/gargantuan_editor_viewport_smoke.exe" --async-readback
& "$Candidate/gargantuan_editor_viewport_smoke.exe" --mesh-resync
& "$Candidate/gargantuan_editor_viewport_smoke.exe" --viewport-workloads
& "$Candidate/gargantuan_editor_viewport_smoke.exe" --require-hdr
& "$Candidate/gargantuan_editor_viewport_presentation_benchmark.exe" --async 10 832 468 60
& "$Candidate/gargantuan_temporal_viewport_lifecycle_tests.exe"
```

The control flag records the old failure. It must be absent on the
acceptance run. The probe uses a generated application whose entry script
calls Quit. It checks exact Play identity through Stop and requires progress
on both sides of an open-mailbox transition. For the pipe test it adds
JSON whitespace to a cheap `GetPlaySessionState` request. Time includes
the local client, both pipe transfers, parsing, dispatch and reply.

| Check | Control | Candidate |
| --- | ---: | ---: |
| Retained process CPU in 750 ms, median of three fresh process launches | 750 ms | 0 ms |
| Process CPU before Play and after explicit Stop, same statistic | 0 ms | 0 ms |
| New Edit images in one 750 ms retained interval, 640 × 360 at 60 Hz | 46 | 0 |
| Explicit capture before Stop | Edit | `PlaySessionExited` |
| Median round trip for 256 bytes, 250 requests | 0.065 ms | 0.059 ms |
| Median round trip for 64 KiB, 32 requests | 3.52 ms | 0.67 ms |
| Median round trip at 1 MiB, eight requests | 55.72 ms | 10.43 ms |
| Median denial at 1 MiB plus one byte, four requests | 51.91 ms | 5.73 ms |

The reader constructs one stream sentry per line. This avoids a tied
output flush for every byte without raising the request limit. A valid
request succeeded after every denial series. Both processes returned
failure on a broken reply pipe while input was still open. The CPU
counter has finite resolution. A zero sample does not certify zero work.
The transfer fixture cannot predict whole-project import or save time.

### Scope

The standalone clock test uses supplied times and requires no display.
The process test exercises retained Play, explicit Stop, pipe limits and
shutdown. These checks do not measure Studio input-to-screen latency.

## Focused controls

`gargantuan_editor_viewport_smoke --async-readback` exercises three occupied
slots, eight subsequent mesh/texture revisions under withheld completion polling,
unchanged native upload/transfer-allocation counters while the CPU projection
consumes those revisions, required full-resync recovery, newest-completed
selection, exact pixels against explicit capture with two independent GUI
ViewportFrame cameras, cancellation across three successive resize generations,
fixed staging limits, a recording abort, recovery, and destruction while a fence
is still owned. The initially busy native fences drain through bounded polling;
then fresh full state is compared against a fresh renderer and must visibly
differ from the pre-gap textured GUI image. Later deliberate explicit captures
serve as deterministic GPU barriers; they are counted separately and are never called by routine
presentation. Its one `[Renderer:AsyncReadback]` row records counters and host
durations, including those deliberate waits.

The existing Foundation test target has a delayed three-slot CPU source. It
checks that no incomplete image is published, busy frames still apply their
publication, delayed completion retains its submission camera/source revisions,
and old-size, stopped, replaced-transport and former-GUI-epoch completions cannot
be republished. Twelve camera moves while completions are pending include reused
and advanced revisions: image delivery continues without cancellation growth,
and the retired ray's displayed receipt rejects picking. A delayed authored GUI
size edit checks that old and new images retain their own immutable layouts.
A full native ring while Play produces three ordered deltas checks that all
three reach the CPU projection, none becomes a native image, and the first
resumed native state is one fresh full publication. The Edit control checks that
busy frames do not repeatedly request full extraction before capacity returns.
Existing synchronous injected-source tests retain coverage of
all ordered Play deltas, Play/Edit transitions, GUI layout picking, stable
ObjectIds, failures and generation negotiation. The CPU fixture does not claim
SDL fence or device-loss coverage.

Run the existing explicit capture, viewport composition, GUI, shadow, occlusion,
material and publication checks after integration. Include normal native Play
with a moving camera, resize while Play runs, stop/restart, transport close/open,
and process disconnect. Injected recording abort tests cancellation before
submission; it is not proof of physical device removal handling.

## Measurement plan and limits

The default `gargantuan_editor_viewport_presentation_benchmark Seconds` remains
the historical empty-publication synchronous-capture sweep. Added targeted modes
are `--async Seconds Width Height TargetFps` and `--sync Seconds Width Height TargetFps`
(zero FPS means uncapped). Async output is labeled `NativeAsyncReadbackOnly` and
reports submission/poll/extraction/image-age distributions and fixed-ring counters.
It uses empty full publications and measures no IPC, Play, actual scene, Studio
consumer or compositor. Warmup and drain use fence polls, not explicit waits.

Measure actual owner-request/Play-step delay, source/consumer cadence, mailbox
consumer age and drop counts in a separate native EditorHost workload on the same
adapter/camera/scene before/after. Avoid using synchronous screenshot throughput
as asynchronous owner cadence. Include static, continuous camera motion, changing
geometry and GUI secondary-view cases at 720p/1080p/4K, plus slow-consumer and
resize stress. The query-only `[Renderer:Readback]` trace is available through the
existing `GARGANTUAN_RENDER_AUDIT_DIAGNOSTICS=1` environment flag without changing
wire results. `LastImageAgeUs` is the age since native recording of the last image
extracted from the native queue, not Studio display age.

Read C++ `GetReadbackMetrics()` during native lifecycle workloads. Routine-only
segments must have zero `SynchronousWaits` delta, pending/peak at most three,
and stable staging after warmup. Owned transfer storage is at most four accepted
viewport BGRA payloads when explicit capture is also used (three when it is not).
Cancelled slots may remain occupied until their fences complete. Confirm that
they drain after polling and that a stalled consumer cannot allocate slots.
The withheld-poll fixture establishes native-application gating while slots are
owned; it does not simulate a physically hung GPU. A driver hang can still
prevent fence completion, and device-loss/teardown behavior is not newly
certified. Readback staging bounds must not be presented as all in-flight upload
or driver-memory bounds.
Report latency/age distributions and busiest pending/oldest age, not just mean
submission time. Report resize and destruction separately: shutdown/recovery
retains an explicit device-idle retirement boundary.

Fence polls and extraction elapsed clocks measure host observation. They exclude
Studio composition/display and do not isolate GPU execution. Staging counters
exclude render targets, SDL deferred target backing, caches, CPU vector capacity
and the unchanged maximum-sized shared-memory mailbox. One adapter cannot
certify all SDL GPU backends or device-loss behavior.

## SDL API basis

The pinned SDL API supports these primitives (available since SDL 3.2.0; reviewed
2026-12-03). Primary API references:

- [SDL_QueryGPUFence](https://wiki.libsdl.org/SDL3/SDL_QueryGPUFence) reports
  signaled status without a fence wait.
- [SDL_MapGPUTransferBuffer](https://wiki.libsdl.org/SDL3/SDL_MapGPUTransferBuffer)
  exposes driver-owned transfer memory. This implementation maps after fence
  completion, copies it, and unmaps before reuse.
- [SDL_ReleaseGPUTexture](https://wiki.libsdl.org/SDL3/SDL_ReleaseGPUTexture) and
  [SDL_ReleaseGPUTransferBuffer](https://wiki.libsdl.org/SDL3/SDL_ReleaseGPUTransferBuffer)
  release resources when safe. Released targets are never referenced again by
  Engine; submitted slot buffers/fences are retained explicitly until completion.

## Studio compatibility source evidence

Read-only source verified at Studio
`048a7b3daee782fbd6deeb9d4cc761e0a2a669b5`, independently of the Engine candidate:

- `experiments/LuiStudio/Host/NativeFrames.cs:101`, `Accepts`, gates lifetime,
  dimensions, attachment and mailbox generation, allowing older-camera images.
- `experiments/LuiStudio/Host/StudioBinding.cs:528`, `AcceptsFrame`, and `:295`,
  `PublishFrame`, retain connection/visibility and exact frame handoff (verified
  by the Studio owner; read-only coordination, no source change here).
- `experiments/LuiStudio/App/Src/ViewportPresenter.luau:86` retains the exact
  presentation lease after size/attachment checks and hands it to interaction.
- `experiments/LuiStudio/App/Src/ViewportInteraction.luau:179`, `PresentedPixel`,
  denies mismatched camera revisions; `:275` gates camera-ready interaction on
  the current acknowledged camera. Engine additionally withholds old-epoch 3D
  receipts, protecting reused revisions with changed rays.

These are compatibility source facts, not current end-to-end LUI latency proof.
No Studio, LUI, mailbox schema or wire command change is required.

## Explicit radiance cost correction (A-03)

The common native recorder can omit the SDR color download for `CaptureRadiance`.
It still runs the actual production passes, commits only successful submission,
then submits the HDR/depth copy in order and performs one explicit fence wait.
The existing radiance regression checks exact exposure-independent HDR values,
depth clear/surface values and SDR rejection. It additionally requires zero
`ColorDownloadBytes`, no SDR slot staging, and one wait per radiance query.
The corrected native radiance controls passed, including exact HDR/depth retries
after five private injected setup failures and zero discarded SDR downloads.
The explicit slot now retains a submitted fence until completion is proven; see
[explicit capture recovery](../CurrentArchitecture/RenderingFoundation7ExplicitCaptureRecovery.md).

## Integration qualification corrections

`IntegrationFoundation01` failed the new delayed GUI layout assertion. Source
inspection found that its Size mutation supplied declaring-property identity
without the required TextButton class identity/version, which EditorHost rejects
as an incomplete semantic request. The fixture ignored that rejection and captured
the old width twice. The correction sends all schema identity fields, requires
mutation success, retains exact displayed widths 8.0/3.2, and checks each receipt's
captured authoritative revision. Failure-only receipt values support diagnosis.
This is a fixture correction; production layout or stale-frame rules do not change.
The corrected Foundation/GUI assertion and subsequent composed native suite pass.

The explicit radiance recorder also sets a default-false `PreserveSceneDepth`
context bit. Only that main depth attachment selects STORE; ordinary presentation
retains DONT_CARE. Radiance subsequently downloads this attachment, so discarding
it had no valid API guarantee even if a device happened to retain its values.
The existing radiance clear/surface-depth checks remain the native verification.
The [SDL store-operation contract](https://wiki.libsdl.org/SDL3/SDL_GPUStoreOp)
and [depth target contract](https://wiki.libsdl.org/SDL3/SDL_GPUDepthStencilTargetInfo)
specify this distinction (primary API references reviewed 2026-12-03). This
correction does not diagnose the separate Q-01 IBL repeatability mechanism.

## Actual host result

Eight bounded WoodlandLighting ABBA runs at 720p and 4K passed the unchanged
15-second Edit/Play resource-readiness gates, camera/resize/stop phases and source
integrity checks. The final full-resync mesh correction is required for this
result; the original candidate's Play preparation timeout remains in the evidence.
Routine observed frames report zero synchronous readback-wait time.

Exact Edit command-to-observed-mailbox median-of-run medians worsened from
30.745 to 58.439ms at 720p and 74.015 to 94.840ms at 4K. Resize observations
improved from 128.132 to 64.703ms and 198.214 to 112.932ms respectively. Request
RTT populations include setup/readiness/timed work. Of 238 Edit requests, 237
matching images were observed; the final 4K request had only 91.364ms of
observation before shutdown and is censored, not proven dropped or superseded.
Consumer polling misses producer frames. These measurements establish bounded
liveness and removal of a routine fence barrier, not universal interaction gains,
display FPS, isolated owner blocking or true Play input-to-visible-pose latency.
