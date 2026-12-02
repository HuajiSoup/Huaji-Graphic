#pragma once
#include <vulkan/vulkan.h>
#include <cstring>
#include <stdexcept>
#include <string>

namespace learn {
// 学习版缓冲所有者：销毁 VkBuffer 后释放绑定内存，禁止复制句柄。
// 上传/更新/reset 前由 Renderer 保证 GPU 已完成使用。
class Buffer {
public:
    ~Buffer() { reset(); }
    Buffer() = default;
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    VkBuffer get() const { return buffer; }
    void write(const void* data, VkDeviceSize size) {
        if (!buffer || !data || size == 0 || size > capacity)
            throw std::runtime_error("Invalid buffer update");
        void* mapped = nullptr;
        check(vkMapMemory(device, memory, 0, size, 0, &mapped));
        std::memcpy(mapped, data, static_cast<size_t>(size));
        vkUnmapMemory(device, memory);
    }
    void reset() noexcept {
        if (buffer) vkDestroyBuffer(device, buffer, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        buffer = VK_NULL_HANDLE; memory = VK_NULL_HANDLE;
        device = VK_NULL_HANDLE;
        capacity = 0;
    }
    void upload(VkPhysicalDevice physical, VkDevice owner, const void* data,
                VkDeviceSize size, VkBufferUsageFlags usage) {
        if (buffer || !data || size == 0) throw std::runtime_error("Invalid buffer upload");
        device = owner;
        try {
            VkBufferCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            info.size = size; info.usage = usage;
            info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device, &info, nullptr, &buffer));
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, buffer, &requirements);
            VkPhysicalDeviceMemoryProperties properties{};
            vkGetPhysicalDeviceMemoryProperties(physical, &properties);
            constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            uint32_t type = 0;
            for (; type < properties.memoryTypeCount; ++type)
                if ((requirements.memoryTypeBits & (1u << type)) &&
                    (properties.memoryTypes[type].propertyFlags & flags) == flags) break;
            if (type == properties.memoryTypeCount) throw std::runtime_error("No host coherent buffer memory");
            VkMemoryAllocateInfo allocate{};
            allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = type;
            check(vkAllocateMemory(device, &allocate, nullptr, &memory));
            check(vkBindBufferMemory(device, buffer, memory, 0));
            capacity = size;
            write(data, size);
        } catch (...) { reset(); throw; }
    }
private:
    static void check(VkResult result) {
        if (result != VK_SUCCESS) throw std::runtime_error("Vulkan buffer operation failed: " + std::to_string(result));
    }
    VkDevice device = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize capacity = 0;
};
}
