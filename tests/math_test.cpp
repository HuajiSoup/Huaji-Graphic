#include "math.hpp"
#include <array>
#include <cstdlib>
#include <iostream>

using Point = std::array<float, 4>;
Point apply(const math::Mat4& m, const Point& p) {
    Point result{};
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) result[r] += m.at(r, c) * p[c];
    return result;
}
void expectNear(float actual, float expected, const char* message) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > 0.0001f) {
        std::cerr << message << ": got " << actual << ", expected " << expected << '\n';
        std::exit(1);
    }
}
int main() {
    const auto ortho = math::orthographic(-10,10,-10,10,0.1f,50);
    const auto orthoNear = apply(ortho,{0,0,-0.1f,1});
    const auto orthoFar = apply(ortho,{0,0,-50,1});
    expectNear(orthoNear[2],0,"orthographic near depth");
    expectNear(orthoFar[2],1,"orthographic far depth");
    const auto orthoCorner=apply(ortho,{10,10,-10,1});
    expectNear(orthoCorner[0],1,"orthographic right edge");
    expectNear(orthoCorner[1],-1,"orthographic Y flip");
    expectNear(orthoCorner[3],1,"orthographic homogeneous W");
    const auto projection = math::perspective(0.785398163f, 2.0f, 0.1f, 100.0f);
    const auto nearPoint = apply(projection, {0, 0, -0.1f, 1});
    const auto farPoint = apply(projection, {0, 0, -100, 1});
    expectNear(nearPoint[2] / nearPoint[3], 0, "Vulkan near depth");
    expectNear(farPoint[2] / farPoint[3], 1, "Vulkan far depth");
    const auto nearX = apply(projection, {1, 1, -2, 1});
    const auto farX = apply(projection, {1, 1, -4, 1});
    expectNear(nearX[0] / nearX[3], 2 * farX[0] / farX[3], "perspective foreshortening");
    expectNear(nearX[1], -2 * nearX[0], "aspect and Y flip");
    const auto rotation = math::rotationY(1.570796327f);
    const auto rotated = apply(rotation, {1, 0, 0, 1});
    expectNear(rotated[0], 0, "rotation X");
    expectNear(rotated[2], -1, "rotation Z");
    const auto view = math::translation(0, 0, -3);
    const Point p{0.3f, -0.2f, 0.4f, 1};
    const auto combined = apply(projection * view * rotation, p);
    const auto sequential = apply(projection, apply(view, apply(rotation, p)));
    for (int i = 0; i < 4; ++i) expectNear(combined[i], sequential[i], "MVP composition");
    const auto center = apply(projection * view, {0, 0, 0, 1});
    expectNear(center[3], 3, "camera distance and clip W");
    std::cout << "Matrix checks passed.\n";
}
