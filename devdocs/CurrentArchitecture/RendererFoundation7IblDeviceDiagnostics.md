# Foundation 7 bounded IBL device diagnostics

This opt-in investigation targets the pre-existing Foundation 6 IndustrialNight
process-output bifurcation (Q01). It does not change the lighting algorithm or
claim a cause or repeatability fix. Original A/B captures and snapshots remain
unchanged in the Foundation 6 audit evidence. Equal CPU snapshots and counters
do not prove equal device resource contents.

Set `GARGANTUAN_IBL_DEVICE_CAPTURE_DIR` to a fresh absolute output directory
**before launching** the process. The default target is submitted frame 24;
`GARGANTUAN_IBL_DEVICE_CAPTURE_FRAME` accepts 1 through 4096. The first
`EditorViewportRenderer::GetVisualDiagnostics()` query at or after that frame
performs one explicit capture per viewport renderer. It records the requested
and actual frame. Keep the original Capture24 inputs, warm-frame count and
query order; a late query is not evidence of exact-frame equality.

With the variable absent, no staging buffers, copy commands, submissions or
fence waits are added. With it present, each IBL preparation queues downloads
on its existing preparation command buffer before transient source-cube release:
all six RGBA16F source-radiance faces at every generated mip, six irradiance
faces, all reflection faces/mips and the BRDF lookup. Each lighting owner keeps
only its latest preparation capture. The explicit query downloads current
lighting cubes and BRDF, initialized fallback faces, committed resident probe
array slots and the valid GPU record-buffer range. Unused array capacity is
deliberately not read because it is not initialized or sampled.

The query submits a dedicated download command buffer and waits its fence plus
any outstanding preparation fences. A preparation fence already polled to
completion records that proof before release. Mapping and export refuse absent
submission or completion proof. There is no routine-frame wait. Diagnostic
exceptions are logged and do not reject a valid lighting preparation, disable
reflections or display a modal UI. A partial failed export is not a valid
capture; only a complete manifest and every referenced complete preparation
manifest qualify. Existing output directories are refused, including repeats.

Transfer allocation is bounded to 16 MiB per collector and 64 MiB of logically
owned staging across the process. This admission counter drops when a collector
releases its SDL transfer handles; SDL may defer physical retirement while a
submission still references them. It is not a physical driver-memory peak cap.
An active lighting owner whose transient capture failed records DiagnosticError
and PreparationCaptured=false; the exported Complete flag remains false even
when its final resources were downloaded successfully. The diagnostic supports only the known
uncompressed RGBA8/RGBA16F/RGBA32F formats, dimensions through 1024, at most 11
mips and 72 layers per request. Texture row pitches align to 256 bytes and
subresource offsets to 512 bytes. Export strips padding, writes raw bytes and
SHA256 hashes, and identifies format, dimensions, layer and mip. Source and
binding metadata retain logical texture identities/revisions, residency and
slot generations, sampler descriptors, device and driver information. SDL
handles identify relationships within a process and must not be compared as
stable cross-process identities.

At the existing maximum source cube size 128, six faces and eight mips require
1,081,088 padded staging bytes. Including irradiance, reflection and BRDF
downloads, a complete preparation uses 1,433,088 bytes, below the 16 MiB owner
limit. An upper bound of 13 such owners plus all current outputs and 12 resident
array slots is 27,077,696 logically owned bytes, below 64 MiB. These are layout
counts, not measured driver residency or transfer timings.

`ProbeRecordsDevice.bin` is actual downloaded device storage. Compare its hash
and bytes to `ProbeRecordsCommittedCpu.bin`. `OpaqueWorldUniformsCpu.bin` is a
copy of the CPU world uniform block submitted to the color pass, **not** a GPU
uniform-buffer readback. Effective color-pass IBL samplers and record bindings
are recorded separately. CPU metadata cannot prove descriptor contents inside
the driver or uniform delivery. Downloading after a frame cannot prove the
resource contents at every earlier sampling instant. Instrumentation can
perturb scheduling; if only one output class appears with diagnostics enabled,
record that observer effect instead of declaring Q01 fixed.

Qualification uses the existing `gargantuan_ibl_gpu_tests` executable with
`--device-capture-only` and an explicit fresh directory. It checks known linear
source radiance, a known uploaded device record, all expected faces/mips,
byte counts/hashes without padding, refusal before completion or on oversized
requests, output preservation on repeat, and an unchanged
reflection sample before/after readback. Existing ordinary IBL/probe GPU tests
and matched Capture24 controls remain necessary. A successful diagnostic test
qualifies the readback path, not the Q01 explanation.

Compare A/B in order: logical source and submitted uniforms; transient source
faces/mips; per-owner irradiance/reflections/BRDF; array slot contents versus
their source cubes; committed CPU versus device records; effective bindings;
then final pixels. Retain every raw result, including failed or partial runs.
If these resources match across distinct A/B output classes, the next bounded
investigation needs sampled-time binding/uniform or downstream evidence rather
than another CPU-only residency theory. No extra warmup, arbitrary tolerance,
disabled effect or unsupported driver diagnosis is part of this path.
