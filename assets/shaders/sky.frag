#version 450
#extension GL_GOOGLE_include_directive : require
#include "scene-color.glsl"
#include "atmosphere.glsl"

layout(location = 0) in vec3 ViewRay;
layout(location = 0) out vec4 OutputColor;

layout(set = 3, binding = 0) uniform SkyUniforms {
    vec4 RightTanAspect;
    vec4 UpTan;
    vec4 LookExposure;
    vec4 EnvironmentColorHasSky;
    vec4 SceneFlags;
    vec4 LinearFaceFlags0;
    vec4 LinearFaceFlags1;
    vec4 FogColorEnabled;
    vec4 FogHorizon;
    vec4 AtmosphereSunDirection;
    vec4 AtmosphereSunRadiance;
    vec4 AtmosphereParameters;
} sky;

layout(set = 2, binding = 0) uniform sampler2D PositiveX;
layout(set = 2, binding = 1) uniform sampler2D NegativeX;
layout(set = 2, binding = 2) uniform sampler2D PositiveY;
layout(set = 2, binding = 3) uniform sampler2D NegativeY;
layout(set = 2, binding = 4) uniform sampler2D PositiveZ;
layout(set = 2, binding = 5) uniform sampler2D NegativeZ;

vec3 ReadSky(sampler2D FaceTexture, vec2 UV, float LinearSource) {
    if (sky.SceneFlags.x < 0.5 && LinearSource < 0.5) return texture(FaceTexture, UV).rgb;
    ivec2 MaxPixel = textureSize(FaceTexture, 0) - 1;
    vec2 Pixel = UV * vec2(MaxPixel + 1) - 0.5;
    ivec2 Corner = ivec2(floor(Pixel));
    vec2 Weight = fract(Pixel);
    vec3 A = texelFetch(FaceTexture, clamp(Corner, ivec2(0), MaxPixel), 0).rgb;
    vec3 B = texelFetch(FaceTexture, clamp(Corner + ivec2(1, 0), ivec2(0), MaxPixel), 0).rgb;
    vec3 C = texelFetch(FaceTexture, clamp(Corner + ivec2(0, 1), ivec2(0), MaxPixel), 0).rgb;
    vec3 D = texelFetch(FaceTexture, clamp(Corner + 1, ivec2(0), MaxPixel), 0).rgb;
    if (LinearSource < 0.5) {
        A = SrgbToLinear(A); B = SrgbToLinear(B);
        C = SrgbToLinear(C); D = SrgbToLinear(D);
    } else {
        // Preserve float32 source radiance while bounding the half-float scene target.
        A = clamp(A, vec3(0.0), vec3(65504.0)); B = clamp(B, vec3(0.0), vec3(65504.0));
        C = clamp(C, vec3(0.0), vec3(65504.0)); D = clamp(D, vec3(0.0), vec3(65504.0));
    }
    return mix(mix(A, B, Weight.x), mix(C, D, Weight.x), Weight.y);
}

vec3 sampleSky(vec3 direction) {
    vec3 absoluteDirection = abs(direction);
    vec2 face;
    float major;
    if (absoluteDirection.x >= absoluteDirection.y && absoluteDirection.x >= absoluteDirection.z) {
        major = absoluteDirection.x;
        if (direction.x >= 0.0) {
            face = vec2(-direction.z, -direction.y) / major;
            return ReadSky(PositiveX, face * 0.5 + 0.5, sky.LinearFaceFlags0.x);
        }
        face = vec2(direction.z, -direction.y) / major;
        return ReadSky(NegativeX, face * 0.5 + 0.5, sky.LinearFaceFlags0.y);
    }
    if (absoluteDirection.y >= absoluteDirection.z) {
        major = absoluteDirection.y;
        if (direction.y >= 0.0) {
            face = vec2(direction.x, direction.z) / major;
            return ReadSky(PositiveY, face * 0.5 + 0.5, sky.LinearFaceFlags0.z);
        }
        face = vec2(direction.x, -direction.z) / major;
        return ReadSky(NegativeY, face * 0.5 + 0.5, sky.LinearFaceFlags0.w);
    }
    major = absoluteDirection.z;
    if (direction.z >= 0.0) {
        face = vec2(direction.x, -direction.y) / major;
        return ReadSky(PositiveZ, face * 0.5 + 0.5, sky.LinearFaceFlags1.x);
    }
    face = vec2(-direction.x, -direction.y) / major;
    return ReadSky(NegativeZ, face * 0.5 + 0.5, sky.LinearFaceFlags1.y);
}

void main() {
    vec3 color = sky.EnvironmentColorHasSky.w > 0.5
        ? sampleSky(EnvironmentSampleDirection(normalize(ViewRay), sky.SceneFlags.yz)) : sky.EnvironmentColorHasSky.rgb;
    if (sky.AtmosphereSunDirection.w > 0.5) {
        vec3 Direction = normalize(ViewRay);
        float Azimuth = atan(Direction.z, Direction.x);
        vec2 UV = vec2(Azimuth / 6.283185307179586 + 0.5,
            0.5 + 0.5 * sign(Direction.y) * sqrt(abs(Direction.y)));
        color = texture(PositiveX, UV).rgb;
        float Separation = acos(clamp(dot(Direction, sky.AtmosphereSunDirection.xyz), -1.0, 1.0));
        float Edge = max(fwidth(Separation), 0.0001);
        float Disc = 1.0 - smoothstep(0.00465 - Edge, 0.00465 + Edge, Separation);
        float Elevation = max(sky.AtmosphereSunDirection.y, 0.0);
        float AirMass = 1.0 / max(Elevation + 0.025 * exp(-11.0 * Elevation), 0.025);
        vec3 SunTransmission = exp(-sky.AtmosphereParameters.x * AirMass
            * (AtmosphereRayleighCoefficient * sky.AtmosphereParameters.y * 8.0
                + vec3(AtmosphereMieExtinction * sky.AtmosphereParameters.z * 1.2)));
        color += sky.AtmosphereSunRadiance.rgb * SunTransmission * (20.0 * Disc);
    }
    if (sky.FogColorEnabled.w > 0.5) {
        float haze = 1.0 - smoothstep(0.0, sky.FogHorizon.x, normalize(ViewRay).y);
        color = mix(color, sky.FogColorEnabled.rgb, haze);
    }
    if (sky.SceneFlags.x < 0.5) color = ToneMapScene(color, sky.LookExposure.w, sky.SceneFlags.w > 0.5);
    OutputColor = vec4(clamp(color, vec3(0.0), vec3(65504.0)), 1.0);
}
