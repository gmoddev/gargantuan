# Blind design for Engine at 516bcad13c34a3f14db32d4efd5ac5b5423325fc

Each line in Plan.tsv defines one independently runnable case. IDs remain fixed. These are hypotheses, including derived invariants and interpretive probes, not an assertion that the documentation promises every detail. Report any refinements separately and retain original observations. Compare identities within their own runtime. Use healthy isolated loopback for positive delivery and local providers for persistence. Drain work at documented boundaries. Treat unsupported prerequisites, nondeterminism and instrumentation failures explicitly. Independently check unexpected results with smaller witnesses. Use fixed seeds with deterministic integer operations and record the generator, bounds and replay commands with the implementation.

## Sources relative to docs/src/content/docs at the base commit

- I — api/instances-and-services.mdx and reference/classes/instance.md, construction, traversal, identity, scripts and hierarchy
- A — developing/instance-attributes.mdx and I, dynamic values and limits
- T — developing/instance-tags.mdx and I, membership and indexes
- N — api/networking-and-persistence.mdx and reference/classes/datastoreservice.md, events, functions, values, replication, save eligibility and storage
- W — api/world-and-rendering.mdx and lifecycle-reference/character.md, bodies, queries, placement, camera and phases
- P — developing/physics.mdx, rigid bodies and safe points
- B — api/block-grid-and-spatial-domains.mdx, blocks, copies, motion, world membership, observations and budgets
- G — api/input-gui-and-media.mdx, players, action mapping, GUI, TweenService and audio
- U — developing/gui-runtime.mdx and reference/classes/guiinputevent.md, pointer and keyboard routes, layout and clip
- D — api/datatypes-and-globals.mdx, VM data, filters, tasks, signal, lifetime and Compute
- R — developing/reactive-state.mdx, scopes, bindings, collections and animation
- V — reference/classes/terrain.md, sample bounds, edits, resources, demand, supply and readiness

## Scope

The only initial inputs are checkout identity, worker instructions and creator-facing documents. No prior chats, audit material, engine implementations or existing test suites used for design. A developer guide contained a link and title for a weld issue while browsing physical contracts. No issue record or linked material consulted and that topic excluded. Freeze before reading internals or changing repository files. No production changes.
