#pragma once
#include "scene.hpp"
#include <functional>
#include <memory>

namespace learn {
// 精简学习接口，不是原版 AVE 的二进制/API 兼容实现。
// Renderer 独占窗口和 Vulkan 资源，析构时按依赖顺序释放。
class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    using CameraPath = std::function<Camera(double seconds)>;
    // 场景在运行期间只读；每帧调用 cameraPath 更新视图。
    void run(const Scene& scene, const CameraPath& cameraPath, uint64_t frameLimit = 0);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
