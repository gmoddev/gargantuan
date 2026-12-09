# Scalar BC7 encoder

`bc7enc/bc7enc.cpp` and `bc7enc/bc7enc.h` are pinned to
[`richgel999/bc7enc_rdo` b9438627eef73a1157e84201b6fa6eb2ffd6d9f0](https://github.com/richgel999/bc7enc_rdo/tree/b9438627eef73a1157e84201b6fa6eb2ffd6d9f0).
Only the scalar encoder subset is included, under its MIT license alternative;
the complete upstream license is retained in `bc7enc/LICENSE`. No ISPC, RDO,
container decoder or command-line tool enters the runtime dependency graph.
The encoder prepares disposable native texture artifacts through trusted offline
asset preparation; routine rendering does not compress source pixels.

Upstream SHA-256: cpp `b90444a091530a13c61fa6375583fcc9bc9ca47e474fd71f818876de68c1b581`,
header `f40f4a956ed6a8845b7909e83831de09512424408b32ca29551bf49aee2fecf6`,
license `b3e843763e8d3bdeb0f469ecd4107fc32b5fa27ebee1af10d2066bc339292800`.
The same revision's decoder under `tests/third_party/bc7decomp` is test-only for
decoded quality controls. It is excluded from runtime source discovery.

# stb_image

`stb_image.h` is pinned to [nothings/stb `4e9b368bfc071e97206ea5c6adba68dd0cbf8897`](https://github.com/nothings/stb/blob/4e9b368bfc071e97206ea5c6adba68dd0cbf8897/stb_image.h).
Upstream SHA-256 before the local patch: `594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3`.
The file includes its public-domain or MIT license grant. Engine compiles only
its Radiance HDR decoder, with stdio disabled and dimensions bounded before
pixel decode.

Local decoder patch: `stbi__getn` compares remaining bytes before pointer
arithmetic, and `stbi__hdr_load` checks every four-byte flat pixel,
four-byte RLE scanline header, run count/value, and literal byte read for EOF.
Upstream used an unchecked `stbi__getn` for flat pixels and `stbi__get8` for
RLE bytes; the latter returns zero at EOF. A truncated flat pixel could use
uninitialized stack bytes, while a truncated RLE run or dump could be accepted
as a zero component. Each failed read now releases both decoder allocations
before returning a decode error. `AssetFoundationTests.cpp` imports complete
flat, legacy wide-flat, RLE-run, and RLE-literal images, then rejects every
shorter byte prefix after each valid header. Keep this patch when updating the
pinned upstream file until upstream provides equivalent exact-read handling.
