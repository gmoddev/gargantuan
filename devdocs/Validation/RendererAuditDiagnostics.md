# Opt-in renderer audit query diagnostics

Status: diagnostic instrumentation; native execution is qualified separately.

Set `GARGANTUAN_RENDER_AUDIT_DIAGNOSTICS=1` in the Engine process environment
before launching EditorHost. Only the exact value `1` enables this flag. Its
value is read once, on the first `EditorViewportRenderer::GetVisualDiagnostics`
query. `GetViewportPresentationState` queries this existing diagnostics path.
With the flag absent or another value, no audit line or object-order walk runs.
There is no new Draw work, EditorHost command, response field or schema change.

An enabled query writes and flushes one `[Renderer:Audit]` line to stderr:

- Adapter, accepted publication, submitted frames, object count and order hash.
- Occlusion passes/target bytes, IBL builds/cache hits, probe builds/updates and
  current resident probe count.
- Material source/view bytes, fallback/eviction/deferred-upload counters,
  shadow passes, uploaded bytes and pipeline creations.
- Copied frame AO enable/radius/strength/bias and IBL intensity; effective local
  AO permission/samples/divisor and selected shared AO/contact samples/divisor.

Counters are cumulative where the existing metrics are cumulative; byte and
resident values are current reported state. Selected occlusion values use the
same quality selector as recording, before dimension/format/allocation fallback
or the optional pixel ceiling. They do not prove a pass executed: use actual
pass and target counters alongside them.

The order hash is FNV-1a over each projected object's Slot followed by Generation,
encoded as four low-to-high bytes per value, in current `GetObjects()` iteration
order. It hashes explicit integers, without pointers or structure padding. It
does not cover material contents, GPU readiness, primitive-level reordering or
complete draw order; equal hashes are supporting evidence, not a pixel proof.

This is an opt-in owner-query observation with O(projected objects) hashing and
stderr I/O. It is outside renderer timing and does not measure GPU execution,
queue occupancy, frame pacing or performance. Diagnostic runs must be labelled
separately from timed qualification. No source settings or GPU resources change.
