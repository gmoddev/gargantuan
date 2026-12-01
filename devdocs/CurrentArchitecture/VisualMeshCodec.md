# Private lossless visual mesh storage

`terrain/VisualMeshCodec` provides bounded process-local cold storage for derived
visual meshes. It owns encoded bytes only, with no raw vertex, decoded material
halo, Instance, Field, GPU or collision pin. It is not a persistence format,
public API, approximate LOD or alternative source authority. Owners retain their
existing lifetime/revision checks and count each unique immutable packed object.

Packing preserves all six float bit patterns, material ID, material sample,
edge start/axis, every index, spacing bits and material extents. Legacy direct
material storage and shared palette/index or direct representations are encoded
separately, preserving their exact values and representation (including unused
palette entries and duplicate IDs). Decoding creates a fresh immutable material
field; its former allocation identity is intentionally not retained. Signed zero
and other vertex float payload bits are preserved without quantization.

Each typed scalar lane chooses raw fixed-width storage or the smaller of bounded
XOR/modular-delta zero runs and categorical value runs. It counts encoded length
before allocating and writes directly to final storage, without trial buffers.
No stream exceeds its corresponding raw size. Counts are bounded to16384 vertices,
49152 indices and35³ material values per representation, with at most256 palette
IDs. Versioned private framing, canonical bounded varints, exact lane lengths,
checksum, count/extent/index/reference validation and final byte exhaustion reject
malformed or truncated input. Cancellation and allocation failure return a typed
status without publishing partial output or modifying the input.

`GetPackedVisualMeshBytes` charges actual byte-vector capacity, the packed object
and shared allocation overhead. The pack-work constant conservatively covers
final output and control storage; the source mesh is charged separately by its
owner. `GetPackedVisualMeshDecodeWorkBytes` bounds complete decoded output plus
64KiB control/allocator allowance, excluding the separately retained packed input.
Decoding uses no full-size temporary vertex, index or material vectors. Both
operations perform bounded linear work with periodic cancellation checks. These
helpers grant no extra preparation or resident partition: callers must reserve
their existing budgets before queueing work and retain input charges until drain.
The dense canonical allowance was increased after actual seed871904 exceeded
the former8192/24576 limits. Complete decode output remains below2MiB and pack
work below3MiB; the independently selected4/8MiB source-worker envelope is still
enforced and retained through actual queued/canceled work retirement.

The focused codec test covers full-field bit equality, layered categorical halo
compression, high-entropy raw fallback, both material representations, no decoded
halo pin, exact byte-limit admission, count/reference denials, malformed framing,
truncation, integrity and cancellation. Passing it alone does not qualify source
residency, rendered coverage, native gameplay or memory improvement of a package.
