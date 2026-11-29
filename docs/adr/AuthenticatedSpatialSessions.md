---
status: accepted
date: 2026-11-28
supersedes: null
superseded_by: null
---

# Compose authenticated admission with spatial sessions

## Problem

Spatial GSES versions 17/18 negotiate Terrain and server-owned coordinate-domain
bindings. Authenticated versions 19/20 negotiate an opaque one-use provider grant
and native server identity. Their hello shapes were incompatible; the runtime
explicitly rejected the combined configuration. Removing the configuration check
alone would either lose the spatial binding or choose the wrong identity path.

## Decision

Versions 21/22 combine those existing contracts. The authenticated hello carries
the unchanged provider proof plus the exact native Terrain binding; version 22
also carries the admitted runtime-distribution identity. Server acceptance
retains authenticated identity, selected spatial domain and content binding.
The client's Ready uses version 21 with matching session, replication, Player
and Terrain identities. Existing 17/18 and 19/20 bytes remain unchanged.

Before sending a proof to a remote host, the client must observe the exact native
transport-authenticated server key. A remote server must own native listener
identity and a trusted admission provider. The insecure-development override
cannot satisfy either requirement. Development spatial remains loopback-only.

The server validates content/profile/package agreement and bounded reservations,
then verifies the proof through the existing provider. No Player, relevance,
structural bootstrap, Terrain window or BlockGrid peer is created before a valid
provider completion. Only then does trusted server policy choose the domain.
Pending authenticated handshakes reserve existing spatial/Terrain capacity so
delayed verification cannot overbook the content owners. Retiring the connection
releases reservations and the provider request; stale callbacks remain ignored.

This composes the current Terrain/BlockGrid publication and readiness machinery.
It does not change spatial representation, visibility ownership, asset audience,
collision partitioning, transport, or byte-admission accounting. Per-grid native
installation receipts and Terrain collision receipts continue to gate movement.
An authenticated identity never grants a private coordinate domain implicitly.

## Host integration

Admitted distributed Players can join pinned authenticated spatial Servers from
the application menu, existing launcher grants and supported LAN/Node directory
handoffs. An enrolled paired private Server uses the same authenticated path for
local hosting. Standard Development loopback workflows remain supported.
Spatial sessions still reject the separate pooled ReliableService configuration;
that combination needs its own scheduling/funding qualification.

The admission provider interface remains unchanged: its proof still binds the
provider's audience, current lease, one-use state and qualified Player identity.
Steam/Node discovery and provider credentials remain outside the gameplay wire.
Reconnect requires a fresh grant; replaying a consumed proof is not reconnect.

## Qualification

Codec tests cover both new versions, truncation, profile downgrade, selected
domain and Ready binding. The focused hybrid fixture covers pending-proof zero
disclosure, bounded pending reservations, authenticated identity, Terrain and
BlockGrid readiness, private-domain isolation, authoritative edits, replay,
fresh-grant reconnect, binding/key mismatch and stale approval after retirement.
It has simulated and real-GNS loopback modes. These are component gates, not
evidence of separately installed clients, physical LAN or public internet play.

Final promotion requires the current world-supervisor codecs/materialization
changes plus actual installed client/server qualification. Physical non-loopback
and authenticated internet deployment remain distinct gates. Existing source
tests or successful loopback operation cannot establish those claims.

## Package admission correction, 2026-11-28

The trusted Dedicated Server spatial target admits complete Terrain closures in
Release as well as Development. The previous Development-only package condition
predated authenticated spatial hosting and prevented staging its Release pair.
This correction keeps exact Workspace manifest/spacing binding, full named-domain
closure admission, distributed-audience exclusion and native authenticated host
policy. It adds no Release terrain deferral or unauthenticated network exception.
