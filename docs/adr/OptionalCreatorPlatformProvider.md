---
status: accepted
date: 2026-11-28
supersedes: null
superseded_by: null
---

# Optional creator platform provider

The standalone creator maturity campaign explicitly requires optional Steam
creator services while preserving offline, independent, LAN and Node operation.
Extend trusted native composition with one typed `ICreatorPlatformProvider`.
It owns bounded lobby/content operations and provider availability, not gameplay
network transport, authoritative player identity, entitlement decisions or world
persistence. This is a second demonstrated semantic provider boundary alongside
the existing typed entitlement provider, not a generic RPC registry or plugin
loader. Native configuration never becomes authored DataModel state.

Application presentation owns the operation broker for its lifetime. The host
passes the provider before bootstrap. None is the normal default. A failed or
unbuilt Steam provider exposes an explicit capability/error result and does not
prevent the game from operating offline. Steamworks is an external opt-in SDK
dependency; no licensed headers, publisher key or application-specific AppID is
committed to the Engine. The configured AppID must match actual SDK identity.

Lobby membership/discovery never establishes admission. `FindServers("Steam")`
intersects real provider lobby session IDs with project/package-scoped offers
received over the existing trusted native launcher channel. Join still acquires
the existing fresh request-bound one-use proof and pinned server key. An absent
trusted broker reports BrokerUnavailable. Steam metadata cannot introduce an
endpoint, grant, key or entitlement. No networking wire/version change follows
from this decision. The native launcher envelope gains Source=Steam while
retaining its existing request/grant/expiry/withdrawal semantics.

The initial Workshop admission format is versioned immutable structure data.
Read only a fixed filename from a provider-identified installed subscription;
validate application identity, project identity, format/schema, bytes and cells.
Scripts never receive a path, file handle, module source or executable resource.
Creators must separately validate block identifiers and gameplay permission
before applying data through normal authoritative world mutation APIs. Workshop
is not an implicit package, code or asset-trust source.

Cancellation retires creator operations but does not claim rollback of a
Steam-owned download. Late lobby creation/join after cancellation is consumed
and left. Shutdown retires waiters, releases query handles, leaves membership,
unregisters callbacks and shuts down the owned SDK. Provider and creator queues
remain bounded. Exact live SDK, broker, installed and cross-account qualification
remain separate from source/native tests.

## Lifecycle correction, 2026-11-28

Ordinary cancelled/timed-out UGC query ownership is released without waiting
for an SDK result: native polling never registers a callback into request
storage. Steam-owned downloads may continue, with receipts admitted only for
current waiters. Membership creation/join differs because completion can join
the user automatically. Retain at most one retired membership ticket for late
leave, expose the lobby capability as recovering until consumed, and keep
unrelated content available. Idempotent synchronous leave bypasses ordinary
capacity/login admission while running and marks pending membership for cleanup.
No global SDK reset or forced recovery timer discards this ownership boundary.
