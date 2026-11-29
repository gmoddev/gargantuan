# Installed authenticated spatial acceptance

This fixture extends the existing standalone host/guest launcher and spatial
package workload. It does not replace the physical-qualifier's pinned readiness
probe or its capture provenance. It changes no firewall, routing, adapter,
service or platform-account configuration.

Stage from the final integrated binaries on the leased native worker:

```text
python -B tests/StandaloneAuthenticatedSpatial.py stage --fixture <gargantuan_spatial_construction_integration_tests.exe> --packager <GargantuanPackager.exe> --player-runtime <RuntimeDistribution> --server-runtime <ServerRuntimeDistribution> --output <fresh-owned-staging-directory>
```

Staging produces validated, relocated Release packages Server, SharedHost,
SharedGuest and SharedReplay, plus HostFixture.json with exact manifest/content
pins. Project is an isolated fixture; canonical Groundwork is untouched. Transfer
only SharedGuest to the guest as its distributed installation. The stage verifies
that client packages contain neither Terrain chunk bytes nor private tile data.
Every package must carry the same exact shared grid asset pins, including each
AssetId explicitly declared in the project's audience policy. Staging rejects
missing pins before native roles start; copied client assets alone cannot
authorize server grid disclosure. HostFixture.json retains the public pin map.
Staging is not execution evidence.

For the single-PC native GNS gate, build
`gargantuan_authenticated_spatial_gns_fixture` (the spatial fixture, packager and
both runtime-distribution dependencies), then run CTest
`-R ^gargantuan_authenticated_spatial_gns$`. This test is registered only with
Windows, SQLite, GNS, the spatial integration fixture and Python available.
It replaces the invalid in-process Server+Client GNS test without weakening
production process exclusivity.

```text
python -B tests/StandaloneAuthenticatedSpatial.py loopback --fixture <gargantuan_spatial_construction_integration_tests.exe> --packager <GargantuanPackager.exe> --player-runtime <RuntimeDistribution> --server-runtime <ServerRuntimeDistribution> --output <owned-evidence-parent>
```

The controller creates a unique child under the evidence parent, stages packages
and launches separate hidden host and guest roles. A startup pipe barrier keeps
each role from creating native descendants before joining the controller's
kill-on-close Windows job. Private Publish/Refresh/completion frames pass only
through bounded pipes. Raw role stdout/stderr, proof environment and grants are
never printed or persisted. Each role retains its normal native Player logs.
The staging child handles no admission frames and retains the last 64 KiB of
its public stdout/stderr in Stage.log, including packaging errors. This output
is drained separately from the private host/guest protocol.
Stage and role execution share a default 240-second deadline (bounded option
60..300); cleanup independently checks the owned job becomes empty. Unexpected
remaining native descendants fail acceptance even when cleanup can retire them.
No unrelated process is enumerated or terminated.

After the role processes exit successfully, NativeTeardown allows at most two
seconds, within the existing overall deadline, for the owned job to empty
naturally. Role process handles alone do not prove that all descendants and
Windows job accounting have retired. Evidence records initial/final active
counts, bounded samples and any remaining job-owned PID/image basenames/exit
state. No argv or environment is inspected. Zero active processes is required
before forced cleanup; a timed-out drain remains a failed acceptance even if
the later cleanup succeeds. Validated functional receipts remain retained on
that failure. The earlier failure without these snapshots does not establish
which descendant remained active.

Evidence.json records only validated public role receipts, manifest/controller
hashes, role exit codes, elapsed time and cleanup outcome. A failure records its
phase and exception type without echoing private frame content. Its scope is
always LoopbackProcesses; it establishes no physical/internet deployment claim.
`gargantuan_authenticated_spatial_controller` separately checks malformed-frame
denial, private-data receipt rejection and actual role/descendant job cleanup.

After both endpoint inventories, source/runtime provenance, normal-LAN addresses,
existing network permissions and resource lease are established, run the roles
through an orchestrator owning their encrypted SSH pipes. Relay the host's
Publish/Refresh frames directly to the guest and guest completion back to the
host. Never print or persist those bounded private JSON frames: they contain
one-use grants. Each stdin barrier times out after 30 seconds. Use hidden
processes with persistent role logs, not chat timing.

```text
python -B StandaloneAuthenticatedSpatial.py host --package <host-stage-root> --profile <fresh-host-profile> --address <host-LAN-IP> --port <existing-authorized-UDP-port>
python -B StandaloneAuthenticatedSpatial.py guest --package <SharedGuest-install> --profile <fresh-guest-profile> --address <host-LAN-IP>
```

The host owns its installed dedicated Server and owner Player. The other PC owns
its installed guest Player. Distinct hostnames, endpoint, session identity and
exact guest manifest are checked. Preserve unrelated processes and captures;
do not manipulate a probe belonging to another campaign.

Each of two guest gameplay generations must prove public BlockGrid/channel state,
slab/cell raycasts, denied private channel/domain disclosure, denied client
mutation, actual authoritative edits, live authority progression, streamed Terrain
collision and owner GUI hydration. Reconnect requires a fresh native grant.
Replaying the spent first grant must fail through the installed application.

Native Luau log records bracket each guest generation. Every required proof
must occur inside each distinct window; duplicated diagnostic forwarding from
one generation cannot satisfy the other. Each generation has a bounded
three-second observation window after joining; this is a fixture allowance,
not a latency measurement. One-time public phase codes distinguish missing grid,
authority attributes, face attributes, channel schema/value and remote admission.
The fixture adds its GUI to the existing unique StarterGui service.

The authority explicitly commits the intended typed channel values together
with its Brick replacement. Definition changes reset channel overrides, so a
bare replacement would otherwise invalidate the fixture's own signal predicate.
Immediate read-back checks both geometry and state. Catalog reads retry only
Busy within bounded attempts/time; uncertain mutations are never blindly retried.

The owner retires the multiplayer Server, reopens the same stable world through
a new owned private Server, and proves that a successful DataStore commit was
replayed into a fresh BlockGrid. This is bounded game-authored persistence across
actual process replacement, not implicit bulk-world auto-save. The new gameplay
VM must print its verified cell/query receipt into Owner.log. Final teardown must
withdraw the listing. Result.json files hold manifest pins and dispositions,
never proofs or privileged credentials.

`--allow-loopback` on both roles permits a single-PC installed-process gate,
whose receipt says LoopbackProcesses. PhysicalNonLoopback requires distinct
hosts and a non-loopback address. Neither mode establishes internet deployment,
live Steam/Node verification, pooled-service funding, packet-capture proof or
indefinite performance guarantees. Record source, binary/package hashes and
both evidence directories separately with actual execution results.

The [installed two-PC controller](StandaloneAuthenticatedSpatialPhysical.md)
prepares a bounded worker-host/local-guest attempt using these same roles and
transient encrypted SSH frames. Its source and mocked tests are preparation;
physical acceptance still requires actual endpoint execution and cleanup receipts.
