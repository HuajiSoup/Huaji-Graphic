#include "scene.hpp"
#include <array>

namespace {
Mesh box(math::Vec3 color) {
    // 每个面独立四个顶点，才能在棱边保持不同的面法线。
    const std::array<math::Vec3, 8> corners{{
        {-0.5f,-0.5f,-0.5f}, {0.5f,-0.5f,-0.5f},
        {0.5f,0.5f,-0.5f}, {-0.5f,0.5f,-0.5f},
        {-0.5f,-0.5f,0.5f}, {0.5f,-0.5f,0.5f},
        {0.5f,0.5f,0.5f}, {-0.5f,0.5f,0.5f}
    }};
    const int faces[6][4] = {{0,3,2,1}, {4,5,6,7}, {0,4,7,3},
                             {1,2,6,5}, {0,1,5,4}, {3,7,6,2}};
    const math::Vec3 normals[6] = {{0,0,-1},{0,0,1},{-1,0,0},
                                  {1,0,0},{0,-1,0},{0,1,0}};
    Mesh mesh;
    for (int face = 0; face < 6; ++face) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const auto n = normals[face];
        for (int corner : faces[face]) {
            const auto p = corners[corner];
            mesh.vertices.push_back({{p.x,p.y,p.z}, {color.x,color.y,color.z}, {n.x,n.y,n.z}});
        }
        for (auto index : {0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base + index);
    }
    return mesh;
}
}

Scene makeDemoScene() {
    Scene scene;
    scene.meshes = {box({0.34f,0.43f,0.32f}), box({0.85f,0.28f,0.12f}),
                    box({0.12f,0.42f,0.78f}), box({0.85f,0.65f,0.22f}),
                    box({0.65f,0.69f,0.73f})};
    auto place = [&](uint32_t mesh, float x, float y, float z,
                     float sx, float sy, float sz, float yaw = 0) {
        scene.objects.push_back({mesh, math::translation(x,y,z) *
            math::rotationY(yaw) * math::scale(sx,sy,sz)});
    };
    place(0, 0,-0.15f,0, 12,0.3f,12); // 地面顶面 y=0
    place(1, 0,0.8f,0, 1.6f,1.6f,1.6f, 0.3f);
    place(2, -2.5f,0.5f,1.1f, 1,1,1, -0.2f);
    place(3, 2.2f,0.7f,-1.3f, 1.3f,1.4f,1.3f, 0.5f);
    for (float x : {-3.5f,3.5f})
        for (float z : {-3.5f,3.5f})
            place(4, x,1.25f,z, 0.45f,2.5f,0.45f);
    return scene;
}

Camera cameraAt(double seconds) {
    constexpr double pi = 3.141592653589793;
    const float angle = static_cast<float>(std::fmod(seconds, 24.0) * (2*pi/24.0));
    return {{8.5f*std::sin(angle), 4.0f+0.6f*std::sin(2*angle),
             8.5f*std::cos(angle)}, {0,0.7f,0}};
}

math::Mat4 Camera::viewProjection(float aspect) const {
    return math::perspective(0.872664626f, aspect, 0.1f, 80.0f) *
           math::lookAt(position, target);
}

math::Vec3 sunlightDirection() { return math::normalized({-0.5f,1.0f,0.4f}); }
math::Mat4 lightViewProjection() {
    // 固定方向光：正交投影覆盖当前小场景，不随相机移动。
    return math::orthographic(-10,10,-10,10,0.1f,50) *
           math::lookAt({-10,20,8}, {0,0,0});
}
