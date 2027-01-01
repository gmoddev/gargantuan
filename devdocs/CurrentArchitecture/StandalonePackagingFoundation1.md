# Standalone Packaging Foundation 1

## Status and boundary

Standalone Packaging Foundation 1 separates an editable project from a portable
runtime package. `PackageBuilder` is the sole packaging implementation used by
the command-line packager and the EditorHost job API. Studio orchestrates that
API; it does not copy files, serialize the project, or define a second package
format.

The [Distributed Player audience](../../docs/protocols/Distributed-Player-Package-v3.md)
is the Foundation 10A candidate for downloadable multiplayer artifacts. It
captures a separate client code and shared-asset projection. The full project
flow on this page applies to trusted offline and Server packages.

The [Runtime Distribution candidate](../../docs/adr/Runtime-Distribution-1.md)
extends this builder with a managed [format 4](../../docs/protocols/Runtime-Distribution-Package-v4.md)
script catalog, publisher trust, and content key admission. [Standard Release](../Validation/StandardRelease.md)
uses compiled managed delivery by default. Legacy formats below describe the
explicit Source and unmanaged Development paths. See the separate
[native qualification record](../Validation/RuntimeDistributionFoundation1.md).

The validated Foundation 1 platform is Windows x64. The manifest/parser/builder
are platform-neutral and the player has executable-relative `$ORIGIN` and
`@loader_path` loader contracts, but Linux and macOS redistributable packages are
not claimed until their hosted package launches pass.

The authority flow is:

```text
authoritative DataModel revision N + Project + AssetService
    -> immutable GamePayload
    -> PackageBuilder + canonical RuntimeDistribution
    -> validated sibling candidate
    -> finalized runtime package for revision N
```

Packaging is not an authoring mutation. It creates no journal or Undo entry. An
EditorHost package job captures current valid in-memory state, including unsaved
changes, and records both the revision and the unsaved flag. Later authoring does
not alter that immutable payload.

## Durable ProjectId

Each project owns a nonzero random 128-bit `ProjectId`, encoded as exactly 32
lowercase hexadecimal characters in `.gargantuan/project.json` format version 1.
Opening a legacy project without this document performs a one-time identity
migration. Reopen, Save, Save As, relocation, and display-name changes preserve
identity; creating a genuinely new destination creates a new identity.

`ProjectId` is distinct from `AssetId`. It identifies the game for package
inspection and per-game runtime data. It is not an authentication credential.

## GamePayload

`GamePayload` is an in-memory, bounded semantic snapshot:

- ProjectId and display name;
- authoritative revision and whether it differs from the persisted revision;
- the canonical project Instance JSON;
- optional project PreRun schema source;
- a runtime-only AssetService catalog plus immutable canonical artifacts.

A terrain-bearing payload also pins the canonical GTMF and GTCH closure from
the same project revision. A trusted loopback Development Player may defer
only the declared dormant GTCH leaves to its server. Offline packages
including managed Offline Player retain complete verification.

It contains no Studio state, EditorHost token, MCP state, source mount, secrets,
or package destination. `PackageBuilder::Capture` obtains project serialization
and assets synchronously from one authoritative world before asynchronous I/O
starts.

Content units carry a producer-selected instance schema version in the immutable
GamePayload. Ordinary capture defaults to the current version 5 writer. A
trusted native producer may explicitly select supported version 4 for retained
authored payloads; every unit must declare that exact version, and mixed,
mismatched or unsupported versions reject before output commit. Snapshot,
staged content manifests and spatial inspection use the same selected version.
This does not change the project snapshot writer or consumer acceptance rules.

The Foundation 3L qualified scale producer uses this compatibility path for its
original 512-object, 273,032-byte v4 workload. It pins the accepted payload and
manifest digests and checks current deserialization/default controls before
packaging. General scale fixtures continue to use evolving v5 serialization;
the qualified producer must not silently rebaseline its byte workload when
saved properties or document-local NodeIds are added.

The CLI opens the disk project, so its captured and persisted revisions are the
same. Studio uses EditorHost and can deliberately package a valid unsaved
revision.

## RuntimeDistribution

`gargantuan_runtime_distribution` stages the one closed redistributable input
next to `gargantuan-packager` and `GargantuanPlayer`. Its strict
`runtime-distribution.json` version 1 names the platform, player,
`RuntimeCompatibility`, and a sorted list of `Runtime`, `Shader`, and `Notice`
files. PackageBuilder copies only listed files; an unrelated file beside the
distribution is ignored.

The Windows distribution includes the selected role executable, SDL3, the
default font, 17 Engine Luau modules, the complete SPIR-V shader set and
dependency notices. The Microsoft C++ runtime is a separately installed system
prerequisite. See [release licensing](../Validation/RuntimeReleaseLicensing.md)
for the required notice and matching Engine source. The staged closure can
include GNS and Protocol Buffers, depending on the build. Tools, EditorHost
and private build receipts stay outside the game.

Explicit Source can retain authored source. The [commercial candidate
profile](../../docs/protocols/Runtime-Distribution-Package-v4.md#private-commercial-candidates)
is an opt-in, saved format-4 projection with a separate private review. The
packager's validated output alone confers no distribution approval.

### Composed renderer shader closure

The composed renderer stages all 33 compiled shader artifacts from the
same native build as the selected Player. In addition to the earlier 18 shaders,
this includes `atmosphere-lut.frag.spv`, `occlusion-depth.frag.spv`,
`occlusion-depth-terrain.frag.spv`, `post-process.frag.spv`,
`scene-resolve-base.frag.spv`, `screen-occlusion.frag.spv`,
`terrain-blend.frag.spv`, and `terrain-blend-portable.frag.spv`. Visual Maturity
adds the four specialized optional surface color variants:
`surface-opaque.frag.spv`, `surface-opaque-portable.frag.spv`,
`surface-terrain-blend.frag.spv`, and `surface-terrain-blend-portable.frag.spv`.
Their pipelines are created lazily only for eligible opted-in draws. Base and
depth variants avoid the optional mapping work. Current staging also includes
`temporal-resolve.frag.spv`, `water.frag.spv` and `water.vert.spv`.

Both runtime-distribution admission and package admission require every shader
under its `Shader` category, even when the authored scene disables an optional
effect. These are shipped code resources; optional effects still create no GPU
passes or targets when disabled. The distributed Player uses this same explicit
shader allowlist. No wildcard paths, arbitrary shader admission, public API,
C++ ABI, scene serialization, package format, or manifest field is introduced.

This corrects an incomplete distribution closure without changing
`RuntimeCompatibility: 1`. Earlier 18- or 26-shader distributions/packages are
incomplete for this composed runtime and are rejected by the updated tooling;
restage and rebuild them with matching binaries and shaders. This does not
retroactively change an older self-contained Player's own validation rules.
Do not combine a newer Player with older shader binaries: the shader binding
and uniform layouts remain an internal build-matched renderer contract.

## Directory package

Foundation 1 deliberately uses a relocatable directory, not a proprietary
single-file archive:

```text
MyGame/
    GargantuanPlayer.exe
    SDL3.dll
    game.package.json
    runtime/
        DefaultActionMap.luau
        DefaultCamera.luau
        DefaultInteractionRuntime.luau
        DefaultCharacterRuntime.luau
        DefaultLocomotion.luau
        DefaultPlayerRuntime.luau
        ...other required Engine modules...
        GargantuanSans.ttf
    content/
        game.instance.json
        content.manifest.json       # package format 2 independent content units
        regions/
            00000000.instance.json
        prerun.luau                 # only when the project has PreRun
        assets/
            catalog.json
            artifacts/<AssetContentId>.gasset
    shaders/
        gui.{vert,frag}.spv
        opaque.{vert,frag}.spv
        shadow.{vert,frag}.spv
    notices/
        Gargantuan.txt
        MSVC-Runtime.txt
        ...other required license texts...
```

The stable executable name is `GargantuanPlayer` in Foundation 1. It is not
semantic identity. The player derives package root solely from its executable
location; current working directory is never package authority.

## Package manifest and integrity

Foundation 3L advances newly built packages to format 2 and adds the optional
closed `Startup.ContentManifest` reference plus its content record. See
[Content Availability Foundation 3L](ContentAvailabilityFoundation3L.md).
The strict reader continues to accept legacy format-1 packages as one complete
bootstrap snapshot with no independent content units.

`game.package.json` is the package marker. Its common fields are:

- `Format: GargantuanGamePackage`;
- `PackageFormatVersion: 2` for this legacy trusted path (`1` remains readable);
- `RuntimeCompatibility: 1`;
- ProjectId, bounded display name, Development/Release configuration;
- captured nonzero revision and unsaved-change disclosure;
- relative player path;
- the closed relative startup paths for project, asset catalog, and optional
  PreRun;
- SHA-256 of the deterministic content table;
- sorted content records containing relative path, byte size, SHA-256, and one
  closed category.

Validation rejects unknown top-level fields, unsupported versions, malformed or
unsorted records, duplicates, case collisions, absolute/backslash/colon/traversal
paths, missing required entries, redirected paths, byte-limit violations, and
any size/hash mismatch. Validation also rejects any undeclared file or directory
inside the package. Every required file is hashed before project parsing or
runtime startup. Package inspection exposes metadata only and never script text.

SHA-256 supplies integrity relative to a trusted manifest; it does not establish
publisher authenticity when an attacker can replace the manifest too. Future
manifest signing and OS executable signing are separate work. The content table
and AssetContentIds form the seam for later delta calculation without adding an
updater now.

## Assets and built-ins

Foundation 1 conservatively packages every project asset whose canonical state is
`Ready` or `Stale`; it does not attempt unsafe script reachability analysis.
`Stale` means the last-known-good artifact is included with a structured warning.
`Failed`, missing, malformed, hash-mismatched, or dependency-incomplete assets
block both configurations.

The runtime catalog has only AssetId, AssetReference, kind, name, ContentId,
content revision, state, and dependency AssetIds. It contains no source path,
source group, logical source key, import log, or reimport provenance. Artifact
bytes must hash to their AssetContentId and every dependency must occur in the
closed catalog. Gameplay resolves these bytes through the existing AssetService.

Built-in fallback image/material behavior remains engine-owned. The default font
and default player modules are explicit RuntimeDistribution resources; none use
source-tree lookup.

## Scripts and schema

Authoring keeps source. Standard compiles eligible scripts with the existing
O0 compiler, removes source from the captured world and application and blanks
compiled client source fields. The builder checks the finished projections.
PreRun remains readable and requires explicit Source in Release.
Gameplay scripts do not run during export. Authoring can bootstrap a saved
schema before deciding eligibility. See the [mode and trust decision](../../docs/adr/Standard-Release-1.md).

## GargantuanPlayer

`GargantuanPlayer` is a narrow host over the production Engine:

1. derive package root from the executable;
2. validate manifest, versions, every content hash, project envelope, and assets;
3. bootstrap native plus optional packaged PreRun schema;
4. deserialize the DataModel with no authoring filesystem;
5. install the runtime AssetService snapshot;
6. construct the normal Engine, SDL host, renderer, scripts, player, physics,
   input, camera, and GUI loop;
7. destroy runtime state and exit with the game's ProcessService code.

`--headless --startup-smoke` is the bounded CI path. A graphical
`--startup-smoke --max-frames N` exercises the real Windows SDL renderer. These
flags do not weaken validation.

The CTest package smoke enables that graphical launch only when configured with
`-DGARGANTUAN_RUN_GRAPHICAL_PACKAGE_SMOKE=ON`. The default remains headless
because generic hosted runners do not guarantee an SDL GPU backend. Graphical
coverage belongs on a GPU-capable host and a missing backend remains a hard
failure whenever the opt-in is enabled.

Runtime modules, font, and shaders resolve only under executable-relative
`runtime/` and `shaders/`. There is no parent/build/source fallback. Linux uses
`$ORIGIN` and macOS uses `@loader_path` for adjacent shared libraries.

The canonical distribution stages all 18 Foundation 3–6 SPIR-V outputs,
including the non-cube-array portable material fragment and opt-in instanced
vertex shaders. Distribution shader verification checks this executable-local
set separately from the build directory; package tests reject missing manifest
members before publishing an output. This does not change package schema or
enable instancing by default.

## UserDataRoot

Runtime-writable state is outside the package. `SDL_GetPrefPath("Gargantuan",
ProjectId)` selects a platform user-data directory keyed by durable ProjectId.
Two projects therefore cannot collide merely because their display names or
executable names match. The package itself remains read-only runtime input.

## Development and Release

Development keeps its existing representation and authoring workflows.
Standard Release defaults to Compiled and Minimal without a project policy.
The SDK-only inventory and capability records identify the original host.
The producer binds the private staged copy to its manifest and reports the
actual exported host hash. Static SDK files, notices and prepared assets
remain subject to closure checks. Stale canonical assets block Release.
See the [operator guide](../Validation/StandardRelease.md) for role selection,
legacy projects, explicit source distribution, Advanced and Strict Commercial.

## Atomicity, replacement, and cancellation

On Windows, the packager opens every existing output-parent component before
staging. It checks each directory handle for redirection and holds these
handles through cleanup so a concurrent rename cannot redirect a later step.
Packagers acquire a destination-specific, exclusive file handle
whose lock expires when the process exits. Windows can deny a directory move
while an application has any file open below it, including a handle opened
with delete sharing. The publisher retries access, sharing and lock errors for
up to two seconds per move and honors cancellation before installing the new
directory. It never replaces an unexpected entry.

When replacing an admitted directory, the publisher first records its previous
and candidate manifest digests in an adjacent recovery directory. It moves the
old package there, installs the verified candidate, then retires the complete
recovery record. A fresh authorized build checks both digests, package
audience, signatures, declared files and any redirections before recovering
from an interrupted commit. A conflicting or unrecognized recovery entry is
preserved for inspection. These steps cover process termination. The commit
still consists of two same-volume directory moves, so callers can observe a
briefly absent output between them. Concurrent publishers receive a failure
and may retry after the owner exits. Package data and the private rollback
record stay outside the installed product until the validated package moves
into the requested path.

Hard process termination can leave an uninstalled, uniquely named staging
directory or a detached backup awaiting cleanup beside the destination.
Recovery operates only on the destination's verified receipt and previous
package. It leaves other sibling directories in place for the owner.

The builder validates inputs, writes and hashes a unique sibling candidate,
validates the complete candidate, then renames it into place. A recognized prior
package is moved to a sibling backup only during finalization and restored if the
candidate rename fails. An arbitrary nonempty directory is refused. Build failure
or cancellation before commit removes the owned candidate and preserves the prior
valid output. Package operations never recursively delete an unrecognized user
directory.

One EditorHost package job may be active. The UI receives bounded phases:
Snapshot, Validate, Stage runtime, Stage content, Hash/manifest, Finalize, and
Complete. The [EditorHost job](../../src/editor/EditorPackaging.cpp) publishes
the terminal phase after storing the full result. Each poll takes one phase
snapshot. `Complete` and the presence of final diagnostics agree with that
snapshot, including on failure or cancellation.

The worker receives an immutable capture and its own output paths. Switching
projects leaves the job and its captured revision intact. The same host can
still poll or cancel it by ID until the next admitted job replaces it.
Cancellation is cooperative during bounded streaming copy and before final
commit. A late request can race a successful commit. Check the terminal result
to learn the outcome. Host shutdown requests cancellation and joins the worker
before releasing its storage.

## Security and resource limits

The format is closed and all parser/copy inputs are bounded. Current principal
limits are 4 MiB manifest, 1 MiB runtime-distribution/catalog documents, 16 MiB
project snapshot, 512 MiB individual content, 8 GiB aggregate content, 16,384
entries, 512-byte relative path, 256-byte display name, 128 runtime dependencies,
64 shaders, and 128 diagnostics. Streaming copies/hash use a 64 KiB buffer.

Symlinks and Windows reparse points are rejected at roots and path components.
Package-relative paths cannot be absolute or escape. Asset provenance is never a
copy source. Windows candidates validate every final and staging path against a
conservative 240-character stream-I/O contract before content staging; names are
never truncated. Diagnostics expose controlled category/code/message/item data,
not exception dumps or arbitrary project paths.

## CLI

The packager and its adjacent `RuntimeDistribution` are sufficient; repository
working directory and `.git` discovery are irrelevant:

```powershell
gargantuan-packager.exe build --project C:\Projects\MyGame --output C:\Builds\MyGame --configuration Release
gargantuan-packager.exe validate C:\Builds\MyGame --expected-manifest-sha256 <original-build-receipt-digest>
gargantuan-packager.exe inspect C:\Builds\MyGame
```

`--runtime <directory>` selects another trusted canonical distribution. The CLI
does not accept individual runtime files or project-controlled copy paths.

## Validation evidence

The automated gate covers deterministic repeat builds, Development and Release,
exact saved and unsaved revisions, concurrent authoring after capture, relocation,
arbitrary working directory, source-free catalog, optional telemetry absence,
package replacement/refusal, cancellation/failure injection at every phase,
path traversal/absolute/case/duplicate/version/count/string/path bounds, modified
project/asset content, missing or undeclared required shaders, wrong shader
category, exact staged-to-package shader bytes, stale/failed/missing assets, and isolated
per-ProjectId user data.

The FirstCompleteGame subprocess smoke builds with the CLI, validates its
canonical Audio catalog/artifact alongside its other generic assets, and
inspects, copies the package to another system-temp directory, launches headless
from an arbitrary working directory and a minimal system-only `PATH`, and launches
with the real Windows renderer. The player checks the package path for SDL and the system
directory for the required Microsoft runtime. The smoke then proves incompatible, shader-missing,
and asset-corrupt packages are rejected. Studio has a separate real EditorHost build
smoke. Packaging benchmarks report capture, asset enumeration, each builder
phase, and size for FirstCompleteGame plus approximately 1K- and 5K-instance
synthetic variants. Disk timings are regression evidence, not an SLA; peak memory
is not yet instrumented.

## Explicit deferred work

- Linux/macOS hosted redistributable launch gates and a published platform matrix;
- installed Studio/Engine distribution assembly;
- symbols and richer Development artifacts;
- reachability pruning, compression, archive/container formats, and package-size
  optimization;
- publisher/package signing, Windows code signing, notarization, and SBOM;
- installers, stores, online publishing, CDN, patch/update services, and rollback;
- protected Luau/bytecode, encrypted assets, DRM, native plugins, mods, dedicated
  server specialization, Node deployment, and mobile packages.
