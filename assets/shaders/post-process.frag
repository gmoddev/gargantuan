#version 450

layout(set = 2, binding = 0) uniform sampler2D Source;
layout(set = 2, binding = 1) uniform sampler2D Secondary;
layout(set = 3, binding = 0) uniform PostUniforms {
    vec4 Parameters; // mode, threshold, spread, elapsed seconds
    vec4 ExposureControl; // key, minimum, maximum, adaptation rate
    vec4 Dimensions; // target width, target height, valid exposure history, unused
};
layout(location = 0) out vec4 OutputColor;

vec3 Highlight(vec3 Color) {
    Color = max(Color, vec3(0));
    float Brightness = max(Color.r, max(Color.g, Color.b));
    float Knee = max(Parameters.y * 0.5, 0.0001);
    float Soft = clamp(Brightness - Parameters.y + Knee, 0.0, 2.0 * Knee);
    Soft = Soft * Soft / (4.0 * Knee);
    return Color * (max(Brightness - Parameters.y, Soft) / max(Brightness, 0.0001));
}

vec3 Tent(sampler2D Image, vec2 Uv, bool Extract) {
    vec2 Texel = 1.0 / vec2(textureSize(Image, 0));
    vec3 Sum = vec3(0);
    for (int Y = -1; Y <= 1; ++Y) for (int X = -1; X <= 1; ++X) {
        vec3 Sample = texture(Image, Uv + vec2(X, Y) * Texel).rgb;
        float Weight = float((X == 0 ? 2 : 1) * (Y == 0 ? 2 : 1)) / 16.0;
        Sum += (Extract ? Highlight(Sample) : Sample) * Weight;
    }
    return Sum;
}

void main() {
    int Mode = int(Parameters.x + 0.5);
    vec2 Uv = gl_FragCoord.xy / Dimensions.xy;
    if (Mode <= 1) {
        OutputColor = vec4(Tent(Source, Uv, Mode == 0), 1);
    } else if (Mode == 2) {
        // Normalized weights keep a constant field constant at every spread.
        OutputColor = vec4(mix(texture(Source, Uv).rgb, Tent(Secondary, Uv, false), Parameters.z), 1);
    } else if (Mode == 3 || Mode == 4) {
        ivec2 Size = textureSize(Source, 0);
        int Stride = Mode == 3 ? 4 : 2;
        ivec2 Origin = ivec2(gl_FragCoord.xy) * Stride;
        vec2 Sum = vec2(0);
        for (int Y = 0; Y < Stride; ++Y) for (int X = 0; X < Stride; ++X) {
            ivec2 At = Origin + ivec2(X, Y);
            if (any(greaterThanEqual(At, Size))) continue;
            vec3 Value = texelFetch(Source, At, 0).rgb;
            Sum += Mode == 3 ? vec2(log(max(dot(max(Value, vec3(0)), vec3(0.2126, 0.7152, 0.0722)), 0.0001)), 1)
                : Value.rg;
        }
        // Carry the coverage weight through odd dimensions without overflowing half-float counts.
        OutputColor = vec4(Sum / float(Stride * Stride), 0, 1);
    } else {
        vec2 Meter = texelFetch(Source, ivec2(0), 0).rg;
        float Average = exp(Meter.r / max(Meter.g, 0.000001));
        float Target = clamp(ExposureControl.x / max(Average, 0.0001), ExposureControl.y, ExposureControl.z);
        float Previous = Dimensions.z > 0.5 ? texelFetch(Secondary, ivec2(0), 0).r : Target;
        float Weight = 1.0 - exp(-ExposureControl.w * Parameters.w);
        OutputColor = vec4(clamp(mix(Previous, Target, Weight), ExposureControl.y, ExposureControl.z), 0, 0, 1);
    }
}
