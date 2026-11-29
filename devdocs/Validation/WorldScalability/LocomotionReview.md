> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `8f050f630ea3915fd1e4d0832d3b591352a9f87246028a7bcf72a8c2f290636d`.

# Independent locomotion review

The policy qualified by this historical receipt is the version in `31218d7d8`
(also in `85ffa8fb2`). The subsequent one-metre ledge correction and separate
new-policy evidence are documented in `LocomotionLowStep.md`; the original
`LocomotionReviewNative.json` bytes are preserved.
It removes the fixed forward step inset, spends the first move's remaining
horizontal request, and disables step assist on the jump tick. No exploratory
downhill tangent/support policy or additional per-tick preview query is retained.
Character:Move remains the movement authority; neither final transforms nor
reported solver velocities are clamped to disguise excess displacement.

## Executed policy evidence

`LocomotionReviewNative.json` records an expanded ordinary ModuleScript probe in
the pinned native Engine `b054ecfbf377796e03556078b82a2aadab9717ee`. It injects the
candidate Luau policy into that existing binary. This qualifies policy behavior
against that binary, not a compiled campaign Engine, rendered performance, or
network prediction. The original `LocomotionNative.json` receipt is preserved.

Exact policy SHA256:
`351b83a7560c8e0e49af171e5998d6df50dade78e694cd9e31bf3848765745f1`.
The retained base harness is
`C:/Groundwork/Validation/WorldScalabilityLocomotion.py`, SHA256
`253bdf77be9305e5b5ee1fd29f8c37839d2d2253a4289cd793f2a5c2d5d8bff7`.
Its independent extension is
`C:/Groundwork/Validation/WorldScalabilityLocomotionReview.py`, SHA256
`f2e5082eb595f25dedcc695433c9ebc25e7e827673169a77c5f46b72e2f19725`.
The extension executes the retained base harness with additional assertions and
an independent receipt destination. Reproduction command, in PowerShell:

```powershell
$env:PYTHONPATH='[retained private locator]
python C:/Groundwork/Validation/WorldScalabilityLocomotionReview.py
```

Each row below covers one second. Horizontal distance is actual Character
position displacement, not requested velocity. Peaks are actual per-tick
horizontal displacement multiplied by tick rate.

| Fixture | Hz | Horizontal distance (m) | Peak horizontal speed (m/s) |
| --- | ---: | ---: | ---: |
| Native Terrain descent, gradient 0.3 | 30 | 16.429688 | 16.5317 |
| Native Terrain descent, gradient 0.3 | 60 | 16.050583 | 17.2580 |
| Native Terrain descent, gradient 0.3 | 120 | 16.019707 | 16.4630 |
| Part stair ascent, 0.5 m risers | 30 | 13.937782 | 16.0000 |
| Part stair ascent, 0.5 m risers | 60 | 13.004046 | 16.0000 |
| Part stair ascent, 0.5 m risers | 120 | 13.183304 | 16.0000 |
| Part stair descent | 30 | 16.157055 | 17.5105 |
| Part stair descent | 60 | 16.000340 | 16.0107 |
| Part stair descent | 120 | 15.993135 | 16.0046 |
| BlockGrid slab step, explicit named motion domain | 30 | 15.422522 | 16.0000 |
| BlockGrid slab step, explicit named motion domain | 60 | 15.219952 | 16.0000 |
| BlockGrid slab step, explicit named motion domain | 120 | 15.374836 | 16.0000 |

The probe also verifies flat walk/run at 16/24 m/s, grounded jump, successful
stair-edge jumps at all three rates, denial of immediate airborne re-jump,
positive uphill rise, and recovered floor support after Terrain/stair descent.
Named-domain BlockGrid checks assert the Character's actual GetMotionWorld
equals that domain. This is one explicit-domain fixture, not exhaustive domain
lifecycle qualification. Existing Terrain uphill results remain
14.0512/14.3311/15.0372 m at 30/60/120 Hz; the retained old policy reproduces
31.0162 m/s uphill against the configured 16 m/s.

## Descent interpretation and remaining limits

The initial native capsule move projects gravity/contact motion into horizontal
travel. Thus a configured 16 m/s request does not promise an exact 16 m/s actual
descent cap. Descent assertions use an explicit 24 m/s **no-runaway envelope**,
with 0.005 m per-tick collision tolerance, plus travel and support checks. This
broad regression guard is not proof of an exact configured-speed cap. Uphill
step-assist displacement assertions retain their stricter requested budget.

The early review deliberately tested an exact descent budget and failed; its
unchanged-policy receipt remains at
`C:/Groundwork/Validation/Walking-Review-5ca51172/Receipt.json` (16.4392 m/s at
30 Hz). Exploratory tangent/support variants also failed, including a stair
contact at 17.1481 m/s in
`C:/Groundwork/Validation/Walking-Review-344becce/Receipt.json`. These external
failure receipts are retained, and their attempted policy changes were removed.
The final tracked success receipt identifies its separate project directory.

`tests/PlayerRuntimeTests.cpp::TestDefaultSlopeBudget` additionally checks actual
inclined-Part descent and recovered support at 30/60/120 Hz using the same stated
no-runaway envelope. That new C++ regression is **unexecuted** pending the
approved native worker/build gate.

Moving platform carry, platform-relative speed, rotational platforms, prediction
and reconciliation are not qualified by these probes. The offline step-assist
change does not alter `DefaultNetworkLocomotion`'s distinct network movement
route. Formal ordinary-path performance and compiled candidate qualification
remain pending. These limits do not justify adding unmeasured native queries or
changing solver movement ownership within this campaign.
