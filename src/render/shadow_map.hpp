#pragma once
#include <vulkan/vulkan.h>
#include <array>
#include <stdexcept>
#include <string>

namespace learn {
// 光源深度图。单在途帧：Renderer 等待 fence 后才允许下一帧写入。
class ShadowMap {
public:
    static constexpr uint32_t resolution = 1024;
    ShadowMap() = default;
    ~ShadowMap() { reset(); }
    ShadowMap(const ShadowMap&) = delete;
    ShadowMap& operator=(const ShadowMap&) = delete;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;

    void create(VkPhysicalDevice physical, VkDevice owner) {
        device = owner;
        VkFormat format = VK_FORMAT_UNDEFINED;
        constexpr auto required = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        for (auto candidate : {VK_FORMAT_D32_SFLOAT,VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physical,candidate,&properties);
            if ((properties.optimalTilingFeatures & required) == required) { format=candidate; break; }
        }
        if (format == VK_FORMAT_UNDEFINED) throw std::runtime_error("No sampleable shadow depth format");
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent = {resolution,resolution,1};
        imageInfo.mipLevels = 1; imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device,&imageInfo,nullptr,&image));
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device,image,&requirements);
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical,&properties);
        uint32_t type=0;
        for (;type<properties.memoryTypeCount;++type)
            if ((requirements.memoryTypeBits & (1u<<type)) &&
                (properties.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) break;
        if (type==properties.memoryTypeCount) throw std::runtime_error("No shadow image memory");
        VkMemoryAllocateInfo allocate{};
        allocate.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate.allocationSize=requirements.size; allocate.memoryTypeIndex=type;
        check(vkAllocateMemory(device,&allocate,nullptr,&memory));
        check(vkBindImageMemory(device,image,memory,0));
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image=image; viewInfo.viewType=VK_IMAGE_VIEW_TYPE_2D; viewInfo.format=format;
        viewInfo.subresourceRange={VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};
        check(vkCreateImageView(device,&viewInfo,nullptr,&view));
        VkSamplerCreateInfo sample{};
        sample.sType=VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sample.magFilter=sample.minFilter=VK_FILTER_NEAREST;
        sample.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sample.addressModeU=sample.addressModeV=sample.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sample.borderColor=VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        check(vkCreateSampler(device,&sample,nullptr,&sampler));

        VkAttachmentDescription depth{};
        depth.format=format; depth.samples=VK_SAMPLE_COUNT_1_BIT;
        depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR; depth.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        depth.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        depth.finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        VkAttachmentReference reference{0,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.pDepthStencilAttachment=&reference;
        std::array<VkSubpassDependency,2> dependencies{};
        // 上一帧采样结束后才能覆盖；写入的深度随后供主 pass 片元采样。
        dependencies[0].srcSubpass=VK_SUBPASS_EXTERNAL; dependencies[0].dstSubpass=0;
        dependencies[0].srcStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[0].dstStageMask=VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependencies[0].srcAccessMask=VK_ACCESS_SHADER_READ_BIT;
        dependencies[0].dstAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].srcSubpass=0; dependencies[1].dstSubpass=VK_SUBPASS_EXTERNAL;
        dependencies[1].srcStageMask=VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependencies[1].dstStageMask=VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[1].srcAccessMask=VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo passInfo{};
        passInfo.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        passInfo.attachmentCount=1; passInfo.pAttachments=&depth;
        passInfo.subpassCount=1; passInfo.pSubpasses=&subpass;
        passInfo.dependencyCount=static_cast<uint32_t>(dependencies.size()); passInfo.pDependencies=dependencies.data();
        check(vkCreateRenderPass(device,&passInfo,nullptr,&pass));
        VkFramebufferCreateInfo fb{};
        fb.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass=pass; fb.attachmentCount=1; fb.pAttachments=&view;
        fb.width=fb.height=resolution; fb.layers=1;
        check(vkCreateFramebuffer(device,&fb,nullptr,&framebuffer));
    }
    void reset() noexcept {
        if (framebuffer) vkDestroyFramebuffer(device,framebuffer,nullptr);
        if (pass) vkDestroyRenderPass(device,pass,nullptr);
        if (sampler) vkDestroySampler(device,sampler,nullptr);
        if (view) vkDestroyImageView(device,view,nullptr);
        if (image) vkDestroyImage(device,image,nullptr);
        if (memory) vkFreeMemory(device,memory,nullptr);
        framebuffer=VK_NULL_HANDLE; pass=VK_NULL_HANDLE; sampler=VK_NULL_HANDLE;
        view=VK_NULL_HANDLE; image=VK_NULL_HANDLE; memory=VK_NULL_HANDLE; device=VK_NULL_HANDLE;
    }
private:
    static void check(VkResult result) {
        if (result!=VK_SUCCESS) throw std::runtime_error("Shadow resource creation failed: "+std::to_string(result));
    }
    VkDevice device=VK_NULL_HANDLE;
    VkImage image=VK_NULL_HANDLE;
    VkDeviceMemory memory=VK_NULL_HANDLE;
};
}
