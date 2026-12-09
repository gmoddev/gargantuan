# Foundation 7 private qualification controls

These process-local EditorViewport constructor switches isolate matched native
captures without changing Studio, schema, packages, authoring state or wire data.
They are not creator settings. Unset variables preserve the normal C++ options;
invalid nonempty values fail before device creation. Capture helpers must record
the requested switches and retain stderr diagnostics as their execution witness.

| Variable | Values |
| --- | --- |
| GARGANTUAN_RENDER_VISIBILITY | Linear, Automatic, Indexed |
| GARGANTUAN_RENDER_INSTANCING | Off, Proof, Contiguous |
| GARGANTUAN_RENDER_INSTANCE_REUSE | On, Off |
| GARGANTUAN_RENDER_SHADOW_INDEX | Off, Automatic, Indexed |

Forced Indexed modes exercise small authored scenes that normally use the linear
fallback. Instancing compatibility and order checks still apply; requesting it
does not guarantee that an authored textured or posed object is eligible.
Ordinary capture uses linear visibility and instancing/shadow indexing off.
The existing default-off audit trace supplies cumulative instance rebuild/reuse
and shadow query counts plus last camera-query statistics. It is a diagnostic
observation, not GPU timing or a pixel-comparison acceptance rule.

SDLRenderer workloads use their existing typed options and the bounded private
ProjectWorkload case object instead. No ordinary render frame reads environment
variables for these controls; constructor parsing occurs once per primary view.
