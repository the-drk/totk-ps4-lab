// Exercise the kit loader ABI with a hosted Vulkan implementation.
#include <vulkan/vulkan.h>

void *ps4kit_vk_get_instance_proc_addr(void) {
    return (void *)vkGetInstanceProcAddr;
}
