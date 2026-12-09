#ifndef GARGANTUAN_ATMOSPHERE_GLSL
#define GARGANTUAN_ATMOSPHERE_GLSL

// Kilometres and inverse kilometres keep the planetary model well conditioned.
const float AtmospherePi = 3.14159265358979323846;
const vec3 AtmosphereRayleighCoefficient = vec3(0.0058, 0.0135, 0.0331);
const float AtmosphereMieCoefficient = 0.003996;
const float AtmosphereMieExtinction = 0.00444;

float AtmosphereRayleighPhase(float Cosine) {
    return (3.0 / (16.0 * AtmospherePi)) * (1.0 + Cosine * Cosine);
}
float AtmosphereMiePhase(float Cosine, float G) {
    float G2 = G * G;
    return (3.0 / (8.0 * AtmospherePi)) * (1.0 - G2) * (1.0 + Cosine * Cosine)
        / ((2.0 + G2) * pow(max(1.0 + G2 - 2.0 * G * Cosine, 0.001), 1.5));
}

// Analytic integration of exp(-falloff * height) along a finite segment.
// Endpoint form avoids inf*0 for a downward ray; a series handles horizontal rays.
float HeightFogOpticalDepth(vec3 Camera, vec3 Point, vec4 Settings) {
    if (Settings.x <= 0.0) return 0.0;
    float Distance = length(Point - Camera);
    float A = clamp(-Settings.y * (Camera.y - Settings.z), -40.0, 40.0);
    float B = clamp(-Settings.y * (Point.y - Settings.z), -40.0, 40.0);
    float Difference = B - A;
    float MeanDensity;
    if (abs(Difference) < 0.001) {
        MeanDensity = exp(A) * (1.0 + Difference * 0.5 + Difference * Difference / 6.0);
    } else {
        MeanDensity = (exp(B) - exp(A)) / Difference;
    }
    return min(Settings.x * Distance * MeanDensity, 80.0);
}

vec3 ApplyAtmosphere(vec3 Color, vec3 Camera, vec3 Point, vec3 SunDirection,
    vec3 SunRadiance, vec4 Parameters, vec4 HeightFog, vec3 FogColor) {
    vec3 Delta = Point - Camera;
    float Distance = length(Delta);
    if (Parameters.x > 0.0 && Distance > 0.0001) {
        vec3 View = Delta / Distance;
        // Segment-averaged density in an exponential flat atmosphere. This is
        // aerial perspective, not shadowed volumetric fog or multiple scattering.
        float RayleighDepth = HeightFogOpticalDepth(Camera, Point, vec4(0.001, 1.0 / 8000.0, 0.0, 0.0));
        float MieDepth = HeightFogOpticalDepth(Camera, Point, vec4(0.001, 1.0 / 1200.0, 0.0, 0.0));
        vec3 R = AtmosphereRayleighCoefficient * Parameters.y * RayleighDepth;
        vec3 M = vec3(AtmosphereMieExtinction * Parameters.z * MieDepth);
        vec3 OpticalDepth = (R + M) * Parameters.x;
        vec3 Transmittance = exp(-min(OpticalDepth, vec3(80.0)));
        float Cosine = clamp(dot(View, SunDirection), -1.0, 1.0);
        vec3 ScatterFraction = (R * AtmosphereRayleighPhase(Cosine)
            + M * (AtmosphereMieCoefficient / AtmosphereMieExtinction)
                * AtmosphereMiePhase(Cosine, Parameters.w)) / max(R + M, vec3(0.000001));
        // The sun segment uses a bounded curvature-aware air-mass approximation.
        float Elevation = max(SunDirection.y, 0.0);
        float AirMass = 1.0 / max(Elevation + 0.025 * exp(-11.0 * Elevation), 0.025);
        vec3 SunTransmission = exp(-Parameters.x * AirMass
            * (AtmosphereRayleighCoefficient * Parameters.y * 8.0
                + vec3(AtmosphereMieExtinction * Parameters.z * 1.2)));
        Color = Color * Transmittance + (1.0 - Transmittance)
            * ScatterFraction * max(SunRadiance, vec3(0.0)) / max(SunDirection.y, 0.01) * SunTransmission * 20.0;
    }
    if (HeightFog.x > 0.0) {
        float Transmittance = exp(-HeightFogOpticalDepth(Camera, Point, HeightFog));
        Color = mix(FogColor, Color, Transmittance);
    }
    return Color;
}
#endif
