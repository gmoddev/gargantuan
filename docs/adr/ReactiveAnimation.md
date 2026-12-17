# RX4 — Scoped native reactive animation

Status: implemented.

Build on qualified RX3 91bfbc2. Scope:Tween(Goal, TweenInfo?) and
Scope:Spring(Goal, FrequencyHz?, DampingRatio?) produce read-only native states.
Inputs may be literals or same-domain readable states. Initial output is the
initial goal, with no initial playback. Goal/parameter changes reconcile at the
existing graph safe point; retarget starts at the last published value. Tween
retarget resets elapsed time; spring preserves continuous position and velocity.

Reuse TweenRuntime's existing simulation clock/phase, independent easing,
timeline sampler and native interpolation/value validation. Native value tracks
register only while running (at most 1024 per VM, separately from the existing
1024 property-playback allowance). Settled/paused/stopped values have no frame
membership or timer. No hidden Instance, per-value task, alternate clock or
property mutation path is added. Bindings retain all RX2 eligibility, claim,
authority, bounds and retirement rules.
Direct animated sinks additionally require the canonical Tweenable opt-in;
integer sinks round before validation. Derived ordinary computed presentation
states retain RX2's existing binding contract. Tweenable is an animation API
policy, not a capability grant or a prohibition on ordinary authorized writes.

Spring uses an independently authored analytic damped oscillator, not easing.
Underdamped, critical and overdamped cases preserve numerical continuity near
critical damping. Frequency is 0.0001–1000 Hz and damping 0–100. Zero damping
can run indefinitely. Settling snaps to the exact goal once component position
and velocity tolerances are met. Internal offsets remain continuous doubles;
published UDim offsets round using the native representation.

Tween supports number, Vector2/3, Color3, UDim/2 and CFrame through existing
kernels. Spring supports the same component types except CFrame: a manifold
rotation/velocity spring is not approximated by matrix-element interpolation.
Unsupported types and type changes reject. Parameters and sampled outputs must
be finite and pass existing native value validation; no new dependency or clamp
conceals overshoot. An invalid later input/sample stops that trajectory, preserves
the last successful output and diagnoses; valid input changes can recover.

Pause/Resume preserve an existing trajectory. Stop freezes output, cancels timing
and zeros spring velocity; a changed input or Resume starts motion again.
SetPosition updates output and retargets from it; Spring additionally exposes
GetVelocity/SetVelocity/AddVelocity. Controls require the creating scope's
execution and ordinary non-computation authority. Animation nodes accept no Set.
Native stepping publishes values/invalidation without executing goal processors
or sink callbacks; existing bounded safe points deliver downstream work.

Explicit scope, Script generation, schema and VM retirement remove all owned
tracks and roots. Preserve RX1–RX3 source/economic controls and the unattributed
RX3 matched +3.9% microbenchmark observation. Qualification must cover clocks,
retarget continuity, numeric/type/bound denials, idle cost, native property/GUI
consumers, scoped ownership, lifecycle, packages and costs. No merge or push.
