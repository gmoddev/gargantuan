#version 450
#extension GL_GOOGLE_include_directive : require
#include "scene-color.glsl"

layout(set = 2, binding = 0) uniform sampler2D SceneColor;
layout(set = 3, binding = 0) uniform ResolveUniforms {
    vec4 ExposureAndEncoding;
};
layout(location = 0) out vec4 OutputColor;

// Bounded FXAA-style local-contrast/orientation/end-of-edge reconstruction.
// Input remains HDR, so convert individual texels BEFORE display-space filtering.
// No history, motion vectors or UI samples participate. At most 45 HDR reads.
vec3 EncodedPixel(ivec2 Pixel) {
    ivec2 Last = textureSize(SceneColor, 0) - ivec2(1);
    vec3 Linear = texelFetch(SceneColor, clamp(Pixel, ivec2(0), Last), 0).rgb;
    return LinearToSrgb(ToneMapScene(Linear, ExposureAndEncoding.x, ExposureAndEncoding.z > 0.5));
}

vec3 EncodedSample(vec2 Pixel) {
    vec2 Base = floor(Pixel);
    vec2 Weight = Pixel - Base;
    ivec2 At = ivec2(Base);
    return mix(mix(EncodedPixel(At), EncodedPixel(At + ivec2(1, 0)), Weight.x),
        mix(EncodedPixel(At + ivec2(0, 1)), EncodedPixel(At + ivec2(1, 1)), Weight.x), Weight.y);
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
    if (Range < max(1.0 / 16.0, High / 8.0)) return C;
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
    vec2 Normal = AlongX ? vec2(0, 1) : vec2(1, 0);
    if (TowardNegative) Normal = -Normal;
    vec2 Tangent = AlongX ? vec2(1, 0) : vec2(0, 1);
    vec2 Edge = vec2(Pixel) + Normal * 0.5;
    float DistanceN = 5.0, DistanceP = 5.0, EndN = 0.0, EndP = 0.0;
    bool FoundN = false, FoundP = false;
    for (int Step = 1; Step <= 4; ++Step) {
        if (!FoundN) {
            EndN = Luma(EncodedSample(Edge - Tangent * float(Step))) - Pair;
            if (abs(EndN) >= Threshold) { FoundN = true; DistanceN = float(Step); }
        }
        if (!FoundP) {
            EndP = Luma(EncodedSample(Edge + Tangent * float(Step))) - Pair;
            if (abs(EndP) >= Threshold) { FoundP = true; DistanceP = float(Step); }
        }
    }
    bool NearestN = DistanceN <= DistanceP;
    bool Found = NearestN ? FoundN : FoundP;
    float End = NearestN ? EndN : EndP;
    bool Opposite = (End < 0.0) != (LC - Pair < 0.0);
    float Offset = Found && Opposite ? 0.5 - min(DistanceN, DistanceP) / (DistanceN + DistanceP) : 0.0;
    vec3 EdgeColor = Offset > 0.0 ? EncodedSample(vec2(Pixel) + Normal * Offset) : C;
    float Subpixel = min(0.75, max(0.0, abs((LN + LS + LW + LE) * 0.25 - LC) / Range - 0.25) * (4.0 / 3.0));
    return mix(EdgeColor, (C + N + S + W + E + NW + NE + SW + SE) / 9.0, Subpixel);
}

void main() {
    if (ExposureAndEncoding.w > 0.5) {
        vec3 Encoded = EdgeAntialiasing(ivec2(gl_FragCoord.xy));
        OutputColor = vec4(ExposureAndEncoding.y > 0.5 ? Encoded : SrgbToLinear(Encoded), 1.0);
        return;
    }
    vec3 Linear = texelFetch(SceneColor, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 Display = ToneMapScene(Linear, ExposureAndEncoding.x, ExposureAndEncoding.z > 0.5);
    if (ExposureAndEncoding.y > 0.5) Display = LinearToSrgb(Display);
    OutputColor = vec4(Display, 1.0);
}
