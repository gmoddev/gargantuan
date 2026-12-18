#version 450
#extension GL_GOOGLE_include_directive : require

#define WORLD_UNIFORM_SET 3
#include "world-uniforms.glsl"
#include "scene-color.glsl"
#include "atmosphere.glsl"
#include "water-depth.glsl"

struct Hull {
    vec4 CenterRadius, Tint;
    vec4 Axes[3];
};
layout(set = 3, binding = 2) uniform WaterDetailParameters {
    vec4 Paths[16];
    vec4 Profiles[16];
    vec2 Counts;
    vec2 RippleAxis;
    Hull Hulls[4];
} detail;

layout(location = 0) in vec4 WorldPosition;
layout(location = 1) in vec2 Local;
layout(location = 2) in vec3 SlopeCrest;
layout(location = 3) flat in vec4 TintTransmission;
layout(location = 4) flat in vec4 Drift;
layout(location = 5) flat in vec4 Sky;
layout(location = 6) flat in vec3 Lighting;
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

// Cosmetic only. Each segment advances and ages in simulation time.
// Reject distant segments before computing the two arms.
float PathDistance(vec2 Point, vec2 A, vec2 B) {
    vec2 D = B - A;
    float T = clamp(dot(Point - A, D) / max(0.0001, dot(D, D)), 0.0, 1.0);
    return length(Point - A - D * T);
}

float WakeMask(vec2 Point, float Noise) {
    float Mask = 0.0;
    for (int I = 0; I < int(water.Effects.z); ++I) {
        vec4 Line = detail.Paths[I];
        vec4 Profile = detail.Profiles[I];
        float Reach = Profile.x * 1.6 + Profile.z * 1.7;
        if (any(greaterThan(abs(Point - (Line.xy + Line.zw) * 0.5),
            abs(Line.xy - Line.zw) * 0.5 + Reach))) continue;
        vec2 Path = Line.zw - Line.xy;
        float Along = clamp(dot(Point - Line.xy, Path) / max(dot(Path, Path), 0.0001), 0.0, 1.0);
        float Age = mix(Profile.z, Profile.w, Along);
        vec2 Side = normalize(vec2(-Path.y, Path.x));
        // Two widening ribbons connect consecutive stern positions.
        // A union of widening circles leaves a row of bright rings.
        vec2 Spread = 0.65 * Profile.x + 1.22 * Profile.zw;
        vec2 Start = Side * Spread.x;
        vec2 End = Side * Spread.y;
        float Width = max(0.14, 0.25 * Profile.x) + Age * 0.19;
        float D = min(PathDistance(Point, Line.xy + Start, Line.zw + End),
            PathDistance(Point, Line.xy - Start, Line.zw - End));
        float Arm = 1.0 - smoothstep(0.08, 1.0, max(D / Width + 0.6 * Noise, 0.0));
        float Center = length(Point - Line.xy - Along * Path);
        float Wash = 1.0 - smoothstep(0.0, mix(Spread.x, Spread.y, Along) + Width, Center);
        float Foam = max(Arm, Wash * (1.0 - smoothstep(0.0, 2.0, Age)));
        Mask = max(Mask, Profile.y * Foam * (1.0 - smoothstep(0.1, 3.0, Age)));
    }
    return Mask * water.Effects.y;
}

// Bounded, local reflection of opaque buoyant blocks. Intersect the
// actual rendered boxes in their local axes. Suppress the sky near contact
// without changing coverage, refraction, depth writes or surface position.
float HullLight(vec3 Ray, vec3 Ambient, vec3 Sun, inout vec3 Reflection) {
    float Contact = 0.0;
    float Nearest = 8.0;
    float Weight = 0.0;
    vec3 Tint = vec3(0.0);
    for (int I = 0; I < int(detail.Counts.x); ++I) {
        vec4 Center = detail.Hulls[I].CenterRadius;
        vec3 Offset = WorldPosition.xyz - Center.xyz;
        if (dot(Offset, Offset) > (Center.w + 8.0) * (Center.w + 8.0)) continue;
        vec4 X = detail.Hulls[I].Axes[0];
        vec4 Y = detail.Hulls[I].Axes[1];
        vec4 Z = detail.Hulls[I].Axes[2];
        mat3 ToLocal = transpose(mat3(X.xyz, Y.xyz, Z.xyz));
        vec3 LocalPoint = ToLocal * Offset;
        vec3 Half = vec3(X.w, Y.w, Z.w);
        float D = length(max(abs(LocalPoint) - Half, vec3(0.0)));
        float Reach = clamp(0.48 * Half.y, 0.08, 0.54);
        Contact = max(Contact, 1.0 - smoothstep(0.0, Reach, D));
        vec3 Direction = ToLocal * Ray;
        vec3 Signs = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(Direction, vec3(0.0)));
        vec3 Inv = Signs / max(abs(Direction), vec3(0.00001));
        vec3 A = (-Half - LocalPoint) * Inv, B = (Half - LocalPoint) * Inv;
        vec3 Entry = min(A, B), Exit = max(A, B);
        float Depth = max(max(Entry.x, Entry.y), Entry.z);
        float Length = min(min(Exit.x, Exit.y), Exit.z) - Depth;
        if (Depth > 0.0 && Depth < Nearest && Length > 0.0) {
            Nearest = Depth;
            // Fade grazing ray hits to avoid a cutout along the silhouette.
            Weight = smoothstep(0.0, 0.06 + 0.28 * Depth, Length);
            Tint = detail.Hulls[I].Tint.rgb;
        }
    }
    float Fade = Weight * (1.0 - smoothstep(0.0, 8.0, Nearest)) * water.Effects.y;
    Fade *= mix(0.93, 0.55, smoothstep(0.2, 2.6, Nearest));
    Reflection = mix(Reflection, Tint * (Ambient + 0.12 * Sun), Fade);
    return 1.0 - 0.56 * Contact * water.Effects.y;
}

void main() {
    vec3 Geometric = normalize(vec3(SlopeCrest.x, 1.0, SlopeCrest.y));
    bool FiniteBed = water.Depth.x > 0.5;
    float Thickness = 0.0;
    bool Dry = false;
    if (FiniteBed) {
        vec2 Gradient;
        float Bed = water.Depth.x > 1.5 ? TerrainBed(WorldPosition.xz, Gradient) : water.Depth.y;
        Dry = water.Depth.x > 1.5 && Bed < water.Depth.z;
        Thickness = WorldPosition.y - Bed;
        if (!CoastalMesh() && abs(Thickness) < 0.025) {
            // Resolve the sign analytically within the grid error envelope.
            float Offset = 0.0;
            for (int I = 0; I < int(water.Controls.x); ++I) {
                vec4 Mode = water.Modes[I];
                Offset += Mode.z * cos(dot(Mode.xy, Local) + Mode.w);
            }
            Thickness = water.CenterOutput.y + Offset - Bed;
        }
        Dry = Dry || Thickness <= 0.0;
    }
    vec2 Direction = detail.RippleAxis;
    vec2 Crosswind = vec2(-Direction.y, Direction.x);
    vec2 Wind = vec2(dot(Local, Direction), dot(Local, Crosswind));
    const mat2 Turn = mat2(0.8, 0.6, -0.6, 0.8);
    vec2 Swirl = Band(Wind * vec2(0.63, 0.24) + vec2(Drift.x, 0.0));
    vec2 Middle = Band(Turn * Wind * vec2(2.7, 1.1) + vec2(Drift.y, 0.0) + Swirl);
    vec2 Small = Band(Wind * vec2(6.8, 3.2) + vec2(Drift.z, 0.0) + 1.3 * Middle);
    vec2 Capillary = Band(Turn * Wind * vec2(22.0, 9.8) + vec2(Drift.w, 0.0) + Small);
    if (Dry) discard;
    float Shoal = FiniteBed && water.Shallow.w > 0.0 ? 1.0 - smoothstep(0.0, water.Shallow.w, Thickness) : 0.0;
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
    vec3 Scattering = mix(TintTransmission.rgb, water.Shallow.rgb, Shoal) * (Ambient + Sun * (0.18 * NoL + 1.2 * Crest));
    float LightScale = 1.0;
    if (detail.Counts.x > 0.5 && dot(View, Geometric) > 0.0)
        LightScale = HullLight(Ray, Ambient, Sun, Reflection);
    vec3 Color = mix(Scattering, Reflection, Fresnel) * LightScale;
    // An instantaneous crest highlight. No extra displacement or force.
    float Breaking = smoothstep(0.075, 0.19, Crest);
    float Filaments = 0.45 * Swirl.y + 0.38 * Middle.x + 0.44 * Small.y + 0.36 * Capillary.x;
    float Froth = Breaking * smoothstep(0.38, 0.82, Filaments + 0.65 * Breaking);
    if (FiniteBed && water.Effects.x > 0.0) {
        float Edge = 1.0 - smoothstep(0.04, 0.65, Thickness + 0.15 * Swirl.y);
        float Lace = smoothstep(0.23, 0.75, 0.7 * Edge + Filaments);
        Froth = max(Froth, water.Effects.x * Edge * Lace);
    }
    if (water.Effects.z > 0.5) {
        float Trail = WakeMask(WorldPosition.xz, 0.65 * Swirl.x + 0.35 * Middle.y);
        Froth = max(Froth, Trail * smoothstep(-0.12, 0.6, Filaments + 0.55 * Trail));
    }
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
    float Transmission = mix(TintTransmission.w, min(0.92, TintTransmission.w + 0.45), Shoal) * exp(-0.7 * (1.0 / max(NoV, 0.08) - 1.0));
    OutputColor = vec4(Color, 1.0 - Transmission * (1.0 - Fresnel) * (1.0 - Froth));
}
