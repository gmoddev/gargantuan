# RX2 native property integration

Status: implemented.

Reuse RX1's single VM-owned graph and scope/Script retirement. Property sources
are native computed adapters with an explicit native invalidation entry point;
opt-in native property notifications invalidate cached reads without executing
processors or effects inside a setter. Scope/domain/authority-compatible sources
may share their adapter. Ordinary Instances acquire no graph nodes or timer.

Native sinks use frozen descriptors for type admission and ordinary checked
property mutation for every write. Cache identity/schema resolution only. Scope
resources hold weak target identities and retire on target destruction. Initial
outputs apply synchronously after validation; subsequent writes use RX1's bounded
safe point. Invalid later outputs preserve prior target state and suspend delivery.

Binding claims and Tween claims are exclusive over existing semantic alias groups.
Reject admission against an active competing owner before cancelling or replacing
anything. Explicit binding disconnect releases its claim. Ordinary imperative
writes remain allowed and a bound expression reasserts on its next changed output.
No interpolation or alternate scheduler is introduced.

Owned New and borrowed Apply use the research's direct argument convention.
Preflight properties/special keys/initial values before applying; Parent is last.
New failure retires newly owned resources. Borrowed Apply preserves the target
and reports an unexpected accepted-prefix failure; it is not a general setter
rollback transaction. Events keep registration authority and argument semantics.
Children composition has explicit owned/borrowed cleanup; keyed transforms and
component reuse remain RX3. No implicit deep tracking, replication or persistence.

Preserve RX1 as pinned regression observations, without turning measured speedups
into universal thresholds. Attribute memory with separate native/VM/allocation and
process controls before optimizing. Complete-interface costs and lifecycle are
required qualification, not inferred from isolated graph timing.
