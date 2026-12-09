#version 450

layout(set = 2, binding = 0) uniform sampler2D SceneDepth;
layout(std140, set = 3, binding = 0) uniform OcclusionUniforms {
    mat4 InverseProjection;
    mat4 Projection;
    vec4 RadiusStrengthBiasSamples;
    vec4 Contact;
    vec4 SunDirection;
} settings;
layout(location = 0) out vec4 OutputVisibility;

vec3 PositionAt(vec2 UV, float Depth) {
    vec4 Position = settings.InverseProjection * vec4(UV.x * 2.0 - 1.0, 1.0 - UV.y * 2.0, Depth, 1.0);
    return Position.xyz / Position.w;
}
vec3 ReadPosition(ivec2 Pixel, ivec2 Size, out float Depth) {
    Pixel = clamp(Pixel, ivec2(0), Size - 1);
    Depth = abs(texelFetch(SceneDepth, Pixel, 0).r);
    return PositionAt((vec2(Pixel) + 0.5) / vec2(Size), Depth);
}
float ReadDepth(ivec2 Pixel, ivec2 Size) {
    return abs(texelFetch(SceneDepth, clamp(Pixel, ivec2(0), Size - 1), 0).r);
}
bool Inside(vec2 UV) { return all(greaterThan(UV, vec2(0))) && all(lessThan(UV, vec2(1))); }

// The projected ray is a line, but its view-space parameter is perspective
// correct. Restrict a depth test to the part of that line inside this texel.
bool RayCell(vec2 Start, vec2 Span, ivec2 Pixel, ivec2 Size, out float Entry, out float Exit) {
    Entry = 0.0;
    Exit = 1.0;
    for (int Axis = 0; Axis < 2; ++Axis) {
        float Low = float(Pixel[Axis]) / float(Size[Axis]);
        float High = float(Pixel[Axis] + 1) / float(Size[Axis]);
        if (abs(Span[Axis]) < 1e-8) {
            if (Start[Axis] < Low || Start[Axis] > High) return false;
        } else {
            float A = (Low - Start[Axis]) / Span[Axis];
            float B = (High - Start[Axis]) / Span[Axis];
            Entry = max(Entry, min(A, B));
            Exit = min(Exit, max(A, B));
        }
    }
    return Exit > Entry;
}

float PerspectiveFraction(float Fraction, float StartW, float EndW) {
    return Fraction * StartW / mix(EndW, StartW, Fraction);
}

bool CasterDepth(float Depth) {
    return !isnan(Depth) && !isinf(Depth) && Depth < 1.0 &&
        (floatBitsToUint(Depth) & 0x80000000u) == 0u;
}

// A local plane only proposes a hit. The actual hit texel must independently
// contain that caster plane. Zero means unproven: retain the nearest fallback;
// one means a proven plane with no verified hit; two means a verified hit.
int PlaneContact(ivec2 Tap, ivec2 Size, float D00, vec3 Surface, vec3 Origin,
    vec3 Light, float Limit, float Thickness, float Bias,
    out float Distance, out vec3 Hit, out vec2 HitUV) {
    if (any(lessThan(Tap, ivec2(1))) || any(greaterThanEqual(Tap + 1, Size))) return 0;
    float D10 = texelFetch(SceneDepth, Tap + ivec2(1, 0), 0).r;
    float D01 = texelFetch(SceneDepth, Tap + ivec2(0, 1), 0).r;
    float D11 = texelFetch(SceneDepth, Tap + ivec2(1, 1), 0).r;
    float DLeft = texelFetch(SceneDepth, Tap - ivec2(1, 0), 0).r;
    float DUp = texelFetch(SceneDepth, Tap - ivec2(0, 1), 0).r;
    if (!CasterDepth(D10) || !CasterDepth(D01) || !CasterDepth(D11) ||
        !CasterDepth(DLeft) || !CasterDepth(DUp)) return 0;
    float Spread = max(max(D00, D10), max(D01, D11)) - min(min(D00, D10), min(D01, D11));
    float Tolerance = max(2e-7, Spread * 0.001);
    // External slope witnesses reject the shallow aligned 2+2 depth step that
    // four corners alone would incorrectly accept as a tilted planar ramp.
    if (abs(D00 + D11 - D10 - D01) > Tolerance ||
        abs(DLeft + D10 - 2.0 * D00) > Tolerance ||
        abs(DUp + D01 - 2.0 * D00) > Tolerance) return 0;
    vec2 Center = (vec2(Tap) + 0.5) / vec2(Size);
    vec3 Right = PositionAt(Center + vec2(1.0 / float(Size.x), 0), D10);
    vec3 Down = PositionAt(Center + vec2(0, 1.0 / float(Size.y)), D01);
    vec3 Diagonal = PositionAt(Center + 1.0 / vec2(Size), D11);
    float ViewSpread = max(max(Surface.z, Right.z), max(Down.z, Diagonal.z)) -
        min(min(Surface.z, Right.z), min(Down.z, Diagonal.z));
    if (ViewSpread > max(0.02, min(Thickness * 4.0, abs(Surface.z) * 0.1))) return 0;
    vec3 Cross = cross(Right - Surface, Down - Surface);
    float LengthSquared = dot(Cross, Cross);
    if (!(LengthSquared > 1e-16)) return 0;
    vec3 Normal = Cross * inversesqrt(LengthSquared);
    float Denominator = dot(Normal, Light);
    if (abs(Denominator) < 1e-4) return 1;
    Distance = dot(Normal, Surface - Origin) / Denominator;
    if (isnan(Distance) || isinf(Distance) || Distance < Bias || Distance > Limit) return 1;
    Hit = Origin + Light * Distance;
    vec4 Clip = settings.Projection * vec4(Hit, 1);
    if (Clip.w <= 1e-4 || Clip.z < 0.0 || Clip.z >= Clip.w) return 1;
    HitUV = vec2(Clip.x, -Clip.y) / Clip.w * 0.5 + 0.5;
    if (!Inside(HitUV)) return 1;
    ivec2 Target = ivec2(HitUV * vec2(Size));
    float TargetDepth = texelFetch(SceneDepth, Target, 0).r;
    if (!CasterDepth(TargetDepth)) return 1;
    vec2 Offset = vec2(Target - Tap);
    float Predicted = D00 + (D10 - D00) * Offset.x + (D01 - D00) * Offset.y;
    if (Predicted < 0.0 || Predicted >= 1.0 ||
        abs(TargetDepth - Predicted) > Tolerance * (1.0 + max(abs(Offset.x), abs(Offset.y)))) return 1;
    // Float-depth extrapolation tolerance grows with distance from its source;
    // also cap agreement in physical view depth, independently of trace slab.
    vec2 TargetUV = (vec2(Target) + 0.5) / vec2(Size);
    if (abs(PositionAt(TargetUV, TargetDepth).z - PositionAt(TargetUV, Predicted).z) >
        max(0.001, Bias * 0.25)) return 1;
    return 2;
}

// A nearest depth belongs to the sampled texel centre, not the requested UV.
vec3 SamplePosition(vec2 UV, ivec2 Size, out float SignedDepth) {
    ivec2 Pixel = clamp(ivec2(UV * vec2(Size)), ivec2(0), Size - 1);
    SignedDepth = texelFetch(SceneDepth, Pixel, 0).r;
    return PositionAt((vec2(Pixel) + 0.5) / vec2(Size), abs(SignedDepth));
}

void main() {
    ivec2 Size = textureSize(SceneDepth, 0);
    ivec2 Pixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), Size - 1);
    vec2 UV = (vec2(Pixel) + 0.5) / vec2(Size);
    float Depth = abs(texelFetch(SceneDepth, Pixel, 0).r);
    if (Depth >= 1.0) { OutputVisibility = vec4(1, 1, 0, 0); return; }
    vec3 Position = PositionAt(UV, Depth);
    float RightDepth, LeftDepth, DownDepth, UpDepth;
    vec3 Right = ReadPosition(Pixel + ivec2(1, 0), Size, RightDepth) - Position;
    vec3 Left = Position - ReadPosition(Pixel - ivec2(1, 0), Size, LeftDepth);
    vec3 Down = ReadPosition(Pixel + ivec2(0, 1), Size, DownDepth) - Position;
    vec3 Up = Position - ReadPosition(Pixel - ivec2(0, 1), Size, UpDepth);
    // Device depth is affine on a projected plane. Prefer the side whose two
    // depths extrapolate to this receiver, rather than the shortest view-Z
    // difference: a different plane can be closer at an intersection.
    float RightError = abs(2.0 * RightDepth - ReadDepth(Pixel + ivec2(2, 0), Size) - Depth);
    float LeftError = abs(2.0 * LeftDepth - ReadDepth(Pixel - ivec2(2, 0), Size) - Depth);
    float DownError = abs(2.0 * DownDepth - ReadDepth(Pixel + ivec2(0, 2), Size) - Depth);
    float UpError = abs(2.0 * UpDepth - ReadDepth(Pixel - ivec2(0, 2), Size) - Depth);
    vec3 Dx = RightError < LeftError ? Right : Left;
    vec3 Dy = DownError < UpError ? Down : Up;
    vec3 Cross = cross(Dx, Dy);
    float NormalLength = dot(Cross, Cross);
    vec3 Normal = NormalLength > 1e-16 ? Cross * inversesqrt(NormalLength) : vec3(0, 0, 1);
    if (dot(Normal, -Position) < 0.0) Normal = -Normal;
    int Samples = clamp(int(settings.RadiusStrengthBiasSamples.w), 4, 16);
    float Radius = max(settings.RadiusStrengthBiasSamples.x, 0.01);
    vec2 ScreenRadius = vec2(abs(settings.Projection[0][0]), abs(settings.Projection[1][1])) *
        Radius / max(-Position.z, 0.01) * 0.5;
    // Fixed low-discrepancy spiral: no time-varying noise or history ghosting.
    float Occlusion = 0.0;
    if (settings.RadiusStrengthBiasSamples.y > 0.0) {
        for (int Index = 0; Index < 16; ++Index) {
            if (Index >= Samples) break;
            float Fraction = (float(Index) + 0.5) / float(Samples);
            float Angle = float(Index) * 2.39996323;
            vec2 SampleUV = UV + vec2(cos(Angle), sin(Angle)) * ScreenRadius * sqrt(Fraction);
            if (!Inside(SampleUV)) continue;
            float SignedDepth;
            vec3 Surface = SamplePosition(SampleUV, Size, SignedDepth);
            if (abs(SignedDepth) >= 1.0) continue;
            vec3 Delta = Surface - Position;
            float Distance = length(Delta);
            if (Distance > 1e-5 && Distance < Radius) {
                float Horizon = max((dot(Normal, Delta) - settings.RadiusStrengthBiasSamples.z) / Distance, 0.0);
                Occlusion += Horizon * (1.0 - Distance / Radius);
            }
        }
    }
    float Ao = clamp(1.0 - 3.0 * settings.RadiusStrengthBiasSamples.y * Occlusion / float(Samples), 0.0, 1.0);
    float ContactVisibility = 1.0;
    if (settings.Contact.y > 0.0 && settings.SunDirection.w > 0.0) {
        vec3 Light = normalize(settings.SunDirection.xyz);
        float TraceLength = max(settings.Contact.x, 0.01);
        float Thickness = max(0.02, TraceLength * 0.08);
        float Bias = max(0.01, settings.RadiusStrengthBiasSamples.z);
        vec3 Origin = Position + Normal * Bias;
        float ContactOcclusion = 0.0;
        vec4 StartClip = settings.Projection * vec4(Origin, 1);
        vec3 End = Origin + Light * TraceLength;
        vec4 EndClip = settings.Projection * vec4(End, 1);
        float ActualLength = TraceLength;
        if (StartClip.w > 1e-4) {
            // Do not project a segment across the eye plane.
            if (EndClip.w < 1e-4) {
                ActualLength *= clamp((StartClip.w - 1e-4) / (StartClip.w - EndClip.w), 0.0, 1.0);
                End = Origin + Light * ActualLength;
                EndClip = settings.Projection * vec4(End, 1);
            }
            float EndW = max(EndClip.w, 1e-4);
            vec2 StartUV = vec2(StartClip.x, -StartClip.y) / StartClip.w * 0.5 + 0.5;
            vec2 EndUV = vec2(EndClip.x, -EndClip.y) / EndW * 0.5 + 0.5;
            vec2 Span = EndUV - StartUV;
            // Adapt to projected length, with explicit 64/128/256 candidate
            // ceilings. Duplicate cells and receiver-plane points are cheap;
            // planar caster candidates require at most seven depth reads.
            float PixelSpan = max(abs(Span.x) * float(Size.x), abs(Span.y) * float(Size.y));
            int TraceSamples = int(clamp(ceil(PixelSpan * 2.0), float(Samples), float(Samples * 16)));
            ivec2 PreviousTap = ivec2(-1);
            for (int Index = 0; Index < 256; ++Index) {
                if (Index >= TraceSamples) break;
                vec2 SampleUV = StartUV + Span * ((float(Index) + 0.5) / float(TraceSamples));
                if (!Inside(SampleUV)) continue;
                ivec2 Tap = clamp(ivec2(SampleUV * vec2(Size)), ivec2(0), Size - 1);
                if (all(equal(Tap, PreviousTap))) continue;
                PreviousTap = Tap;
                float SampleDepth = texelFetch(SceneDepth, Tap, 0).r;
                if (!CasterDepth(SampleDepth)) continue;
                vec3 Surface = PositionAt((vec2(Tap) + 0.5) / vec2(Size), SampleDepth);
                float Height = dot(Normal, Surface - Position);
                if (Height <= Bias) continue;
                float PlaneDistance;
                vec3 PlaneHit;
                vec2 PlaneUV;
                int Proof = PlaneContact(Tap, Size, SampleDepth, Surface, Origin, Light,
                    ActualLength, Thickness, Bias, PlaneDistance, PlaneHit, PlaneUV);
                if (Proof != 0) {
                    if (Proof == 2) {
                        float HitHeight = dot(Normal, PlaneHit - Position);
                        float Fraction = PlaneDistance / TraceLength;
                        float EdgeFade = clamp(min(min(PlaneUV.x, PlaneUV.y), min(1.0-PlaneUV.x, 1.0-PlaneUV.y)) * 20.0, 0.0, 1.0);
                        float PlaneConfidence = smoothstep(Bias, Bias * 2.0, HitHeight);
                        ContactOcclusion = max(ContactOcclusion, (1.0 - Fraction * Fraction) * EdgeFade * PlaneConfidence);
                    }
                    continue;
                }
                float Entry, Exit;
                if (!RayCell(StartUV, Span, Tap, Size, Entry, Exit)) continue;
                float StartDistance = PerspectiveFraction(Entry, StartClip.w, EndW) * ActualLength;
                float EndDistance = PerspectiveFraction(Exit, StartClip.w, EndW) * ActualLength;
                float StartZ = Origin.z + Light.z * StartDistance;
                float EndZ = Origin.z + Light.z * EndDistance;
                float Near = max(StartZ, EndZ);
                float Far = min(StartZ, EndZ);
                // Unproven silhouette texels must not extrude a long slab in
                // view direction. Bound their uncertainty by the source pixel
                // footprint; verified plane intersections above remain exact.
                vec2 TexelWorld = 2.0*max(-Surface.z,0.0) /
                    (vec2(Size)*vec2(abs(settings.Projection[0][0]),abs(settings.Projection[1][1])));
                float FallbackThickness = min(Thickness,max(0.005,1.5*max(TexelWorld.x,TexelWorld.y)));
                if (Height > Bias && Near > Surface.z - FallbackThickness && Far < Surface.z) {
                    float HitDistance = StartDistance;
                    if (abs(Light.z) > 1e-6) {
                        float A = (Surface.z - FallbackThickness - Origin.z) / Light.z;
                        float B = (Surface.z - Origin.z) / Light.z;
                        HitDistance = clamp(min(A, B), StartDistance, EndDistance);
                    }
                    float DepthRange = Near - Far;
                    float Overlap = max(min(Near, Surface.z) - max(Far, Surface.z - FallbackThickness), 0.0);
                    float Coverage = DepthRange > 1e-6 ? clamp(Overlap / DepthRange, 0.0, 1.0) : 1.0;
                    float Fraction = clamp(HitDistance / TraceLength, 0.0, 1.0);
                    float EdgeFade = clamp(min(min(SampleUV.x, SampleUV.y), min(1.0-SampleUV.x, 1.0-SampleUV.y)) * 20.0, 0.0, 1.0);
                    float PlaneConfidence = smoothstep(Bias, Bias * 2.0, Height);
                    ContactOcclusion = max(ContactOcclusion, (1.0 - Fraction * Fraction) * Coverage * EdgeFade * PlaneConfidence);
                }
            }
        }
        ContactVisibility = 1.0 - settings.Contact.y * ContactOcclusion;
    }
    // RGBA16F exactly represents integer codes1..1024. Zero remains invalid;
    // the spare validity channel carries a 5+5-bit octahedral receiver normal.
    vec2 Octahedral = Normal.xy / (abs(Normal.x)+abs(Normal.y)+abs(Normal.z));
    if (Normal.z<0.0) Octahedral = (1.0-abs(Octahedral.yx)) *
        mix(vec2(-1.0),vec2(1.0),greaterThanEqual(Octahedral,vec2(0.0)));
    uvec2 Quantized = uvec2(round(clamp(Octahedral*0.5+0.5,vec2(0.0),vec2(1.0))*31.0));
    float PackedNormal = float(1u+Quantized.x+Quantized.y*32u);
    OutputVisibility = vec4(Ao, ContactVisibility, log2(1.0 + max(-Position.z, 0.0)), PackedNormal);
}
