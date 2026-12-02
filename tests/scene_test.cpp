#include "scene.hpp"
#include <array>
#include <cstdlib>
#include <iostream>

void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
std::array<float,4> apply(const math::Mat4& m, math::Vec3 p) {
    const float v[] = {p.x,p.y,p.z,1};
    std::array<float,4> result{};
    for (int r=0; r<4; ++r)
        for (int c=0; c<4; ++c) result[r] += m.at(r,c)*v[c];
    return result;
}
bool near(float a, float b) { return std::isfinite(a) && std::abs(a-b)<0.0001f; }
int main() {
    const auto scene = makeDemoScene();
    const auto lightVP=lightViewProjection();
    const auto sun=sunlightDirection();
    require(near(math::dot(sun,sun),1),"normalized sunlight direction");
    const auto origin=apply(lightVP,{0,0,0}), towardsSun=apply(lightVP,sun);
    require(near(origin[0],towardsSun[0]) && near(origin[1],towardsSun[1]) &&
            towardsSun[2]<origin[2],"shadow view agrees with sunlight direction");
    for (const auto& object : scene.objects) {
        const auto mvp=lightVP*object.model;
        for (const auto& vertex : scene.meshes[object.mesh].vertices) {
            const auto clip=apply(mvp,{vertex.position[0],vertex.position[1],vertex.position[2]});
            require(std::abs(clip[0])<=1 && std::abs(clip[1])<=1 && clip[2]>=0 && clip[2]<=1,
                    "shadow projection covers every scene vertex");
        }
    }
    require(scene.objects.size() == 8, "ground, three boxes and four pillars");
    for (const auto& mesh : scene.meshes) {
        require(mesh.indices.size()%3 == 0, "triangle index count");
        for (auto i : mesh.indices) require(i < mesh.vertices.size(), "mesh index range");
        for (size_t i=0; i<mesh.indices.size(); i+=3) {
            auto point = [&](uint32_t index) {
                const auto& v=mesh.vertices[index];
                return math::Vec3{v.position[0],v.position[1],v.position[2]};
            };
            const auto a=point(mesh.indices[i]), b=point(mesh.indices[i+1]), c=point(mesh.indices[i+2]);
            const auto n=math::normalized(math::cross(b-a,c-a));
            const auto& expected=mesh.vertices[mesh.indices[i]].normal;
            require(near(n.x,expected[0]) && near(n.y,expected[1]) && near(n.z,expected[2]),
                    "face winding agrees with normal");
        }
    }
    for (double time : {0.0,6.0,12.0,18.0,24.0,1000.0}) {
        const auto camera = cameraAt(time), nextLap = cameraAt(time+24.0);
        require(near(camera.position.x,nextLap.position.x) &&
                near(camera.position.y,nextLap.position.y) &&
                near(camera.position.z,nextLap.position.z), "camera period is 24 seconds");
        const auto view = math::lookAt(camera.position,camera.target);
        const auto eye = apply(view,camera.position);
        require(near(eye[0],0) && near(eye[1],0) && near(eye[2],0), "view maps eye to origin");
        const auto center=apply(camera.viewProjection(4.0f/3),camera.target);
        require(near(center[0],0) && near(center[1],0) && center[3]>0,
                "camera always aims at target in front");
        require(center[2]/center[3]>0 && center[2]/center[3]<1, "target is in depth range");
        for (const auto& object : scene.objects) {
            require(object.mesh<scene.meshes.size(), "object mesh exists");
            const auto mvp=camera.viewProjection(4.0f/3)*object.model;
            for (const auto& v : scene.meshes[object.mesh].vertices) {
                const auto clip=apply(mvp,{v.position[0],v.position[1],v.position[2]});
                for (auto x : clip) require(std::isfinite(x), "finite clip coordinates");
                require(clip[3]>0 && clip[2]>=0 && clip[2]<=clip[3], "geometry remains in depth range");
            }
        }
    }
    std::cout << "Scene geometry and orbit camera checks passed.\n";
}
