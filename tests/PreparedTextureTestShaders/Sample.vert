#version 450
// Test-only full-screen triangle. No production shader closure dependency.
void main() {
    const vec2 Positions[3] = vec2[](vec2(-1.0,-1.0),vec2(3.0,-1.0),vec2(-1.0,3.0));
    gl_Position = vec4(Positions[gl_VertexIndex],0.0,1.0);
}
