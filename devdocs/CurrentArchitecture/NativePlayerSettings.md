---
status: current
owner: standalone-host
last_verified: 2026-11-28
related_code:
  - include/gargantuan/runtime/PlayerSettings.hpp
  - src/host/player/StandalonePlayer.cpp
  - src/render/Renderer.cpp
  - src/services/ApplicationService.cpp
  - src/runtime/ApplicationPresentation.cpp
related_adrs: []
---

# Native player settings candidate

Integration 1 retains the existing typed settings, revision/CAS and private
profile contract. Visual distance demand uses a weak scoped
`PlayerVisualDistanceObservation`: explicit `GetObservedSettings` refreshes that
demand, while ordinary pacing/audio/preferences keep cheap `GetSettings`. The
observation owns neither saved preferences nor renderer resources. Revalidate
creation, expiry, replacement and retirement if either observation or visual
policy changes; this source reconciliation is not a native Studio pairing pass.

The Visual Maturity candidate adds independent local `SurfaceVariation = Off | High`
and `FoliageFiltering = Authored | Off` settings. Defaults are Off and Authored.
Surface High enables bounded two-phase sampling only under High, Ultra or Custom
RenderQuality; lower presets cap it off. Eligibility currently requires opaque
world-projected PBR materials, repeat/mip samplers for every referenced role and
native-sRGB color resources. Terrain uses the same mapping per eligible layer.
This does not introduce an ordinary UV-mesh authoring attribute. No color gains,
new images, render targets or temporal history are involved. The two phases double
eligible map samples; triplanar four-role rock grows from 12 to 24 samples per
active layer. Transition blending can soften contrast and requires scene review.

FoliageFiltering Off independently suppresses optional alpha-coverage mip
preparation and sampling in opaque and shadow paths. Authored retains authored
filter opt-outs and does not override nearest/linear sampler policy. These local
controls never mutate saved material or Lighting state. Their independent
RenderEffectsQuality flags default to false and true, respectively; selecting
RenderQuality Off alone retains authored foliage filtering.

November30 stabilization adds closed `Fog = Authored | Light | Off` to the existing
ApplicationService player settings. The native copied-frame overlay disables
both geometry/sky fog for Off, doubles authored start/end for Light, and leaves
Authored unchanged. It never changes saved Lighting or authoritative state.
Groundwork persists PlayerFog using its existing bounded application preference
CAS path and restores it on application startup. Session kit fog remains a
separately labelled authored override. Fog does not request content or repair LOD
coverage. Native setting validation and immutable overlay restoration are tested;
installed physical appearance and restart remain owner confirmation.

This development implementation extends the standalone lifecycle candidate.
Source inspection, class generation, documentation integrity and the isolated
native settings/cadence test are verified. An installed graphical package and
the affected full Engine tests remain required before production qualification.

## Ownership and creator surface

The native Player host owns `PlayerSettingsRuntime` for the application lifetime.
It passes a borrowed reference into application presentation before bootstrap;
the owner outlives application shutdown. Only current application entry/menu
execution can use the `ApplicationService` settings methods. A gameplay Script,
dedicated Server or authoring graph receives `Unavailable`. No settings Instance
is replicated or serialized into a world. Application/gameplay VMs remain separate.

`GetPlayerSettingsCapabilities()` returns a frozen result with bounded display
information, supported window/presentation modes and explicit capability flags.
`GetPlayerSettings()` returns effective window state, accepted application audio
and frame cap values, and the previous host opportunity's timing. Display IDs
are transient OS identifiers, not persistent hardware identity; re-query them
after restart or monitor changes. No monitor serial, filesystem path or account
information is exposed. Display enumeration is limited to 32 entries.

`SetPlayerSettings(Options)` accepts a partial flat table. Window modes are
`Windowed`, `Borderless` and `Exclusive`. Exclusive resolution must match a
display mode actually offered by SDL. Width and height are window-coordinate
units, independent from drawable pixel dimensions under DPI scaling. Bounds
are 320..16384 by 200..16384. Presentation modes are `VSync`, `Immediate` and
`Mailbox`; unsupported requests return `UnsupportedPresentationMode` before
platform mutation. There is no silent fallback. VSync/SDR is SDL's guaranteed
baseline, and successful configuration survives subsequent renderer resize.

`FrameRateLimit` is zero for no explicit cap or an integer from 15 through 1000.
MasterVolume, MenuMusicVolume, GameplayMusicVolume and EffectsVolume are finite
linear gains in [0,1]. Unknown keys and invalid types fail before any native
change. Native SDL exposes RenderDistance and closed RenderQuality/ShadowQuality
overrides; the latter require supported sampled D32 depth arrays. Other hosts
advertise false unless they implement the same presentation policy. Unsupported
changes fail before native display mutation. No arbitrary renderer configuration
names are accepted.

RenderQuality is High (512 local lights), Medium (128) or Low (32). These are
stable-prefix light budgets plus a shadow-quality ceiling; they make no resolution
scaling, antialiasing or texture-quality claim. Default High with ShadowQuality
Authored preserves authored presentation. Explicit ShadowQuality Low/Medium/High
selects the existing 1/2/4 directional cascade and 512/1024/2048 resolution seams,
with maximum shadow distances 128/256/512, clamped to authored shadow distance.
Low disables local spot shadows. Medium/Low render presets cap an explicit higher
shadow request; EffectiveShadowQuality reports the selected policy. Off disables
legacy, cascade and spot caster passes, binds initialized depth fallbacks and
releases optional directional/local arrays. The baseline legacy allocation remains
owned by the renderer and is not counted as released quality memory.

RenderDistance is zero for the world's default distance or 16..100000 units.
ApplicationDisplay applies the override to its existing copied presentation
frame, retaining the original LastWorldFrame. It clamps far/depth coefficients
and recomputes view-projection while preserving authored lens/off-axis terms and
never extending the authored far plane. Renderer clipping/culling uses that same
displayed camera. It changes no authoritative camera, gameplay query, picking
source graph, logical/physical residency, spatial storage or collision partition. Changing back
to zero restores the authored frame, including during pause. Immutable local-light
copies are reused while source/policy remain unchanged. Quality does not alter
geometry/material publication or per-draw texture projection.

The large-world candidate additionally forwards the accepted requested scalar
from StandalonePlayer to `Engine::SetPlayerVisualDistance` before gameplay steps.
This trusted Main-only host method rejects invalid/nonfinite/out-of-domain calls
without mutation and exposes no Luau entry point or DataModel pointer. Draw
creates a separate demand-camera copy for the owning view's
`UpdateTerrainVisualDensity`: far distance is the minimum of the authored far
plane, a nonzero player request, and an enabled owning-world visual policy's
MaximumDistance. Zero follows the world default, still bounded by authored far.
The authored Camera and published camera remain unchanged. The source/collision
authority and protected movement coverage contracts do not change; a client
preference cannot grant logical source admission.

`GetPlayerSettings()` reports the accepted requested `RenderDistance` separately
from the last completed view's `EffectiveRenderDistance` demand ceiling and
`RenderDistanceMaximum` native policy ceiling (zero means no enabled native
policy). `VisualDistanceAvailable` means an active view was observed.
`VisualDistanceMode` is `Unavailable`, `CameraOnly`, or `NativeVisualDemand`;
the latter identifies an enabled Terrain visual-demand route, not a promise that
all geometry within the ceiling is resident. A no-policy fully resident game
keeps camera-only behavior. Paused sessions retain the last completed view
observation; retirement/menu return clears it without discarding the preference.

`VisualTerrainDiagnosticsAvailable` comes from the native source visual facility's
availability snapshot. Separate `VisualTargets`, `VisualReadyTargets`,
`VisualLeaves`, `VisualJobs`, `VisualBytes`, `VisualFailures`,
`VisualCapacityLimited` and `VisualPreparationUnsupported` copy actual bounded
coordinator observations. Ready counts published nonempty mesh targets; explicit
air can resolve without increasing it. Neither Ready/Targets nor a configured
ceiling measures complete requested-radius coverage. These observational fields
are read-only output and are rejected as setting input; applying a settings value
cannot forge them. Existing application preferences persist only chosen requested
settings, with no new store or service.

Focused source tests cover request/policy/authored bounds, copied camera identity,
float rounding, diagnostic separation and session reset. Native execution and
installed graphical/game acceptance of this distance-demand integration remain
separate qualification requirements.

Window changes are asynchronous on some platforms. A successful request means
accepted, not displayed. `Pending` compares the requested transition with the
effective native state; a denied transition can remain pending. The creator
should re-query and offer a timeout/revert UI. Native failures can occur after
part of a multi-field request has taken effect. Failure replies include
`Effective`, and unaccepted profile/cap values retain their last valid state.
The host never opens a modal error dialog. Calls after closing return WrongState.

Accepted settings are application lifetime state. Persist selected fields with
the bounded application-profile preferences API and apply them during bootstrap.
Do not write them into authoritative world DataStores or the installation tree.

### World antialiasing candidate

The large-world candidate adds closed `Antialiasing` choices `Off` (default) and
`FXAA`. `Antialiasing` capability is true only for the SDL HDR scene/resolve path.
Headless and non-HDR paths do not advertise it; requesting FXAA there returns
UnsupportedSetting before display mutation. The disabled option remains valid.
`EffectiveAntialiasing` comes from the renderer provider's applied graphics state,
separately from the accepted requested setting. Accepted settings may precede the
next host graphics application. This is not a presented-frame acknowledgement.
Provider capability loss reports effective Off while retaining the accepted
request; it must not claim that an unsupported path rendered AA.

The shader performs bounded FXAA-style local contrast, edge orientation,
four-step endpoint searches in each direction and subpixel filtering. It samples
only world scene color before GUI composition. Individual HDR samples are tone
mapped and perceptually encoded before interpolation, then decoded if the output
target performs sRGB encoding. No extra target/history/pipeline or texture is
allocated for this initial prototype. Worst-case work is45HDR texel reads plus
tone mapping/encoding per filtered pixel, versus the unchanged single fetch when
Off. This deliberate arithmetic cost needs actual GPU qualification; it is not
advertised as free or an exact NVIDIA preset. Temporal stabilization and absence
of vegetation shimmer are not claimed. MSAA and TAA alternatives and the required
quality/cost checks are recorded in the campaign validation note.

Persist the closed requested option using existing bounded application scalar
preferences; do not persist transient effective state. Groundwork's isolated
menu needs to add the option to its existing settings/preference allowlist.

## Simulation and presentation

`PlayerSimulationCadence` advances gameplay on a pause-aware 60Hz timeline,
independent of presentation count. Each host opportunity consumes at most four
due ticks, retaining remaining time for later opportunities. The Engine's
injected native clock advances with those ticks; render rate cannot multiply
gameplay time. Handshake ticks have their own 60Hz wall deadline, preventing an
uncapped title loop from immediately consuming its authentication timeout.
The gameplay timeline is held throughout provider/content/bootstrap preparation
and released at activation. Loading duration cannot accumulate gameplay ticks.

Every intermediate gameplay publication is consumed in order. The renderer's
native `Draw(Publication, Present)` overload applies projection/resources even
when `Present` is false, then skips command-buffer/presentation work. This keeps
structural deltas, assets, UI and removal history intact at caps below simulation
rate. The final publication alone can request a swapchain image. Application
texture deltas are appended once per opportunity, not once per catch-up tick.

Uncapped VSync uses the swapchain's blocking acquisition, without an additional
hardcoded 16,667us sleep. Immediate/Mailbox support uncapped presentation where
the device advertises it. Explicit caps wake for whichever comes first: a due
presentation or simulation opportunity. No-device operation retains a bounded
60Hz host cadence. Physics never reads the configured presentation cap.
Capped presentation advances an absolute deadline and skips missed opportunities;
menu callback and layout work does not accumulate in every requested interval.

Timing distinguishes host interval, CPU work excluding swapchain acquisition,
simulation work, swapchain acquisition wait, explicit pacing wait, and consumed
simulation steps. A swapchain acquisition measurement is CPU elapsed wait,
not GPU rendering duration. `GpuMeasurementAvailable` remains false. These are
per-opportunity diagnostics, so a low render cap can show more host opportunities
than submitted frames. Foreground refresh-rate measurements remain a separate
qualification gate.

## Audio

`ApplicationPresentation` attaches the existing concrete `AudioMixService`
before running its entry Script. The service is still abstract to creators;
ordinary scripts cannot instantiate it. Application and gameplay have separate
AudioRuntime/mixer lifetimes, sharing only the host's audio output. A headless
application still exposes valid semantic mix controls without claiming a device.

Profile master/music/effects factors multiply the graph-local mix at the bounded
PCM mixer boundary. They preserve creator-authored category gain/mute values,
existing gain ramps and the distinction between held gameplay audio and running
menu audio. MenuMusicVolume affects Music-category application Sounds;
GameplayMusicVolume affects Music-category gameplay Sounds. EffectsVolume
affects Effects-category Sounds in both graphs. UI/Ambience use master and their
existing graph-local category controls. This adds no new category or wire value.

## Verification

`tests/PlayerSettingsTests.cpp` checks invalid/nonfinite values, unsupported
provider outcomes, accepted-state retention, independent cap/VSync selection,
absent-provider reporting, pause and equal simulation progression with 15, 30
and 144 presentation opportunities per second. GUI Foundation covers concrete
application mixer access during bootstrap. The standalone native graphics overlay
test passes immutable-source/restoration, cached light budgets, preset ceilings
and exact near/far clip mapping while preserving off-axis lens terms. Renderer
Depth additionally checks zero legacy/cascade/spot passes under Off and successful
shadow resumption. Audio Foundation checks actual mixed PCM gain composition.
Those affected Engine suites, installed display changes,
physical audio output and foreground pacing still require the candidate binary.
The [installed public audio fixture](../../tests/StandalonePackageAudio.md) routes
actual SDL disk PCM from Music-category menu/gameplay Sounds. Its eight bounded
stages measure separate music gain, master silence, relative .5/.25 amplitude
and retained gains through pause/resume/retirement. Public settings assignments
alone cannot pass; the candidate must execute the PCM gate. It measures no
physical speaker output.

The [installed settings fixture](../../tests/StandalonePlayerSettings.md) stages
an ordinary relocated package and uses only public application/gameplay APIs.
Its graphical path checks supported native mode transitions, bounded effective
settling, quality/distance/gain state, caps versus 60Hz simulation, and explicit
preference persistence across replacements and two process launches. Headless
execution independently checks honest display unavailability. Graphical work is
restricted to an owner-selected private worker desktop; source authoring and
syntax checks do not establish execution. The public timing surface has no
presented-frame counter, so that fixture records host opportunities and consumed
simulation ticks without claiming measured display FPS, GPU time or physical
audio/latency qualification.
Explicit `stage --private-desktop` coverage omits Exclusive requests on a
non-input desktop and records Exclusive as NotMeasured with its advertised
capability. Default staging still requires advertised Exclusive transitions and
return to settle. Mode enumeration advertises platform availability; the OS can
deny a specific request, which remains an explicit native failure. Non-input
desktop coverage establishes no foreground fullscreen result.
