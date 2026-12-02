#pragma once
#include "math.hpp"
#include <cstdint>
#include <vector>

// 场景层不包含 Vulkan 类型：网格描述形状，物体描述摆放。
struct Vertex {
    float position[3];
    float color[3];
    float normal[3];
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};
struct Object {
    uint32_t mesh;
    math::Mat4 model;
};
struct Scene {
    // 雾密度单位约为 1/世界长度，数值越大越不透明。
    float fogDensity = 0.13f;
    float cloudDensity = 0.55f;
    std::vector<Mesh> meshes;
    std::vector<Object> objects;
};
Scene makeDemoScene();

struct Camera {
    math::Vec3 position;
    math::Vec3 target;
    math::Mat4 viewProjection(float aspect) const;
};
// 确定性轨迹：相同时间总是得到相同相机，方便之后对比算法。
Camera cameraAt(double seconds);
math::Vec3 sunlightDirection();
math::Mat4 lightViewProjection();
