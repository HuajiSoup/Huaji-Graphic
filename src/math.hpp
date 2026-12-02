#pragma once
#include <cmath>

// 列主序存储，使用列向量：result = projection * view * model * position。
// at(row, column) 对应 GLSL 矩阵的 [column][row]。
namespace math {
struct Vec3 { float x, y, z; };
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
inline float dot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
inline Vec3 normalized(Vec3 a) {
    const float length = std::sqrt(dot(a, a));
    return {a.x/length, a.y/length, a.z/length};
}
struct Mat4 {
    float data[16]{};
    float& at(int row, int column) { return data[column * 4 + row]; }
    float at(int row, int column) const { return data[column * 4 + row]; }
    static Mat4 identity() {
        Mat4 m;
        for (int i = 0; i < 4; ++i) m.at(i, i) = 1.0f;
        return m;
    }
};
static_assert(sizeof(Mat4) == 64, "GLSL mat4 requires 16 floats");
inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 result;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col)
            for (int k = 0; k < 4; ++k)
                result.at(row, col) += a.at(row, k) * b.at(k, col);
    return result;
}
inline Mat4 translation(float x, float y, float z) {
    auto m = Mat4::identity();
    m.at(0, 3) = x; m.at(1, 3) = y; m.at(2, 3) = z;
    return m;
}
inline Mat4 scale(float x, float y, float z) {
    auto m = Mat4::identity();
    m.at(0,0) = x; m.at(1,1) = y; m.at(2,2) = z;
    return m;
}
// eye != target，且 up 不能与观察方向平行。
inline Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up = {0, 1, 0}) {
    const auto forward = normalized(target - eye);
    const auto right = normalized(cross(forward, up));
    const auto cameraUp = cross(right, forward);
    auto m = Mat4::identity();
    m.at(0,0)=right.x; m.at(0,1)=right.y; m.at(0,2)=right.z;
    m.at(1,0)=cameraUp.x; m.at(1,1)=cameraUp.y; m.at(1,2)=cameraUp.z;
    m.at(2,0)=-forward.x; m.at(2,1)=-forward.y; m.at(2,2)=-forward.z;
    m.at(0,3)=-dot(right, eye);
    m.at(1,3)=-dot(cameraUp, eye);
    m.at(2,3)=dot(forward, eye);
    return m;
}
inline Mat4 rotationX(float angle) {
    auto m = Mat4::identity();
    const float c = std::cos(angle), s = std::sin(angle);
    m.at(1, 1) = c; m.at(1, 2) = -s;
    m.at(2, 1) = s; m.at(2, 2) = c;
    return m;
}
inline Mat4 rotationY(float angle) {
    auto m = Mat4::identity();
    const float c = std::cos(angle), s = std::sin(angle);
    m.at(0, 0) = c; m.at(0, 2) = s;
    m.at(2, 0) = -s; m.at(2, 2) = c;
    return m;
}
// 右手系，相机朝 -Z；Vulkan NDC 深度为 [0, 1]。
// 正高度 viewport 向下为 +Y，因此投影中翻转 Y，保持世界 +Y 朝画面上方。
inline Mat4 perspective(float fovRadians, float aspect, float nearPlane, float farPlane) {
    Mat4 m;
    const float f = 1.0f / std::tan(fovRadians * 0.5f);
    m.at(0, 0) = f / aspect;
    m.at(1, 1) = -f;
    m.at(2, 2) = farPlane / (nearPlane - farPlane);
    m.at(2, 3) = farPlane * nearPlane / (nearPlane - farPlane);
    m.at(3, 2) = -1.0f;
    return m;
}
// 与 perspective 一样：相机朝 -Z，Vulkan 深度 [0,1]，翻转 Y。
inline Mat4 orthographic(float left, float right, float bottom, float top,
                         float nearPlane, float farPlane) {
    auto m = Mat4::identity();
    m.at(0,0) = 2.0f/(right-left);
    m.at(1,1) = -2.0f/(top-bottom);
    m.at(2,2) = 1.0f/(nearPlane-farPlane);
    m.at(0,3) = -(right+left)/(right-left);
    m.at(1,3) = (top+bottom)/(top-bottom);
    m.at(2,3) = nearPlane/(nearPlane-farPlane);
    return m;
}
} // namespace math
