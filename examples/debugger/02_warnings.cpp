// Intentional mistakes for static analysis only. Do not run.
#include <vulkan/vulkan.h>

void missingRelease(VkDevice device) {
    VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore semaphore = VK_NULL_HANDLE; // Warning: handle stays local
    if (vkCreateSemaphore(device, &info, nullptr, &semaphore) != VK_SUCCESS) return;
}

void repeatedDestroy(VkDevice device) {
    VkFenceCreateInfo info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    if (vkCreateFence(device, &info, nullptr, &fence) != VK_SUCCESS) return;

    vkDestroyFence(device, fence, nullptr);
    vkDestroyFence(device, fence, nullptr); // Warning: repeated destroy
}
