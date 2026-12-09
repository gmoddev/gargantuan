#include "scene-color.glsl"
#ifdef GARGANTUAN_SURFACE_VARIATION
#include "surface-variation.glsl"

bool ActiveSurfaceVariation = false;
SurfaceVariationMapping SurfaceMapping;
#endif
#if defined(GARGANTUAN_SURFACE_VARIATION) || (defined(GARGANTUAN_TERRAIN_BLEND) && !defined(GARGANTUAN_OCCLUSION_DEPTH))
vec3 SurfaceWorldDx;
vec3 SurfaceWorldDy;
#endif

layout(location = 0) in vec3 FragmentNormal;
layout(location = 1) in vec4 FragmentColor;
layout(location = 2) in vec4 WorldPosition;
layout(location = 3) in vec4 ShadowPosition;
layout(location = 4) in vec2 FragmentUV;
layout(location = 5) flat in vec4 FragmentMaterialValues;
layout(location = 6) in vec4 FragmentTangent;
layout(location = 7) flat in vec4 FragmentMaterialFlags;
layout(location = 8) flat in vec4 FragmentEmissiveOcclusion;
layout(location = 9) flat in vec4 FragmentMaterialControls;
layout(location = 10) flat in vec4 FragmentColorSamplerModes;
layout(location = 11) flat in vec4 FragmentTextureProjection;

layout(location = 0) out vec4 OutputColor;

#define WORLD_UNIFORM_SET 3
#include "world-uniforms.glsl"

layout(set = 2, binding = 0) uniform sampler2DShadow ShadowMap;
#ifdef GARGANTUAN_TERRAIN_BLEND
layout(set = 2, binding = 1) uniform sampler2DArray BaseColorTexture;
layout(set = 2, binding = 2) uniform sampler2DArray NormalTexture;
layout(set = 2, binding = 3) uniform sampler2DArray MetallicRoughnessTexture;
layout(set = 2, binding = 4) uniform sampler2DArray EmissiveTexture;
layout(set = 2, binding = 5) uniform sampler2DArray OcclusionTexture;
layout(set = 2, binding = 13) uniform sampler3D TerrainMaterialField;
layout(set = 2, binding = 14) uniform sampler2D ScreenVisibilityTexture;
#define LOCAL_LIGHT_BINDING 15
#define LIGHT_TILE_BINDING 16
#define REFLECTION_PROBE_BINDING 17
#else
layout(set = 2, binding = 13) uniform sampler2D ScreenVisibilityTexture;
#define LOCAL_LIGHT_BINDING 14
#define LIGHT_TILE_BINDING 15
#define REFLECTION_PROBE_BINDING 16
layout(set = 2, binding = 1) uniform sampler2D BaseColorTexture;
layout(set = 2, binding = 2) uniform sampler2D NormalTexture;
layout(set = 2, binding = 3) uniform sampler2D MetallicRoughnessTexture;
layout(set = 2, binding = 4) uniform sampler2D EmissiveTexture;
layout(set = 2, binding = 5) uniform sampler2D OcclusionTexture;
#endif
layout(set = 2, binding = 6) uniform samplerCube EnvironmentIrradiance;
layout(set = 2, binding = 7) uniform samplerCube EnvironmentReflections;
layout(set = 2, binding = 8) uniform sampler2D EnvironmentBrdf;

struct LocalLight {
    vec4 PositionRange;
    vec4 DirectionOuter;
    vec4 ColorIntensity;
    vec4 ShapeInner;
};
layout(std430, set = 2, binding = LOCAL_LIGHT_BINDING) readonly buffer LocalLightBuffer {
    LocalLight LocalLights[];
};
layout(std430, set = 2, binding = LIGHT_TILE_BINDING) readonly buffer LightTileBuffer {
    uint TileWords[];
};
const uint TileLightLimit = 24u;
const uint TileStride = TileLightLimit + 1u;

float SHADOW_SPREAD = 2.0;
vec2 SHADOW_TEXEL_SIZE = vec2(1.0 / 2048.0);
vec2 POISSON_DISK[4] = vec2[](
        vec2(-0.94201624, -0.39906216),
        vec2(0.94558609, -0.76890725),
        vec2(-0.094184101, -0.92938870),
        vec2(0.34495938, 0.29387760)
    );

#include "shadow-sampling.glsl"

const float Pi = 3.141592653589793;

int AddressTexel(int Pixel, int Size, int Wrap) {
    if (Wrap == 2) return clamp(Pixel, 0, Size - 1);
    if (Wrap == 1) {
        int Period = 2 * Size;
        int Address = (Pixel % Period + Period) % Period;
        return min(Address, Period - 1 - Address);
    }
    return (Pixel % Size + Size) % Size;
}

#ifndef GARGANTUAN_TERRAIN_BLEND
vec4 ReadColorTexel(sampler2D Map, ivec2 Pixel, ivec2 Dimensions, ivec2 Wrap) {
    ivec2 Address = ivec2(AddressTexel(Pixel.x, Dimensions.x, Wrap.x),
        AddressTexel(Pixel.y, Dimensions.y, Wrap.y));
    vec4 Texel = texelFetch(Map, Address, 0);
    return vec4(SrgbToLinear(Texel.rgb), Texel.a);
}

vec4 SampleLinearColor(sampler2D Map, vec2 UV, bool NativeSrgb, int WrapMode, int FilterMode) {
    if (NativeSrgb) return texture(Map, UV);
    // Budget or capability fallback decodes level-zero color before interpolation.
    ivec2 Dimensions = textureSize(Map, 0);
    ivec2 Wrap = ivec2(WrapMode % 3, WrapMode / 3);
    if (all(equal(Dimensions, ivec2(1)))) return ReadColorTexel(Map, ivec2(0), Dimensions, Wrap);
    vec2 FootprintX = dFdx(UV) * vec2(Dimensions);
    vec2 FootprintY = dFdy(UV) * vec2(Dimensions);
    bool Minified = max(dot(FootprintX, FootprintX), dot(FootprintY, FootprintY)) > 1.0;
    bool Nearest = (FilterMode & (Minified ? 1 : 2)) != 0;
    vec2 Address = mix(fract(UV), mod(UV, 2.0), equal(Wrap, ivec2(1)));
    Address = mix(Address, clamp(UV, 0.0, 1.0), equal(Wrap, ivec2(2)));
    vec2 Pixel = Address * vec2(Dimensions);
    if (Nearest) return ReadColorTexel(Map, ivec2(floor(Pixel)), Dimensions, Wrap);
    Pixel -= 0.5;
    ivec2 Lower = ivec2(floor(Pixel));
    vec2 Weight = fract(Pixel);
    return mix(
        mix(ReadColorTexel(Map, Lower, Dimensions, Wrap), ReadColorTexel(Map, Lower + ivec2(1, 0), Dimensions, Wrap), Weight.x),
        mix(ReadColorTexel(Map, Lower + ivec2(0, 1), Dimensions, Wrap), ReadColorTexel(Map, Lower + 1, Dimensions, Wrap), Weight.x),
        Weight.y);
}
#endif

vec3 SafeDirection(vec3 Value, vec3 Fallback) {
    float LengthSquared = dot(Value, Value);
    return LengthSquared > 1e-12 && !isinf(LengthSquared) ? Value * inversesqrt(LengthSquared) : Fallback;
}

vec3 ProjectionWeights() {
    vec3 Weight = abs(SafeDirection(FragmentNormal, vec3(0, 1, 0)));
    Weight *= Weight;
    Weight *= Weight;
    return Weight / max(Weight.x + Weight.y + Weight.z, 1e-8);
}

vec3 ProjectionSigns() {
    return mix(vec3(-1.0), vec3(1.0), greaterThanEqual(FragmentNormal, vec3(0.0)));
}

vec2 ProjectionUV(int Axis) {
    vec3 Point = WorldPosition.xyz * FragmentTextureProjection.x;
    vec3 Signs = ProjectionSigns();
    if (Axis == 0) return vec2(Point.y, Point.z * Signs.x);
    if (Axis == 1) return vec2(Point.x, -Point.z * Signs.y);
    return vec2(Point.x, Point.y * Signs.z);
}

#if defined(GARGANTUAN_SURFACE_VARIATION) || (defined(GARGANTUAN_TERRAIN_BLEND) && !defined(GARGANTUAN_OCCLUSION_DEPTH))
vec2 SurfaceProjectionGradient(vec3 Delta, int Axis, float Scale) {
    vec3 Value = Delta * Scale;
    vec3 Signs = ProjectionSigns();
    if (Axis == 0) return vec2(Value.y, Value.z * Signs.x);
    if (Axis == 1) return vec2(Value.x, -Value.z * Signs.y);
    return vec2(Value.x, Value.y * Signs.z);
}
#endif

#ifndef GARGANTUAN_TERRAIN_BLEND
vec4 SampleMaterialMap(sampler2D Map) {
    if (FragmentTextureProjection.x <= 0.0) return texture(Map, FragmentUV);
    vec3 Weight = ProjectionWeights();
#ifdef GARGANTUAN_SURFACE_VARIATION
    if (ActiveSurfaceVariation) {
        vec4 Result = vec4(0);
        for (int Axis = 0; Axis < 3; ++Axis)
            Result += SampleSurfaceVariation(Map, ProjectionUV(Axis),
                SurfaceProjectionGradient(SurfaceWorldDx, Axis, FragmentTextureProjection.x),
                SurfaceProjectionGradient(SurfaceWorldDy, Axis, FragmentTextureProjection.x), SurfaceMapping) * Weight[Axis];
        return Result;
    }
#endif
    return texture(Map, ProjectionUV(0)) * Weight.x + texture(Map, ProjectionUV(1)) * Weight.y +
        texture(Map, ProjectionUV(2)) * Weight.z;
}

vec4 SampleMaterialColor(sampler2D Map, bool NativeSrgb, int WrapMode, int FilterMode) {
    if (FragmentTextureProjection.x <= 0.0) return SampleLinearColor(Map, FragmentUV, NativeSrgb, WrapMode, FilterMode);
#ifdef GARGANTUAN_SURFACE_VARIATION
    // Eligibility requires prepared native-sRGB color views; preserve the
    // existing explicit-decode level-zero fallback without randomizing it.
    if (ActiveSurfaceVariation && NativeSrgb) return SampleMaterialMap(Map);
#endif
    vec3 Weight = ProjectionWeights();
    return SampleLinearColor(Map, ProjectionUV(0), NativeSrgb, WrapMode, FilterMode) * Weight.x +
        SampleLinearColor(Map, ProjectionUV(1), NativeSrgb, WrapMode, FilterMode) * Weight.y +
        SampleLinearColor(Map, ProjectionUV(2), NativeSrgb, WrapMode, FilterMode) * Weight.z;
}

vec3 MaterialNormal(vec3 Normal) {
    if (FragmentMaterialFlags.z > 0.5) {
        if (FragmentTextureProjection.x > 0.0) {
            vec3 Weight = ProjectionWeights();
            vec3 Signs = ProjectionSigns();
#ifdef GARGANTUAN_SURFACE_VARIATION
            vec3 X, Y, Z;
            if (ActiveSurfaceVariation) {
                X = SampleSurfaceVariationNormal(NormalTexture, ProjectionUV(0), SurfaceProjectionGradient(SurfaceWorldDx,0,FragmentTextureProjection.x), SurfaceProjectionGradient(SurfaceWorldDy,0,FragmentTextureProjection.x), SurfaceMapping);
                Y = SampleSurfaceVariationNormal(NormalTexture, ProjectionUV(1), SurfaceProjectionGradient(SurfaceWorldDx,1,FragmentTextureProjection.x), SurfaceProjectionGradient(SurfaceWorldDy,1,FragmentTextureProjection.x), SurfaceMapping);
                Z = SampleSurfaceVariationNormal(NormalTexture, ProjectionUV(2), SurfaceProjectionGradient(SurfaceWorldDx,2,FragmentTextureProjection.x), SurfaceProjectionGradient(SurfaceWorldDy,2,FragmentTextureProjection.x), SurfaceMapping);
            } else {
                X = texture(NormalTexture, ProjectionUV(0)).xyz * 2.0 - 1.0;
                Y = texture(NormalTexture, ProjectionUV(1)).xyz * 2.0 - 1.0;
                Z = texture(NormalTexture, ProjectionUV(2)).xyz * 2.0 - 1.0;
            }
#else
            vec3 X = texture(NormalTexture, ProjectionUV(0)).xyz * 2.0 - 1.0;
            vec3 Y = texture(NormalTexture, ProjectionUV(1)).xyz * 2.0 - 1.0;
            vec3 Z = texture(NormalTexture, ProjectionUV(2)).xyz * 2.0 - 1.0;
#endif
            X.xy *= FragmentMaterialControls.x;
            Y.xy *= FragmentMaterialControls.x;
            Z.xy *= FragmentMaterialControls.x;
            vec3 DeltaX = vec3((X.z - 1.0) * Signs.x, X.x, X.y * Signs.x);
            vec3 DeltaY = vec3(Y.x, (Y.z - 1.0) * Signs.y, -Y.y * Signs.y);
            vec3 DeltaZ = vec3(Z.x, Z.y * Signs.z, (Z.z - 1.0) * Signs.z);
            Normal = SafeDirection(Normal + DeltaX * Weight.x + DeltaY * Weight.y + DeltaZ * Weight.z, Normal);
            return gl_FrontFacing ? Normal : -Normal;
        }
        vec3 Tangent = FragmentTangent.xyz - Normal * dot(Normal, FragmentTangent.xyz);
        if (dot(Tangent, Tangent) > 1e-12 && !isinf(dot(Tangent, Tangent))) {
            Tangent = normalize(Tangent);
            vec3 Bitangent = cross(Normal, Tangent) * (FragmentTangent.w < 0.0 ? -1.0 : 1.0);
            vec3 Sampled = texture(NormalTexture, FragmentUV).xyz * 2.0 - 1.0;
            Sampled.xy *= FragmentMaterialControls.x;
            Normal = SafeDirection(mat3(Tangent, Bitangent, Normal) * Sampled, Normal);
        }
    }
    return gl_FrontFacing ? Normal : -Normal;
}
#else
struct TerrainLayer {
    vec4 Base;
    vec4 Factors; // metallic, roughness, occlusion strength, normal scale
    vec4 Emissive; // factor RGB, texture present
    vec4 Controls; // projection scale, base/normal/MR texture presence
    vec4 Presence; // occlusion texture present
};
layout(std140, set = 3, binding = 1) uniform TerrainBlendUniforms {
    ivec4 Indices; // three constant array layers and tuple count
    mat4 WorldToField;
    vec4 FieldControls;
    ivec4 FieldExtent; // xyz atlas extent; w0 tuple,1 VolumeV1,2 SurfaceLayersV1,3 transition
    ivec4 TransitionInfo; // x immutable ordered view count
    vec4 TransitionWidths[2];
    vec4 TransitionOriginSpacing[8];
    ivec4 TransitionExtentMode[8];
    ivec4 TransitionAtlasY[2];
    TerrainLayer Layers[64];
} terrainBlend;

vec2 TerrainUV(int Axis, float Scale) {
    vec3 Point = WorldPosition.xyz * Scale;
    vec3 Signs = ProjectionSigns();
    if (Axis == 0) return vec2(Point.y, Point.z * Signs.x);
    if (Axis == 1) return vec2(Point.x, -Point.z * Signs.y);
    return vec2(Point.x, Point.y * Signs.z);
}
vec4 TerrainMap(sampler2DArray Map, int Layer, float Scale) {
    vec3 Weight = ProjectionWeights();
#ifdef GARGANTUAN_SURFACE_VARIATION
    if (ActiveSurfaceVariation) {
        vec4 Result = vec4(0);
        for (int Axis = 0; Axis < 3; ++Axis)
            Result += SampleSurfaceVariation(Map, TerrainUV(Axis,Scale), float(Layer),
                SurfaceProjectionGradient(SurfaceWorldDx,Axis,Scale),
                SurfaceProjectionGradient(SurfaceWorldDy,Axis,Scale), SurfaceMapping) * Weight[Axis];
        return Result;
    }
#endif
#ifndef GARGANTUAN_OCCLUSION_DEPTH
    // Both color variants use gradients computed before nonuniform layer
    // selection. This changes LOD derivation, not projection or sample count.
    return textureGrad(Map,vec3(TerrainUV(0,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,0,Scale),SurfaceProjectionGradient(SurfaceWorldDy,0,Scale)) * Weight.x +
        textureGrad(Map,vec3(TerrainUV(1,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,1,Scale),SurfaceProjectionGradient(SurfaceWorldDy,1,Scale)) * Weight.y +
        textureGrad(Map,vec3(TerrainUV(2,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,2,Scale),SurfaceProjectionGradient(SurfaceWorldDy,2,Scale)) * Weight.z;
#else
    return texture(Map, vec3(TerrainUV(0, Scale), Layer)) * Weight.x +
        texture(Map, vec3(TerrainUV(1, Scale), Layer)) * Weight.y +
        texture(Map, vec3(TerrainUV(2, Scale), Layer)) * Weight.z;
#endif
}
vec3 TerrainNormal(vec3 Normal, int Layer, float Scale, float NormalScale) {
    vec3 Weight = ProjectionWeights();
    vec3 Signs = ProjectionSigns();
#ifdef GARGANTUAN_SURFACE_VARIATION
    vec3 X, Y, Z;
    if (ActiveSurfaceVariation) {
        X = SampleSurfaceVariationNormal(NormalTexture,TerrainUV(0,Scale),float(Layer),SurfaceProjectionGradient(SurfaceWorldDx,0,Scale),SurfaceProjectionGradient(SurfaceWorldDy,0,Scale),SurfaceMapping);
        Y = SampleSurfaceVariationNormal(NormalTexture,TerrainUV(1,Scale),float(Layer),SurfaceProjectionGradient(SurfaceWorldDx,1,Scale),SurfaceProjectionGradient(SurfaceWorldDy,1,Scale),SurfaceMapping);
        Z = SampleSurfaceVariationNormal(NormalTexture,TerrainUV(2,Scale),float(Layer),SurfaceProjectionGradient(SurfaceWorldDx,2,Scale),SurfaceProjectionGradient(SurfaceWorldDy,2,Scale),SurfaceMapping);
    } else {
        X = textureGrad(NormalTexture,vec3(TerrainUV(0,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,0,Scale),SurfaceProjectionGradient(SurfaceWorldDy,0,Scale)).xyz * 2.0 - 1.0;
        Y = textureGrad(NormalTexture,vec3(TerrainUV(1,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,1,Scale),SurfaceProjectionGradient(SurfaceWorldDy,1,Scale)).xyz * 2.0 - 1.0;
        Z = textureGrad(NormalTexture,vec3(TerrainUV(2,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,2,Scale),SurfaceProjectionGradient(SurfaceWorldDy,2,Scale)).xyz * 2.0 - 1.0;
    }
#elif !defined(GARGANTUAN_OCCLUSION_DEPTH)
    vec3 X = textureGrad(NormalTexture,vec3(TerrainUV(0,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,0,Scale),SurfaceProjectionGradient(SurfaceWorldDy,0,Scale)).xyz * 2.0 - 1.0;
    vec3 Y = textureGrad(NormalTexture,vec3(TerrainUV(1,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,1,Scale),SurfaceProjectionGradient(SurfaceWorldDy,1,Scale)).xyz * 2.0 - 1.0;
    vec3 Z = textureGrad(NormalTexture,vec3(TerrainUV(2,Scale),Layer),SurfaceProjectionGradient(SurfaceWorldDx,2,Scale),SurfaceProjectionGradient(SurfaceWorldDy,2,Scale)).xyz * 2.0 - 1.0;
#else
    vec3 X = texture(NormalTexture, vec3(TerrainUV(0, Scale), Layer)).xyz * 2.0 - 1.0;
    vec3 Y = texture(NormalTexture, vec3(TerrainUV(1, Scale), Layer)).xyz * 2.0 - 1.0;
    vec3 Z = texture(NormalTexture, vec3(TerrainUV(2, Scale), Layer)).xyz * 2.0 - 1.0;
#endif
    X.xy *= NormalScale; Y.xy *= NormalScale; Z.xy *= NormalScale;
    vec3 DeltaX = vec3((X.z - 1.0) * Signs.x, X.x, X.y * Signs.x);
    vec3 DeltaY = vec3(Y.x, (Y.z - 1.0) * Signs.y, -Y.y * Signs.y);
    vec3 DeltaZ = vec3(Z.x, Z.y * Signs.z, (Z.z - 1.0) * Signs.z);
    return SafeDirection(Normal + DeltaX * Weight.x + DeltaY * Weight.y + DeltaZ * Weight.z, Normal);
}
struct TerrainSurface {
    vec4 Base;
    vec3 Normal;
    float Metallic;
    float Roughness;
    float Occlusion;
    vec3 Emissive;
};
// A view is independently normalized before distribution mixing. In particular,
// air support in VolumeV1 cannot change another view's declared blend fraction.
void AddTerrainField(vec3 P,ivec3 Extent,int AtlasY,bool Surface,float Fraction,
    inout float Weights[64],inout uvec2 Active) {
    if(Fraction<=0.0)return;
    if(Surface)P.y=0.0;
    ivec3 Center=ivec3(floor(P+vec3(.5)));
    vec3 F=P-vec3(Center),Left=vec3(.5)-F,Right=vec3(.5)+F;
    vec3 Low=.5*Left*Left,Mid=vec3(.75)-F*F,High=.5*Right*Right;
    vec3 WX=vec3(Low.x,Mid.x,High.x),WY=vec3(Low.y,Mid.y,High.y),WZ=vec3(Low.z,Mid.z,High.z);
    float Local[64];for(int I=0;I<64;++I)Local[I]=0.0;
    float Sum=0.0;
    for(int Z=0;Z<3;++Z)for(int Y=(Surface?1:0);Y<(Surface?2:3);++Y)for(int X=0;X<3;++X){
        ivec3 T=Center+ivec3(X-1,Y-1,Z-1)+ivec3(1);if(Surface)T.y=0;
        if(any(lessThan(T,ivec3(0)))||any(greaterThanEqual(T,Extent)))continue;
        uint Slot=uint(round(texelFetch(TerrainMaterialField,T+ivec3(0,AtlasY,0),0).r*255.0));
        if(Slot>=uint(terrainBlend.Indices.w))continue;
        float W=Surface?WX[X]*WZ[Z]:WX[X]*WY[Y]*WZ[Z];Local[Slot]+=W;Sum+=W;
    }
    // Preserve the legacy volume/top shader's exact low-mass policy. A tiny
    // positive master halo must not be normalized into a different material.
    // Slot0 is the SAME immutable global palette fallback, never the top field.
    if(Sum<1e-8){for(int I=0;I<64;++I)Local[I]=0.0;Local[0]=1.0;Sum=1.0;}
    for(int I=0;I<terrainBlend.Indices.w;++I)if(Local[I]>0.0){Weights[I]+=Fraction*Local[I]/Sum;Active[uint(I)>>5u]|=1u<<(uint(I)&31u);}
}
TerrainSurface SampleTerrainSurface(vec3 GeometricNormal) {
    float Weights[64];
    float Total=0.0;
    bool Field=terrainBlend.FieldExtent.w!=0;
    bool SurfaceLayers=terrainBlend.FieldExtent.w==2;
    bool UniformField=false;
    uvec2 Active=uvec2(0);
    if(terrainBlend.FieldExtent.w==3) {
        for(int I=0;I<64;++I)Weights[I]=0.0;
        vec3 Local=(terrainBlend.WorldToField*WorldPosition).xyz;
        AddTerrainField(Local/terrainBlend.FieldControls.x,ivec3(35,1,35),0,true,1.0,Weights,Active);
        // Finite WORLD-space native cores, rebased into this immutable chart.
        // The same region reaches diagonal tiles without extending a whole side.
        // Priority cascade: coarsest height last, then canonical volume. Native
        // cohort proof propagates higher regions and coherent canonical overlap.
        for(int View=0;View<terrainBlend.TransitionInfo.x;++View){
            vec4 Chart=terrainBlend.TransitionOriginSpacing[View];ivec4 Shape=terrainBlend.TransitionExtentMode[View];
            vec3 P=(Local-Chart.xyz)/Chart.w;if(Shape.w==2)P.y=0.0;
            vec3 Core=vec3(Shape.xyz)-vec3(3.0),Outside=max(max(-P,P-Core),vec3(0.0));if(Shape.w==2)Outside.y=0.0;
            vec3 Falloff=vec3(1.0)-smoothstep(vec3(0.0),vec3(terrainBlend.TransitionWidths[View/4][View%4]/Chart.w),Outside);
            float Influence=Falloff.x*Falloff.y*Falloff.z;
            if(Influence<=0.0)continue;
            for(int I=0;I<terrainBlend.Indices.w;++I)Weights[I]*=1.0-Influence;
            AddTerrainField(P,Shape.xyz,terrainBlend.TransitionAtlasY[View/4][View%4],Shape.w==2,Influence,Weights,Active);
        }
        Total=0.0;for(int I=0;I<terrainBlend.Indices.w;++I)Total+=Weights[I];
    } else if(Field) {
        // Quadratic cardinal B-spline reconstruction of exact categorical IDs.
        // Fragment sampling, rather than vertex classification, makes the material
        // boundary independent of the MC33 triangulation and neighboring tuples.
        vec3 P=(terrainBlend.WorldToField*WorldPosition).xyz/terrainBlend.FieldControls.x;
        // Explicit far exterior contract. Heights never address a categorical
        // volume or clamp its Y edge: only the XZ top-layer halo is sampled.
        if(SurfaceLayers) P.y=0.0;
        ivec3 Center=ivec3(floor(P+vec3(0.5)));
        ivec3 CenterTexel=Center+ivec3(1);
        if(SurfaceLayers) CenterTexel.y=0;
        uint CenterSlot=255u;
        if(all(greaterThanEqual(CenterTexel,ivec3(0))) && all(lessThan(CenterTexel,terrainBlend.FieldExtent.xyz)))
            CenterSlot=uint(round(texelFetch(TerrainMaterialField,CenterTexel,0).r*255.0));
        UniformField=CenterSlot<uint(terrainBlend.Indices.w);
        // A homogeneous neighborhood reconstructs exactly one material with
        // weight one. Verify every tap; the centre ID alone is not sufficient.
        for(int Z=-1;Z<=1 && UniformField;++Z) for(int Y=(SurfaceLayers?0:-1);Y<=(SurfaceLayers?0:1) && UniformField;++Y) for(int X=-1;X<=1 && UniformField;++X) {
            ivec3 T=Center+ivec3(X,Y,Z)+ivec3(1);
            if(SurfaceLayers) T.y=0;
            if(any(lessThan(T,ivec3(0))) || any(greaterThanEqual(T,terrainBlend.FieldExtent.xyz))) {UniformField=false;break;}
            UniformField=uint(round(texelFetch(TerrainMaterialField,T,0).r*255.0))==CenterSlot;
        }
        if(UniformField) {
            Active[CenterSlot>>5u]=1u<<(CenterSlot&31u);Total=1.0;
        } else {
        // Separable quadratic basis: each axis is evaluated once, without pow
        // or repeated per-tap absolute-distance reconstruction.
        vec3 F=P-vec3(Center);
        vec3 Left=vec3(0.5)-F,Right=vec3(0.5)+F;
        vec3 Low=0.5*Left*Left,Mid=vec3(0.75)-F*F,High=0.5*Right*Right;
        vec3 WX=vec3(Low.x,Mid.x,High.x),WY=vec3(Low.y,Mid.y,High.y),WZ=vec3(Low.z,Mid.z,High.z);
        for(int Z=0;Z<3;++Z) for(int Y=(SurfaceLayers?1:0);Y<(SurfaceLayers?2:3);++Y) for(int X=0;X<3;++X) {
            ivec3 S=Center+ivec3(X-1,Y-1,Z-1);
            ivec3 T=S+ivec3(1);
            if(SurfaceLayers) T.y=0;
            if(any(lessThan(T,ivec3(0))) || any(greaterThanEqual(T,terrainBlend.FieldExtent.xyz))) continue;
            uint Slot=uint(round(texelFetch(TerrainMaterialField,T,0).r*255.0));
            if(Slot>=uint(terrainBlend.Indices.w)) continue;
            float W=SurfaceLayers?WX[X]*WZ[Z]:WX[X]*WY[Y]*WZ[Z];
            uint Word=Slot>>5u,Bit=1u<<(Slot&31u);
            if((Active[Word]&Bit)==0u) {Weights[Slot]=W;Active[Word]|=Bit;}
            else Weights[Slot]+=W;
            Total+=W;
        }
        }
    } else {
        Weights[0]=0.0;Weights[1]=0.0;Weights[2]=0.0;
        Weights[0]=max(FragmentUV.x,0.0);
        if(terrainBlend.Indices.w>1) Weights[1]=max(FragmentUV.y,0.0);
        if(terrainBlend.Indices.w>2) Weights[2]=max(1.0-FragmentUV.x-FragmentUV.y,0.0);
        Total=Weights[0]+Weights[1]+Weights[2];
    }
    if(Total<1e-8) {Weights[0]=1.0;Total=1.0;if(Field){Active=uvec2(1,0);UniformField=true;}}
    TerrainSurface Result = TerrainSurface(vec4(0), vec3(0), 0, 0, 0, vec3(0));
    // Keep Index draw-uniform, as in the tuple path: implicit texture
    // derivatives must not mix different layer projection scales in a quad.
    for(int Index=0;Index<terrainBlend.Indices.w;++Index) {
        if(Field && (Active[uint(Index)>>5u]&(1u<<(uint(Index)&31u)))==0u) continue;
        float Weight = Field && UniformField ? 1.0 : Weights[Index]/Total;
        if(Weight<=0.0) continue;
        TerrainLayer Layer = terrainBlend.Layers[Index];
#ifdef GARGANTUAN_SURFACE_VARIATION
        ActiveSurfaceVariation = world.ScreenVisibility.w > 0.5 && Layer.Controls.x > 0.0 && Layer.Presence.y > 0.5;
        if (ActiveSurfaceVariation) SurfaceMapping = BuildSurfaceVariation(WorldPosition.xyz, Layer.Controls.x);
#endif
        int Slot = Field ? Index : terrainBlend.Indices[Index];
        vec4 Base = Layer.Base;
        if (Layer.Controls.y > 0.5) Base *= TerrainMap(BaseColorTexture, Slot, Layer.Controls.x);
        vec2 MR = Layer.Factors.xy;
        if (Layer.Controls.w > 0.5) MR *= TerrainMap(MetallicRoughnessTexture, Slot, Layer.Controls.x).bg;
        vec3 Normal = Layer.Controls.z > 0.5 ? TerrainNormal(GeometricNormal, Slot, Layer.Controls.x, Layer.Factors.w) : GeometricNormal;
        float Occlusion = Layer.Presence.x > 0.5 ? mix(1.0, TerrainMap(OcclusionTexture, Slot, Layer.Controls.x).r, Layer.Factors.z) : 1.0;
        vec3 Emissive = Layer.Emissive.rgb;
        if (Layer.Emissive.w > 0.5) Emissive *= TerrainMap(EmissiveTexture, Slot, Layer.Controls.x).rgb;
        Result.Base += Base * Weight;
        Result.Normal += Normal * Weight;
        Result.Metallic += MR.x * Weight; Result.Roughness += MR.y * Weight;
        Result.Occlusion += Occlusion * Weight; Result.Emissive += Emissive * Weight;
    }
    Result.Normal = SafeDirection(Result.Normal, GeometricNormal);
    if (!gl_FrontFacing) Result.Normal = -Result.Normal;
    Result.Base.a = 1.0;
    return Result;
}
#endif

#include "probe-lighting.glsl"

vec3 EvaluateEnvironment(vec3 Base, vec3 Normal, vec3 View, float Metallic, float Roughness) {
    return EvaluateSpatialEnvironment(Base, Normal, View, Metallic, Roughness);
}

vec3 EvaluateDirect(vec3 Base, vec3 Normal, vec3 Light, vec3 View, float Metallic, float Roughness) {
    float NoL = max(dot(Normal, Light), 0.0);
    float NoV = max(dot(Normal, View), 0.0);
    if (NoL <= 0.0 || NoV <= 0.0) return vec3(0.0);
    vec3 Half = SafeDirection(Light + View, Normal);
    float NoH = clamp(dot(Normal, Half), 0.0, 1.0);
    float VoH = clamp(dot(View, Half), 0.0, 1.0);
    float Alpha = max(Roughness * Roughness, 0.002025);
    float AlphaSquared = Alpha * Alpha;
    float Denominator = 1.0 + NoH * NoH * (AlphaSquared - 1.0);
    float Distribution = AlphaSquared / max(Pi * Denominator * Denominator, 1e-12);
    float Visibility = 0.5 / max(NoL * sqrt(NoV * NoV * (1.0 - AlphaSquared) + AlphaSquared) +
        NoV * sqrt(NoL * NoL * (1.0 - AlphaSquared) + AlphaSquared), 1e-6);
    vec3 F0 = mix(vec3(0.04), Base, Metallic);
    vec3 Fresnel = F0 + (1.0 - F0) * pow(1.0 - VoH, 5.0);
    vec3 Diffuse = (1.0 - Fresnel) * (1.0 - Metallic) * Base / Pi;
    return (Diffuse + Distribution * Visibility * Fresnel) * NoL;
}

vec3 EvaluateLocalLights(vec3 Base, vec3 Normal, vec3 View, float Metallic, float Roughness, bool Physical) {
    if (world.LocalLighting.x < 0.5) return vec3(0.0);
    uvec2 Tile = uvec2(gl_FragCoord.xy) / uint(world.LocalLighting.z);
    uint Offset = (Tile.y * uint(world.LocalLighting.y) + Tile.x) * TileStride;
    uint Count = min(TileWords[Offset], TileLightLimit);
    vec3 Result = vec3(0.0);
    for (uint Index = 0u; Index < Count; ++Index) {
        LocalLight Source = LocalLights[TileWords[Offset + 1u + Index]];
        vec3 Delta = Source.PositionRange.xyz - WorldPosition.xyz;
        float DistanceSquared = dot(Delta, Delta);
        float RangeSquared = Source.PositionRange.w * Source.PositionRange.w;
        if (DistanceSquared >= RangeSquared) continue;
        vec3 Light = SafeDirection(Delta, Normal);
        float NormalDotLight = max(dot(Normal, Light), 0.0);
        if (NormalDotLight <= 0.0) continue;
        float Cone = 1.0;
        if (Source.ShapeInner.y > 0.5) {
            float Cosine = dot(Source.DirectionOuter.xyz, -Light);
            float Outer = Source.DirectionOuter.w;
            float Inner = Source.ShapeInner.x;
            Cone = Inner > Outer ? smoothstep(Outer, Inner, Cosine) : step(Outer, Cosine);
        }
        float RelativeSquared = DistanceSquared / RangeSquared;
        float Falloff = max(0.0, 1.0 - RelativeSquared * RelativeSquared);
        float Irradiance = Source.ColorIntensity.w * Cone * Falloff * Falloff / max(DistanceSquared, 0.01);
        Irradiance *= EvaluateSpotShadow(Source.ShapeInner.z, Normal, NormalDotLight);
        vec3 Response = Physical ? EvaluateDirect(Base, Normal, Light, View, Metallic, Roughness)
            : Base * NormalDotLight;
        Result += Source.ColorIntensity.rgb * Irradiance * Response;
    }
    return Result;
}

float EvaluateShadow(float NormalDotLight) {
    if (world.SunDirectionIntensity.w <= 0.0 || world.EnvironmentLighting.w < 0.5) return 1.0;
    if (world.ShadowControls.x > 0.5)
        return EvaluateDirectionalCascades(SafeDirection(FragmentNormal, vec3(0, 1, 0)), NormalDotLight);
    vec3 shadowCoordinate = ShadowPosition.xyz / ShadowPosition.w;
    float bias = max(0.003 * (1.0 - NormalDotLight), 0.0005);
    float currentDepth = shadowCoordinate.z - bias;

    float shadowFactor = 1.0;
    if (shadowCoordinate.x >= 0.0 && shadowCoordinate.x <= 1.0 &&
            shadowCoordinate.y >= 0.0 && shadowCoordinate.y <= 1.0 &&
            shadowCoordinate.z >= 0.0 && shadowCoordinate.z <= 1.0) {
        shadowFactor = 0.0;
        for (int i = 0; i < 4; i++) {
            vec2 sampleUV = shadowCoordinate.xy + (POISSON_DISK[i] * SHADOW_TEXEL_SIZE * SHADOW_SPREAD);
            shadowFactor += texture(ShadowMap, vec3(sampleUV, currentDepth));
        }
        shadowFactor /= 4;
    }

    return shadowFactor;
}

#ifndef GARGANTUAN_OCCLUSION_DEPTH
#include "atmosphere.glsl"
#endif

// AO retains its four bilinear taps. Contact visibility uses a continuous 3x3
// quadratic footprint, gated against this fragment's projected receiver plane.
// Only visibility is filtered; unrelated receiver depths cannot become a ramp.
vec2 ReadScreenVisibility(vec2 DepthGradient, vec3 ReceiverNormal) {
    if (world.ScreenVisibility.z < 0.5 || FragmentMaterialValues.y == 2.0) return vec2(1);
    ivec2 Size = textureSize(ScreenVisibilityTexture, 0);
    vec2 Pixel = gl_FragCoord.xy * world.ScreenVisibility.xy * vec2(Size) - 0.5;
    ivec2 Low = ivec2(floor(Pixel));
    vec2 Fraction = fract(Pixel);
    float ViewDepth = max(-(world.ViewMatrix * WorldPosition).z, 0.0);
    ivec2 Center = ivec2(floor(Pixel + 0.5));
    vec2 Delta = Pixel - vec2(Center);
    vec2 MinusWeight = 0.5 * (0.5 - Delta) * (0.5 - Delta);
    vec2 CenterWeight = 0.75 - Delta * Delta;
    vec2 PlusWeight = 0.5 * (0.5 + Delta) * (0.5 + Delta);
    vec2 Sum = vec2(0), WeightSum = vec2(0);
    float ContactSupport = 0.0;
    for (int Y = -1; Y <= 1; ++Y) for (int X = -1; X <= 1; ++X) {
        ivec2 Tap = Center + ivec2(X,Y);
        vec4 Value = texelFetch(ScreenVisibilityTexture, clamp(Tap, ivec2(0), Size-1), 0);
        float Valid = Value.w>0.0 ? 1.0 : 0.0;
        float SampleDepth = exp2(Value.z) - 1.0;
        if (all(greaterThanEqual(Tap, Low)) && all(lessThanEqual(Tap, Low+1))) {
            float Weight = (Tap.x == Low.x ? 1.0-Fraction.x : Fraction.x) *
                (Tap.y == Low.y ? 1.0-Fraction.y : Fraction.y);
            Weight *= Valid * exp(-abs(SampleDepth-ViewDepth) / max(0.02, ViewDepth * 0.01));
            Sum.x += Value.x * Weight;
            WeightSum.x += Weight;
        }
        if (any(lessThan(Tap, ivec2(0))) || any(greaterThanEqual(Tap, Size))) continue;
        vec2 SampleScreen = (vec2(Tap)+0.5) / (vec2(Size)*world.ScreenVisibility.xy);
        float ExpectedDeviceDepth = gl_FragCoord.z + dot(DepthGradient, SampleScreen-gl_FragCoord.xy);
        float Denominator = ExpectedDeviceDepth*world.ProjectionMatrix[2][3]-world.ProjectionMatrix[2][2];
        if (abs(Denominator)<1e-8) continue;
        float ExpectedDepth = -(world.ProjectionMatrix[3][2]-ExpectedDeviceDepth*world.ProjectionMatrix[3][3])/Denominator;
        float Tolerance = max(0.005, ExpectedDepth*0.001);
        float Difference = abs(SampleDepth-ExpectedDepth);
        if (ExpectedDepth<=0.0 || Difference>Tolerance*2.0) continue;
        uint Packed = uint(max(Value.w-1.0,0.0)+0.5);
        vec2 Octahedral = vec2(float(Packed%32u),float(Packed/32u))*(2.0/31.0)-1.0;
        vec3 SampleNormal = vec3(Octahedral,1.0-abs(Octahedral.x)-abs(Octahedral.y));
        if (SampleNormal.z<0.0) SampleNormal.xy = (1.0-abs(SampleNormal.yx)) *
            mix(vec2(-1.0),vec2(1.0),greaterThanEqual(SampleNormal.xy,vec2(0.0)));
        SampleNormal = SafeDirection(SampleNormal,vec3(0,0,1));
        float NormalWeight = smoothstep(0.9,0.98,dot(ReceiverNormal,SampleNormal));
        float WeightX = X<0 ? MinusWeight.x : X==0 ? CenterWeight.x : PlusWeight.x;
        float WeightY = Y<0 ? MinusWeight.y : Y==0 ? CenterWeight.y : PlusWeight.y;
        ContactSupport += WeightX*WeightY*Valid*step(0.95,dot(ReceiverNormal,SampleNormal));
        float Weight = WeightX*WeightY*Valid*NormalWeight*exp(-Difference/Tolerance);
        Sum.y += Value.y*Weight;
        WeightSum.y += Weight;
    }
    return vec2(WeightSum.x>1e-5 ? clamp(Sum.x/WeightSum.x,0.0,1.0) : 1.0,
        WeightSum.y>1e-5 ? 1.0-(1.0-clamp(Sum.y/WeightSum.y,0.0,1.0))*smoothstep(0.9,1.0,ContactSupport) : 1.0);
}

void main() {
#ifndef GARGANTUAN_OCCLUSION_DEPTH
    vec2 VisibilityDepthGradient = vec2(0);
    vec3 VisibilityReceiverNormal = vec3(0,0,1);
    // This flag is uniform for the draw. Enabled derivatives must remain before
    // material-dependent sampling or alpha discard, including for masked quads.
    if (world.ScreenVisibility.z >= 0.5) {
        VisibilityDepthGradient = vec2(dFdx(gl_FragCoord.z), dFdy(gl_FragCoord.z));
        vec3 VisibilityViewPosition = (world.ViewMatrix*WorldPosition).xyz;
        VisibilityReceiverNormal = SafeDirection(cross(dFdx(VisibilityViewPosition),dFdy(VisibilityViewPosition)),
            SafeDirection(mat3(world.ViewMatrix)*FragmentNormal,vec3(0,0,1)));
        if (dot(VisibilityReceiverNormal,-VisibilityViewPosition)<0.0) VisibilityReceiverNormal=-VisibilityReceiverNormal;
    }
#endif
    vec3 GeometricNormal = SafeDirection(FragmentNormal, vec3(0.0, 1.0, 0.0));
#if defined(GARGANTUAN_SURFACE_VARIATION) || (defined(GARGANTUAN_TERRAIN_BLEND) && !defined(GARGANTUAN_OCCLUSION_DEPTH))
    // Terrain color derivatives precede nonuniform material-layer selection.
    // Ordinary/depth base wrappers retain the original source implementation.
    {
        SurfaceWorldDx = dFdx(WorldPosition.xyz);
        SurfaceWorldDy = dFdy(WorldPosition.xyz);
#if defined(GARGANTUAN_SURFACE_VARIATION) && !defined(GARGANTUAN_TERRAIN_BLEND)
        ActiveSurfaceVariation = FragmentTextureProjection.x > 0.0 && FragmentTextureProjection.y > 0.5 &&
            FragmentMaterialFlags.x > 0.5 && FragmentMaterialValues.y == 0.0 &&
            (FragmentMaterialFlags.y < 0.5 || FragmentMaterialControls.z > 0.5) &&
            (FragmentMaterialControls.y < 0.5 || FragmentMaterialControls.w > 0.5);
        if (ActiveSurfaceVariation) SurfaceMapping = BuildSurfaceVariation(WorldPosition.xyz, FragmentTextureProjection.x);
#endif
    }
#endif
#ifdef GARGANTUAN_TERRAIN_BLEND
    bool Physical = true;
#ifdef GARGANTUAN_OCCLUSION_DEPTH
    vec4 baseColor = vec4(1);
#else
    TerrainSurface Surface = SampleTerrainSurface(GeometricNormal);
    vec4 baseColor = Surface.Base;
#endif
#else
    bool Physical = FragmentMaterialFlags.x > 0.5;
    vec4 baseColor = FragmentColor;
#ifdef GARGANTUAN_OCCLUSION_DEPTH
    // Only MASK coverage needs material color in the signed-depth prepass.
    if (FragmentMaterialValues.y == 1.0 && FragmentMaterialFlags.y > 0.5) {
#else
    if (FragmentMaterialFlags.y > 0.5) {
#endif
        baseColor *= Physical ? SampleMaterialColor(BaseColorTexture, FragmentMaterialControls.z > 0.5,
            int(FragmentColorSamplerModes.x), int(FragmentColorSamplerModes.z)) : texture(BaseColorTexture, FragmentUV);
    }
    if (FragmentMaterialValues.y == 1.0 && baseColor.a < FragmentMaterialValues.x) discard;
    if (FragmentMaterialValues.y != 2.0) baseColor.a = 1.0;
#endif
#ifdef GARGANTUAN_OCCLUSION_DEPTH
    // Sign carries CastShadow without another target or changing depth testing.
    float Depth = FragmentTextureProjection.w > 0.5 ? -gl_FragCoord.z : gl_FragCoord.z;
    OutputColor = vec4(Depth, 0, 0, 1);
    return;
#else
    vec2 Visibility = ReadScreenVisibility(VisibilityDepthGradient,VisibilityReceiverNormal);
    vec3 Light = SafeDirection(world.SunDirectionIntensity.xyz, vec3(0.0, 1.0, 0.0));
    float NormalDotLight = max(dot(GeometricNormal, Light), 0.0);
    vec3 Sun = world.SunColorFogEnabled.rgb * world.SunDirectionIntensity.w * EvaluateShadow(NormalDotLight) * Visibility.y;
    vec3 color;
    if (Physical) {
#ifdef GARGANTUAN_TERRAIN_BLEND
        vec3 Normal = Surface.Normal;
        float Metallic = Surface.Metallic;
        float Roughness = Surface.Roughness;
        float Occlusion = Surface.Occlusion;
#else
        vec3 Normal = MaterialNormal(GeometricNormal);
        float Metallic = FragmentMaterialValues.z;
        float Roughness = FragmentMaterialValues.w;
        if (FragmentMaterialFlags.x > 1.5) {
            vec2 RoughnessMetallic = SampleMaterialMap(MetallicRoughnessTexture).gb;
            Metallic *= RoughnessMetallic.y;
            Roughness *= RoughnessMetallic.x;
        }
        float Occlusion = FragmentEmissiveOcclusion.w > 0.0 ?
            mix(1.0, SampleMaterialMap(OcclusionTexture).r, FragmentEmissiveOcclusion.w) : 1.0;
#endif
        vec3 View = SafeDirection(world.CameraPositionFogEnd.xyz - WorldPosition.xyz, Normal);
        vec3 Base = clamp(baseColor.rgb, 0.0, 1.0);
        color = EvaluateEnvironment(Base, Normal, View, Metallic, Roughness) * Occlusion * Visibility.x;
        color += Sun * EvaluateDirect(Base, Normal, Light, View, Metallic, Roughness);
        color += EvaluateLocalLights(Base, Normal, View, Metallic, Roughness, true);
#ifdef GARGANTUAN_TERRAIN_BLEND
        vec3 Emissive = Surface.Emissive;
#else
        vec3 Emissive = FragmentEmissiveOcclusion.rgb;
        if (FragmentMaterialControls.y > 0.5) Emissive *= SampleMaterialColor(EmissiveTexture,
            FragmentMaterialControls.w > 0.5, int(FragmentColorSamplerModes.y), int(FragmentColorSamplerModes.w)).rgb;
#endif
        color += Emissive;
    } else {
        color = baseColor.rgb * (world.AmbientExposure.rgb * Visibility.x + Sun * NormalDotLight);
        color += EvaluateLocalLights(baseColor.rgb, GeometricNormal, GeometricNormal, 0.0, 1.0, false);
    }
    color = ApplyAtmosphere(color, world.CameraPositionFogEnd.xyz, WorldPosition.xyz,
        Light, world.SunColorFogEnabled.rgb * world.SunDirectionIntensity.w,
        world.AtmosphereParameters, world.HeightFogParameters, world.FogColorStart.rgb);
    if (world.SunColorFogEnabled.w > 0.5) {
        float distanceToCamera = length(WorldPosition.xyz - world.CameraPositionFogEnd.xyz);
        float fogRange = max(world.CameraPositionFogEnd.w - world.FogColorStart.w, 0.0001);
        float fogFactor = clamp((distanceToCamera - world.FogColorStart.w) / fogRange, 0.0, 1.0);
        color = mix(color, world.FogColorStart.rgb, fogFactor);
    }
    if (FragmentMaterialFlags.w > 1.5) {
        OutputColor = vec4(FiniteSceneColor(color), baseColor.a);
        return;
    }
    color = ToneMapScene(color, world.AmbientExposure.w, world.EnvironmentRotationTone.z > 0.5);
    if (Physical && FragmentMaterialFlags.w > 0.5) color = LinearToSrgb(color);
    OutputColor = vec4(color, baseColor.a);
#endif
}
