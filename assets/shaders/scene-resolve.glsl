#ifndef GARGANTUAN_SCENE_RESOLVE_GLSL
#define GARGANTUAN_SCENE_RESOLVE_GLSL

#include "scene-color.glsl"

layout(set = 2, binding = 0) uniform sampler2D SceneColor;
#ifdef GARGANTUAN_SCENE_POST_PROCESSING
layout(set = 2, binding = 1) uniform sampler2D BloomColor;
layout(set = 2, binding = 2) uniform sampler2D AdaptedExposure;
#endif
layout(set = 3, binding = 0) uniform ResolveUniforms {
    vec4 ExposureAndEncoding;
#ifdef GARGANTUAN_SCENE_POST_PROCESSING
    vec4 BloomAndGrading; // bloom intensity, saturation, contrast, auto exposure active
    vec4 ColorBalance;
#endif
};
layout(location = 0) out vec4 OutputColor;

#ifdef GARGANTUAN_SCENE_POST_PROCESSING
vec3 ResolvePixel(ivec2 Pixel) {
    ivec2 Last = textureSize(SceneColor, 0) - ivec2(1);
    Pixel = clamp(Pixel, ivec2(0), Last);
    vec3 Linear = texelFetch(SceneColor, Pixel, 0).rgb;
    if (BloomAndGrading.x > 0.0)
        Linear += texture(BloomColor, (vec2(Pixel) + 0.5) / vec2(Last + 1)).rgb * BloomAndGrading.x;
    float Exposure = ExposureAndEncoding.x;
    if (BloomAndGrading.w > 0.5) Exposure *= texelFetch(AdaptedExposure, ivec2(0), 0).r;
    if (any(notEqual(ColorBalance.rgb, vec3(1)))) Linear *= ColorBalance.rgb;
    vec3 Display = ToneMapScene(Linear, Exposure, ExposureAndEncoding.z > 0.5);
    if (BloomAndGrading.y != 1.0) {
        float Gray = dot(Display, vec3(0.2126, 0.7152, 0.0722));
        Display = mix(vec3(Gray), Display, BloomAndGrading.y);
    }
    if (BloomAndGrading.z != 1.0) Display = (Display - 0.18) * BloomAndGrading.z + 0.18;
    return clamp(Display, vec3(0), vec3(1));
}

#endif

// Bounded FXAA-style local-contrast/orientation/end-of-edge reconstruction.
// Input remains HDR, so convert individual texels BEFORE display-space filtering.
// No history, motion vectors or UI samples participate. At most 25 HDR reads.
vec3 EncodedPixel(ivec2 Pixel) {
#ifdef GARGANTUAN_SCENE_POST_PROCESSING
    return LinearToSrgb(ResolvePixel(Pixel));
#else
    ivec2 Last = textureSize(SceneColor, 0) - ivec2(1);
    vec3 Linear = texelFetch(SceneColor, clamp(Pixel, ivec2(0), Last), 0).rgb;
    return LinearToSrgb(ToneMapScene(Linear, ExposureAndEncoding.x, ExposureAndEncoding.z > 0.5));
#endif
}

vec3 EncodedAxisSample(ivec2 Pixel, ivec2 Axis, float Offset) {
    // All FXAA samples lie on an integer tangent coordinate. Interpolate only
    // along the normal; a generic 2D bilinear fetch needlessly reads four texels.
    float Base = floor(Offset);
    ivec2 At = Pixel + Axis * int(Base);
    return mix(EncodedPixel(At), EncodedPixel(At + Axis), Offset - Base);
}

float Luma(vec3 Encoded) { return dot(Encoded, vec3(0.299, 0.587, 0.114)); }

vec3 EdgeAntialiasing(ivec2 Pixel) {
    vec3 C = EncodedPixel(Pixel);
    vec3 N = EncodedPixel(Pixel + ivec2(0, -1));
    vec3 S = EncodedPixel(Pixel + ivec2(0, 1));
    vec3 W = EncodedPixel(Pixel + ivec2(-1, 0));
    vec3 E = EncodedPixel(Pixel + ivec2(1, 0));
    float LC = Luma(C), LN = Luma(N), LS = Luma(S), LW = Luma(W), LE = Luma(E);
    float Low = min(LC, min(min(LN, LS), min(LW, LE)));
    float High = max(LC, max(max(LN, LS), max(LW, LE)));
    float Range = High - Low;
    // Keep low-contrast slopes eligible on dark textile and alpha-tested edges.
    if (Range < max(0.038, High * 0.095)) return C;
    vec3 NW = EncodedPixel(Pixel + ivec2(-1, -1));
    vec3 NE = EncodedPixel(Pixel + ivec2(1, -1));
    vec3 SW = EncodedPixel(Pixel + ivec2(-1, 1));
    vec3 SE = EncodedPixel(Pixel + ivec2(1, 1));
    float LNW = Luma(NW), LNE = Luma(NE), LSW = Luma(SW), LSE = Luma(SE);
    float Horizontal = abs(LNW - 2.0 * LW + LSW) + 2.0 * abs(LN - 2.0 * LC + LS)
        + abs(LNE - 2.0 * LE + LSE);
    float Vertical = abs(LNW - 2.0 * LN + LNE) + 2.0 * abs(LW - 2.0 * LC + LE)
        + abs(LSW - 2.0 * LS + LSE);
    bool AlongX = Horizontal >= Vertical;
    float Negative = AlongX ? LN : LW;
    float Positive = AlongX ? LS : LE;
    bool TowardNegative = abs(Negative - LC) >= abs(Positive - LC);
    float Neighbor = TowardNegative ? Negative : Positive;
    float Pair = (Neighbor + LC) * 0.5;
    float Threshold = abs(Neighbor - LC) * 0.25;
    ivec2 Normal = AlongX ? ivec2(0, 1) : ivec2(1, 0);
    if (TowardNegative) Normal = -Normal;
    ivec2 Tangent = AlongX ? ivec2(1, 0) : ivec2(0, 1);
    const int SearchPositions[4] = int[4](1, 2, 4, 8);
    float DistanceN = 12.0, DistanceP = 12.0, EndN = 0.0, EndP = 0.0;
    bool FoundN = false, FoundP = false;
    for (int Index = 0; Index < 4; ++Index) {
        int Step = SearchPositions[Index];
        if (!FoundN) {
            EndN = Luma(EncodedAxisSample(Pixel - Tangent * Step, Normal, 0.5)) - Pair;
            if (abs(EndN) >= Threshold) { FoundN = true; DistanceN = float(Step); }
        }
        if (!FoundP) {
            EndP = Luma(EncodedAxisSample(Pixel + Tangent * Step, Normal, 0.5)) - Pair;
            if (abs(EndP) >= Threshold) { FoundP = true; DistanceP = float(Step); }
        }
    }
    bool NearestN = DistanceN <= DistanceP;
    bool Found = NearestN ? FoundN : FoundP;
    float End = NearestN ? EndN : EndP;
    bool Opposite = (End < 0.0) != (LC - Pair < 0.0);
    float EdgeOffset = Found && Opposite ? 0.5 - min(DistanceN, DistanceP) / (DistanceN + DistanceP) : 0.0;
    float Neighborhood = (2.0 * (LN + LS + LW + LE) + LNW + LNE + LSW + LSE) / 12.0;
    float Subpixel = clamp(abs(Neighborhood - LC) / Range, 0.0, 1.0);
    Subpixel = Subpixel * Subpixel * (3.0 - 2.0 * Subpixel);
    Subpixel = 0.75 * Subpixel * Subpixel;
    float Offset = max(EdgeOffset, Subpixel);
    // Reuse the chosen neighbour. A single bright hair sample or dark hole has
    // no stable preferred direction. Only there, blend symmetrically to
    // avoid a one-sided shift as the strongest neighbour alternates.
    vec3 Across = AlongX ? (TowardNegative ? N : S) : (TowardNegative ? W : E);
    vec3 Edge = mix(C, Across, Offset);
    float Isolation = min(min(abs(LN - LC), abs(LS - LC)), min(abs(LE - LC), abs(LW - LC))) / Range;
    float Peak = smoothstep(0.38, 0.85, Isolation) * smoothstep(0.30, 0.70, Subpixel);
    return mix(Edge, mix(C, 0.25 * (N + S + E + W), 0.58), Peak);
}

void main() {
    if (ExposureAndEncoding.w > 0.5) {
        vec3 Encoded = EdgeAntialiasing(ivec2(gl_FragCoord.xy));
        OutputColor = vec4(ExposureAndEncoding.y > 0.5 ? Encoded : SrgbToLinear(Encoded), 1.0);
        return;
    }
#ifdef GARGANTUAN_SCENE_POST_PROCESSING
    vec3 Display = ResolvePixel(ivec2(gl_FragCoord.xy));
#else
    vec3 Linear = texelFetch(SceneColor, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 Display = ToneMapScene(Linear, ExposureAndEncoding.x, ExposureAndEncoding.z > 0.5);
#endif
    if (ExposureAndEncoding.y > 0.5) Display = LinearToSrgb(Display);
    OutputColor = vec4(Display, 1.0);
}

#endif
