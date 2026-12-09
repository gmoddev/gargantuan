// Bounded two-phase mapping shared by eligible world-projected PBR paths.
#ifndef GARGANTUAN_SURFACE_VARIATION_GLSL
#define GARGANTUAN_SURFACE_VARIATION_GLSL

struct SurfaceVariationMapping {
    vec2 OffsetA;
    vec2 OffsetB;
    vec2 RotationA; // cosine, sine: proper source-UV rotation
    vec2 RotationB;
    float WeightB;
};

uint SurfaceVariationHash(ivec3 Cell) {
    uvec3 Bits = uvec3(Cell);
    uint Value = Bits.x * 0x8da6b343u ^ Bits.y * 0xd8163841u ^ Bits.z * 0xcb1ab31fu;
    Value ^= Value >> 16;
    Value *= 0x7feb352du;
    Value ^= Value >> 15;
    Value *= 0x846ca68bu;
    return Value ^ (Value >> 16);
}

float SurfaceVariationUnit(ivec3 Cell) {
    return float(SurfaceVariationHash(Cell) & 0x00ffffffu) * (1.0 / 16777216.0);
}

vec2 SurfaceVariationRotation(int Index) {
    const float D = 0.7071067811865476;
    const vec2 Rotations[8] = vec2[8](vec2(1,0), vec2(D,D), vec2(0,1), vec2(-D,D),
        vec2(-1,0), vec2(-D,-D), vec2(0,-1), vec2(D,-D));
    // Phase already comes from the world hash field. Consecutive 45-degree
    // choices cover all eight orientations without hash collisions or mirrors.
    return Rotations[uint(Index) & 7u];
}

vec2 RotateSurfaceVariation(vec2 Value, vec2 Rotation) {
    return vec2(Rotation.x * Value.x - Rotation.y * Value.y,
        Rotation.y * Value.x + Rotation.x * Value.y);
}

float SurfaceVariationField(vec3 Position) {
    ivec3 Cell = ivec3(floor(Position));
    vec3 Fraction = fract(Position);
    // C2 continuity at macro-cell boundaries; no time or screen coordinates.
    vec3 Weight = Fraction * Fraction * Fraction * (Fraction * (Fraction * 6.0 - 15.0) + 10.0);
    float A = mix(SurfaceVariationUnit(Cell), SurfaceVariationUnit(Cell + ivec3(1,0,0)), Weight.x);
    float B = mix(SurfaceVariationUnit(Cell + ivec3(0,1,0)), SurfaceVariationUnit(Cell + ivec3(1,1,0)), Weight.x);
    float C = mix(SurfaceVariationUnit(Cell + ivec3(0,0,1)), SurfaceVariationUnit(Cell + ivec3(1,0,1)), Weight.x);
    float D = mix(SurfaceVariationUnit(Cell + ivec3(0,1,1)), SurfaceVariationUnit(Cell + ivec3(1,1,1)), Weight.x);
    return mix(mix(A, B, Weight.y), mix(C, D, Weight.y), Weight.z);
}

SurfaceVariationMapping BuildSurfaceVariation(vec3 WorldPosition, float TextureScale) {
    // One macro cell spans four source repeats. Eight smoothly traversed phase
    // choices break up the source period without generating another texture.
    float Phase = SurfaceVariationField(WorldPosition * (TextureScale * 0.25)) * 8.0;
    int Index = int(floor(Phase));
    SurfaceVariationMapping Result;
    Result.OffsetA = vec2(SurfaceVariationUnit(ivec3(Index,17,23)), SurfaceVariationUnit(ivec3(Index,47,71)));
    Result.OffsetB = vec2(SurfaceVariationUnit(ivec3(Index+1,17,23)), SurfaceVariationUnit(ivec3(Index+1,47,71)));
    Result.RotationA = SurfaceVariationRotation(Index);
    Result.RotationB = SurfaceVariationRotation(Index + 1);
    // Narrower transition than a full linear blend limits loss of contrast.
    // This is not histogram preservation and must be judged in actual captures.
    Result.WeightB = smoothstep(0.35, 0.65, fract(Phase));
    return Result;
}

vec4 SampleSurfaceVariation(sampler2D Map, vec2 UV, vec2 Dx, vec2 Dy, SurfaceVariationMapping Mapping) {
    vec4 A = textureGrad(Map, RotateSurfaceVariation(UV, Mapping.RotationA) + Mapping.OffsetA,
        RotateSurfaceVariation(Dx, Mapping.RotationA), RotateSurfaceVariation(Dy, Mapping.RotationA));
    vec4 B = textureGrad(Map, RotateSurfaceVariation(UV, Mapping.RotationB) + Mapping.OffsetB,
        RotateSurfaceVariation(Dx, Mapping.RotationB), RotateSurfaceVariation(Dy, Mapping.RotationB));
    return mix(A, B, Mapping.WeightB);
}

vec4 SampleSurfaceVariation(sampler2DArray Map, vec2 UV, float Layer, vec2 Dx, vec2 Dy, SurfaceVariationMapping Mapping) {
    vec4 A = textureGrad(Map, vec3(RotateSurfaceVariation(UV, Mapping.RotationA) + Mapping.OffsetA, Layer),
        RotateSurfaceVariation(Dx, Mapping.RotationA), RotateSurfaceVariation(Dy, Mapping.RotationA));
    vec4 B = textureGrad(Map, vec3(RotateSurfaceVariation(UV, Mapping.RotationB) + Mapping.OffsetB, Layer),
        RotateSurfaceVariation(Dx, Mapping.RotationB), RotateSurfaceVariation(Dy, Mapping.RotationB));
    return mix(A, B, Mapping.WeightB);
}

// q=R*u+offset: each source normal's tangent xy returns to the projection
// tangent basis through R^T BEFORE blending. The signed triplanar conversion
// and authored normal strength remain the caller's responsibility.
vec3 DecodeSurfaceVariationNormal(vec3 Encoded, vec2 Rotation) {
    vec3 Value = Encoded * 2.0 - 1.0;
    Value.xy = RotateSurfaceVariation(Value.xy, vec2(Rotation.x, -Rotation.y));
    return Value;
}

vec3 NormalizeSurfaceVariationNormal(vec3 Value) {
    float LengthSquared = dot(Value, Value);
    return LengthSquared > 1e-12 ? Value * inversesqrt(LengthSquared) : vec3(0,0,1);
}

vec3 SampleSurfaceVariationNormal(sampler2D Map, vec2 UV, vec2 Dx, vec2 Dy, SurfaceVariationMapping Mapping) {
    vec3 A = textureGrad(Map, RotateSurfaceVariation(UV, Mapping.RotationA) + Mapping.OffsetA,
        RotateSurfaceVariation(Dx, Mapping.RotationA), RotateSurfaceVariation(Dy, Mapping.RotationA)).xyz;
    vec3 B = textureGrad(Map, RotateSurfaceVariation(UV, Mapping.RotationB) + Mapping.OffsetB,
        RotateSurfaceVariation(Dx, Mapping.RotationB), RotateSurfaceVariation(Dy, Mapping.RotationB)).xyz;
    return NormalizeSurfaceVariationNormal(mix(DecodeSurfaceVariationNormal(A, Mapping.RotationA),
        DecodeSurfaceVariationNormal(B, Mapping.RotationB), Mapping.WeightB));
}

vec3 SampleSurfaceVariationNormal(sampler2DArray Map, vec2 UV, float Layer, vec2 Dx, vec2 Dy, SurfaceVariationMapping Mapping) {
    vec3 A = textureGrad(Map, vec3(RotateSurfaceVariation(UV, Mapping.RotationA) + Mapping.OffsetA, Layer),
        RotateSurfaceVariation(Dx, Mapping.RotationA), RotateSurfaceVariation(Dy, Mapping.RotationA)).xyz;
    vec3 B = textureGrad(Map, vec3(RotateSurfaceVariation(UV, Mapping.RotationB) + Mapping.OffsetB, Layer),
        RotateSurfaceVariation(Dx, Mapping.RotationB), RotateSurfaceVariation(Dy, Mapping.RotationB)).xyz;
    return NormalizeSurfaceVariationNormal(mix(DecodeSurfaceVariationNormal(A, Mapping.RotationA),
        DecodeSurfaceVariationNormal(B, Mapping.RotationB), Mapping.WeightB));
}

#endif
