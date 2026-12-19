// Intentional mistakes for static analysis only. Do not run.
#include <vulkan/vulkan.h>

void invalidFence(VkDevice device, VkFence* output) {
    VkFenceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO; // Error: wrong sType
    info.flags = 0x80u; // Error: unsupported fence flag
    vkCreateFence(device, &info, nullptr, output);
}

void missingCreateInfo(VkDevice device, VkFence* output) {
    vkCreateFence(device, nullptr, nullptr, output); // Error: null pCreateInfo
}

void missingBarrierArray(VkCommandBuffer cmd) {
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = nullptr; // Error: nonzero count requires an array
    vkCmdPipelineBarrier2(cmd, &dep);
}
