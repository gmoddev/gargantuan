#version 450
// SDL Vulkan fragment sampler set2 and fragment uniform set3, slot0.
layout(set=2,binding=0) uniform sampler2D Source;
layout(std140,set=3,binding=0) uniform Parameters { ivec4 Requested; };
layout(location=0) out vec4 Color;
void main() {
    // OriginUpperLeft Vulkan gl_FragCoord indexes exact native target texels.
    // Explicit fetch exercises sampled-image format decoding and exact mip.
    Color = texelFetch(Source,ivec2(gl_FragCoord.xy),Requested.x);
}
