<div align="center">

<img src="./assets/github/banner.png" alt="Gargantuan" width="656px" />

# Gargantuan

**An experimental standalone game engine built around Luau, Instances, a DataModel, and server-authoritative runtime semantics.**

<a href="./LICENSE.md"><img src="https://img.shields.io/github/license/gmoddev/gargantuan?style=flat-square&label=License" alt="MPL-2.0 License" /></a>
<a href="https://github.com/teamfireworks/gargantuan"><img src="https://img.shields.io/badge/Derived%20from-Team%20Fireworks%20Gargantuan-informational?style=flat-square" alt="Derived from Team Fireworks Gargantuan" /></a>

</div>

## Overview

Gargantuan is a C++23 game engine centered on Luau scripting and an Instance/DataModel programming model familiar to Roblox developers, but with its own runtime, authority, networking, persistence, editor, security, and platform semantics.

This project is an independently developed continuation of Team Fireworks' discontinued Gargantuan game engine, with a substantially expanded architecture, scope, and feature set.

Originally forked from [Team Fireworks' Gargantuan](https://github.com/teamfireworks/gargantuan), this repository has since evolved into a separately maintained project with its own architecture, engineering priorities, and development roadmap. While the original project remains the source of the codebase's provenance, this continuation is not an official successor or an alternate development branch of the original project.

Gargantuan is not intended to be a drop-in Roblox runtime. Familiar names and concepts are retained where useful, but compatibility does not take precedence over engine-defined behavior.

## Current Status

Gargantuan is experimental. Engine implements the authoring and isolated Play
boundaries for this local creator loop. Running it in Studio requires a
source-matched Native Host build and Studio's own exact-source launch
qualification; independent repository heads are not a combined release:

```text
Create/Open Project
        ↓
Author Instances and Luau
        ↓
Save / Undo / Redo
        ↓
Play in an isolated runtime DataModel
        ↓
Rendering, physics, input, scripts, animation and gameplay
        ↓
Stop
        ↓
Return to the unchanged authoring document
```

### Recent Engine changes

- [Native reactive state](docs/src/content/docs/developing/reactive-state.mdx) supports scoped bindings, collections and animation. [Beacon Outpost](samples/BeaconOutpost/README.md) demonstrates an interactive HUD.
- [TweenService](devdocs/CurrentArchitecture/TweenRuntime.md) animates eligible properties and manages playback conflicts.
- EditorHost supports revision-checked terrain samples and bounded palette previews. The engine also retires live physics references when their targets are destroyed.

Implemented systems include:

- generation-safe Instance identity and explicit lifetime/ownership rules;
- an authoritative DataModel and validated mutation gateway;
- ordered change journals, project revisions, transactions, Undo/Redo, and deterministic persistence;
- native classes plus runtime schema support for custom classes, class extensions, custom enums, Attributes, and Tags;
- Luau execution, tasks, signals, Script/ModuleScript authoring, bounded diagnostics, and capability-aware native boundaries;
- renderer-neutral immutable render publication, editor picking, lighting/environment foundations, skeletal animation, GPU skinning, and semantic animated attachments;
- backend-neutral rigid physics with Box3D plus a separate deformable/XPBD path;
- player lifecycle, default engine-shipped Luau input/camera/locomotion policy, kinematic character movement, and root-motion authority;
- server-authoritative networking with bounded protocol handling, scheduling/backpressure, reliable/unreliable/sequenced delivery, RemoteEvent/RemoteFunction semantics, GameNetworkingSockets integration, prediction/reconciliation, interpolation, spatial relevance, and bounded Character publication;
- packaged player/server execution paths and project packaging infrastructure;
- a public versioned EditorHost boundary used by the separately authored Gargantuan Studio.

The project is developed against explicit ownership and trust-boundary invariants. Renderer state, Studio state, replication projections, snapshots, and caches are intentionally non-authoritative views of the live DataModel.

## Architecture at a Glance

```text
                    Gargantuan Studio
                         │
                 versioned EditorHost IPC
                         │
                         ▼
Authoring commands ──> MutationGateway ──> Authoritative DataModel
                                             │
                      ┌──────────────────────┼──────────────────────┐
                      │                      │                      │
                      ▼                      ▼                      ▼
                ChangeJournal       Render Publication       Replication
                      │                      │                      │
                      ▼                      ▼                      ▼
             Studio projections       Renderer backend       Network peers
```

Important architectural rules include:

- the DataModel owns live Instance state and authoritative mutation;
- `ObjectId` identity is generation-safe and never pointer-, path-, or name-based;
- external mutations are bounded, validated, authorized, and committed atomically;
- rendering consumes immutable published value data rather than traversing the live graph;
- Studio receives DTOs, schema, journals, stable IDs, and pixels through EditorHost rather than linking to engine internals;
- transport identity is distinct from Player identity;
- backend implementations such as Box3D, SDL GPU, serialization libraries, and GameNetworkingSockets sit behind Gargantuan-owned semantic boundaries where replacement is expected;
- Luau is a product-level runtime choice rather than a generic replaceable scripting backend.

For the current invariant and subsystem map, start with [`AICONTEXT.md`](./AICONTEXT.md) and [`docs/architecture/README.md`](./docs/architecture/README.md).

## Gargantuan Studio

[Gargantuan Studio](https://github.com/GantriaEngine/gargantuan-studio) is a separate
editor whose primary UI is LUI with Luau-owned workflows. Its Native Host owns
windows, processes, IPC and frame lifetimes. Engine's public EditorHost owns
authoritative project state, source commits, revisions, persistence and Undo/Redo.
Studio does not link against private engine internals.

Studio presents project, document, source, asset and viewport tools through
bounded commands and non-authoritative projections. Its owning
[architecture](https://github.com/GantriaEngine/gargantuan-studio/blob/main/ARCHITECTURE.md)
and [LUI integration record](https://github.com/GantriaEngine/gargantuan-studio/blob/main/experiments/LuiStudio/README.md)
define workflow support, source pins and UI qualification limits. Avalonia is
a frozen historical reference.

Historical integration reference: Engine `b5df1e7b1b80da27158ea794626f90a8ebd8a6d2` with Studio `dc960b5433b73e1d305548e0dc5a8dfc0d9cf2f3` retains its original source-bound scopes and limits in the [source reconciliation report](devdocs/DocumentationReconstruction/AccuracyReport.md). These original identities remain historical provenance.

## Current development evidence and product boundaries

Development source is `3e5f4d36e6663eb1a69dc40a9971e3e8574bdb39`: four accepted implementation/tooling corrections after I1 and one documentation-only fixture-provenance clarification. Product qualification is closed at the named bounded scopes below. Private archival recovery, the local public-history review and any future publication have separate gates; no whole binary is labeled as built from this final source merely because the development/tooling source advanced.

The retained Studio pairing uses Engine/EditorHost runtime source `84fce4fa6562ad8d77d2245b688af7b5b06ebb85` (I1 checkpoint `1b20509a67b85efb586da4dcc0fa99e2fdbfe6fd` supplies the corresponding documentation/test closure), Studio App `d3148d2f6446e3c39d4cd942fa3b94317be4d911`, and native LUI `d02c32984cea56a59111863cfacca48e0bc405da`. Actual semantic passes cover SceneSource, BeaconPlayStop, GUI preview, runtime-input inspection, runtime profiling and GUI package Build, at their original driver epochs. RootDebug, AssetImport, AssetPreview and CharacterComposition remain failed and unqualified in the broader frozen-product runs. GUI Build did not launch a Player; full GUI Build-and-Run lacks the supported owned userdata/profile boundary. These results establish named private creator workflows rather than broad debugger, animation or Character authoring readiness.

The newer private GNS Player is a separate one-TU producer on native base `1b20509a67b85efb586da4dcc0fa99e2fdbfe6fd` with the selected `64421703f9875048046cfb1d766f8006d916b492` Player correction. It has not replaced the retained Studio kit. Its fresh fourteen-case batch passed thirteen cases and failed the complete multiplayer case at the existing owned-server image-path check. Later settings/role/timeline controls and replacement timing did not run. The failure and its output-only diagnostic remain failures, with no inferred fix, whole-suite or latency claim.

The streamed Terrain/Character/script/persistence journeys and flat resident population/navigation cases are separate supported workloads. Two control, observed and competing journey repeats completed with their actual delivered-work/resource/retirement witnesses; historical compatibility separately used the exact retained old Creator producer and fresh copied reopen slots. These results establish neither one scene with all subsystem maxima nor general user-save compatibility. Observed captures are actual Play-target readbacks, but their presentation records remained Edit/inactive: no Play GPU/submission timing or causal observer-overhead claim follows. Fresh aggregate revisit is separate from durable reopen.

The original `64421703f9875048046cfb1d766f8006d916b492` recipient source completed its five-target compile; that original whole receipt remains failed at its old embedded-source reader. A later read-only audit verified both unchanged 69-file stock Player/Server runtime kits and recovered the exact original source ZIP from their unchanged legal notices using the separately staged corrected reader. The final source archive preserves all covered C++/build/generator/dependency inputs through the recorded component-equivalence bridge; it was not itself compiled. Runtime-kit integrity/source recovery is separate from an assembled game package or public binary distribution.

Selected Node source is `de852b2503b0a2f3d4e85e5eb9d9c33d01e86bba`; no new composed hosted adapter/image/TLS/trust/session qualification is established. Physical input/display/audio/network endpoints and production MSVC19.50+ public-binary qualification remain unqualified. No production deployment or remote repository transition occurred. The exact ClockworkWisp and ClockworkCharm project fixtures have recovered original local-generation provenance under the existing MPL terms; see their [fixture provenance](samples/CreatorCharacter/README.md). This is not a license clearance for unrelated assets. Intended organization access and separate publication approval remain prerequisites.

## Related Repositories

The wider Gargantuan project is split across several repositories:

| Repository | Purpose |
| --- | --- |
| [`gargantuan`](https://github.com/gmoddev/gargantuan) | Core engine, runtime, EditorHost, networking, packaging, rendering and physics boundaries |
| [`gargantuan-studio`](https://github.com/GantriaEngine/gargantuan-studio) | LUI authoring environment, Native Host and Studio-side tooling boundary |
| [`gargantuan-node`](https://github.com/gmoddev/gargantuan-node) | Go backend-service foundation for Core discovery, DataStore, player authentication, entitlements and diagnostics |
| [`gargantuan-mcp`](https://github.com/gmoddev/gargantuan-mcp) | Conservative MCP server for bounded Studio-backed inspection and opt-in authoring operations |
| [`gargantuan-telemetry`](https://github.com/gmoddev/gargantuan-telemetry) | Optional replaceable Rust telemetry library and C ABI for crash/performance reporting |

These repositories are intentionally separated by explicit process and protocol boundaries rather than sharing engine internals.

## Building

Clone recursively because the engine uses Git submodules:

```bash
git clone --recursive https://github.com/gmoddev/gargantuan.git
cd gargantuan
```

The current development workflow uses CMake, Ninja, Just, Rokit/Lute-generated class sources, and `glslc` for shaders.

Typical setup:

```bash
rokit install
lute tools/classgen
just configure build_type=Release
just build
```

The exact platform prerequisites and validation commands are documented in [`devdocs/Compiling.md`](./devdocs/Compiling.md).

The build produces the engine executable as well as separate player and packaging targets. Optional GameNetworkingSockets support is controlled by CMake configuration.

## Runtime Example

```lua
local Workspace = game:GetService("Workspace")

local Part = Instance.new("Part")
Part.Name = "RuntimePart"
Part.Size = Vector3.new(4, 1, 4)
Part.CFrame = CFrame.new(0, 3, 0)
Part.Anchored = true
Part.Parent = Workspace

print("[Gameplay:Spawn]", Part:GetFullName())
```

Code executed during Play operates on the isolated runtime DataModel. Stopping the session destroys runtime-only state and returns Studio to the authoring project rather than merging gameplay mutations back into it.

## Networking

Networking is designed as an engine subsystem rather than a thin socket wrapper. The current implementation includes:

- bounded hostile-input handling and versioned protocol contracts;
- deterministic simulated transport for validation;
- scheduling, priorities, admission and backpressure;
- optional Valve GameNetworkingSockets transport;
- structural replication and peer-specific materialization;
- reliable, unreliable, and sequenced delivery semantics;
- bounded RemoteEvents and request/response RemoteFunctions;
- production-style session and Player/Character lifecycle handling;
- Character prediction, reconciliation, interpolation, root-motion authority and variable-rate publication;
- server-owned spatial regions, relevance, enter/leave/reentry, and owner-character pinning.

Production account identity, discovery/matchmaking orchestration, and the final online service integration are still evolving.

## Backend Services

`gargantuan-node` provides the current backend-service foundation. Its implemented contracts include Core registration/discovery, Diagnostics, revisioned key/value and document/query DataStore services, player authentication, and entitlement checks over generated protobuf/gRPC APIs.

The engine is not required to depend on a Node process for local/offline execution. Online identity and service authority are designed as explicit optional boundaries rather than assumptions embedded into the core runtime.

Packaged `GargantuanServer` uses local package content by default. A deployment
that builds the optional Node ContentStreaming adapter can select it explicitly:

```text
GargantuanServer --bind 127.0.0.1:46000 \
  --content-provider node \
  --content-residency on-demand \
  --content-node-endpoint node.example:7443 \
  --content-node-root-ca deployment-root.pem \
  --content-node-token-env GARGANTUAN_NODE_TOKEN
```

Node mode is TLS-only and reads the workload token from the named environment
variable; no literal-token CLI is provided. These are trusted Server deployment
options, not package, Player, client-protocol, or Luau settings. Explicit Node
selection fails closed and never falls back to local content.

## Experimental Scope

Gargantuan is not feature complete and should not yet be considered a production replacement for established engines.

Major areas still under active development include broader gameplay APIs, asset import/cooking, final rendering/material systems, debugger/profiler UX, collaboration and multiplayer Studio orchestration, production account/session infrastructure, packaging/distribution polish, and wider platform validation.

Current verified defects and engineering gaps are tracked in [`KNOWN_ISSUES.md`](./KNOWN_ISSUES.md). Roadmaps and future-architecture documents should not be read as implemented behavior.

## Documentation

The repository contains both current and historical/future design material. When documents disagree, tests, enforced invariants, and verified current architecture take precedence.

Useful entry points:

- [Developer reference](docs/src/content/docs/index.mdx) — getting started, architecture, APIs and subsystem guides;
- [Inventory and reconciliation](devdocs/DocumentationReconstruction/AccuracyReport.md) — source pins, independent review and integration gate;
- [`AICONTEXT.md`](./AICONTEXT.md) — compact architecture and subsystem routing map;
- [`docs/architecture/README.md`](./docs/architecture/README.md) — architectural authority and documentation structure;
- [`docs/invariants/Core.md`](./docs/invariants/Core.md) — core invariants;
- [`devdocs/CurrentArchitecture/`](./devdocs/CurrentArchitecture/) — detailed subsystem contracts and implementation notes;
- [`devdocs/Compiling.md`](./devdocs/Compiling.md) — build and test workflow;
- [`KNOWN_ISSUES.md`](./KNOWN_ISSUES.md) — verified current defects/gaps.

## Relationship to the Original Gargantuan

This project retains provenance from the original [Team Fireworks Gargantuan](https://github.com/teamfireworks/gargantuan) codebase and remains distributed under its applicable open-source licensing terms.

The current `gmoddev/gargantuan` codebase, however, has accumulated substantial independent architecture and implementation across editor integration, mutation/persistence semantics, runtime schema, networking, Character systems, security boundaries, physics/render isolation, packaging, and related services. New users should evaluate this repository as its own evolving engine rather than assuming behavior, compatibility, roadmap, or contribution practices from upstream.

## License

Gargantuan is licensed under the [Mozilla Public License 2.0](./LICENSE.md).
