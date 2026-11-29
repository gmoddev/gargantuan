---
status: current
owner: networking
last_verified: 2026-11-28
---

# Authenticated spatial GSES versions 21 and 22

This specification extends the existing GSES handshake. All integers are little
endian. Frames remain bounded to 256 bytes. Header: four-byte `GSES` magic,
uint16 version, uint8 kind, uint8 reserved zero. Kinds are ClientHello=1,
ServerAccepted=2 and ClientReady=3. Existing versions 17/18 and 19/20 retain
their previous representations; no implicit downgrade is performed.

NetworkLimits is the existing eight-uint32 block, admitted by its current bounds.
ObjectId is uint32 slot plus uint32 generation. A nonzero domain must have both
valid components; zero/zero identifies Workspace. A Terrain binding is exactly
32 bytes. Zero means no Workspace Terrain bootstrap; trusted peer configuration
must match it exactly. Proof remains 32 opaque bytes interpreted only by the
trusted admission provider. Package identity is uint32 length 64 followed by
exactly 64 lowercase hexadecimal ASCII bytes.

| Message | Fields following header | Total bytes |
| --- | --- | --- |
| Hello 21 | uint64 nonce, NetworkLimits, proof, Terrain binding | 112 |
| Hello 22 | Hello 21 fields, package identity | 180 |
| Accepted 21 | uint64 nonce, uint64 session epoch, uint64 replication epoch, Player ObjectId, uint32 PlayerId, uint8 identity=2, uint8 zero, uint16 zero, NetworkLimits, Terrain binding, authorized domain ObjectId | 120 |
| Accepted 22 | Accepted 21 fields, package identity | 188 |
| Ready 21 | uint64 session epoch, uint64 replication epoch, Player ObjectId, Terrain binding | 64 |

There is no Ready 22. The accepted package identity is already pinned by the
hello/acceptance exchange; readiness uses normalized authenticated-spatial
version 21. Nonces, epochs, Player identities and negotiated limits retain
their existing validity rules. Reserved bits, trailing bytes, truncation,
unknown versions, invalid package spelling, partial domain identities and
wrong identity kinds reject the handshake.

Only ServerAccepted carries an authorized domain. The client cannot request one
through this wire. The server checks expected spatial/Terrain/package profile
before forwarding the proof; provider approval precedes Player creation and
content selection. Ready must echo the exact accepted session, replication,
Player and Terrain identities, with completed applicable Terrain readiness.

Before client Hello is queued, native transport server-key evidence must match
the trusted launch grant for remote admission. The proof format and provider
interface are unchanged. Proof audience/expiry/replay checks remain provider
responsibility; a socket, client-supplied PlayerId or content hash is never an
authentication assertion.
