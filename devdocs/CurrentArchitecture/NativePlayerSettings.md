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

RenderDistance is zero to preserve the authored camera or 16..100000 units.
ApplicationDisplay applies the override to its existing copied presentation
frame, retaining the original LastWorldFrame. It clamps far/depth coefficients
and recomputes view-projection while preserving authored lens/off-axis terms and
never extending the authored far plane. Renderer clipping/culling uses that same
displayed camera. It changes no authoritative camera, gameplay query, picking
source graph, residency, spatial storage or collision partition. Changing back
to zero restores the authored frame, including during pause. Immutable local-light
copies are reused while source/policy remain unchanged. Quality does not alter
geometry/material publication or per-draw texture projection.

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
