---
status: current
owner: runtime
related_code:
  - src/services/TweenService.cpp
  - src/classes/Tween.cpp
  - include/gargantuan/math/Interpolation.hpp
  - src/classes/Script.cpp
  - assets/services/TweenService.luau
---

# Native property tween foundation

## Accepted source and reused mechanisms

The existing lazy per-ScriptEngine runtime, engine frame phase, shared userdata,
ObjectRegistry, frozen descriptors, checked property mutation, Script execution
generation and native/Luau signals remain the owners. No thread, independent
clock, reactive dependency graph, wire format or package format is added.
The independent easing implementation and all licensing notices remain unchanged;
[provenance](IndependentEasingProvenance.md) distinguishes historical imports.

## API and playback

`game:GetService("TweenService"):Create(Target, Info, Goals)` returns transient
VM-local shared `Tween` userdata. Goals is a plain table of 1–16 named,
typed end values, with at most 256 backing slots. All names, values, access and
semantic conflicts are checked before a handle is returned. Creation does not
claim or mutate the target. It must already belong to this live DataModel.

`TweenInfo.new(Time?, Style?, Direction?, RepeatCount?, Reverses?, DelayTime?)`
defaults to 1 second, Quad, Out, 0, false, 0. Time/delay must be finite in
0–86400 seconds. RepeatCount is an integer in -1–1000: zero runs one cycle,
positive counts add cycles, and -1 repeats forever with positive Time.
Delay runs once before the first cycle, including on replay; it is not repeated.
Each reverse cycle has one outward and one return leg of Time seconds each.
Zero-duration finite playback applies its terminal value on the first step
after delay. Reverse terminal value is the captured start; otherwise it is goal.

`Play()` snapshots current values for a new playback. Calling it while playing
or delayed is a no-op; while paused it resumes the existing trajectory.
`Pause()` retains claims but consumes no elapsed time. `Resume()` and paused
`Play()` revalidate caller access in the same domain. `Cancel()` leaves current
values, releases claims and queues one Cancelled completion. Cancelling a Begin
or already terminal handle does nothing. Completed/cancelled handles can replay.
`Destroy()` silently cancels, disconnects completion handlers, and permanently
retires a handle; it is idempotent. Retained Lua references remain readable.

Readonly `PlaybackState` is Begin, Delayed, Playing, Paused, Completed or
Cancelled. `TweenInfo` is the configuration. `Instance` resolves the weak target
or returns nil after target/runtime retirement. `Completed(State)` fires for
natural completion, cancellation, replacement, destroyed/unavailable targets
and rejected samples. Retirement of the creator, Destroy and VM shutdown
suppress completion dispatch.

`TweenService:GetValue(Alpha, Style, Direction)` validates the exact enum types,
clamps finite input to 0–1, returns exact endpoints and preserves curve overshoot.
All 11 independent easing families and 3 directions are available. Further
generic Luau interpolation helpers are deferred: datatypes already expose Lerp,
and a permissive arbitrary-userdata helper would weaken the supported-type
contract.

## Interpolation and property register

`math/Interpolation.hpp` supplies reusable native function selection and value
kernels. It owns no clock, property, target or callback. Float/double preserve
native representation; integers and UDim offsets round; colors and vectors blend
components; CFrame uses position interpolation and shortest-arc quaternion slerp.
Tween input/output validation requires finite values and proper orthonormal
CFrame rotation. Booleans, strings, enums, object references and arbitrary
userdata have no kernel. Back/Elastic overshoot is retained. Out-of-range samples
cancel through normal validation rather than bypassing bounds or clamping
unrelated property semantics.

Scalar GUI angles and Vector3 Euler rotation goals blend their components
linearly, permitting deliberate winding. Use CFrame when a shortest spatial
rotation arc is required.

Only native properties explicitly annotated `tweenable` in the existing class
DSL are accepted. The generator emits `InstanceProperty::Tweenable/TweenGroup`;
native registration rejects inconsistent opt-ins. Inherited policy follows the
canonical descriptor. Custom scalar/extension properties have no implicit opt-in.

| Declaring class | Supported properties |
| --- | --- |
| GuiBase2d | Opacity |
| GuiObject | AnchorPoint, BackgroundColor3, BackgroundTransparency, Position, Rotation, Size, ZIndex |
| TextLabel | TextColor3, TextTransparency, TextSize |
| TextBox | PlaceholderColor3 |
| ImageLabel | ImageColor3, ImageTransparency |
| ScrollingFrame | CanvasPosition, CanvasSize, ScrollBarThickness |
| UIListLayout | Padding |
| BasePart | CFrame, Position, Rotation, Size, Color, Transparency |
| Camera | CFrame, FieldOfView, HorizontalFieldOfView, DiagonalFieldOfView |
| Attachment | CFrame |
| LocalLight | LightColor, LightIntensity, LightRange, LightCFrame |

ZIndex remains an explicitly supported rounded numeric presentation property.
LayoutOrder, collision masks/groups, physics control flags and other writable
state remain unmarked. This table describes declaring members, including their
ordinary inherited availability. State-dependent setters can reject a sample:
for example, transform animation does not grant permission to move unsupported
source-world dynamic bodies. Prefer anchored Parts for authored movement.

Creation resolves immutable descriptor pointers and native conversion/functions
once. Play/Resume/sample still check captured access, target identity/scope and
schema generation. Generation change invalidates the handle before dereferencing
a cached descriptor, including after a synchronous setter callback. The private
resolved-descriptor entry calls the same checked Instance mutation body as
ordinary ApplyPropertyMutation. Existing setter validation, dirty state, journal,
replication, physics and notifications remain intact. Generated setters retain
their own invariant checks; this change does not promise zero internal lookup.

## Conflict, phase and time semantics

Playback claims are generation-safe target identity plus semantic property key.
New Play preflights every start before cancelling whole overlapping playbacks
in admission order. BasePart Position/Rotation/CFrame share Transform; Camera
field-of-view aliases share FieldOfView. One goal table cannot contain two members
of the same group. Other properties remain independent. A client cannot replace
an authoritative playback in a shared offline VM. External writes use normal
authority and the next tween sample can reassert its captured trajectory.

Engine calls StepTweens once on Main before PreSimulation, including headless
execution. It uses the supplied simulation timeline; parked gameplay/debugger
clocks do not accrue hidden wall time. Host presentation can continue while
gameplay is held. PreSimulation/PreRender/default camera or gameplay code can
subsequently change a property in that frame; intentional camera movement should
use CameraType.Scriptable and one owner for that camera.

Elapsed arithmetic samples repeat/reverse position directly, without iterating
missed cycles. Exact positive cycle boundaries apply the prior cycle's endpoint;
the following forward sample starts its next cycle. New playbacks admitted during
a step wait for the next step. Per-sample values prevalidate as a set, then
ordinary setters commit alphabetically. This is not an atomic property batch:
state-dependent rejection or reentrant pause/cancel/destruction can retain an
accepted prefix. Liveness is checked after each setter.

State/claim retirement precedes FIFO completion dispatch. Completions added by
a completion callback wait for another step. No completion fires once VM teardown
starts. Error paths are catchable Luau errors or bounded rejection counters,
not modal windows.

## Ownership and bounds

Handles contain immutable native goals, target ObjectId and a weak runtime.
Active/paused playback retains a handle, never the target Instance. Creation
captures the issuing Script execution identity, including task/signal
continuations. A later same-VM consumer can control a shared handle subject to
permissions; its Play/Resume capabilities become the write context, while
creation ownership remains unchanged.

Script execution retirement disconnects its tween completion callbacks and
silently retires owned handles. Successful original-coroutine return does not
retire its execution. A weak per-Script record unlinks on Tween destruction;
there is no inactive-handle scan or permanent per-tween signal connection.
There are at most 65536 live tracked handles per Script execution. Destroy also
breaks a user completion closure which captures its own Tween. The native
destructor disconnects handlers for ordinary garbage-collected handles.
Use Once or explicit Destroy for self-capturing callbacks; automatic collection
cannot infer cycles hidden behind native Lua registry references.

At most 1024 active/paused plus pending completion slots exist per VM.
Only runnable sequences are sampled. One scoped native Destroying connection
per claimed target cancels even paused work, and disconnects with the last claim.
Final shared-owner release does not fire Destroying: a rotating maintenance
pass checks at most 8 claimed targets per step. Unavailable paused targets
therefore retire within ceil(claimed targets / 8) steps for a stable claimed
target set, at most 128 steps at the native bound; admission/removal churn can
change that latency. The eight-check work bound always applies. Paused
maintenance is bounded, not zero cost. Never-played,
completed and cancelled retained handles cause no scheduler work when no
claims/completions remain. Engine Stop/project replacement shuts down the VM
and releases all runnable, held, target and completion records.

## Creator and reactive handoff

[Small examples](../../docs/examples/README.md) cover GUI transitions, hover
feedback, attribute-driven presentation, Part movement, color/transparency and
repeat/reverse. The [API guide](../../docs/src/content/docs/api/input-gui-and-media.mdx)
contains the ordinary contract. EditorHost schema discovery adds Tweenable and
TweenGroup metadata; generated method signatures include Create and GetValue,
and the native reference generator includes Tween returned-object members.

RX4's [reactive animation states](ReactiveRuntime.md#native-animation-states-rx4)
reuse the curves, interpolation, timeline sampler and native value validation.
TweenRuntime owns a bounded native value-track lane on the same simulation
step, after property samples and before completion dispatch. It retains only
runnable callbacks, with a start-of-step registration fence. There are at most
1024 value tracks separately from the existing 1024 property slots. Value tracks
carry no target or ambient capability; graph-owned native adapters handle their
scope lifetime, retargeting and propagation. Paused/settled tracks unregister.
Their sample counter is a native qualification diagnostic, not an IPC or Luau
pointer/registry inspection surface. Spring uses a separate analytic continuous
solver; it is not fixed-duration easing. Property playback semantics above remain
unchanged and still use the same checked mutation path.

Studio already consumes the runtime through isolated Play and packaged Player.
Additional tooling can offer property-filtered completion/hover from Tweenable,
TweenGroup, Create/GetValue signatures and the generated Tween reference. A
visual editor, persisted tween tracks, reactive graph or new IPC inspection
protocol are outside this change.
