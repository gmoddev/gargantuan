---
status: current
owner: rendering
last_verified: 2026-12-03
related_code:
  - tools/rendering-foundation6/ProjectWorkload.cpp
  - tools/rendering-foundation6/BuildNative.py
  - tools/rendering-foundation6/RunQualification.py
related_adrs: []
---

# Authored Rendering Foundation 6 showcase workflow

The active showcase extension uses five ordinary independently authored creator
projects: AlpineValley, WoodlandLighting, ArchitecturalLighting, IndustrialNight
and MaterialsLightingGallery. This is part of the existing Rendering Foundation
6 campaign, rather than a separate world format or renderer. Authoring sources
and project staging are isolated beside the campaign worktree in ShowcaseSuite.
Groundwork, Landscape01 and the independent Physics campaign remain untouched.

## Qualification state

The initial composed source `9e09110de` was built locally after the owner explicitly
authorized bypassing the occupied worker. This is an offline Release profile:
GNS and Steam are disabled, local SQLite is enabled, and WorkTrace is enabled.
All 18 composed native checks pass with the explicit offline packaging subset;
the full TerrainRender and TerrainRuntime suites also pass. This does not qualify
distributed or protected managed-package workflows.

Five ordinary projects and their origin-bound GASPs pass native save/reopen,
exact reexport, asset closure and relocated reopen in Local14. The isolated suite
delivery index links 156 accepted native capture records (149 stills and seven
64-frame motion sequences), 105 actual-project measurement cases with 12,600 raw
timed frames, and five officially built/validated/inspected standalone packages
with clean bounded headless startup in StandaloneFinal03. Independent image
reviews retain visible rock repetition, fine foliage aliasing, stepped contacts
and simple cloth/prop limits. A native Application Play visibility probe retains
identical unobscured world pixels through 120 idle/hide/restore frames.

The final local physical scope is RX7900XT/Vulkan. Headless startup has no display
settings provider and does not qualify graphical Player clicks; native settings
and GUI tests retain their API scope. CPU phases and whole-frame completion-fence
clocks are not isolated GPU timestamps or game FPS. Individual signed contrasts
are preserved, including zero/negative values; combined High costs more than Off
in all five observed studies. The previous NativeCandidate05 records retain
their original source, scenes and GPU-vendor scope rather than extending that
scope to the new five-place collection.

The December 3 shader-only Native09 refinement preserves the selected five-place
sources and qualifies fourteen matched stills, four matched 32-pose native
routes, three GPU suites and fifty measured workloads. Its thirty-shader closure
changes eleven files while preserving both depth variants and the Native06
host/libraries/modules. The existing visibility alpha channel carries a packed
normal, so its writer and forward readers must be distributed together. The
earlier five standalone packages retain their own qualified profile. See
[refinement evidence](../Validation/RenderingFoundation6Refinement.md) for the
accepted foliage/contact/rock changes, costs and remaining limits.

## Creator and persistence boundaries

Generators call the existing public EditorHost schema, instance/property/source,
asset import, project save, GASP export and GASP reopen workflows. Native Terrain
authoring additionally uses the bounded Samples-brush creator extension, rather
than private Field serialization or a render-mesh approximation. See the current
[EditorHost protocol](EditorHostProtocol.md) for the validated sample contract.
The ordinary asset catalog, content-addressed artifacts, script bindings and
Terrain closure remain with each project. There is no showcase serializer.

BuildSuite records native project reopen, complete available assets, GASP reopen
and exact GASP reexport. FinalizeSuite copies a completed project into a fresh
delivery directory and repeats the supported reopen against that relocated
closure. A bare origin-bound GASP without its project assets is not a complete
delivery. Packages use the official Packager and staged Player distribution.

The shared demonstration controller edits public Lighting/instance properties
in the offline gameplay graph. Its separate Application controller changes
client-local ApplicationService graphics settings. Neither introduces a new
authority path, replication protocol or preference store. World geometry is
authored once; no showcase Terrain regeneration script runs during measurements.
The gallery cloth remains the existing native deformable body and attachments.

## Runtime and asset closure

The composed official Player and Server stage scripts require all 30 current
shaders. Runtime manifests are written by the existing CMake staging script;
the showcase tools do not patch manifests or combine old binaries with new
shader inventories. StageComposedRuntime replays the pinned official staging
arguments into the owned candidate outputs. BuildNative --showcases additionally
builds native GAS authoring, AssetFoundation, Packaging and saved-project workload
targets. RunQualification --showcases includes those three regression suites
after the official distributions have been staged.

Professional originals are retained with source URLs, authors, licensing and
hashes. Derived images respect measured image/file/catalog/decoded-resource
limits. Source RGB is not recolored. Successful immutable artifact reads are
memoized within a single LoadProjectAssets operation by ContentId; logical
records still undergo native decoding, hash validation and CPU admission. The
existing bounded unique-artifact SourceMount budget is preserved.

## Comparison and measurement scopes

CaptureSuite uses public viewport controls with optional GraphicsQualityV1,
which applies the existing Player AA/shadow/effect policies to a capture view.
The ordinary compatibility API dimension/pixel limits still apply. Matched arms
retain geometry, materials, fixed camera and unrelated lighting/exposure. Native
gameplay motion and exposure transitions require separate moving-camera records;
static Edit screenshots cannot qualify cloth dynamics or exposure adaptation.

The tracked gargantuan_project_workload target opens an actual ordinary creator
project through the production loader and runs the native Engine and SDL
renderer. Authored scripts/default avatars are disabled for fixed-scene timing;
native physics remains enabled. It warms native resources and records raw frame
CSV, distributions, named resource counters, process private memory and actual
scene/Terrain counts. Each arm runs in a fresh process under the admitted worker
lease by default. The owner-authorized local exception requires explicit local
mode and confines projects/plans/results and native tools to the isolated suite
and build roots; children run BelowNormal with hidden windows and owned temporary
storage. Its camera and public Lighting/local quality policy are explicit JSON
case inputs; that configuration is not a new place format.

CPU phase clocks, SDL Draw wall time and whole-frame GPU completion-fence wait
have separate scopes. No pixel readback occurs within timed frames. The pinned
SDL API has no GPU timestamp support, so the completion fence is not an isolated
GPU pass timer. Named logical resource bytes and process private memory do not
constitute complete GPU VRAM accounting. Preparation must settle before timing;
live native deformables may continue vertex uploads while texture, mip, target,
shader/pipeline and lighting preparation remain strictly checked.

The renderer audit additionally records the actual selected device's adapter
name and self-reported driver name/version/info in the workload summary. The
native-only `SDLRenderer::GetDeviceInfo` reads SDL device properties once after
timing; optional unavailable properties use an explicit `unknown` marker and
destroyed renderers report `destroyed`. This does not add per-frame string
metrics, a Schema member, Studio protocol field or authored state. A backend
name such as Vulkan and a Windows hardware inventory alone do not establish
the adapter selected by a historical process; older summaries retain that gap.

No volumetric shafts, TAA, dynamic GI, refraction or automatic atmosphere IBL is
added. Outdoor analytic sky and fixed HDR probe illumination are distinct. Scene
composition, masked foliage stability, lighting readability and creator usability
must pass independent actual-image review in addition to native persistence and
package validation.
