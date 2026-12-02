#version 450
layout(location = 0) in vec3 inPosition;
layout(push_constant) uniform ShadowTransform { mat4 lightMVP; } transform;
void main() {
    gl_Position = transform.lightMVP * vec4(inPosition, 1.0);
}
