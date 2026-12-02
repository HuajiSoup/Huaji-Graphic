#pragma once
// Adapted from UnlimitedLife-Linux/include/AVE/render/pipeline.h (Pipeline::
// bind/push_constant). Copyright notice and MIT license: see LICENSE here.
// Removed alib5, reflection, shared ownership and descriptor support.
// This is a non-owning recording helper; renderer owns the pipeline/layout.
#include <vulkan/vulkan.h>
#include <memory>
#include <type_traits>

namespace learn::ave_lite {
class PipelineBinding {
public:
    PipelineBinding(VkPipeline pipeline, VkPipelineLayout layout)
        : pipeline(pipeline), layout(layout) {}
    void bind(VkCommandBuffer command) const {
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    }
    template<class T>
    void push_constant(VkCommandBuffer command, const T& data) const {
        static_assert(std::is_trivially_copyable_v<T>, "Push data must be plain bytes");
        static_assert(sizeof(T) <= 128 && sizeof(T)%4 == 0, "Learning pipeline push range");
        vkCmdPushConstants(command, layout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           static_cast<uint32_t>(sizeof(T)), std::addressof(data));
    }
private:
    VkPipeline pipeline;
    VkPipelineLayout layout;
};
}
