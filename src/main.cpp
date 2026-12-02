#include "render/renderer.hpp"
#include "scene.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    try {
        uint64_t frameLimit = 0;
        if (argc != 1) {
            if (argc != 3 || std::string(argv[1]) != "--frames")
                throw std::runtime_error("Usage: vulkan_triangle [--frames positive-integer]");
            const std::string value = argv[2];
            if (value.empty() || value.find_first_not_of("0123456789") != std::string::npos)
                throw std::runtime_error("--frames requires a positive integer");
            frameLimit = std::stoull(value);
            if (!frameLimit) throw std::runtime_error("--frames must be greater than zero");
        }
        const auto scene = makeDemoScene();
        learn::Renderer renderer;
        renderer.run(scene, cameraAt, frameLimit);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
