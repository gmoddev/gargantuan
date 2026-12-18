#version 450
#extension GL_GOOGLE_include_directive : require

#define WORLD_UNIFORM_SET 3
#include "world-uniforms.glsl"
#include "scene-color.glsl"
#include "atmosphere.glsl"

layout(location = 0) in vec4 WorldPosition;
layout(location = 1) in vec2 Local;
layout(location = 2) in vec3 SlopeCrest;
layout(location = 3) flat in vec4 TintTransmission;
layout(location = 4) flat in vec4 Drift;
layout(location = 5) flat in vec4 Sky;
layout(location = 6) flat in vec3 Lighting;
layout(location = 7) flat in vec2 Direction;
layout(location = 0) out vec4 OutputColor;

layout(set = 2, binding = 0) uniform sampler2DShadow ShadowMap;
layout(set = 2, binding = 1) uniform samplerCube EnvironmentReflections;
layout(set = 2, binding = 3) uniform sampler2D AtmosphereLookup;
#define GARGANTUAN_WATER_DIRECTIONAL
#include "shadow-sampling.glsl"

float SunVisibility(vec3 Normal, float NoL) {
    if (world.SunDirectionIntensity.w <= 0.0 || world.EnvironmentLighting.w < 0.5) return 1.0;
    if (world.ShadowControls.x > 0.5) return EvaluateDirectionalCascades(Normal, NoL);
    vec4 P = world.ShadowBiasMatrix * WorldPosition;
    if (P.w <= 0.0 || !ShadowCoordinateInside(P.xyz / P.w)) return 1.0;
    return texture(ShadowMap, P.xyz / P.w - vec3(0, 0, max(0.003 * (1.0 - NoL), 0.0005)));
}

// Procedural slopes only. Wrap the integer lattice so reduced time offsets
// can cross a period without a visible discontinuity.
vec2 SlopeAt(ivec2 Cell) {
    uvec2 Seed = uvec2(Cell & ivec2(255));
    Seed = Seed * uvec2(1597334677u, 3812015801u) + 1973u;
    Seed = (Seed ^ (Seed.yx >> 15u)) * uvec2(2246822519u, 3266489917u);
    Seed ^= Seed.yx >> 13u;
    return vec2(Seed >> 8u) * (2.0 / 16777216.0) - 1.0;
}

vec2 Band(vec2 P) {
    vec2 Footprint = fwidth(P);
    float Weight = 1.0 - smoothstep(0.28, 1.25, max(Footprint.x, Footprint.y));
    ivec2 I = ivec2(floor(P));
    vec2 T = smoothstep(vec2(0.0), vec2(1.0), fract(P));
    vec2 A = mix(SlopeAt(I), SlopeAt(I + ivec2(1, 0)), T.x);
    vec2 B = mix(SlopeAt(I + ivec2(0, 1)), SlopeAt(I + ivec2(1)), T.x);
    return mix(A, B, T.y) * Weight;
}

vec3 ReflectedSky(vec3 Ray) {
    vec3 Color = Sky.rgb;
    if (Sky.w > 0.5) {
        float Azimuth = atan(Ray.z, Ray.x);
        vec2 UV = vec2(Azimuth / 6.28318530718 + 0.5, 0.5 + 0.5 * sqrt(max(Ray.y, 0.0)));
        Color = textureLod(AtmosphereLookup, UV, 0).rgb;
    } else if (world.EnvironmentLighting.x > 0.5) {
        vec3 Lookup = EnvironmentSampleDirection(Ray, world.EnvironmentRotationTone.xy);
        Color = textureLod(EnvironmentReflections, Lookup, 0.12 * world.EnvironmentLighting.y).rgb *
            world.EnvironmentLighting.z;
    }
    if (Lighting.z > 0.0)
        Color = mix(world.FogColorStart.rgb, Color, smoothstep(0.0, Lighting.z, Ray.y));
    return Color;
}

void main() {
    vec3 Geometric = normalize(vec3(SlopeCrest.x, 1.0, SlopeCrest.y));
    vec2 Crosswind = vec2(-Direction.y, Direction.x);
    vec2 Wind = vec2(dot(Local, Direction), dot(Local, Crosswind));
    const mat2 Turn = mat2(0.8, 0.6, -0.6, 0.8);
    vec2 Swirl = Band(Wind * vec2(0.63, 0.24) + vec2(Drift.x, 0.0));
    vec2 Middle = Band(Turn * Wind * vec2(2.7, 1.1) + vec2(Drift.y, 0.0) + Swirl);
    vec2 Small = Band(Wind * vec2(6.8, 3.2) + vec2(Drift.z, 0.0) + 1.3 * Middle);
    vec2 Capillary = Band(Turn * Wind * vec2(22.0, 9.8) + vec2(Drift.w, 0.0) + Small);
    vec2 Fine = Lighting.y * (0.11 * Swirl + 0.095 * Middle + 0.076 * Small + 0.055 * Capillary);
    Fine = Direction * Fine.x + Crosswind * (0.67 * Fine.y);
    vec3 ToEye = world.CameraPositionFogEnd.xyz - WorldPosition.xyz;
    float Distance = length(ToEye);
    vec3 View = ToEye / max(Distance, 0.0001);
    vec3 N = normalize(Geometric + vec3(Fine.x, 0.0, Fine.y));
    if (dot(Geometric, View) < 0.0) N = -N;
    float NoV = clamp(dot(N, View), 0.0, 1.0);
    float Fresnel = 0.0204 + 0.9796 * pow(1.0 - NoV, 5.0);
    vec3 Ray = reflect(-View, N);
    vec3 Light = world.SunDirectionIntensity.xyz;
    float NoL = max(0.0, dot(Geometric, Light));
    vec3 Sun = world.SunColorFogEnabled.rgb * world.SunDirectionIntensity.w * SunVisibility(Geometric, NoL);
    vec3 Ambient = world.AmbientExposure.rgb;
    vec3 Reflection = ReflectedSky(Ray);
    float SunAlignment = clamp(dot(Ray, Light), 0.0, 1.0);
    float Glint = pow(SunAlignment, 560.0) * 17.0 + pow(SunAlignment, 64.0) * 0.35;
    Reflection += Sun * Glint;
    float Crest = max(SlopeCrest.z, 0.0);
    vec3 Scattering = TintTransmission.rgb * (Ambient + Sun * (0.18 * NoL + 1.2 * Crest));
    vec3 Color = mix(Scattering, Reflection, Fresnel);
    // An instantaneous crest highlight. No extra displacement or force.
    float Breaking = smoothstep(0.075, 0.19, Crest);
    float Filaments = 0.45 * Swirl.y + 0.38 * Middle.x + 0.44 * Small.y + 0.36 * Capillary.x;
    float Froth = Breaking * smoothstep(0.38, 0.82, Filaments + 0.65 * Breaking);
    Color = mix(Color, (Ambient + Sun * NoL) * vec3(0.82, 0.94, 0.99), Froth);
    Color = ApplyAtmosphere(Color, world.CameraPositionFogEnd.xyz, WorldPosition.xyz, Light,
        world.SunColorFogEnabled.rgb * world.SunDirectionIntensity.w, world.AtmosphereParameters,
        world.HeightFogParameters, world.FogColorStart.rgb);
    if (world.SunColorFogEnabled.w > 0.5) {
        float Fog = (Distance - world.FogColorStart.w) / max(0.0001, world.CameraPositionFogEnd.w - world.FogColorStart.w);
        Color = mix(Color, world.FogColorStart.rgb, clamp(Fog, 0.0, 1.0));
    }
    if (Lighting.x > 1.5) Color = FiniteSceneColor(Color);
    else {
        Color = ToneMapScene(Color, world.AmbientExposure.w, world.EnvironmentRotationTone.z > 0.5);
        if (Lighting.x > 0.5) Color = LinearToSrgb(Color);
    }
    float Transmission = TintTransmission.w * exp(-0.7 * (1.0 / max(NoV, 0.08) - 1.0));
    OutputColor = vec4(Color, 1.0 - Transmission * (1.0 - Fresnel) * (1.0 - Froth));
}
