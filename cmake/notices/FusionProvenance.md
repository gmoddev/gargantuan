# Fusion adaptation provenance

Pinned repository: https://github.com/dphfox/Fusion

Commit: `2790f7b6272bdf7cd0bbfee259a2f9d79ea20810`.
Reviewed archive SHA256:
`b63fac7d6a94e3ea9dbd5d2a63050345229022267005bdb3011c25dd084393d2`.
The Git archive comment identifies the commit; the GitHub recursive tree was
retrieved and all 338 archive file blobs matched their Git object hashes.
This recovers the commit pin missing from the earlier documentation-only review.

Snapshot version: unreleased 0.4, not a claim about released 0.3 behavior.
Full MIT license and Daniel P H Fox copyright are preserved in Fusion.txt.
Gargantuan remains MPL-2.0. Native translation/renaming does not erase attribution.

Native Graph.hpp/Graph.cpp adapt the algorithms in Graph/evaluate, depend, change,
Observer and State/Computed/Value/peek: explicit tracking and lazy pull, reachable
invalidation, eager sinks and dynamic dependency replacement. Native changes use
integer revisions, deduplication, generation-safe handles, protected callbacks,
failure dependency recovery, bounded propagation and explicit VM/Script retirement.
They do not reproduce Roblox-specific workarounds, UI defaults or platform hooks.

The comparison fixture uses pinned core modules in the actual Engine Luau VM,
with a documented import/platform adapter. It does not execute RobloxExternal or
claim identical timing semantics: native Batch has no direct Fusion equivalent.
Fixture adapters and measurement differences must remain visible in validation.

The complete notice accompanies editable source/tooling kits and the existing
mandatory runtime notice; its digest is pinned by the distribution checks. No
additional external shared library or alternative scripting runtime is introduced.

RX3's shipped ReactiveCollections.luau policy was authored against Gargantuan's
scope/property API and explicit collection identity requirements. It is not an
import of Fusion's collection modules; the retained comparison fixture contains
the previously pinned graph closure. The new Keyed/When API and snapshot failure
contract are documented separately and do not claim Fusion API equivalence.
The native graph remains an adaptation as described above, and the complete
Fusion notice remains applicable in source kits and runtime products. RX3 adds
no new third-party dependency and leaves MPL-2.0 unchanged.

RX4's Spring.hpp and scalar Luau qualification reference are independently
authored from the damped oscillator equation stated in ReactiveAnimation.md.
They do not import Fusion's spring coefficients, packing or animation modules.
The adapter reuses Gargantuan's qualified TweenService kernels and scheduler
phase. Native graph adaptation and its full Fusion notice remain applicable;
no existing or historical attribution is removed.
