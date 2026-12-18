#version 450
#extension GL_GOOGLE_include_directive : require

#include "world-uniforms.glsl"
#define WATER_VERTEX
#include "water-depth.glsl"

layout(location = 0) out vec4 WorldPosition;
layout(location = 1) out vec2 Local;
layout(location = 2) out vec3 SlopeCrest;
layout(location = 3) flat out vec4 TintTransmission;
layout(location = 4) flat out vec4 Drift;
layout(location = 5) flat out vec4 Sky;
layout(location = 6) flat out vec3 Lighting;
layout(location = 7) flat out vec2 Direction;

void main() {
    // A repeated endpoint on each side joins rows with zero-area triangles.
    // Transposing the strip preserves the diagonal chosen by the CPU.
    ivec2 Cells = ivec2(water.SizeGrid.zw);
    int Stride = 2 * max(Cells.x, Cells.y) + 4;
    int Row = gl_VertexIndex / Stride;
    int Slot = clamp(gl_VertexIndex % Stride - 1, 0, Stride - 3);
    ivec2 Corner = ivec2(Slot / 2, Row + (Slot & 1));
    if (Cells.y > Cells.x) Corner = Corner.yx;
    if (water.Controls.y > 0.5) Corner.x = Cells.x - Corner.x;
    vec2 XZ = (vec2(Corner) / water.SizeGrid.zw - 0.5) * water.SizeGrid.xy;
    float Height = 0.0;
    vec3 Shape = vec3(0.0);
    for (int Index = 0; Index < int(water.Controls.x); ++Index) {
        vec4 Mode = water.Modes[Index];
        float Phase = dot(Mode.xy, XZ) + Mode.w;
        float Y = Mode.z * cos(Phase);
        Height += Y;
        Shape.xy += Mode.xy * (Mode.z * sin(Phase));
        Shape.z += Y * length(Mode.xy);
    }
    if (CoastalMesh()) {
        vec2 Gradient;
        float FloorY = TerrainBed(water.CenterOutput.xz + XZ, Gradient);
        float T = FloorY < water.Depth.z ? 0.0 : clamp((water.CenterOutput.y - FloorY) / water.Depth.w, 0.0, 1.0);
        float Scale = T * T * (3.0 - 2.0 * T);
        // Differentiate the amplitude envelope for smooth optical normals.
        // Surface contact still uses the actual displaced strip triangles.
        Shape *= Scale;
        Shape.xy += Height * (6.0 * T * (1.0 - T) / water.Depth.w) * Gradient;
        Height *= Scale;
    }
    vec4 Position = vec4(water.CenterOutput.xyz + vec3(XZ.x, Height, XZ.y), 1.0);
    gl_Position = world.ProjectionMatrix * world.ViewMatrix * Position;
    WorldPosition = Position;
    Local = XZ;
    SlopeCrest = Shape;
    TintTransmission = water.TintTransmission;
    Drift = water.Drift;
    Sky = water.Sky;
    Lighting = vec3(water.CenterOutput.w, water.Controls.zw);
    Direction = water.Controls.x > 0.0 ? normalize(water.Modes[0].xy) : vec2(1, 0);
}
