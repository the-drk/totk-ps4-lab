// The kit exposes the loader at its C ABI. Load device commands after create.
extern void *ps4kit_vk_get_instance_proc_addr(void);

#define LAB_VK_INSTANCE(X) \
    X(vkCreateDevice) \
    X(vkDestroyInstance) \
    X(vkEnumerateDeviceExtensionProperties) \
    X(vkEnumeratePhysicalDevices) \
    X(vkGetDeviceProcAddr) \
    X(vkGetPhysicalDeviceFeatures) \
    X(vkGetPhysicalDeviceFormatProperties) \
    X(vkGetPhysicalDeviceImageFormatProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceProperties2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties)

#define LAB_VK_DEVICE(X) \
    X(vkAllocateCommandBuffers) \
    X(vkAllocateDescriptorSets) \
    X(vkAllocateMemory) \
    X(vkBeginCommandBuffer) \
    X(vkBindBufferMemory) \
    X(vkBindImageMemory) \
    X(vkCmdBeginRenderPass) \
    X(vkCmdBindPipeline) \
    X(vkCmdBindDescriptorSets) \
    X(vkCmdCopyBuffer) \
    X(vkCmdCopyBufferToImage) \
    X(vkCmdCopyImageToBuffer) \
    X(vkCmdDraw) \
    X(vkCmdDispatch) \
    X(vkCmdEndRenderPass) \
    X(vkCmdPipelineBarrier) \
    X(vkCmdPushConstants) \
    X(vkCmdResetQueryPool) \
    X(vkCmdSetScissor) \
    X(vkCmdWriteTimestamp) \
    X(vkCreateBuffer) \
    X(vkCreateCommandPool) \
    X(vkCreateComputePipelines) \
    X(vkCreateDescriptorPool) \
    X(vkCreateDescriptorSetLayout) \
    X(vkCreateFence) \
    X(vkCreateFramebuffer) \
    X(vkCreateGraphicsPipelines) \
    X(vkCreateImage) \
    X(vkCreateImageView) \
    X(vkCreatePipelineLayout) \
    X(vkCreateQueryPool) \
    X(vkCreateRenderPass) \
    X(vkCreateSampler) \
    X(vkCreateSemaphore) \
    X(vkCreateShaderModule) \
    X(vkDestroyBuffer) \
    X(vkDestroyCommandPool) \
    X(vkDestroyDescriptorPool) \
    X(vkDestroyDescriptorSetLayout) \
    X(vkDestroyDevice) \
    X(vkDestroyFence) \
    X(vkDestroyFramebuffer) \
    X(vkDestroyImage) \
    X(vkDestroyImageView) \
    X(vkDestroyPipeline) \
    X(vkDestroyPipelineLayout) \
    X(vkDestroyQueryPool) \
    X(vkDestroyRenderPass) \
    X(vkDestroySampler) \
    X(vkDestroySemaphore) \
    X(vkDestroyShaderModule) \
    X(vkEndCommandBuffer) \
    X(vkFreeMemory) \
    X(vkFlushMappedMemoryRanges) \
    X(vkGetBufferMemoryRequirements) \
    X(vkGetDeviceQueue) \
    X(vkGetImageMemoryRequirements) \
    X(vkGetQueryPoolResults) \
    X(vkInvalidateMappedMemoryRanges) \
    X(vkMapMemory) \
    X(vkQueueSubmit) \
    X(vkResetCommandBuffer) \
    X(vkResetFences) \
    X(vkUnmapMemory) \
    X(vkUpdateDescriptorSets) \
    X(vkWaitForFences)

#define DECLARE(proc) static PFN_##proc proc;
DECLARE(vkCreateInstance)
LAB_VK_INSTANCE(DECLARE)
LAB_VK_DEVICE(DECLARE)
#ifdef LAB_HOST_PIPELINE_CACHE
#define LAB_VK_CACHE(X) X(vkCreatePipelineCache) X(vkGetPipelineCacheData) X(vkDestroyPipelineCache)
LAB_VK_CACHE(DECLARE)
#endif
#undef DECLARE

static PFN_vkGetInstanceProcAddr kit_get_instance_proc_addr(void) {
    return (PFN_vkGetInstanceProcAddr)ps4kit_vk_get_instance_proc_addr();
}

static void kit_load_global(void) {
    PFN_vkGetInstanceProcAddr load = kit_get_instance_proc_addr();
    REQUIRE(load);
    vkCreateInstance = (PFN_vkCreateInstance)load(VK_NULL_HANDLE, "vkCreateInstance");
    REQUIRE(vkCreateInstance);
}

static void kit_load_instance(VkInstance instance) {
    PFN_vkGetInstanceProcAddr load = kit_get_instance_proc_addr();
#define LOAD(proc) proc = (PFN_##proc)load(instance, #proc); REQUIRE(proc);
    LAB_VK_INSTANCE(LOAD)
#undef LOAD
}

static void kit_load_device(VkDevice device) {
#define LOAD(proc) proc = (PFN_##proc)vkGetDeviceProcAddr(device, #proc); REQUIRE(proc);
    LAB_VK_DEVICE(LOAD)
#ifdef LAB_HOST_PIPELINE_CACHE
    LAB_VK_CACHE(LOAD)
#undef LAB_VK_CACHE
#endif
#undef LOAD
}

#undef LAB_VK_INSTANCE
#undef LAB_VK_DEVICE
