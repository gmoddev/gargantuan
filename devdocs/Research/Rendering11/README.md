> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `669a7a33441a608084a4eb9e91d3c7c54936fe54455691cd52d8b24aa3ca2afa`.

# Rendering Foundation 11 — rejected diffuse-lighting experiment

2026-12-08. Base: independently accepted F10
`7e82bfd17d465b147114962d6ebb8126641d9de8`. Verdict: **research only; no feature
adoption or default promotion**. The requested bounded sequence reached its
two-iteration limit. The final native estimator fails its original energy/error
gates, and authored captures retain adverse mottled shading. Production code is
restored to F10. This is a supported negative result, not delivery of the desired
substantial lighting improvement and not rejection of all screen-space GI.

## Recovery and selection

E/pi diffuse IBL, authored ambient, global/environment lighting,32 published/12
resident/two selected local reflection probes, box-projected specular, roughness
prefiltering, AO/contact visibility and a native offline scene-radiance probe
baker already exist. F6's selected Architecture bake is distinct from its valid
but rejected Woodland03 bake. None was recreated. The frozen five-scene F10
baseline identified dynamic visible color transport as the main new opportunity;
it did not demonstrate absent diffuse IBL or a missing brightness multiplier.

Lane A compared improved existing probes, baked SH volumes, current-frame screen
transport and directional AO. Static probe changes repeat F6's limited captured
generation; dynamic volumes/capture scheduling introduce new authoring and
validity foundations; AO alone supplies no colored bounce. The selected smallest
experiment extended the existing per-view screen-visibility owner. No external
code, SDK, new executor, world cache, competing history owner or renderer backend
was added. Primary research/license/source details remain in A/Assessment01.

The archived source adds a material-aware MRT of direct diffuse plus supported
emission, excluding ambient/IBL/specular/fog/post. One bounded cosine gather and
3x3 depth/normal filter produce incoming E/pi and coverageC. Covered diffuse
replaces the corresponding probe/global baseline; it is not blindly added to
beauty or attenuated by AO a second time. Unsupported/offscreen information
retains fallback. Legacy/transparent transport is excluded. Current actual depth
is used, not F10's temporal silhouette proxy. Quality Off/Low/High and all new
production interfaces have since been removed. See the rejected ADR for the
historical signal, energy, sampler/storage and cap details.

## Locked native reference and two iterations

A240x160 raw-linear-HDR fixture uses an actual PBR receiver and visible rectangular
emissive/direct source. Independent64x64 world-area quadrature,32x32 convergence
and an independent closed-form audit agree. All source corners are onscreen and
within High radius4; actual D32 receiver membership and camera roundtrips pass.
The reference does not reuse shader directions, stepping, thickness or filtering.

| Native epoch | Emissive energy ratio | NormalizedL1 | Six-bin correlation | Verdict |
| --- | ---: | ---: | ---: | --- |
| Iteration1, Focus11/Indirect09 |0.45218|0.55455|-0.59563|7 locked failures, including Low positivity |
| Iteration2, sealed Focus14/Indirect13 |0.41084|0.58922|0.83326|4 locked energy/L1 failures |
| Original gates |0.6..1.4|<=0.5|>=0.65|Unchanged throughout |

Direct-diffuse final ratios/error track emissive:0.410825/0.589208. Iteration1's
global fixed4/8 directions correlate with the fixture orientation, providing
about one robust High emitter ray across the planar receiver and a reversed
gradient. Interpolating depth deltas across different surfaces is an additional
weakness. The final correction adds deterministic spatial angular phase and four
first-bracket bisections with a witnessed clear origin. Ray counts4/8, coarse
steps6/8, radii2.5/4, filter, resources, gain and pass count remain fixed. This
improves shape and Low positivity but fails adequate transport. No gain, broader
blur, extra ray counts, reference changes or third tuning iteration followed.

Passing facts remain distinct: seven causal negatives (black, source removed,
backface, blocker, beyond radius, offscreen, metallic receiver) are zero;16 actual
incremental changes match fresh current-state rendering exactly; final equal-
radiance invariant MAE is0.00000205 and missing-source fallback MAE0. Raw capture
with TAA requested is unchanged and records no temporal pass/history. Recolor,
movement, removal, opening/closing via blocker and material/source changes update
immediately in this fixture. These do not qualify arbitrary dynamics, animated
Characters, transparent transport, all direct-light types or a complete GI system.

## Authored visuals and temporal boundary

Five fresh matched F10 baselines cover Alpine Valley, Woodland, Architecture,
Industrial Night and Gallery. Final-candidate FXAA pairs keep exact projects,
camera/exposure/settings and32 camera poses, with TAA Off. The first8 held frames
are byte-identical within each arm for all five scenes; this is determinism, not
proof of moving-world stability. Native stills/selected poses/crops are lossless;
paired H264 clips play at illustrative12fps, not measured engineFPS.

The Gallery vase acquires a mottled dark lower band that changes through the
lateral camera path. Architecture's chair gains splotchy variation without a
large coherent room-fill improvement. Industrial and outdoor selected regions
show limited benefit. Full-frame review matters: some adverse changes lie outside
the18 predeclared crop rectangles. Industrial's foreground pump fitting also loses
visible contrast/extent; exact main geometry is retained, so this is an appearance
observation, not a claim that geometry was removed or a diagnosed source cause.
A's independent actual-pixel review is retained
separately; no final-frame similarity number is used to override transport failure.
Existing metallic reflections remain their old probe/environment implementation;
conditional SSR is deferred.

The rejected path has no lighting history or TAA requirement. Its attempted
whole-view final-TAA rejection for changed transport sources passed CPU checks,
including offscreen sources, but sustained composed motion/first-quiet behavior
is unqualified. That policy is absent from restored production. F10 submitted
frame/history/capture/picking owners and their existing limitations remain intact.

## Diagnostic economics, RX7900XT/Vulkan

| Architecture, FXAA | Off median host Draw | Rejected High | New logical images |
| --- | ---: | ---: | ---: |
|720p, single control|1.2550ms|1.5298ms (separate60-frame authored arm)|5,529,600B |
|1080p, two reversed120-frame pairs, median of run medians|2.02240ms|2.76465ms|12,441,600B |
|4K, single120-frame pair|6.1212ms|8.7895ms|49,766,400B |

The1080 difference is+0.74225ms; its predeclared<=5ms investigation guard is not
the rejection cause. It does not excuse failed quality. Existing AO images add
8,294,400B at1080 and33,177,600B at4K, separately. The candidate adds one source
MRT/traversal plus two full-screen gather/filter passes; warm timed image
allocations/releases are zero. CPU prepare and process-private observations are
in Measurements18.json. Source/gather/filter bandwidth and isolated GPU execution
were not measured. Worst gather texel reads are52 Low/116 High, not GPU timing.

Warm medians omit a consequential startup observation: Authored14 Alpine records
6.1625345s cumulative GI CPU preparation before measurement, versus36.9us added
across its60 timed frames. The timer includes optional resource and pipeline
preparation. Other scene observations are much lower. This is one cold-process
observation, not an attributed driver/JIT/cache cause or universal startup cost.

Draw includes the native completion fence; inclusive CPU columns are not additive
GPU times. Logical image bytes, whole-process private memory, driver allocation,
physical VRAM and deferred retirement differ. Only primary RX7900XT/Vulkan is
newly measured. No lower-hardware or universal economics claim is made. All five
authored720p cases retain complete native summaries, timings and actual submitted
mode/resource witnesses; they are diagnostic, not feature-acceptance passes.

## Regression and unexecuted adoption gates

Settings and CPU temporal controls pass. The new-source ordinary viewport
lifecycle control passes submission/busy/drop/abort/epoch/pick/resize/multiview
and fallback with GI disabled. All five disabled stills are byte-identical to
the new F10 baseline; Off records zero new pass/bytes/preparation. Industrial
Night's fresh baseline repeat is exact. Historical F9 camera tails and F10
Woodland disabled-resize+11.83115ms remain open and unattributed; no new mailbox,
compositor, physical-display or universal latency-preservation claim is made.

The core failure stops adoption qualification. Full animated Character+GI,
package/relocation, current composed prepared resources/LOD/TAA, enabled resize/
multiview/retirement and lower hardware were not executed. Existing F10 results
remain their original source/runtime scope and are not relabeled F11. A compatible
real Character fixture was recovered, but its proposed GI arm was not applied.

The first cold build failed a missing GLM test include, fixed narrowly; later
builds passed. Focus10Diffuse failed invalid fixture Fog input before native
rendering; only that input was corrected. Focus13 ran while the runtime closure
was being sealed and is invalid. Focus14 is the immutable authoritative repeat.
All failed/invalid epochs are preserved. Independent F supports rejection and
research-only retention; final seal review is separate from native execution.

## Delivery and decision

Campaign root: `[retained private locator]`.
`Delivery/Reports.zip` is compact reports/evidence tables;
`Delivery/VisualEvidence.zip` is separate matched native images/motion;
`Delivery/RejectedSource.zip` preserves both exact source epochs, complete text
patches including new files, build/tool recipes and identities. No rejected
runtime is installed or promoted. Production restoration is mechanically bound
by Artifacts/Research/Restoration17.json (25 tracked raw hashes and Git blobs
exact;17 new files absent). Documentation is the only committed change.

No third iteration, SSR expansion, Terrain integration, Foundation12 policy,
merge, push, publish or default promotion follows. Read [the integration handoffs](Handoffs.md)
and [reproduction/source disposition](Reproduction.md) before any future work.
