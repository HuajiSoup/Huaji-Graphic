#version 450
#extension GL_GOOGLE_include_directive : require
#include "atmosphere.glsl"
layout(location = 0) out vec3 worldRay;
void main() {
    // 不需要顶点缓冲：一个覆盖整个窗口的三角形。
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(p, 1.0, 1.0);
    vec4 world = inverse(frame.viewProjection) * vec4(p, 1.0, 1.0);
    worldRay = world.xyz/world.w - frame.cameraTime.xyz;
}
