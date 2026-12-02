#version 450
#extension GL_GOOGLE_include_directive : require
#include "atmosphere.glsl"
layout(location = 0) in vec3 vertexColor;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec3 worldPosition;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 normal = normalize(worldNormal);
    float diffuse = max(dot(normal, frame.sun.xyz), 0.0);
    float visibility = surfaceShadow(worldPosition, normal);
    vec3 surface = vertexColor * (0.22 + 0.78 * diffuse * visibility);
    vec3 eyeToSurface = worldPosition - frame.cameraTime.xyz;
    float distanceToSurface = length(eyeToSurface);
    vec3 color = applyAtmosphere(surface, eyeToSurface/max(distanceToSurface,0.0001), distanceToSurface);
    outColor = vec4(color, 1.0);
}
