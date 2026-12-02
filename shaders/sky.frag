#version 450
#extension GL_GOOGLE_include_directive : require
#include "atmosphere.glsl"
layout(location = 0) in vec3 worldRay;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 ray = normalize(worldRay);
    vec3 sky = mix(vec3(0.62,0.73,0.81), vec3(0.21,0.39,0.64),
                   smoothstep(-0.12,0.4,ray.y));
    sky += vec3(1.0,0.85,0.62) * pow(max(dot(ray,frame.sun.xyz),0.0),256.0);
    outColor = vec4(applyAtmosphere(sky,ray,32.0),1.0);
}
