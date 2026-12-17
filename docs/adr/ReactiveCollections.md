# RX3 — Scoped collections and ordinary Luau components

Status: implemented.

Reuse RX2's graph, checked mutation, scope retirement and native Instances.
Follow the retained research's shipped-Luau collection lane. Native code supplies
bounded raw-key enumeration, normal VM integration and linear children membership;
moving matching policy into C++ requires measurement, not an assumption.

ForValues matches raw value identity with duplicate occurrence reuse and key
roaming. ForKeys and ForPairs retain input-key identity. Explicit Keyed maps a
dense input array by a pure selector's unique string/finite-number ID. Replacing
an item's data updates its value state without rerunning its component factory.
Reorder updates an index state. Factories run once per admitted item lifetime
under their captured ordinary authority; reactive computations remain pure.
Components are ordinary functions taking a scope and application properties.

Collection outputs are deferred read-only snapshots. Keyed reconciliation is O(N)
over bounded input snapshots, without a per-frame scan. General mapping families
sort numeric then string input keys (O(N log N)) for deterministic Index values.
Frozen record replacement
permits only changed item states to invalidate. Mutable record reassignment uses
RX1's explicit Set semantics; there is no deep mutation observation.

Input/identity/output validation precedes retirement of old item scopes. Failed
new factories retire provisional scopes and preserve existing entries. Later
admission errors diagnose, preserve the previous valid output and can recover on
a valid input change. Initial failure raises and retires provisional scopes.
An independently failing returned computed still follows RX1's failed-read and
RX2's sink-suspension contract; the mapper is not a general error boundary.
Arbitrary user side effects and mutations of shared Lua tables cannot be rolled
back. Parent/Script/schema/VM retirement uses existing native ownership.

Children preserve Instance identity and avoid reparenting retained membership.
Dense output order and index bindings are explicit; GUI LayoutOrder remains the
normal ordering authority. Conditional components use the same keyed lifetime.
Windowed views can be ordinary Luau slices over application state; automatic
virtualization, animation and Studio authoring abstractions remain separate.

Retain MPL-2.0 and the existing Fusion notices. RX1/RX2 measurements remain pinned
observations. Qualify collection construction, edits and cleanup before proposing
another optimization campaign.
