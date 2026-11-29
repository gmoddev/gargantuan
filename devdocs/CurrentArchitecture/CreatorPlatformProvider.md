---
status: current
owner: standalone-host
last_verified: 2026-11-28
related_code:
  - include/gargantuan/platform/CreatorPlatform.hpp
  - src/platform/SteamCreatorPlatform.cpp
  - src/platform/CreatorPlatform.cpp
  - src/runtime/CreatorPlatformRuntime.cpp
  - src/host/player/SessionDirectory.hpp
related_adrs:
  - ../../docs/adr/OptionalCreatorPlatformProvider.md
---

# Optional creator platform candidate

This is implemented development source. The Windows SDK165 adapter linked in
the integrated native build; parser/runtime, adapter ownership/deadline and GUI
tests passed. The adapter ownership tests use a deterministic SDK stand-in.
Actual SDK initialization, lobby discovery/membership and empty content queries
were also exercised against the private development application, as scoped
below. Trusted broker handoff and compatible Workshop item download/read remain
separate gates.

## Build and composition

The default build has no Steam SDK or DLL dependency. Set
`GARGANTUAN_WITH_STEAMWORKS=ON` and `GARGANTUAN_STEAMWORKS_SDK_ROOT` to an external
authorized SDK directory containing `public/steam/steam_api.h` and x64
redistributables. Windows/Linux x64 are the initial optional build targets.
CMake stages the actual redistributable and attribution into the normal
manifested runtime distribution. Only known steam_api64.dll/libsteam_api.so and
Steamworks notice names extend the existing bounded runtime allowlist. No
publisher credentials or SDK sources are packaged.

The licensed adapter is a separate optional `gargantuan_steamworks` native-host
library, excluded from the core source glob. Its SDK include path and feature
define are private. Only the opted-in Player host/probe links it; toggling Steam
support does not add an SDK dependency or compile definition to every core source.
Dedicated Server distribution remains independent of this client SDK library.

`GargantuanPlayer --steam-app-id <project app>` requests the optional provider.
Steam's actual launch/development context must initialize the same AppID; a
mismatch rejects provider availability. Engine code contains no game-specific
AppID. This path does not restart Steam, open modal errors, alter commercial
configuration, publish an application or create credentials. An ordinary offline
launch constructs None and does not call the Steam SDK.

One native owner initializes the process-global SDK. Callback pumping occurs on
the application host thread. The application operation broker is distinct from
authoritative gameplay VMs and tears down before their enclosing host resources.
`ApplicationService:GetPlatformCapabilities()` returns a frozen per-capability
snapshot; availability follows the actual SDK and logged-on state. The provider
is optional and failures leave the offline application usable.

## Lobby and server discovery

ApplicationService exposes FindPlatformLobbies, CreatePlatformLobby,
JoinPlatformLobby and LeavePlatformLobby. Operations support Await, GetResult,
GetState, GetProgress, Cancel, Completed and ProgressChanged. Each application
and native provider has at most 16 pending operations. Search has one active SDK
request and at most 32 results. Requests use a 30-second host deadline. Late
create/join completion after cancellation/timeout leaves the newly entered lobby
instead of leaking membership. At most one such native membership request stays
quarantined until consumed or shutdown. While it remains, capabilities report
`Lobbies=false`, `Error="RecoveringLobby"`, and lobby requests fail with that code.
Content remains independently available. The provider never abandons a ticket
which can still auto-join a lobby. If Steam never completes it, lobby recovery
requires normal provider shutdown; the engine does not reset the global SDK.

Synchronous idempotent LeavePlatformLobby bypasses application/provider pending
limits and the logged-on availability gate while the provider is running. It
leaves current membership and marks pending membership for late cleanup. This
allows connection retirement under full load or after loss of login. A stopped
provider still rejects work without calling the SDK. Lobby option tables are
limited to 64 Lua storage slots before iteration, including empty sparse storage.

Cancelled/timed-out ordinary query waiters release their UGC query handles and
native queue slots immediately on the next pump. Their opaque SDK calls have no
registered request callback or pointer into retired storage, and late results
are ignored. Download queries also release their handles before waiting on the
Steam-owned download. The callback receipt map is bounded to 16 and admits only
the configured application/item with a current, uncancelled download waiter.
Cancellation is not a statement that an SDK side effect rolled back. See
[Steam's query handle lifetime contract](https://partner.steamgames.com/doc/api/ISteamUGC#ReleaseQueryUGCRequest).

Real lobby queries filter the SDK's current application by stable project ID
and GargantuanProtocol=1. Metadata includes bounded Name and SessionId, membership
count/capacity and public lobby-owner identity. These are untrusted display and
discovery hints. No endpoint, grant, account token or server key is obtained from
metadata. Query results cannot confer ownership or entitlement.

`SessionService:FindServers("Steam")` runs that actual SDK search, then returns
only session IDs also present in the current trusted launcher directory, using
the launcher's validated name. Steam uses one bounded page (no cursor). The
native host requires `--session-directory-source Steam` with the existing private
directory channel. Its offers remain bound to ProjectID and player package
digest. Join acquires a fresh request-bound grant through SessionDirectory;
revocation, expiry, endpoint/key matching and replay admission remain unchanged.
Without that issuer, discovery/hosting reports BrokerUnavailable. The SDK does
not manufacture one-use proof material.

`SessionService:Host({Discovery="Steam"})` requires the optional live provider,
configured trusted broker, enrolled authoritative Server and private invitation
channel. After actual owner readiness the host publishes its existing grant
envelope with Source=Steam, creates a real project lobby carrying that native
session ID, and awaits SDK publication before succeeding. Failure follows the
existing startup discard/drain path. Leave, cancellation and connection retirement
withdraw invitations and leave membership. LAN and Node behavior are preserved.
The launcher/broker must implement Source=Steam provisioning; merely opening a
channel is not live broker qualification. Steam-backed game-server registry,
friends/invitation UX and a new gameplay transport are not implemented here.

## Live development receipt, 2026-11-29 UTC

The actual compiled adapter initialized as private AppID 5765390 and created a
project lobby. A real filtered search found that exact lobby on attempt 2 after
549 ms; owner/session/name/member/capacity metadata matched the created row.
Duplicate membership returned Busy. Leave and repeated leave succeeded, then an
attempt to join the closed lobby returned JoinFailed. QueryContent and
Subscriptions succeeded with zero items. No compatible item download or
structure hydration is established by an empty query.

Probe executable SHA-256:
`b8bd3e424a6ff3d5680bad482e36a32a02c40c2e4b7c047504fb2e03d4dad4f2`.
SDK runtime SHA-256:
`e6d9bafb9a41e42fba7b21553db49f8719027af3f0deb23ff86cfc44d60e776d`.
The separate existing Node authentication and ownership providers also passed
their opt-in live tests. These observations do not qualify the SessionService
trusted broker, a second account, or internet spatial gameplay. The private
application's commercial settings and access distribution were unchanged.

## Workshop content

QueryPlatformContent reads current-application published content in native pages
of 50, bounded to page1..1000. GetSubscribedPlatformContent reads up to 64 current
subscriptions. Details are validated against the actual consumer AppID and banned
state before exposing metadata or admitting download/read. Results include
subscription, installed, needs-update, downloading and byte-progress state.
DownloadPlatformContent uses the actual SDK download request and callback, with
at most 120 seconds before the creator operation times out. Cancellation does
not roll back a Steam-owned download, subscription or cached content.

ReadPlatformStructure rechecks details, subscription, installed/current status,
then copies only `structure.gwstructure.json` beneath Steam's native installed
content root. Native no-follow traversal pins Windows ancestors against rename
and opens the leaf against concurrent writers. POSIX uses relative openat and
O_NOFOLLOW. Reparse points, symlinks, hard links and nonregular leaves fail closed.
No script-supplied filename or path exists. The copied bytes become owned data.

The neutral version1 JSON has exactly Format="GargantuanStructure", Version=1,
ProjectId, SchemaVersion=1 and Cells. Limits are 1MiB and 1..4096 cells. Each cell
has exactly integer X/Y/Z in[-4096,4096], ASCII catalogue token Block (1..64
letters/digits/dot/hyphen/underscore), and integer Rotation0..3. Positions must be
unique. Foreign projects, unknown versions, unsupported schemas, duplicate cells,
unknown fields, numeric overflow and executable/module fields are rejected.
Returned structures and their arrays/cells are frozen. These are catalogue
descriptions, not trusted executables or automatic world edits. The game validates
block catalogue membership, placement and authoritative permission separately.
Updating/unsubscribing can invalidate later reads; previously copied immutable
data remains a snapshot. Publishing/update authoring is a separate creator-tool
workflow and is not exposed to gameplay.

## Existing identity and other capabilities

This provider does not replace Node's trusted Steam ticket/ownership path or
EntitlementService. IdentityTickets, Entitlements, Achievements, Statistics,
CloudSaves, WorkshopPublishing, Invitations and Overlay flags are false for this
surface. Their absence cannot be inferred from an SDK wrapper name. Steam
authentication is not proof of lobby discovery, Workshop support or transport
qualification. LAN, Node, independent multiplayer and offline distribution retain
their existing ownership contracts.

## Verification and owner gates

`gargantuan_creator_platform_tests` covers data parsing and rooted reads, including
cross-project/schema failures, executable fields, numeric overflow, bounds,
duplicate positions and hard links. GUI Foundation injects a native provider to
verify immutable async operations, cancellation and the Steam/trusted-directory
intersection. These are deterministic tests, not live Steam evidence.

`gargantuan_creator_platform_lifecycle_tests` compiles the production adapter
against a small test-owned SDK behavioral stand-in. It covers leave under full
capacity/offline, reclaimed query handles/capacity, stale result/callback denial,
late create/join cleanup, explicit recovery and exactly-once shutdown. The
`gargantuan_creator_platform_deadline` CTest waits for the actual 30-second
production deadline and checks query reclamation plus late membership cleanup.
These sources await candidate execution; the stand-in proves neither SDK ABI
compatibility nor live Steam behavior. GUI Foundation also exercises sparse
option storage rejection and synchronous leave at the creator operation limit.

The non-CTest `gargantuan_creator_platform_probe <appid> <projectid>` exercises
actual SDK initialization, filtered lobby search, UGC query and subscriptions.
With `--create-lobby`, it additionally requires the actual created lobby's
identity, metadata, sole membership and capacity to appear in a real search
within a shared five-second discovery budget. Sequential retries pump callbacks
between searches; an empty successful response cannot pass. Public receipts
contain booleans, counts and timing, never lobby/account IDs. The probe checks
duplicate membership denial, idempotent leave and a bounded SDK rejection when
rejoining the closed lobby; provider shutdown always retires owned resources.
This gate measures actual callback results and may fail on propagation or service
latency. Source and isolated probe tests do not establish live qualification.
Its optional `--create-lobby` argument creates and leaves a real bounded development
lobby. Run it only in the authorized application's Steam context, never with a
publisher key on the command line. Candidate tests and this probe require a full
linked build. Cross-account host/join requires a second authorized account and
the trusted proof broker. Workshop data acceptance needs a subscribed compatible
structure item; an empty list does not qualify downloads, installation or import.
