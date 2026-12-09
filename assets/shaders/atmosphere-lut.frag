#version 450
#extension GL_GOOGLE_include_directive : require
#include "atmosphere.glsl"

layout(location = 0) out vec4 OutputColor;
layout(set = 3, binding = 0) uniform AtmosphereUniforms {
    vec4 Parameters;
    vec4 SunDirectionAltitude;
    vec4 SunRadianceSamples;
} Atmosphere;

const float GroundRadius = 6360.0;
const float TopRadius = 6460.0;

vec2 IntersectSphere(vec3 Origin, vec3 Direction, float Radius) {
    float B = dot(Origin, Direction);
    float Discriminant = B * B - dot(Origin, Origin) + Radius * Radius;
    if (Discriminant < 0.0) return vec2(-1.0);
    float Root = sqrt(Discriminant);
    return vec2(-B - Root, -B + Root);
}
vec2 Density(vec3 Position) {
    float Altitude = max(length(Position) - GroundRadius, 0.0);
    return exp(-Altitude / vec2(8.0, 1.2));
}
void main() {
    vec2 UV = gl_FragCoord.xy / vec2(128.0, 64.0);
    float Y = UV.y * 2.0 - 1.0;
    Y = sign(Y) * Y * Y;
    float Azimuth = (UV.x - 0.5) * (2.0 * AtmospherePi);
    float Horizontal = sqrt(max(1.0 - Y * Y, 0.0));
    vec3 Direction = vec3(cos(Azimuth) * Horizontal, Y, sin(Azimuth) * Horizontal);
    vec3 Origin = vec3(0.0, GroundRadius + max(Atmosphere.SunDirectionAltitude.w * 0.001, 0.002), 0.0);
    vec3 Sun = normalize(Atmosphere.SunDirectionAltitude.xyz);
    float Distance = IntersectSphere(Origin, Direction, TopRadius).y;
    vec2 Ground = IntersectSphere(Origin, Direction, GroundRadius);
    if (Ground.x > 0.0) Distance = min(Distance, Ground.x);
    if (Distance <= 0.0 || Atmosphere.Parameters.x <= 0.0) { OutputColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    int Samples = clamp(int(Atmosphere.SunRadianceSamples.w), 8, 32);
    vec2 ViewDepth = vec2(0.0);
    vec3 SumR = vec3(0.0), SumM = vec3(0.0);
    vec3 BetaR = AtmosphereRayleighCoefficient * Atmosphere.Parameters.y;
    float BetaM = AtmosphereMieExtinction * Atmosphere.Parameters.z;
    for (int Index = 0; Index < 32; ++Index) {
        if (Index >= Samples) break;
        float T0 = float(Index) / float(Samples);
        float T1 = float(Index + 1) / float(Samples);
        float Start = T0 * T0 * Distance;
        float End = T1 * T1 * Distance;
        float Step = End - Start;
        vec3 Position = Origin + Direction * ((Start + End) * 0.5);
        vec2 LocalDensity = Density(Position);
        ViewDepth += LocalDensity * (Step * 0.5);
        vec2 GroundSun = IntersectSphere(Position, Sun, GroundRadius);
        if (GroundSun.x <= 0.0) {
            float SunDistance = max(IntersectSphere(Position, Sun, TopRadius).y, 0.0);
            vec2 SunDepth = vec2(0.0);
            for (int LightIndex = 0; LightIndex < 8; ++LightIndex) {
                float S0 = float(LightIndex) / 8.0;
                float S1 = float(LightIndex + 1) / 8.0;
                float SunStart = S0 * S0 * SunDistance;
                float SunEnd = S1 * S1 * SunDistance;
                SunDepth += Density(Position + Sun * ((SunStart + SunEnd) * 0.5)) * (SunEnd - SunStart);
            }
            vec2 OpticalDepth = (ViewDepth + SunDepth) * Atmosphere.Parameters.x;
            vec3 Transmission = exp(-min(BetaR * OpticalDepth.x + vec3(BetaM * OpticalDepth.y), vec3(80.0)));
            SumR += Transmission * (LocalDensity.x * Step);
            SumM += Transmission * (LocalDensity.y * Step);
        }
        ViewDepth += LocalDensity * (Step * 0.5);
    }
    float Cosine = clamp(dot(Direction, Sun), -1.0, 1.0);
    vec3 Radiance = (SumR * BetaR * AtmosphereRayleighPhase(Cosine)
        + SumM * (AtmosphereMieCoefficient * Atmosphere.Parameters.z)
            * AtmosphereMiePhase(Cosine, Atmosphere.Parameters.w))
        * Atmosphere.Parameters.x * Atmosphere.SunRadianceSamples.rgb * 20.0;
    // A finite solar disc preserves HDR highlights for bloom without one-pixel
    // sun energy in the coarse lookup. It is evaluated by the visible sky shader.
    OutputColor = vec4(clamp(Radiance, vec3(0.0), vec3(65504.0)), 1.0);
}
