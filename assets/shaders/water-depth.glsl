// Shared by both stages. Bed samples use the same four-corner validity
// rule and bilinear interpolation as Bed::Read, independent of wave LOD.
#ifdef WATER_VERTEX
layout(set = 0, binding = 0) uniform sampler2D BedAtlas;
layout(set = 1, binding = 1) uniform WaterParameters {
#else
layout(set = 2, binding = 4) uniform sampler2D BedAtlas;
layout(set = 3, binding = 1) uniform WaterParameters {
#endif
    vec4 CenterOutput;
    vec4 SizeGrid;
    vec4 Modes[6];
    vec4 TintTransmission;
    vec4 Drift;
    vec4 Controls;
    vec4 Sky;
    vec4 BedGrid;
    vec4 Depth;
    vec4 Shallow;
    vec4 Effects;
} water;

float BedTexel(ivec2 P) {
    ivec2 Cell = P / 32;
    int Tile = Cell.y * int(water.BedGrid.w) + Cell.x;
    ivec2 Location = ivec2(Tile % 32, Tile / 32) * 32 + (P % 32);
    return texelFetch(BedAtlas, Location, 0).r;
}

float TerrainBed(vec2 World, out vec2 Gradient) {
    Gradient = vec2(0.0);
    vec2 P = World * water.BedGrid.z - water.BedGrid.xy;
    vec2 End = vec2(water.BedGrid.w, water.Effects.w) * 32.0 - 1.0;
    if (any(lessThan(P, vec2(0.0))) || any(greaterThanEqual(P, End))) return -100000.0;
    ivec2 Cell = ivec2(floor(P));
    vec2 UV = fract(P);
    vec4 Corner = vec4(BedTexel(Cell), BedTexel(Cell + ivec2(1, 0)),
        BedTexel(Cell + ivec2(0, 1)), BedTexel(Cell + ivec2(1)));
    if (min(min(Corner.x, Corner.y), min(Corner.z, Corner.w)) <= -100000.0) return -100000.0;
    Gradient = vec2(mix(Corner.y - Corner.x, Corner.w - Corner.z, UV.y),
        mix(Corner.z - Corner.x, Corner.w - Corner.y, UV.x)) * water.BedGrid.z;
    return mix(mix(Corner.x, Corner.y, UV.x), mix(Corner.z, Corner.w, UV.x), UV.y);
}

bool CoastalMesh() {
    return water.Depth.x > 1.5 && water.Depth.w > 0.0 && water.Controls.x > 0.0;
}
