---
status: current
owner: process-bootstrap
last_verified: 2026-12-30
related_code:
  - src/telemetry/
  - src/Main.cpp
  - include/gargantuan/editor/EditorHost.hpp
  - src/editor/EditorHost.cpp
  - tests/OptionalTelemetryTests.cpp
related_adrs: []
---
# Optional telemetry host integration

## Ownership and availability

Telemetry is an optional process-level observer. `Main.cpp` owns one
`telemetry::OptionalTelemetry` for the complete Engine or EditorHost process;
it is not owned by `Engine`, `DataModel`, `EditorHost`, a project, or a Play
session. The adapter contains the only telemetry ABI calls in this repository.
The callback accepted by `EditorHost::Run` is a generic fail-open process
observer used only to check a cached performance deadline after a request.

Crash Reports and Performance Snapshots default disabled. With both
disabled, the V1 adapter does not try to load a library, create telemetry storage,
register crash observation, or start telemetry work. Standalone Engine enables
a category only through the explicit process arguments
`--telemetry-crashes` and `--telemetry-performance`.

Studio-launched EditorHost accepts the three closed environment fields
`GARGANTUAN_TELEMETRY_CRASHES`, `GARGANTUAN_TELEMETRY_PERFORMANCE`, and
`GARGANTUAN_TELEMETRY_LAUNCH_ID` only in `--editor-host` mode when the launch
token has Studio's random 64-lowercase-hex form. A standalone Engine never
treats ambient values as consent. The launch ID becomes only the child's
nonpersistent parent-launch correlation ID; the EditorHost creates its own
random launch ID.

## Discovery and ABI negotiation

The normal path is derived from the operating system's current executable
location, never the working directory, project root, `.gargantuan`, `PATH`, a
script location, or project input:

| Platform | Executable-adjacent filename |
| --- | --- |
| Windows | `gargantuan_telemetry.dll` |
| Linux | `libgargantuan_telemetry.so` |
| macOS | `libgargantuan_telemetry.dylib` |

Windows uses `LoadLibraryExW` with DLL-directory and system-directory search
constraints. Unix-like hosts use `dlopen` with immediate, local resolution.
The V1 adapter resolves exactly `GargantuanTelemetry_GetApi`, requests major ABI
1 with its caller table size, and validates the returned ABI, structure size,
and every required V1 function pointer before initialization. There is no
static telemetry link and Rust is not an Engine build dependency.

An absent image is a silent `Unavailable` state. An invalid image, missing
export, incompatible/short API table, initialization failure, caught ABI
exception, or unhealthy runtime status produces at most one fixed stderr
diagnostic and permanently changes that adapter to no-op. No diagnostic uses
EditorHost stdout. Initialization failure unloads the not-yet-owned image;
after successful initialization V1 remains mapped until process exit. Shutdown
uses a 100 ms best-effort flush request and contains every returned error or
exception.

## Independent calibration capability

`telemetry::CalibrationSharing` is an optional process owner with a separate,
default-off opt-in. Neither existing consent bit, launch information nor any
environment field enables this path. When disabled it does no discovery,
collection or export. When enabled at host setup it uses the executable-adjacent
library and resolves **only** `GargantuanTelemetry_GetCalibrationApi` with
version 1. An absent or older library, wrong size, missing function, wrong
version or refusal closes this path without affecting local calibration or V1.
No V1 initialization, launch ID, event envelope, timestamp, storage path,
performance schedule or transport is involved.

The exact two-function table contains `SetConsent(u32)` and
`Submit(const CalibrationSampleV1*)`. The input is six 32-bit words in order,
size 24, version 1, three cost bands (upload, submission, synchronization,
each 0 through 2) and a zero reserved word. The Rust owner retains at most
four canonical bytes in volatile memory, version and those three bands. One
attempt per owner is allowed. A refusal, drop or error has no retry. Explicit
revocation and shutdown disable offers and ask the library to purge the slot
immediately, even after a failed offer. Revocation is final for that session.
The library stays mapped until the host owner is destroyed.

There is **no external calibration transmission**. A single aggregate cannot
establish anonymity. Network addresses and timing can link otherwise coarse
observations. Any future transport requires separate review and consent.
Only a qualification build exposes an in-memory test reader. The host tests
accept `--calibration legacy|release|sink <library>` to verify these binaries
without using any collector.

In a standalone graphical process the combination
`--grid-calibration auto --share-grid-calibration` permits the one
in-memory aggregate. Automatic control alone, profile reuse, V1 crash
consent and V1 performance consent all leave sharing disabled. Omit the
sharing flag on the next launch to keep it off. The host closes the
channel through `GridSession::RevokeSharing` and on teardown, with no
retry or buffered export. Local calibration can continue after revocation.
This is an engineering test sink. There is no collector or IP anonymity
guarantee. The [host capacity checks](RendererBackendBoundary.md#safety-and-decisions)
precede any offer.

## Exact Engine and EditorHost V1 data

Initialization forwards only:

- the closed component (`engine` or `editor_host`);
- fixed application version `0.0.0`, build ID `gargantuan-main`, and build
  configuration `debug` or `release`;
- a random per-process launch ID and optional random Studio parent launch ID;
- the two category bits; and
- an absolute application-local telemetry storage directory.

The current host integration supplies no collector endpoint or routing key.
A distributor operating a collector must supply those as trusted build/install
configuration without accepting project input.

Controlled-fatal reports contain only a fixed host-owned numeric failure code,
the current closed phase, process uptime, and zero host-supplied frames. Raw
exception text and logs remain in the existing local error path and never enter
the telemetry report. When Crash Reports consent is active, the V1 library owns
its documented Windows unhandled-crash observer and bounded crash spool.

Engine performance observation maintains only a fixed in-process accumulator:
frame count, saturating total/average, maximum, count above 50 ms, and eight
fixed buckets with upper bounds 8.333, 16.667, 25, 33.333, 50, 100, 250, and
1,000 ms. Approximate p50/p95 are derived from those buckets. A frame performs
no allocation, lock, telemetry ABI call, storage, or network operation before
the cached V1 due uptime. At that due point the adapter submits one fixed
snapshot and refreshes the library-owned schedule. EditorHost supplies no frame
block and polls only after bounded protocol requests.

## Explicit exclusions

The adapter has no arguments or fields for project path/name, script source,
Output/log text, usernames, machine name, environment contents, account IDs,
Instance names, persistent identifiers, command lines, input, screenshots,
minidumps, DataModel pointers, Studio documents, Luau values, or arbitrary
events. It does not traverse or serialize project state. Only the three closed
Studio child-policy environment values are read, and their names/values are not
forwarded as arbitrary environment data.

## Consent, revocation, and deployment

Engine command-line category choices last for that process. `SetConsent`
remains a narrow adapter operation so a host-owned preference surface can apply
revocation without exposing the ABI elsewhere; V1 performs its queue/spool
purge. An adapter that has already degraded still applies consent reductions to
its local collection gates and forwards them to the initialized V1 library; it
never re-enables a category from that state. Studio owns its separate persisted
preferences and invokes the same ABI transition before saving a revoked choice.

A distribution opts in by placing the correctly named library beside the
corresponding executable and establishing explicit local consent. The Engine
build never copies, downloads, repairs, or requires it. A distributor opts out
completely by omitting or deleting that single library; Engine startup,
EditorHost startup, project open, Play/Stop, Save, and shutdown retain their
ordinary paths.

## Verification

`gargantuan_optional_telemetry` builds host-independent fake dynamic libraries
and covers all-disabled, absent, valid, wrong ABI, short table, missing export,
initialization failure, runtime submission failure, shutdown failure,
independent categories, revocation after runtime degradation, repeated
phase/Play-style lifecycle, fixed
crash/performance structures, and forbidden-data canaries. The fake libraries
are test targets only and are never deployed with the Engine.

## Deferred cross-repository ABI manifest

The host tests and telemetry repository's C/C#/Rust harnesses independently
exercise ABI V1, but no release artifact mechanically binds the two repositories.
A later contract-release milestone should have `gargantuan-telemetry` publish
`contracts/telemetry-abi-v1.json` beside its library. The deterministic manifest
must contain the export name, ABI version, status/enum values, API-table slot
order, and every public structure's size, alignment, field name, type, offset,
and array extent. Telemetry CI should generate and compare it from the normative
C header; Engine CI should compile a tiny consumer that compares its C++ view
against the pinned manifest for the telemetry release it packages. This is a
conformance artifact, not a runtime dependency or replacement for ABI negotiation.
