// Intentional mistakes for static analysis only. Do not run.
#include <vulkan/vulkan.h>

void inspectFences(VkDevice device, VkFence* output) {
    VkFenceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; // Error: wrong sType
    vkCreateFence(device, &info, nullptr, output);

    info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkFence localFence = VK_NULL_HANDLE; // Warning: no release on success
    vkCreateFence(device, &info, nullptr, &localFence);
}
