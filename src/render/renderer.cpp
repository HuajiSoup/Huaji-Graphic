#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include "renderer.hpp"
#include "buffer.hpp"
#include "shadow_map.hpp"
#include "../../third_party/ave/pipeline_binding.hpp"
#include "../../third_party/ave/swapchain_policy.inl"
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed (VkResult=" +
                                 std::to_string(result) + ")");
}

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT,
    VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    std::cerr << "[Vulkan validation] " << data->pMessage << '\n';
    return VK_FALSE;
}

} // namespace

namespace learn {
// Vulkan 后端：场景代码不需要接触这些句柄。
struct Renderer::Impl {
public:
    ~Impl() { cleanup(); }

    void run(const Scene& inputScene, const Renderer::CameraPath& inputPath, uint64_t frameLimit) {
        if (window) throw std::runtime_error("Renderer::run may only be called once");
        scene = &inputScene;
        cameraPath = inputPath;
        if (!cameraPath) throw std::runtime_error("Camera path is empty");
        initWindow();
        createInstance();
        check(glfwCreateWindowSurface(instance, window, nullptr, &surface), "create surface");
        pickPhysicalDevice();
        createDevice();
        createCommandsAndSync();
        createGeometry();
        createSwapchainResources();

        std::cout << "F: toggle fog/clouds; H: toggle shadows; Esc: quit.\n";
        const double startTime = glfwGetTime();
        uint64_t frames = 0;
        while (!glfwWindowShouldClose(window) && (!frameLimit || frames < frameLimit)) {
            glfwPollEvents();
            if (glfwWindowShouldClose(window)) break;
            elapsed = glfwGetTime() - startTime;
            if (drawFrame()) ++frames;
        }
        check(vkDeviceWaitIdle(device), "wait for device");
        std::cout << "Rendered " << frames << " frames.\n";
    }

private:
    const Scene* scene = nullptr;
    Renderer::CameraPath cameraPath;
    double elapsed = 0;
    bool fogEnabled = true, shadowsEnabled = true;
    struct alignas(16) FrameUniform {
        math::Mat4 lightVP, viewProjection;
        float cameraTime[4], fog[4], sun[4];
    };
    static_assert(sizeof(FrameUniform) == 176 && offsetof(FrameUniform,cameraTime)==128,
                  "Match GLSL std140 Frame");
    Buffer frameUniform;
    ShadowMap shadow;
    VkDescriptorSetLayout descriptorLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    VkPipeline shadowPipeline = VK_NULL_HANDLE, skyPipeline = VK_NULL_HANDLE;
    VkPipelineLayout shadowPipelineLayout = VK_NULL_HANDLE, skyPipelineLayout = VK_NULL_HANDLE;
    struct DrawRange { uint32_t firstIndex, count; int32_t vertexOffset; };
    std::vector<DrawRange> meshRanges;
    struct Transform { math::Mat4 mvp, model; };
    static_assert(sizeof(Transform) == 128, "Vulkan guarantees 128 bytes of push constants");
    GLFWwindow* window = nullptr;
    bool glfwInitialized = false;
    bool resized = false;
    bool validation = false;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    // 单个在途帧允许所有帧缓冲共享一张深度图像。
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkImage depthImage = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory = VK_NULL_HANDLE;
    VkImageView depthView = VK_NULL_HANDLE;
    Buffer vertexBuffer, indexBuffer;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
    // 简化为一个在途帧：CPU 等待上一次提交完成后才重用 command。
    VkFence frameFence = VK_NULL_HANDLE;
    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    // present 的等待信号量必须按交换链图像分配，而不是按 CPU 帧分配。
    std::vector<VkSemaphore> renderFinished;

    void initWindow() {
        glfwSetErrorCallback([](int code, const char* message) {
            std::cerr << "[GLFW " << code << "] " << message << '\n';
        });
        if (!glfwInit()) throw std::runtime_error("GLFW init failed; check DISPLAY/WSLg.");
        glfwInitialized = true;
        if (!glfwVulkanSupported())
            throw std::runtime_error("No Vulkan loader/driver or window-system support. Run vulkaninfo --summary.");
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(800, 600, "Vulkan learning scene - orbit camera", nullptr, nullptr);
        if (!window) throw std::runtime_error("Cannot create GLFW window.");
        glfwSetWindowUserPointer(window, this);
        glfwSetFramebufferSizeCallback(window, [](GLFWwindow* w, int, int) {
            static_cast<Impl*>(glfwGetWindowUserPointer(w))->resized = true;
        });
        glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int, int action, int) {
            if (action != GLFW_PRESS) return;
            auto& app = *static_cast<Impl*>(glfwGetWindowUserPointer(w));
            if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w, GLFW_TRUE);
            if (key == GLFW_KEY_F) {
                app.fogEnabled = !app.fogEnabled;
                std::cout << "Fog: " << (app.fogEnabled ? "on" : "off") << '\n';
            }
            if (key == GLFW_KEY_H) {
                app.shadowsEnabled = !app.shadowsEnabled;
                std::cout << "Shadows: " << (app.shadowsEnabled ? "on" : "off") << '\n';
            }
        });
    }

    void createInstance() {
        uint32_t count = 0;
        const char** required = glfwGetRequiredInstanceExtensions(&count);
        if (!required) throw std::runtime_error("GLFW cannot find Vulkan surface extensions.");
        std::vector<const char*> extensions(required, required + count);

#ifndef NDEBUG
        uint32_t layerCount = 0;
        check(vkEnumerateInstanceLayerProperties(&layerCount, nullptr), "count layers");
        std::vector<VkLayerProperties> layers(layerCount);
        check(vkEnumerateInstanceLayerProperties(&layerCount, layers.data()), "enumerate layers");
        validation = std::any_of(layers.begin(), layers.end(), [](const auto& layer) {
            return std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0;
        });
        if (!validation) std::cerr << "Validation layer unavailable; continuing without it.\n";
#endif
        if (validation) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Learning Vulkan scene";
        app.apiVersion = VK_API_VERSION_1_0;

        VkDebugUtilsMessengerCreateInfoEXT debug{};
        debug.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        debug.pfnUserCallback = debugCallback;
        const char* layer = "VK_LAYER_KHRONOS_validation";
        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &app;
        info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        info.enabledLayerCount = validation ? 1 : 0;
        info.ppEnabledLayerNames = validation ? &layer : nullptr;
        info.pNext = validation ? &debug : nullptr;
        check(vkCreateInstance(&info, nullptr, &instance), "create instance");
        if (validation) {
            auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
            if (!create) throw std::runtime_error("Debug messenger entry point unavailable.");
            check(create(instance, &debug, nullptr, &messenger), "create debug messenger");
        }
    }

    std::optional<uint32_t> suitableQueue(VkPhysicalDevice candidate) {
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
        for (uint32_t i = 0; i < count; ++i) {
            VkBool32 present = VK_FALSE;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &present), "query present support");
            if (families[i].queueCount && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present)
                return i;
        }
        return std::nullopt;
    }

    void pickPhysicalDevice() {
        uint32_t count = 0;
        check(vkEnumeratePhysicalDevices(instance, &count, nullptr), "count devices");
        std::vector<VkPhysicalDevice> devices(count);
        check(vkEnumeratePhysicalDevices(instance, &count, devices.data()), "enumerate devices");
        int bestScore = -1;
        for (auto candidate : devices) {
            auto family = suitableQueue(candidate);
            if (!family) continue;
            uint32_t extensionCount = 0;
            check(vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, nullptr), "count device extensions");
            std::vector<VkExtensionProperties> extensions(extensionCount);
            check(vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, extensions.data()), "enumerate device extensions");
            if (std::none_of(extensions.begin(), extensions.end(), [](const auto& e) {
                return std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
            })) continue;
            uint32_t formats = 0, modes = 0;
            check(vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, &formats, nullptr), "count formats");
            check(vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, &modes, nullptr), "count present modes");
            if (!formats || !modes) continue;
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(candidate, &properties);
            int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 100 :
                        properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 50 : 0;
            if (score > bestScore) {
                bestScore = score;
                physicalDevice = candidate;
                queueFamily = *family;
            }
        }
        if (!physicalDevice) throw std::runtime_error("No device supports graphics + presentation + VK_KHR_swapchain.");
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physicalDevice, &properties);
        std::cout << "Vulkan device: " << properties.deviceName << '\n';
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            std::cout << "CPU software rendering: useful for learning, unsuitable for GPU benchmarks.\n";
    }

    void createDevice() {
        float priority = 1.0f;
        VkDeviceQueueCreateInfo queueInfo{};
        queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueInfo.queueFamilyIndex = queueFamily;
        queueInfo.queueCount = 1;
        queueInfo.pQueuePriorities = &priority;
        const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queueInfo;
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = &extension;
        check(vkCreateDevice(physicalDevice, &info, nullptr, &device), "create device");
        vkGetDeviceQueue(device, queueFamily, 0, &queue);
    }

    void createCommandsAndSync() {
        VkCommandPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = queueFamily;
        check(vkCreateCommandPool(device, &pool, nullptr, &commandPool), "create command pool");
        VkCommandBufferAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate.commandPool = commandPool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device, &allocate, &command), "allocate command buffer");
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        check(vkCreateSemaphore(device, &semaphore, nullptr, &imageAvailable), "create acquire semaphore");
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        check(vkCreateFence(device, &fence, nullptr, &frameFence), "create frame fence");
    }

    uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags flags) {
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice, &properties);
        for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & flags) == flags)
                return i;
        throw std::runtime_error("No suitable Vulkan memory type");
    }

    void createGeometry() {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        for (const auto& mesh : scene->meshes) {
            if (mesh.vertices.empty() || mesh.indices.empty())
                throw std::runtime_error("Empty scene mesh");
            if (vertices.size() + mesh.vertices.size() > static_cast<size_t>(INT32_MAX) ||
                indices.size() + mesh.indices.size() > static_cast<size_t>(UINT32_MAX))
                throw std::runtime_error("Scene exceeds indexed draw limits");
            for (auto index : mesh.indices)
                if (index >= mesh.vertices.size()) throw std::runtime_error("Mesh index out of bounds");
            meshRanges.push_back({static_cast<uint32_t>(indices.size()),
                static_cast<uint32_t>(mesh.indices.size()), static_cast<int32_t>(vertices.size())});
            vertices.insert(vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
            indices.insert(indices.end(), mesh.indices.begin(), mesh.indices.end());
        }
        if (vertices.empty()) throw std::runtime_error("Scene has no geometry");
        for (const auto& object : scene->objects)
            if (object.mesh >= meshRanges.size()) throw std::runtime_error("Object mesh out of bounds");
        vertexBuffer.upload(physicalDevice, device, vertices.data(),
                            vertices.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        indexBuffer.upload(physicalDevice, device, indices.data(),
                           indices.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    }

    void createDepthResources() {
        depthFormat = VK_FORMAT_UNDEFINED;
        for (auto candidate : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate, &properties);
            if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                depthFormat = candidate;
                break;
            }
        }
        if (depthFormat == VK_FORMAT_UNDEFINED) throw std::runtime_error("No supported depth format");
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = depthFormat;
        image.extent = {extent.width, extent.height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(device, &image, nullptr, &depthImage), "create depth image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, depthImage, &requirements);
        VkMemoryAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex = memoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device, &allocate, nullptr, &depthMemory), "allocate depth memory");
        check(vkBindImageMemory(device, depthImage, depthMemory, 0), "bind depth memory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = depthImage;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = depthFormat;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        check(vkCreateImageView(device, &view, nullptr, &depthView), "create depth view");
    }

    void createSwapchainResources() {
        VkSurfaceCapabilitiesKHR caps{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps), "query surface capabilities");
        uint32_t count = 0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, nullptr), "count surface formats");
        if (!count) throw std::runtime_error("Surface has no formats.");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &count, formats.data()), "query surface formats");
        auto selected = formats.front();
        for (auto f : formats)
            if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                selected = f;
        if (selected.format == VK_FORMAT_UNDEFINED) selected.format = VK_FORMAT_B8G8R8A8_SRGB;
        format = selected.format;
        int width, height;
        glfwGetFramebufferSize(window, &width, &height);
        const VkExtent2D requested{static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
        const auto windowExtent = ave::detail::window_extent(caps, requested, false);
        extent = ave::detail::swapchain_extent(caps, windowExtent, false);
        if (!ave::detail::valid_swapchain_extent(caps, extent, false))
            throw std::runtime_error("Invalid swapchain extent");
        uint32_t imageCount = caps.minImageCount + 1;
        if (caps.maxImageCount) imageCount = std::min(imageCount, caps.maxImageCount);
        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for (auto option : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
            if (caps.supportedCompositeAlpha & option) { alpha = option; break; }
        }
        VkSwapchainCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface = surface;
        info.minImageCount = imageCount;
        info.imageFormat = format;
        info.imageColorSpace = selected.colorSpace;
        info.imageExtent = extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform = ave::detail::swapchain_transform(caps, false);
        info.compositeAlpha = alpha;
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR; // 所有实现必须支持，类似垂直同步。
        info.clipped = VK_TRUE;
        check(vkCreateSwapchainKHR(device, &info, nullptr, &swapchain), "create swapchain");
        check(vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr), "count swapchain images");
        images.resize(count);
        check(vkGetSwapchainImagesKHR(device, swapchain, &count, images.data()), "get swapchain images");
        images.resize(count);
        views.resize(count, VK_NULL_HANDLE);
        renderFinished.resize(count, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < count; ++i) {
            VkImageViewCreateInfo view{};
            view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = images[i];
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = format;
            view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            view.subresourceRange.levelCount = 1;
            view.subresourceRange.layerCount = 1;
            check(vkCreateImageView(device, &view, nullptr, &views[i]), "create image view");
            VkSemaphoreCreateInfo semaphore{};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            check(vkCreateSemaphore(device, &semaphore, nullptr, &renderFinished[i]), "create present semaphore");
        }
        createDepthResources();
        shadow.create(physicalDevice, device);
        createFrameDescriptors();
        createRenderPass();
        createPipeline(false, false);
        createPipeline(true, false);
        createPipeline(false, true);
        framebuffers.resize(count, VK_NULL_HANDLE);
        for (uint32_t i = 0; i < count; ++i) {
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = renderPass;
            const std::array<VkImageView, 2> attachments{views[i], depthView};
            framebuffer.attachmentCount = static_cast<uint32_t>(attachments.size());
            framebuffer.pAttachments = attachments.data();
            framebuffer.width = extent.width;
            framebuffer.height = extent.height;
            framebuffer.layers = 1;
            check(vkCreateFramebuffer(device, &framebuffer, nullptr, &framebuffers[i]), "create framebuffer");
        }
    }

    void createFrameDescriptors() {
        FrameUniform initial{};
        frameUniform.upload(physicalDevice, device, &initial, sizeof(initial), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        const std::array<VkDescriptorSetLayoutBinding,2> bindings{{
            {0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,nullptr},
            {1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr}
        }};
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount=static_cast<uint32_t>(bindings.size()); layout.pBindings=bindings.data();
        check(vkCreateDescriptorSetLayout(device,&layout,nullptr,&descriptorLayout),"create frame descriptor layout");
        const std::array<VkDescriptorPoolSize,2> sizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1}
        }};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets=1; pool.poolSizeCount=static_cast<uint32_t>(sizes.size()); pool.pPoolSizes=sizes.data();
        check(vkCreateDescriptorPool(device,&pool,nullptr,&descriptorPool),"create frame descriptor pool");
        VkDescriptorSetAllocateInfo allocate{};
        allocate.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate.descriptorPool=descriptorPool; allocate.descriptorSetCount=1; allocate.pSetLayouts=&descriptorLayout;
        check(vkAllocateDescriptorSets(device,&allocate,&descriptorSet),"allocate frame descriptor");
        const VkDescriptorBufferInfo buffer{frameUniform.get(),0,sizeof(FrameUniform)};
        const VkDescriptorImageInfo image{shadow.sampler,shadow.view,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        std::array<VkWriteDescriptorSet,2> writes{};
        for (auto& write : writes) {
            write.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet=descriptorSet; write.descriptorCount=1;
        }
        writes[0].dstBinding=0; writes[0].descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; writes[0].pBufferInfo=&buffer;
        writes[1].dstBinding=1; writes[1].descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; writes[1].pImageInfo=&image;
        vkUpdateDescriptorSets(device,static_cast<uint32_t>(writes.size()),writes.data(),0,nullptr);
    }

    void createRenderPass() {
        VkAttachmentDescription color{};
        color.format = format;
        color.samples = VK_SAMPLE_COUNT_1_BIT;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentDescription depth{};
        depth.format = depthFormat;
        depth.samples = VK_SAMPLE_COUNT_1_BIT;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        const std::array<VkAttachmentDescription, 2> attachments{color, depth};
        VkAttachmentReference depthReference{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &reference;
        subpass.pDepthStencilAttachment = &depthReference;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                  VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = dependency.srcStageMask;
        dependency.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = static_cast<uint32_t>(attachments.size());
        info.pAttachments = attachments.data();
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        info.dependencyCount = 1;
        info.pDependencies = &dependency;
        check(vkCreateRenderPass(device, &info, nullptr, &renderPass), "create render pass");
    }

    VkShaderModule loadShader(const char* name) {
        const std::string path = std::string(TRIANGLE_SHADER_DIR) + '/' + name;
        std::ifstream file(path, std::ios::ate | std::ios::binary);
        if (!file) throw std::runtime_error("Cannot open shader: " + path);
        const auto size = file.tellg();
        if (size <= 0 || static_cast<std::streamoff>(size) % 4 != 0)
            throw std::runtime_error("Invalid SPIR-V size: " + path);
        std::vector<uint32_t> code(static_cast<size_t>(size) / 4);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(size)))
            throw std::runtime_error("Cannot read shader: " + path);
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size() * sizeof(uint32_t);
        info.pCode = code.data();
        VkShaderModule module = VK_NULL_HANDLE;
        check(vkCreateShaderModule(device, &info, nullptr, &module), "create shader module");
        return module;
    }

    // 同一套固定状态创建：场景管线、仅深度的阴影管线、无深度测试的天空管线。
    void createPipeline(bool shadowPass, bool skyPass) {
        auto& outputPipeline = shadowPass ? shadowPipeline : skyPass ? skyPipeline : pipeline;
        auto& outputLayout = shadowPass ? shadowPipelineLayout : skyPass ? skyPipelineLayout : pipelineLayout;
        VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE;
        try {
            vert = loadShader(shadowPass ? "shadow.vert.spv" : skyPass ? "sky.vert.spv" : "triangle.vert.spv");
            if (!shadowPass) frag = loadShader(skyPass ? "sky.frag.spv" : "triangle.frag.spv");
            std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
            for (auto& stage : stages) {
                stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                stage.pName = "main";
            }
            stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            stages[0].module = vert;
            stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[1].module = frag;
            VkPipelineVertexInputStateCreateInfo input{};
            input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
            const std::array<VkVertexInputAttributeDescription, 3> attributes{{
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
                {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, color)},
                {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)}
            }};
            input.vertexBindingDescriptionCount = 1;
            input.pVertexBindingDescriptions = &binding;
            input.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
            input.pVertexAttributeDescriptions = attributes.data();
            if (shadowPass) input.vertexAttributeDescriptionCount = 1;
            if (skyPass) { input.vertexBindingDescriptionCount=0; input.vertexAttributeDescriptionCount=0; }
            VkPipelineInputAssemblyStateCreateInfo assembly{};
            assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            VkPipelineViewportStateCreateInfo viewport{};
            viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
            viewport.viewportCount = 1;
            viewport.scissorCount = 1;
            VkPipelineRasterizationStateCreateInfo raster{};
            raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            raster.polygonMode = VK_POLYGON_MODE_FILL;
            raster.cullMode = VK_CULL_MODE_NONE;
            raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
            // 随深度斜率偏移写入，抑制表面采样自身产生的条纹（shadow acne）。
            raster.depthBiasEnable = shadowPass ? VK_TRUE : VK_FALSE;
            raster.depthBiasConstantFactor = 1.25f;
            raster.depthBiasSlopeFactor = 1.75f;
            raster.lineWidth = 1.0f;
            VkPipelineMultisampleStateCreateInfo samples{};
            samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
            samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            VkPipelineDepthStencilStateCreateInfo depth{};
            depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
            depth.depthTestEnable = VK_TRUE;
            depth.depthWriteEnable = VK_TRUE;
            depth.depthCompareOp = VK_COMPARE_OP_LESS;
            if (skyPass) depth.depthTestEnable = depth.depthWriteEnable = VK_FALSE;
            VkPipelineColorBlendAttachmentState attachment{};
            attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            VkPipelineColorBlendStateCreateInfo blend{};
            blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            blend.attachmentCount = 1;
            blend.pAttachments = &attachment;
            if (shadowPass) blend.attachmentCount = 0;
            const std::array<VkDynamicState, 2> dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamic{};
            dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
            dynamic.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
            dynamic.pDynamicStates = dynamicStates.data();
            VkPipelineLayoutCreateInfo layout{};
            layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
            VkPushConstantRange transform{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Transform)};
            layout.pushConstantRangeCount = 1;
            layout.pPushConstantRanges = &transform;
            if (shadowPass) transform.size=sizeof(math::Mat4);
            if (skyPass) layout.pushConstantRangeCount=0;
            layout.setLayoutCount=1; layout.pSetLayouts=&descriptorLayout;
            check(vkCreatePipelineLayout(device, &layout, nullptr, &outputLayout), "create pipeline layout");
            VkGraphicsPipelineCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            info.stageCount = shadowPass ? 1 : static_cast<uint32_t>(stages.size());
            info.pStages = stages.data();
            info.pVertexInputState = &input;
            info.pInputAssemblyState = &assembly;
            info.pViewportState = &viewport;
            info.pRasterizationState = &raster;
            info.pMultisampleState = &samples;
            info.pColorBlendState = &blend;
            info.pDepthStencilState = &depth;
            info.pDynamicState = &dynamic;
            info.layout = outputLayout;
            info.renderPass = shadowPass ? shadow.pass : renderPass;
            check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &outputPipeline), "create graphics pipeline");
        } catch (...) {
            if (frag) vkDestroyShaderModule(device, frag, nullptr);
            if (vert) vkDestroyShaderModule(device, vert, nullptr);
            throw;
        }
        if (frag) vkDestroyShaderModule(device, frag, nullptr);
        vkDestroyShaderModule(device, vert, nullptr);
    }

    void recordCommands(uint32_t imageIndex) {
        const auto camera = cameraPath(elapsed);
        const auto vp = camera.viewProjection(static_cast<float>(extent.width)/extent.height);
        const auto lightVP = lightViewProjection();
        const auto sun = sunlightDirection();
        const FrameUniform frame{lightVP,vp,
            {camera.position.x,camera.position.y,camera.position.z,static_cast<float>(elapsed)},
            {scene->fogDensity,scene->cloudDensity,fogEnabled ? 1.0f : 0.0f,shadowsEnabled ? 1.0f : 0.0f},
            {sun.x,sun.y,sun.z,0}};
        // drawFrame 已等待 frameFence，更新这一份 UBO 不会覆盖 GPU 正在读取的数据。
        frameUniform.write(&frame,sizeof(frame));
        check(vkResetCommandBuffer(command,0),"reset command buffer");
        VkCommandBufferBeginInfo begin{};
        begin.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        check(vkBeginCommandBuffer(command,&begin),"begin command buffer");
        const VkDeviceSize offset=0;
        const auto vertex=vertexBuffer.get();
        vkCmdBindVertexBuffers(command,0,1,&vertex,&offset);
        vkCmdBindIndexBuffer(command,indexBuffer.get(),0,VK_INDEX_TYPE_UINT32);
        auto viewportFor = [&](uint32_t width, uint32_t height) {
            const VkViewport viewport{0,0,static_cast<float>(width),static_cast<float>(height),0,1};
            const VkRect2D scissor{{0,0},{width,height}};
            vkCmdSetViewport(command,0,1,&viewport); vkCmdSetScissor(command,0,1,&scissor);
        };
        auto drawObject = [&](const Object& object) {
            const auto& mesh=meshRanges[object.mesh];
            vkCmdDrawIndexed(command,mesh.count,1,mesh.firstIndex,mesh.vertexOffset,0);
        };
        // Pass 1：从光源看场景，只保存最近表面的深度。
        VkClearValue shadowClear{}; shadowClear.depthStencil={1,0};
        VkRenderPassBeginInfo pass{};
        pass.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        pass.renderPass=shadow.pass; pass.framebuffer=shadow.framebuffer;
        pass.renderArea.extent={ShadowMap::resolution,ShadowMap::resolution};
        pass.clearValueCount=1; pass.pClearValues=&shadowClear;
        vkCmdBeginRenderPass(command,&pass,VK_SUBPASS_CONTENTS_INLINE);
        viewportFor(ShadowMap::resolution,ShadowMap::resolution);
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_GRAPHICS,shadowPipeline);
        for (const auto& object : scene->objects) {
            const auto lightMVP=lightVP*object.model;
            vkCmdPushConstants(command,shadowPipelineLayout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(lightMVP),&lightMVP);
            drawObject(object);
        }
        vkCmdEndRenderPass(command);
        // ShadowMap render pass 的 outgoing dependency 保证写入对片元采样可见。
        std::array<VkClearValue,2> clears{};
        clears[0].color={{0.06f,0.10f,0.16f,1}}; clears[1].depthStencil={1,0};
        pass.renderPass=renderPass; pass.framebuffer=framebuffers[imageIndex];
        pass.renderArea.extent=extent;
        pass.clearValueCount=static_cast<uint32_t>(clears.size()); pass.pClearValues=clears.data();
        vkCmdBeginRenderPass(command,&pass,VK_SUBPASS_CONTENTS_INLINE);
        viewportFor(extent.width,extent.height);
        // 天空不写深度。随后场景覆盖天空，表面 shader 将雾积分截断在可见表面。
        vkCmdBindPipeline(command,VK_PIPELINE_BIND_POINT_GRAPHICS,skyPipeline);
        vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_GRAPHICS,skyPipelineLayout,0,1,&descriptorSet,0,nullptr);
        vkCmdDraw(command,3,1,0,0);
        const ave_lite::PipelineBinding binding(pipeline,pipelineLayout);
        binding.bind(command);
        vkCmdBindDescriptorSets(command,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&descriptorSet,0,nullptr);
        for (const auto& object : scene->objects) {
            const Transform transform{vp*object.model,object.model};
            binding.push_constant(command,transform);
            drawObject(object);
        }
        vkCmdEndRenderPass(command);
        check(vkEndCommandBuffer(command),"end command buffer");
    }

    bool drawFrame() {
        check(vkWaitForFences(device, 1, &frameFence, VK_TRUE, UINT64_MAX), "wait for frame fence");
        uint32_t index = 0;
        const VkResult acquired = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX,
                                                        imageAvailable, VK_NULL_HANDLE, &index);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR) { recreateSwapchain(); return false; }
        if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) check(acquired, "acquire image");
        recordCommands(index);
        // 只有确认会提交新工作后才 reset fence，避免 out-of-date 分支死锁。
        check(vkResetFences(device, 1, &frameFence), "reset frame fence");
        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &imageAvailable;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &command;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &renderFinished[index];
        check(vkQueueSubmit(queue, 1, &submit, frameFence), "submit frame");
        VkPresentInfoKHR present{};
        present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &renderFinished[index];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain;
        present.pImageIndices = &index;
        const VkResult result = vkQueuePresentKHR(queue, &present);
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR && result != VK_ERROR_OUT_OF_DATE_KHR)
            check(result, "present frame");
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR ||
            acquired == VK_SUBOPTIMAL_KHR || resized) recreateSwapchain();
        return true;
    }

    void recreateSwapchain() {
        int width = 0, height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        while (width == 0 || height == 0) {
            if (glfwWindowShouldClose(window)) return;
            glfwWaitEvents();
            glfwGetFramebufferSize(window, &width, &height);
        }
        check(vkDeviceWaitIdle(device), "wait before swapchain recreation");
        destroySwapchainResources();
        createSwapchainResources();
        resized = false;
    }

    void destroySwapchainResources() {
        if (shadowPipeline) vkDestroyPipeline(device,shadowPipeline,nullptr);
        if (skyPipeline) vkDestroyPipeline(device,skyPipeline,nullptr);
        if (shadowPipelineLayout) vkDestroyPipelineLayout(device,shadowPipelineLayout,nullptr);
        if (skyPipelineLayout) vkDestroyPipelineLayout(device,skyPipelineLayout,nullptr);
        shadowPipeline=VK_NULL_HANDLE; skyPipeline=VK_NULL_HANDLE;
        shadowPipelineLayout=VK_NULL_HANDLE; skyPipelineLayout=VK_NULL_HANDLE;
        if (descriptorPool) vkDestroyDescriptorPool(device,descriptorPool,nullptr);
        if (descriptorLayout) vkDestroyDescriptorSetLayout(device,descriptorLayout,nullptr);
        descriptorPool=VK_NULL_HANDLE; descriptorLayout=VK_NULL_HANDLE; descriptorSet=VK_NULL_HANDLE;
        frameUniform.reset();
        shadow.reset();
        for (auto framebuffer : framebuffers) if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr);
        framebuffers.clear();
        if (depthView) vkDestroyImageView(device, depthView, nullptr);
        if (depthImage) vkDestroyImage(device, depthImage, nullptr);
        if (depthMemory) vkFreeMemory(device, depthMemory, nullptr);
        depthView = VK_NULL_HANDLE;
        depthImage = VK_NULL_HANDLE;
        depthMemory = VK_NULL_HANDLE;
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
        if (pipelineLayout) vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        pipelineLayout = VK_NULL_HANDLE;
        if (renderPass) vkDestroyRenderPass(device, renderPass, nullptr);
        renderPass = VK_NULL_HANDLE;
        for (auto view : views) if (view) vkDestroyImageView(device, view, nullptr);
        views.clear();
        for (auto semaphore : renderFinished) if (semaphore) vkDestroySemaphore(device, semaphore, nullptr);
        renderFinished.clear();
        if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
        images.clear();
    }

    void cleanup() {
        if (device) {
            vkDeviceWaitIdle(device);
            destroySwapchainResources();
            indexBuffer.reset();
            vertexBuffer.reset();
            if (frameFence) vkDestroyFence(device, frameFence, nullptr);
            if (imageAvailable) vkDestroySemaphore(device, imageAvailable, nullptr);
            if (commandPool) vkDestroyCommandPool(device, commandPool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
        if (messenger) {
            auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroy) destroy(instance, messenger, nullptr);
        }
        if (instance) vkDestroyInstance(instance, nullptr);
        if (window) glfwDestroyWindow(window);
        if (glfwInitialized) glfwTerminate();
    }
};
} // namespace

namespace learn {
Renderer::Renderer() : impl(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;
void Renderer::run(const Scene& scene, const CameraPath& path, uint64_t frameLimit) {
    impl->run(scene, path, frameLimit);
}
}
