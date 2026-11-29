---
status: current
date: 2026-08-29
owner: runtime-audio
related_code:
  - assets/classes/Sound.luau
  - assets/services/AudioMixService.luau
  - include/gargantuan/audio/AudioBackend.hpp
  - include/gargantuan/audio/AudioRuntime.hpp
  - include/gargantuan/classes/Sound.hpp
  - src/assets/AssetImporter.cpp
  - src/audio/AudioRuntime.cpp
  - src/audio/SdlAudioBackend.cpp
  - src/services/AudioMixService.cpp
  - src/runtime/SemanticSpatialResolver.cpp
  - tests/AudioFoundationTests.cpp
  - tests/AudioFoundationBenchmark.cpp
---

# Audio Foundation 1

## Public Sound API

`Sound` is a constructible schema-backed `Instance`; audio files remain assets
owned by the one public `AssetService`. Foundation 8 adds `AudioMixService`
for local presentation controls.

The authored properties are:

| Property | Foundation 1 contract |
| --- | --- |
| `SoundId : string` | Empty or strict `asset://`/`builtin://` reference with the `AssetReference:Audio` editor hint. Playback accepts only a resolved Audio-kind asset. |
| `Volume : number` | Finite linear gain in `[0, 1]`; default `1`. |
| `MixCategory : Enum.SoundMixCategory` | `Effects`, `UI`, `Ambience`, or `Music`; default `Effects`. |
| `PlaybackSpeed : number` | Finite simple-rate multiplier in `[0.25, 4]`; default `1`. Speed and pitch change together. |
| `Looped : boolean` | Wraps at the canonical frame boundary without queue growth. |
| `RollOffMinDistance : number` | Finite nonnegative full-gain distance; default `10`. It must remain below max. |
| `RollOffMaxDistance : number` | Finite silent distance in `(min, 100000]`; default `100`. |

`TimePosition` is a transient, noneditable runtime number in `[0, 30]`. A
script may read it or set it to seek; it is deliberately neither serialized nor
replicated. `PlaybackState` is the read-only `SoundPlaybackState` enum with
exact values `Stopped`, `Playing`, and `Paused`. It is the semantic authority;
an SDL stream or device state never becomes gameplay state.

`Play()` admits one voice starting at the current `TimePosition`. Calling it
again on the same Sound replaces/restarts that voice from zero. `Pause()` keeps
the position, `Resume()` continues a paused voice, and `Stop()` releases it and
resets the position to zero. Changing `SoundId` while active restarts from zero;
changing `TimePosition` seeks on the next runtime reconciliation. Natural
non-looped completion stops, resets the position, and fires `Ended` exactly
once. Stop, destruction, device failure, missing assets, and voice rejection do
not masquerade as natural completion.

## AssetService Audio kind and importer

`AssetKind::Audio` has stable wire value `4`, after Image `0`, Mesh `1`, Font
`2`, and Material `3`. The existing importer registry owns the private WAV
importer and the existing catalog, reimport, integrity, persistence, reference
safety, metadata, and package paths apply unchanged. `ResolveAudio` returns an
engine-owned immutable resource, never a decoder or backend handle.

Foundation 1 accepts RIFF/WAVE with one PCM `fmt ` chunk and one `data` chunk:

- little-endian integer PCM format 1;
- 16-bit samples;
- mono or stereo;
- sample rates from 8 kHz through 48 kHz;
- nonempty, frame-aligned sample data.

WAV was selected because it needs no new media framework or runtime decoder and
keeps packaging and security behavior explicit. OGG Vorbis, MP3, and streaming
decode are deferred.

## Canonical artifact and bounds

Audio requires canonical artifact version 2. Its self-contained payload is the
artifact magic/version/kind followed by sample rate, channel count, frame count,
and little-endian interleaved PCM16. Source WAV files are not needed at runtime.
Content hashes cover metadata and PCM bytes.

Foundation 1 intentionally chooses bounded resident decode, not an unbounded
all-audio policy. One clip is limited to 30 seconds, 1,440,000 frames, two
channels, and 5,760,000 decoded PCM bytes. The common 8 MiB source bound still
applies, and the WAV chunk table is limited to 128 entries. The importer checks
RIFF length, chunk padding, duplicate required chunks, format/byte/block rates,
sample-rate/channel/bit-depth support, frame multiplication, decoded size, and
duration before allocating the PCM vector. Empty/truncated/trailing/impossible
layouts fail before publication. External URLs and nested formats do not exist.

Short SFX and bounded music cues can therefore be resident. Long music and
incremental decode are explicit Foundation 2 work rather than silently decoding
multi-hour input into memory.

## Backend boundary and runtime ownership

The private ownership chain is:

```text
Sound authored/runtime semantics
    -> AudioRuntime (main runtime thread, voices/listener/mixer/residency)
    -> IAudioBackend (stereo float frames and queue metrics only)
    -> SdlAudioBackend (SDL device stream)
```

Public schema and `Sound` headers contain no SDL types, device IDs, channels,
streams, or backend pointers. `IAudioBackend` deals only in availability,
sample rate, queued frames, interleaved float submission, clear/shutdown,
diagnostics, and bounded metrics. Tests inject a deterministic fake backend.

`AudioRuntime` owns weak Sound identities, at most one voice per Sound, immutable
canonical resources, the fixed 256-frame stereo mix block, a pre-reserved
completion list, and backend lifetime. Every Engine binds Sound descendants to
that runtime. The semantic/runtime thread resolves assets, admits voices,
updates positions, mixes, and marshals `Ended` by directly finishing the Sound
after a block. Destroyed Sounds and destroyed spatial ancestors are observed
before use.

The SDL implementation uses SDL 3.4's push-stream API. Gargantuan registers no
audio callback: the runtime thread mixes bounded blocks and
`SDL_PutAudioStreamData` copies them into SDL's stream; SDL's device thread only
drains SDL-owned data. Consequently no audio callback can call Luau, inspect the
DataModel, read files, decode, acquire engine mutexes, allocate engine objects,
or log. Shutdown first stops semantic voices, clears the stream, destroys it,
and then releases the SDL audio subsystem reference.

## Listener, positioning, attenuation, and pan

The one gameplay listener is the current runtime `Workspace.CurrentCamera`
transform. Standalone and Studio Play use the runtime camera. Edit-mode/editor
camera preview is not implemented and cannot leak into Play.

A Sound is positional only when the shared semantic spatial resolver finds an
`Attachment` chain anchored by a `BasePart`. Ordinary Attachment CFrames retain
their static composition. A `JointPath`-bound Attachment beneath a skinned
MeshPart instead resolves the current renderer-independent joint model pose,
owner CFrame/Size, and local offset as defined by [Animation Foundation 2B](AnimationFoundation2SemanticAnchors.md).
A Sound directly under a BasePart is at that part's world position. Sounds
under folders, GUI, the DataModel, or any other non-spatial chain are 2D and
retain source stereo. There is no redundant `Sound.Position`, per-frame
`Sound.Position` mutation, or Animator logic in AudioRuntime.

The runtime thread resolves the latest semantic source position while producing
its fixed copied mix block. SDL's device side still drains only SDL-owned float
samples and never touches Animator, Attachment, the DataModel, or animation
locks. Paused animation freezes the source; resume, owner movement, binding
changes, bind-pose fallback, and Animator destruction all follow the same
resolver automatically. Headless/no-device execution can still prove the
semantic source transform without audible hardware.

Positional stereo clips are downmixed to mono before panning. Distance gain is
the deterministic linear curve:

```text
distance <= min: 1
distance >= max: 0
otherwise:       1 - (distance - min) / (max - min)
```

The normalized listener-space right component produces `[-1, 1]` pan. Equal-
power cosine/sine gains map that pan to stereo, then distance and Volume are
applied. This is ordinary desktop stereo positioning, not HRTF, binaural audio,
occlusion, or environmental acoustics.

## Mixing, looping, speed, and voice limits

The mixer output is 48 kHz, stereo float. Mono duplicates into stereo for 2D;
stereo 2D preserves channels. Linear interpolation resamples canonical PCM at
`sourceRate / outputRate * PlaybackSpeed`, so playback speed changes pitch.
Final accumulation clamps to `[-1, 1]`.

Looping wraps the fractional frame position with `fmod` at the clip frame count.
The normal backend target is 1,024 frames, in fixed 256-frame mix blocks. The
runtime observes monotonic pump intervals and retains a decaying upper envelope
with 25% headroom when slower presentation opportunities need more buffered
audio. The queue stays below 8,192 frames (about 171 ms at 48 kHz), and a pump
submits at most 32 blocks. Idle and held transitions reset the cadence estimate.
This keeps low frame caps from starving a 21 ms queue without unbounded catch-up
or moving DataModel reads onto the device callback. Already queued samples can
delay audible gain changes by that bounded queue; physical output latency is
not established by the rendered PCM tests.

There are exactly 256 simultaneous admitted voices per AudioRuntime. Admission
is deterministic by Sound `ObjectId` reconciliation order. At the limit the
newest request is rejected, its Sound returns to Stopped/position zero, and one
bounded diagnostic is emitted per Sound/code. Foundation 1 has no speculative
priority property or stealing heuristic.

### Local master and category mix

`AudioMixService` is a native service attached by Engine to an offline or
network-client runtime DataModel, including headless modes and the isolated
Studio Play world. Local client scripts use `game:GetService("AudioMixService")`
to set master and category gain and mute. Main-only native access requires an
attached runtime and the relevant read or mutate capability. Trusted Core and
Client domains can use the controls. A dedicated server or authoring world has
no attached mixer and ordinary service discovery cannot create one.

The standalone application's separate AudioRuntime is attached to its concrete
AudioMixService before entry bootstrap, so menu code can discover the service
before playing authored Sounds. Application profile music gains distinguish
menu and gameplay at the PCM boundary; see
[native player settings](NativePlayerSettings.md). The
[installed audio fixture](../../tests/StandalonePackageAudio.md) measures those
public controls with actual SDL disk output and preserves pause/resume/retire
source-isolation checks. Its source does not establish executed qualification.

Master and category gains accept finite numbers in `[0, 1]`. Gains start at
`1` and mute flags start at `false`. A mute flag suppresses the effective gain
while retaining the configured value for unmute. Each voice multiplies its own
Volume by effective master and category gains while retaining the same
positional attenuation, pan, and final clamp. AudioRuntime reads a fixed array
of effective gains once per step. A gain change ramps from its previous value
to the target across one newly mixed 256-frame block for voices that have
already mixed audio. New voices start at the current target gain, so a sound
played after mute contributes no opening audio. Already queued frames
play out under the bounded backend queue. Muted voices keep advancing on the
existing playback clock and fire natural `Ended` normally when a device is
available. Gain changes add no voice, queue, asset decoding, or work on the
device thread.

Mix preferences are private to one attached runtime session. Gain and mute
changes produce no DataModel revision, journal or network update. Teardown
detaches the service before retiring voices, clears its settings and makes a
retained handle inactive. The next runtime gets unity defaults. Headless
clients can configure local preferences without initializing SDL audio.

## Device failure and headless behavior

`EngineProviderConfiguration.AudioEnabled` defaults false. Headless players,
CTest, servers, and direct PlaySession tests do not initialize SDL audio; Sound
Instances still deserialize and their methods remain safe. A requested play on
an unavailable provider returns the Sound to Stopped with a bounded diagnostic.

Graphical standalone/player hosts enable the SDL backend. The production
EditorHost enables it only for its isolated runtime Play clone; authoring/edit
mode never opens an audio device. SDL initialization failure, no default device,
queue-query failure, and submission/device loss all fail open: gameplay keeps
running, voices are stopped, and repeat diagnostics are bounded. The runtime
never throws through the game loop for device availability.

## Persistence, packaging, and Studio

Authored Sound properties serialize through schema version 1; runtime state and
`TimePosition` do not. The saved and replicated `MixCategory` enum selects how
each local mixer routes the Sound. Existing projects without a saved category
keep the `Effects` default. Authored JSON, GAS, and structural snapshots omit
the local mixer and its descendants. The frozen schema exposes the mix methods
without providing a construction factory for authored or replicated nodes.
The shared JSON and
GAS graph loader restores both saved rolloff distances through the reflected Sound setters in an order that preserves
`min < max` even when the saved range lies outside the construction defaults.
Invalid pairs fail graph admission. Where a file omits either field, the omitted
distance keeps its construction default and the supplied field is validated against
it. Studio Play receives the exact authoring snapshot and
asset snapshot, but creates independent Sound objects and voices. Stop destroys
the AudioRuntime before the runtime world, so no voice crosses sessions and all
authoring Sounds/properties remain unchanged.

Audio artifacts use the generic AssetService capture/write/load pipeline and
the generic PackageBuilder asset manifest. Packages contain `.gasset` PCM data,
not source WAV paths. The existing SDL runtime distribution already contains
the selected backend. FirstCompleteGame's package smoke now carries and validates
its Audio catalog/artifact after relocation.

Studio needs no audio panel. The generic schema Insert Object path discovers
Sound and the inspector edits its authored fields including the mix category.
`AssetReference:Audio` filters the common picker to Audio. The common import dialog admits `.wav`; the
catalog, reimport, delete, save/reopen, Play, and diagnostics stay generic.

## Performance and validation

`gargantuan_audio_foundation_benchmark` measures WAV decode, AssetService
resolve, Play-to-first-software-submission latency, wall/mixer CPU, ordinary
heap allocations, admitted/rejected voices, submitted frames, and queue-empty
observations. Cases cover 1, 32, 128, and 257 requests, 32 moving positional
voices, short looping SFX, and the maximum resident clip. Queue-empty metrics
are software-side observations, not fabricated hardware/audible latency.
Foundation 8 adds `AudioReconcile` and `AudioMix` to opt-in runtime work
captures for admission and block-mixing costs.

The 2026-08-26 Windows Release baseline decoded the maximum clip in 46.072 ms
and resolved it 100,000 times in 17.088 ms. Across 500 mixer steps, measured
mixer CPU was 3.564 ms for one voice, 93.046 ms for 32, 372.267 ms for 128,
and 741.908 ms for the capped 256 admissions from 257 requests. The 32-voice
moving-positional and looping-SFX cases measured 98.432 ms and 91.908 ms.
Play-to-first-software-submission ranged from 15 us for one voice to 1.862 ms
at limit stress. These are reproducible software observations on the test host,
not guarantees about device or audible latency.

The functional gate covers valid/automatic WAV import, malformed and oversize
rejection, canonical save/reopen, property validation, 2D stereo, volume,
speed, play/pause/resume/stop/seek, looping, `Ended`, attenuation/pan, moving
Part and Attachment anchors, missing/reimported/deleted assets, Sound/parent
destruction, 256-voice admission, device unavailable/loss, repeated lifecycle,
and shutdown. Animation Foundation 2B additionally inspects a copied backend
mix and proves that pan changes with the same animated Attachment used by
Interaction, without per-pose allocation. FirstCompleteGame adds three
positional pickup cues, one quiet looping joint-bound cue, and one 2D
round-completion cue without making gameplay depend on hearing them.
The mix regression checks native and Luau argument bounds, authority and
session isolation, unity and adjusted PCM, mute and completion, and authored
category persistence and structural snapshot selection.

## Explicit deferrals

Audio currently omits OGG/MP3, streaming and long-form music,
pitch-preserving time stretch, overlapping voices from one Sound, priorities or
voice stealing, custom mixer groups or routing graphs, advanced HRTF, Doppler,
occlusion, reverb, environmental acoustics, DSP graphs, microphone input, voice
chat, capture, procedural synthesis, HTTP/radio, editor preview, or a music
timeline. Bounded streaming decode and buffering, evidence-based voice priority,
device hotplug and higher-quality spatialization remain future work.
