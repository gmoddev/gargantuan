---
status: current
owner: networking
last_verified: 2026-11-28
---

# Authenticated spatial session candidate

The [accepted composition](../../docs/adr/AuthenticatedSpatialSessions.md) adds
[GSES 21/22](../../docs/protocols/Authenticated-Spatial-GSES-v21.md) for spatial
sessions with authenticated provider admission. This is implementation status;
execution and promotion identities belong in campaign qualification records.

The prior blocker was structural: versions 19/20 omitted Terrain/domain profile
negotiation while 17/18 carried no provider proof. Configuration and package hosts
therefore rejected their combination. The new hello retains proof, advertised
limits, optional distribution identity and exact Terrain binding. Decoding
normalizes authenticated spatial acceptance/Ready to 21 while preserving wire
22's package identity. Existing profiles are not reinterpreted.

Native transport identity is checked before the proof enters the client send
queue. A remote server requires native listener identity and the existing
IGameAdmissionProvider; a remote client requires its nonzero pinned public key
and opaque grant. The development escape hatch cannot authorize remote spatial
traffic. Authentication and visibility remain separate: after approval, the
server creates a qualified Player and resolves its trusted initial audience.
Standalone Player admission/connection-retirement logs expose only fixed phase
text and the numeric `DisconnectReason` from the existing GameSession result.
They omit raw backend diagnostics, identities, arguments and proofs. This does
not change event ordering or admission; a transport disposition alone does not
attribute a physical failure to a firewall or another network component.

While approval is pending, each peer owns a bounded reservation rather than a
BlockGrid peer or Terrain job. The eight-spatial-peer and four-concurrent-Terrain
ceilings include pending reservations. Successful owner creation transfers that
reservation into the current content state; denial, timeout, disconnect and Stop
retire the peer and release its provider request. Late callbacks cannot revive
the connection. A refused profile never reaches the identity provider.

Existing structural replication, native Terrain validation/collision, BlockGrid
installation fences, geometry disclosure, asset pins and motion protections are
used unchanged. Ready is not a universal assertion that every possible grid has
arrived: per-grid coverage/placement receipts continue to gate native motion and
queries. Terrain bootstrap requires the current complete verified spawn window
and collision readiness. Named-domain transfer remains a separate protected
operation. Reconnect allocates a new session/replication lifetime and needs a
fresh provider grant before current authoritative state can be disclosed.

Player/Server package hosts permit this composition for admitted distributed
spatial content and trusted authenticated grants. Application menu hosting,
launcher invitations and existing LAN/Node directory acquisition reach the same
configuration. No new gameplay discovery provider or network transport is added.
Spatial pooled ReliableService remains unsupported and rejected; this patch
does not qualify a pooled-service funding contract for native content.

Trusted Dedicated Server spatial packages may carry complete authored Workspace
and named-domain Terrain in Development or Release. Build and load both require
the Workspace digest to match the runtime-distribution pin; complete admission
also compares the pin's spacing with the admitted GTMF grid. Every referenced
domain manifest/chunk and grid segment still passes the ordinary exact hash,
identity, size and closure-count checks. Release does not enable partial terrain
admission: LoopbackDevelopmentClient remains restricted to an unmanaged trusted
Development client without an application. Distributed Players carry only the
public Workspace pin and eligible code/assets, with no GTMF/GTCH, private-domain
state or authoritative project document. Package support does not authorize a
Release server to accept an unauthenticated terrain session; native host identity,
trusted proof admission and the existing ReliableService rejection remain gates.
Shared BlockGrid asset pins are captured from the admitted project's rooted
audience policy before runtime-distribution metadata and client identity are
formed. Capture does not resolve that policy's existence against process cwd.
The installed staging fixture rejects missing/mismatched public pins before
starting native roles; delivered client assets alone do not establish a pinned
server disclosure authority. Its public cell wait emits one bounded diagnostic
per gameplay generation without changing the mandatory readiness proof.

Owned paired-server snapshots preserve the logical profile and project scope,
but use `Paths::GetNativePath` for Windows snapshot/profile IO. The internal
snapshot root retains this spelling through exact manifest/content validation,
the native owned child executable launch and destructor removal. Windows child
cwd is explicitly the trusted parent's executable directory from SDL_GetBasePath,
which must be absolute and below MAX_PATH. Windows rejects a longer child cwd
even with an extended executable path. The parent cwd is never changed and no
arbitrary inherited cwd is substituted; Server derives its admitted package
and runtime roots from its own executable independently. Reparse denial,
caller-pinned manifest, paired project/revision,
trusted-server audience and complete closure checks remain mandatory. The
240-character package publication policy is separate and unchanged: a runtime
profile is not a package output destination. The Windows
`gargantuan_private_server_snapshot_long_profile` regression stages ordinary
short-path packages, rejects a forged manifest, copies/admit-checks the real
pair below a profile longer than 300 characters, invokes the production owned
child channel with both a short Server `--help` baseline and the long snapshot,
checks zero child exits, unchanged parent cwd and snapshot cleanup. Numeric
creation/exit diagnostics distinguish Win32 failure from a child startup failure;
it records no
private channel bytes. Full startup/admission remains the installed GNS gate;
new long-path source requires actual candidate execution before qualification.

The focused gargantuan_authenticated_spatial_protocol gate checks codec denial
and existing nonspatial admission regression paths. The hybrid executable
gargantuan_authenticated_spatial_tests checks real Terrain/BlockGrid fields with
simulated transport, including preapproval disclosure denial, capacity,
identity retention, private-domain rejection, edits, fresh reconnect, wrong
binding/key and stale callbacks. Native GNS remains process-exclusive: creating a Server and
Client adapter in that executable is not a supported native qualification path.
The `gargantuan_authenticated_spatial_gns` CTest instead uses the installed
host/guest process controller on Windows with SQLite and GNS enabled. Its identities/proofs are
fixture-owned, not live Steam/Node credentials. Its checks cover installed package
admission, public grid/query/edit and Terrain collision, private disclosure denial,
GUI hydration, fresh-grant reconnect, spent-grant rejection and durable edit replay.

The [installed host/guest fixture](../../tests/StandaloneAuthenticatedSpatial.md)
stages Release packages for a separate two-process or two-PC gate, including
fresh-grant reconnect, spent-grant rejection and committed edit replay through a
new owned Server. Its loopback controller stages exact packages, owns role/native
descendants in a kill-on-close Windows job, enforces a total deadline and relays
one-use grant frames only in bounded transient pipes. Public Evidence.json records
LoopbackProcesses, typed role dispositions and an empty cleanup job; it never
contains private frames or grants. This source correction requires actual native
execution before a pass can be recorded. It does not modify the pinned physical readiness probe.
The staging-only child retains a bounded 64 KiB public diagnostic tail in
Stage.log; host/guest private pipe output is still never retained.

Durable provider replay, separately installed client/server processes, physical
non-loopback operation, current world-candidate codecs and authenticated internet
deployment require their corresponding integration gates. Component source alone
does not establish those qualifications or a production latency envelope.
