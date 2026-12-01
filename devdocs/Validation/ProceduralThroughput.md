> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `567d331dac92d77eb3b3f5de91a0f9c4abef17c15885294aed2d87e27929bff3`.

# Procedural streaming throughput candidate — 2026-11-30

## Scope and provenance

Base Engine source: `de023a9c8a23c5b2fc2ac0f2e1404cfe2a8a6d49`, containing
source-backed runtime `6598ddf21b42aa452e1b1e8f2081bc435012700a`.
Base Groundwork: `7008f80812c3e023ae7222293ecdb215cede89a9`.
Isolated Engine branch: `implementation/procedural-streaming-throughput-20261130`.
Game: `C:/Groundwork/Development/Hybrid-Throughput-20261130`.
The full measured stage/decision report is `Docs/ProceduralThroughput.md` there;
the final promotion receipts bind committed source and binary identities.
No merge, push or publication is performed.

Frozen measured `Native05` EditorHost SHA256:
`8f089b40e83891778f5ebbf38b41177f98a93db9e643fab0ced14d23dcbcd1d6`.
Frozen Player SHA256:
`eeb77213bde05efcd4d1d5f1b9b98c06ae4fcfb6e6b59951554e1a9103d23133`.
Native05 source archive SHA256:
`4b00560cc3efc09f9ee31241ba24fef6f9368eb3786f66b0a206502a9f5f464c`.
The source-input manifest/equivalence receipt is authoritative for binding this
pre-commit build to the final tree. Documentation-only changes need no runtime
rebuild. Runtime and canonical nested distribution Player hashes agree.

## Implemented and measured

The [current candidate contract](../CurrentArchitecture/ProceduralThroughput.md)
records exact row reads, uniform halo skips, collision/visual reuse, single-slot
refill, native source leaf preparation with capacity fallback, post-presentation
trusted polling and bounded opt-in tracing. The game caches exact numerical
terms and changes its active cooperative slice3→6ms. No new worker VM or native
procedural generator was introduced.

The representative hosted128m baseline admitted spawn in15.109s and travelled
132.047m in31.171s (4.24m/s). Traces identified repeated8-packet transactions,
collision/publication work and frame-opportunity waits. Native job start p50 was
about.015ms, but worker-finish→publication p50 was16.25ms and regional admitted→
ready p50 was5.55s. Overlapping/nested stages are not additive elapsed totals.
Baseline Main used69.4CPUsec over111.9elapsedsec; major Terrain workers used8.56
and7.89CPUsec. This does not justify an all-core numerical-saturation claim.

The optimized128m flight admitted spawn in3.647s and travelled128.402m in5.859s
(21.92m/s). Native worker-finish→publication p50 fell6.13ms and admitted→ready
p50 fell55.5ms. Whole-run nested collision preparation fell18.696→2.429s,
halo9.824→1.303s and extraction6.023→2.772s. Larger Field transactions did not
reduce Field work itself (.757→.809s). Source decode remained about.04s.
These are matched configuration/quality comparisons; startup drift causes small
address/endpoint differences and no repeated statistical confidence is claimed.

Actual ground128m walk/sprint passed at16.25/20.72m/s (requested16/24). The512m
flight passed20.49m/s with prediction off. Prediction on was slower19.78m/s and
raised peak private memory524→619MB; the game default is off. LongFlight02 passed
2.048km out and return, four lateral direction changes and edited-spawn restoration:
20.94m/s outbound, about20.6return,12.7%/14.9%sampled readiness waiting. Scenery
stayed at mostnine; private bytes peaked527MB and ended475MB. This is a bounded
run, not an indefinitely certified memory plateau.

## Focused native regression ledger

Native Windows Release builds used four jobs and existing pinned dependencies.
No unrelated full suite was repeated after test-only changes.

| Checkpoint | Executed affected checks | Disposition |
|---|---|---|
| Native01 | Field, coordinator, runtime, PhysicsStage, surface, source residency | Five initial passes; Field fixture exceeded capture-key bound with duplicate keys; corrected test only, reran Field and passed. |
| Native02 | Same six | All passed after no-op/retirement/uniform-halo changes. |
| Native03 | SourceBinding, SourceResidency, coordinator, runtime | All passed after host polling changes; unaffected numerical/surface/physics evidence carried forward. |
| Native04 | SourceBinding, SourceResidency, bounded trace | All passed. Trace exercised8writers/8,000events,128-record capacity,7,872drops, explicit joins, disabled/invalid/no-overwrite paths. |
| Native05 | SourceBinding, SourceResidency, coordinator, runtime | All passed after native leaf admission. Ordinary27-target denial, out-of-leaf denial, exact semantic contents, unchanged collision reuse and source coverage retained. |
| Linux focused ASan/UBSan/LSan | Field, coordinator, RegionSource, persistence codecs, registry, surface, trace | Seven passed,6.57s tests after compilation. |

Native05's fallback policy test cancels/drains a real bulk job then supplies an
explicit capacity-denial receipt. It proves fallback sequencing, not a measured
real oversized-world acceptance. No production receipt is fabricated by gameplay.
The core source tests also retain foreign/stale/canceled generation, reversal,
durable denial, uncertain root acknowledgement, multipart reopen, writer lifetime
and teardown cases. A Linux mini-build excludes integrated Engine/Luau/provider
lifetimes; do not call it a full-runtime sanitizer pass.

The first bulk build failed on a missing native header include; correction and
successful affected build are retained. Linux's first build failed because its
isolated fixture omitted GLM headers; staging existing headers fixed the fixture,
then seven tests passed. No dependency/toolchain was installed.

## Retained failed and incomplete evidence

- Baseline01's128m route failed a hardcoded250m revisit threshold. The raw failure
  is retained; only the distance-aware test expectation changed.
- Baseline02 and CombinedTrace01 stopped on test-selected nonexposed paint targets.
  The corrected selector uses the same normal reach/visibility validation;
  production tool validation was not relaxed.
- LongFlight01 reached2.048km at20.9m/s, then its old survey edit target failed the
  unchanged aim gate after lateral turns. It is not an end-to-end pass. LongFlight02
  separately proves full return/re-entry without that remote edit probe.
- Native01–04 preliminary runtime copies had stale nested Player distributions.
  They were used only as correctly identified EditorHost diagnostic executables,
  never packaged for promotion. The assembly helper was corrected; Native05's
  canonical distributions match its root Player. Earlier artifacts remain.
- Earlier installed foreground automation did not establish gameplay. No hosted
  capture or successful controller wrapper upgrades that historical result.

## Final focused gameplay and delivery amendment

The full-game remote512mDig, normal durability acknowledgement, flight ascent,
return and fresh-process remote-sample reopen passed. The original4.1kmjourney's
saved spawn also passed fresh-process reopen. Look, Tab open/close/pointer capture,
walking, flight ascent/descent and35spause/resume beyond30sholder TTL passed in
the hosted controls case.

Longer ground outbound legs measured514.151m/32s (walk16.07m/s,zero sampled
readiness wait) and512.07m/24.718s (sprint20.72m/s,13.1%wait). Both complete
out-and-return tests FAILED: their unsteered return stalled near(-189,18,-277)
with75/75source regions ready and movement streaming gate false. Deterministic
game source inspection finds a tree trunk at(-190,-276),base16m, consistent with
collision obstruction. Native contact attribution was not captured. These
failures are retained; they do not prove arbitrary ground traversal or a source
throughput failure. No geometry/tool/controller behavior was altered to pass them.

The first reopen fixture reused only the data parent with a copied project path.
Studio's canonical project-root digest scopes its play storage, so it opened a
different namespace and failed the unchanged reopen assertion. Reusing the exact
original project/data passed without storage copying or migration.

Release build/validate/inspect passed;168transferred package files were verified.
A separate installed full-game acceptance clone on the identical Player passed
headless managed startup and normal durable construction/terrain tools,exit0.
Its first attempt failed before world creation because the fixture omitted the
required existing absolute profile parent. Creating that directory and enabling
SDL diagnostic info logging corrected configuration/observation only. Both
receipts remain; the shipped launcher already creates its profile directory.
No installed foreground focus/input/presentation claim follows from headless.

Production package manifest SHA256:
`88a643781d17c2327adbd3b48cb3278347b0229ad57c858a744bcd75ac45c1a1`.
Private project: `ddaa4a38ee9c0d688ec497b503e6cb2e`.
All284Game/Assets/authored metadata input files matched the local delivery.
The shipped metadata contains no acceptance probe. See machine-readable
[native input equivalence](ProceduralThroughput/NativeInputs.json),
[regressions including failed attempts](ProceduralThroughput/RegressionResults.json)
and hardware (original private evidence retained outside this public source snapshot). Full hosted results and
screenshots live in the isolated game's `Docs/Evidence/Throughput` and
`Docs/Screenshots/Throughput`; raw logs remain in the campaign Evidence archive.

## Remaining product and measurement limits

Main collision/publication still produces tails: short traced publication p95
about24.7ms/max32.9ms;512m hosted callback final-window p95about46.9ms/p99about60.4ms,
whole-run peak78.3ms. Callback gaps include IPC/capture/scheduling, not GPU FPS.
The newer callback observer includes startup/editing that the old observer omitted;
their global peaks cannot be compared as identical scopes. No hitch-free claim.

Actual GPU completion/fence/retirement and durable provider IO/mutex/fsync are not
separately observed. Material/mesh and density/packing stages have explicit grouped
timings. The timing ledger records these gaps instead of inventing a complete CPU
split. Fast flight remains partially readiness-limited.

Native BlockGrid logical source composition, distant visual-only source terrain,
slope drift and material blending/bands remain open. This candidate neither
reimplements prior page-local BlockGrid/query work nor certifies a new maximum
Terrain extent. Scenery ownership, deterministic clipping/rebuild, collision
gating, durable retirement and construction replay remain necessary game policy.
Installed foreground focus/input and manual cave traversal remain separate manual
qualification requirements unless a final receipt explicitly supplies that evidence.

Focused source review was performed by the implementing agent against immutable
diffs and executed tests; no independent-agent review is claimed. Review covered
row bounds/negative addressing, exact geometry identity, native-only cohort limits,
generation cancellation/withdrawal, publish-after-lease release, pause/transfer
guards, diagnostic allocation/drop/export ownership and uncertainty retention.
