# One-metre ledge fallback

The combined Windows PlayerRuntimeTests run exposed a real regression in the
candidate's removal of the fixed forward inset. The existing useful low-step
assertion remains unchanged: maximum character Y must exceed 2.75 and final X
must exceed 5 after 32 ticks at 60 Hz. The fixture is a one-metre-high Part at
X[2,6), floor Y0, capsule radius1/height4. Earlier standalone stair evidence used
half-metre risers and did not cover this case.

An isolated ordinary ModuleScript in pinned Engine
`b054ecfbf377796e03556078b82a2aadab9717ee` reproduced the failure. Its unchanged
receipt is `C:/Groundwork/Validation/LowStep-45222966/Receipt.json`: final
X1.0049998, maximumY1.995. At the obstruction, the actual blocking contact normal
was (-1,0,0). The original previews moved up1.25, forward0.2666664, then down with
applied translation(-0.2678144,-1.25,0), returning to the original floor. The
neutral downward mover slides off the rounded edge; this was not a fixture reach
error or a useful step that could be recovered by changing the assertion.

The initial Luau correction preserved the existing three-preview path. Only when
that path rejects a blocked step, and the actual contact normal is unwalkable
and opposes horizontal travel, it searches at most one capsule radius ahead for
higher walkable support. Two neutral capsule previews find that support; a third
previews **only the tick's unspent horizontal translation** at the measured rise.
The original up preview bounds clearance and maximum rise. These are at most
three additional previews on a failed blocked-step attempt, with no query added
to the unobstructed flat path. Walkable slope contacts cannot enter the fallback.

The support-search inset is never committed. Actual lift and budgeted forward
segments still pass through Character:Move; no final transform, solver velocity
or reported displacement is clamped. Grounded and floor normal come from the
actual final move, not future support. The exact ledge trace includes a brief
unsupported interval before the capsule center reaches the ledge; real contact
is recovered rather than invented. Native collision/domain/filter semantics are
retained, including collidable BlockGrid geometry with CanQuery=false. No
CapsuleCast replacement or native API was introduced.

## Executed policy evidence

`LocomotionLowStepNative.json` retains the separate rerun of the full previous
Terrain/stair/domain/jump probe plus low-step case summaries and raw receipt
locations. The old `LocomotionNative.json` and `LocomotionReviewNative.json`
receipts remain unchanged. New policy SHA256:
`694960d90a7bbbbe27a8d7708f08ae9e24185b11f485a57b1ea68c60f17e9194`.

All observations below execute that Luau policy as an ordinary ModuleScript in
the pinned binary, **not** a rebuilt candidate Engine. Low-step durations match
32/60 seconds; each result records actual position displacement.

| Case | Hz | Final X | Maximum Y | Observed result |
| --- | ---: | ---: | ---: | --- |
| One-metre Part ledge | 30 | 8.375888 | 2.995 | Traversed and recovered support |
| One-metre Part ledge | 60 | 8.402226 | 2.99525 | Traversed and recovered support |
| One-metre Part ledge | 120 | 8.426116 | 2.995 | Traversed and recovered support |
| Insufficient ceiling clearance | 60 | 1.005 | 1.995 | Correctly remained blocked |
| Three-metre wall | 60 | 1.005 | 1.995 | Correctly remained blocked |
| Collidable BlockGrid, CanQuery=false | 60 | 8.402226 | 2.99525 | Traversed and recovered support |

Flat/upward tick peaks stayed at16.00005m/s or below. The30Hz trace later descends
off the far edge and reaches17.18155m/s from native gravity/contact projection;
this is the pre-existing descent distinction, not an exact descent speed cap.
The original32tick60Hz C++ fixture additionally checks each tick against its
configured budget plus0.005m collision tolerance and final actual support.

The full retained review probe passed flat16/24m/s walk/run, Terrain uphill and
downhill, half-metre Part stairs uphill/downhill, grounded and stair-edge jumps,
airborne re-jump denial, recovered support and an explicit named motion domain
at30/60/120Hz. Terrain uphill displacement/rise remained **exactly unchanged**:
14.0512/4.21462,14.3311/4.29882,15.0372/4.5112m. Thus the fallback did not turn the
smooth-ramp case into radius-sized upward hops. New Part stair ascent distances
were15.190361/15.422241/15.653114m, with16m/s tick peaks. The existing stated
24m/s descent safety envelope still passes.

Raw low-step traces and their reproduction helper are retained under
`C:/Groundwork/Validation/LowStep-*` and
`C:/Groundwork/Validation/WorldScalabilityLowStep.py`. A first attempted
query-disabled Part fixture reported unsupported `Part.CanQuery`; that harness
failure remains in `LowStep-30fdbd04` and is not counted as a native failure or a
successful collision test. The valid query-disabled fixture uses BlockGrid.

Standalone Luau compilation and source checks passed. Rebuilding/rerunning the
combined candidate PlayerRuntimeTests remains required; these policy probes do
not substitute for it, rendered performance or multiplayer qualification.

## Exact lift correction and current identity

The first fallback's lift was implicitly assumed vertical. An angled obstruction
can project an upward move horizontally, so checking only the following forward
segment omitted real travel. The current policy additionally previews the exact
(0,Rise,0) lift with the same neutral mover, requires the complete rise within
0.001m, starts its forward preview from the lift's actual Position, and charges
both lift and forward horizontal projections to the tick budget. It commits only
those validated native segments. The original three-preview path and walkable
slope guard are unchanged. The maximum is now seven previews, only after a
blocked attempt exhausts the original path; unobstructed walking adds none.

Current policy SHA256:
`bed54b5975ccf9f56c6f167965b912d6b50b7ba6d38f0c392f2b4f12aa161025`.
The separate `LocomotionLiftNative.json` records the complete retained review
rerun against this policy plus focused ledge, ceiling, wall, query-disabled
BlockGrid and angled-obstruction cases. `LocomotionLowStepNative.json` remains
the unchanged evidence for the preceding 694960d9 policy.

The angled fixture adds a6×0.5×8m roof at(1,5.38,0), rotated30degrees aboutZ,
after the avatar settles on the normal floor. Native preview data proves why the
full-height up preview cannot stand in for the shorter lift: the1.25m up request
applies(0.12978065,1.0252132,0), while the intended1m lift applies
(0.02152741,0.96271324,0). The exact-lift guard therefore rejects it before
movement. FinalX remains1.005, maximumY1.995. The unchecked-lift reconstruction
retained separately in `LowStep-9ee64134` spent0.28819382m horizontally in one
60Hz tick (17.29163m/s), exposing the missing lift travel. Its separate source
hash identifies it as the reconstructed unchecked variant, not a substituted
historical receipt.

The current exact-lift policy retained the unobstructed one-metre ledge result
X8.4022255/maxY2.99525 and every prior review assertion. Terrain uphill
displacement/rise and the full stair/domain review outputs are unchanged from
the immediately preceding fallback. These remain pinned-binary policy probes;
the combined candidate C++ rerun is still required.
