// Swapchain presentation and present-timing probe.
// PS4: VK_KHR_swapchain on VideoOut through ps4-kit's ps4_vk_wsi.h.
// Hosted: VK_EXT_headless_surface and VK_KHR_swapchain through a standard loader.
#define _POSIX_C_SOURCE 200809L
#define VK_NO_PROTOTYPES
#include "probe_log.h"
#include <vulkan/vulkan.h>
#ifdef LAB_KIT_VULKAN
#include "ps4_vk_wsi.h"
#include "ps4_kit.h"
#else
extern "C" PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance, const char*);
#endif
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>
#include "present_counters.h"

#define REQUIRE(expr) do { if (!(expr)) { \
    lab_probe_fprintf(stderr, "present probe line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (0)
#define VK_CHECK(expr) do { VkResult result_ = (expr); if (result_ != VK_SUCCESS) { \
    lab_probe_fprintf(stderr, "%s returned %d\n", #expr, result_); std::exit(1); \
} } while (0)

enum {
    FRAMES_IN_FLIGHT = 3,
    SCREEN_WIDTH = 1920,
    SCREEN_HEIGHT = 1080,
    MAX_INTERVALS = 262144,
    REPORT_INTERVAL_NS = 10000000000,
    TRACE_SIZE = 8,
    VALIDATION_FRAMES = 6,
    COLOR_BYTES = 4,
};

static const float kClearColors[6][4] = {
    {1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1},
    {1, 1, 0, 1}, {0, 1, 1, 1}, {1, 0, 1, 1},
};

#define PROBE_INSTANCE_FUNCS(X) \
    X(vkCreateInstance) \
    X(vkDestroyInstance) \
    X(vkEnumeratePhysicalDevices) \
    X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkCreateHeadlessSurfaceEXT) \
    X(vkDestroySurfaceKHR) \
    X(vkCreateDevice) \
    X(vkGetDeviceProcAddr)

#define PROBE_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) \
    X(vkGetDeviceQueue) \
    X(vkCreateSwapchainKHR) \
    X(vkDestroySwapchainKHR) \
    X(vkGetSwapchainImagesKHR) \
    X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR) \
    X(vkCreateImageView) \
    X(vkDestroyImageView) \
    X(vkCreateRenderPass) \
    X(vkDestroyRenderPass) \
    X(vkCreateFramebuffer) \
    X(vkDestroyFramebuffer) \
    X(vkCreateCommandPool) \
    X(vkDestroyCommandPool) \
    X(vkAllocateCommandBuffers) \
    X(vkResetCommandPool) \
    X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) \
    X(vkCmdBeginRenderPass) \
    X(vkCmdEndRenderPass) \
    X(vkCmdResetQueryPool) \
    X(vkCmdWriteTimestamp) \
    X(vkCreateQueryPool) \
    X(vkDestroyQueryPool) \
    X(vkGetQueryPoolResults) \
    X(vkCreateFence) \
    X(vkDestroyFence) \
    X(vkWaitForFences) \
    X(vkResetFences) \
    X(vkCreateSemaphore) \
    X(vkDestroySemaphore) \
    X(vkCreateBuffer) \
    X(vkDestroyBuffer) \
    X(vkGetBufferMemoryRequirements) \
    X(vkAllocateMemory) \
    X(vkFreeMemory) \
    X(vkBindBufferMemory) \
    X(vkMapMemory) \
    X(vkUnmapMemory) \
    X(vkInvalidateMappedMemoryRanges) \
    X(vkCmdCopyImageToBuffer) \
    X(vkCmdPipelineBarrier) \
    X(vkQueueSubmit) \
    X(vkDeviceWaitIdle)

#define DECLARE(name) static PFN_##name name;
PROBE_INSTANCE_FUNCS(DECLARE)
PROBE_DEVICE_FUNCS(DECLARE)
#undef DECLARE

struct PhaseStats {
    uint64_t count;
    uint64_t total_ns;
    uint64_t max_ns;
};

static void add(PhaseStats *stats, uint64_t ns) {
    ++stats->count;
    stats->total_ns += ns;
    if (ns > stats->max_ns) stats->max_ns = ns;
}

static double mean_us(const PhaseStats &stats) {
    return stats.count ? (double)stats.total_ns / (double)stats.count / 1000.0 : 0.0;
}

static uint64_t now_ns() {
    struct timespec time;
    REQUIRE(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

static void expected_color(VkFormat format, unsigned index, uint8_t out[4]) {
    const float *color = kClearColors[index % 6];
    uint8_t rgba[COLOR_BYTES] = {
        (uint8_t)(color[0] * 255.0f), (uint8_t)(color[1] * 255.0f),
        (uint8_t)(color[2] * 255.0f), (uint8_t)(color[3] * 255.0f),
    };
    if (format == VK_FORMAT_B8G8R8A8_UNORM) {
        out[0] = rgba[2];
        out[1] = rgba[1];
        out[2] = rgba[0];
        out[3] = rgba[3];
    } else {
        std::memcpy(out, rgba, sizeof(rgba));
    }
}

static size_t heap_used_mib(int *overflow_heaps) {
#ifdef LAB_KIT_VULKAN
    return ps4_heap_in_use_mib(overflow_heaps);
#else
    (void)overflow_heaps;
    FILE *file = std::fopen("/proc/self/statm", "r");
    if (!file) return 0;
    unsigned long pages = 0, resident = 0;
    int matched = std::fscanf(file, "%lu %lu", &pages, &resident);
    std::fclose(file);
    if (matched != 2) return 0;
    long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? (size_t)resident * (size_t)page / (1024u * 1024u) : 0;
#endif
}

struct FrameSlot {
    VkCommandPool pool;
    VkCommandBuffer command;
    VkFence fence;
    VkSemaphore acquired;
    VkSemaphore rendered;
    VkBuffer readback;
    VkDeviceMemory readback_memory;
    uint8_t *readback_pixels;
    uint8_t expected_color[COLOR_BYTES];
    uint64_t validation_frame;
    int validate;
    int in_flight;
};

struct Presenter {
    VkDevice device;
    VkQueue queue;
    VkSwapchainKHR swapchain;
    VkFormat format;
    VkExtent2D extent;
    uint32_t image_count;
    VkImage *images;
    VkImageView *views;
    VkFramebuffer *framebuffers;
    VkRenderPass pass;
    VkQueryPool timestamps;
    uint64_t timestamp_mask;
    double timestamp_period_ns;
    FrameSlot slots[FRAMES_IN_FLIGHT];
};

static double parse_duration(int argc, char **argv) {
#ifdef LAB_KIT_VULKAN
    const double fallback = 1800.0;
#else
    const double fallback = 2.0;
#endif
    if (argc < 2) return fallback;
    char *end = nullptr;
    double value = std::strtod(argv[1], &end);
    REQUIRE(end && *end == '\0' && value >= 0.1 && value <= 14400.0);
    return value;
}

static PFN_vkGetInstanceProcAddr get_instance_proc_addr() {
#ifdef LAB_KIT_VULKAN
    PFN_vkGetInstanceProcAddr load = ps4kit::vk_get_instance_proc_addr_fn();
#else
    PFN_vkGetInstanceProcAddr load = (PFN_vkGetInstanceProcAddr)vkGetInstanceProcAddr;
#endif
    REQUIRE(load);
    return load;
}

static void load_instance(PFN_vkGetInstanceProcAddr load, VkInstance instance) {
#define LOAD(name) name = (PFN_##name)load(instance, #name); REQUIRE(name);
    PROBE_INSTANCE_FUNCS(LOAD)
#undef LOAD
}

static void load_device(VkDevice device) {
#define LOAD(name) name = (PFN_##name)vkGetDeviceProcAddr(device, #name); REQUIRE(name);
    PROBE_DEVICE_FUNCS(LOAD)
#undef LOAD
}

static void create_swapchain(Presenter *p, VkPhysicalDevice physical, VkSurfaceKHR surface) {
    VkSurfaceCapabilitiesKHR caps{};
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps));
    uint32_t count = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, nullptr));
    REQUIRE(count);
    VkSurfaceFormatKHR *formats = (VkSurfaceFormatKHR *)std::calloc(count, sizeof(*formats));
    REQUIRE(formats);
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, formats));
    VkSurfaceFormatKHR chosen = formats[0];
    for (uint32_t i = 0; i < count; ++i) {
        if (formats[i].format == VK_FORMAT_R8G8B8A8_UNORM ||
            formats[i].format == VK_FORMAT_B8G8R8A8_UNORM) {
            chosen = formats[i];
            break;
        }
    }
    std::free(formats);
    REQUIRE(chosen.format == VK_FORMAT_R8G8B8A8_UNORM ||
        chosen.format == VK_FORMAT_B8G8R8A8_UNORM);
    REQUIRE(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    p->format = chosen.format;
    if (caps.currentExtent.width != UINT32_MAX) {
        p->extent = caps.currentExtent;
    } else {
        p->extent.width = SCREEN_WIDTH;
        p->extent.height = SCREEN_HEIGHT;
        p->extent.width = std::max(caps.minImageExtent.width,
            std::min(caps.maxImageExtent.width, p->extent.width));
        p->extent.height = std::max(caps.minImageExtent.height,
            std::min(caps.maxImageExtent.height, p->extent.height));
    }
    p->image_count = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount && p->image_count > caps.maxImageCount)
        p->image_count = caps.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha)) {
        REQUIRE(caps.supportedCompositeAlpha);
        alpha = (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha & -caps.supportedCompositeAlpha);
    }
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface;
    info.minImageCount = p->image_count;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = p->extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    VK_CHECK(vkCreateSwapchainKHR(p->device, &info, nullptr, &p->swapchain));
    uint32_t images = 0;
    VK_CHECK(vkGetSwapchainImagesKHR(p->device, p->swapchain, &images, nullptr));
    REQUIRE(images);
    VkImage *handles = (VkImage *)std::calloc(images, sizeof(*handles));
    REQUIRE(handles);
    VK_CHECK(vkGetSwapchainImagesKHR(p->device, p->swapchain, &images, handles));
    p->images = handles;
    p->image_count = images;
    p->views = (VkImageView *)std::calloc(images, sizeof(*p->views));
    p->framebuffers = (VkFramebuffer *)std::calloc(images, sizeof(*p->framebuffers));
    REQUIRE(p->views && p->framebuffers);

    VkAttachmentDescription color{};
    color.format = chosen.format;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference reference{};
    reference.attachment = 0;
    reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &reference;
    VkRenderPassCreateInfo pass_info{};
    pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    pass_info.attachmentCount = 1;
    pass_info.pAttachments = &color;
    pass_info.subpassCount = 1;
    pass_info.pSubpasses = &subpass;
    VK_CHECK(vkCreateRenderPass(p->device, &pass_info, nullptr, &p->pass));

    for (uint32_t i = 0; i < images; ++i) {
        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = handles[i];
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = chosen.format;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.layerCount = 1;
        VK_CHECK(vkCreateImageView(p->device, &view_info, nullptr, &p->views[i]));
        VkFramebufferCreateInfo framebuffer_info{};
        framebuffer_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer_info.renderPass = p->pass;
        framebuffer_info.attachmentCount = 1;
        framebuffer_info.pAttachments = &p->views[i];
        framebuffer_info.width = p->extent.width;
        framebuffer_info.height = p->extent.height;
        framebuffer_info.layers = 1;
        VK_CHECK(vkCreateFramebuffer(p->device, &framebuffer_info, nullptr, &p->framebuffers[i]));
    }
}

static void read_gpu_time(const Presenter *p, unsigned index, uint64_t *gpu_ns) {
    *gpu_ns = 0;
    if (!p->timestamps) return;
    uint64_t ticks[2];
    VkResult result = vkGetQueryPoolResults(p->device, p->timestamps, index * 2, 2,
        sizeof(ticks), ticks, sizeof(*ticks), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
    if (result != VK_SUCCESS) return;
    uint64_t ticks_delta = (ticks[1] - ticks[0]) & p->timestamp_mask;
    *gpu_ns = (uint64_t)((double)ticks_delta * p->timestamp_period_ns);
}

static void create_readback(Presenter *p, const VkPhysicalDeviceMemoryProperties &memory,
    FrameSlot *slot) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = COLOR_BYTES;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VK_CHECK(vkCreateBuffer(p->device, &info, nullptr, &slot->readback));
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(p->device, slot->readback, &requirements);
    uint32_t type = 0;
    while (type < memory.memoryTypeCount &&
        !((requirements.memoryTypeBits & (UINT32_C(1) << type)) &&
          (memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)))
        ++type;
    REQUIRE(type < memory.memoryTypeCount);
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = type;
    VK_CHECK(vkAllocateMemory(p->device, &allocation, nullptr, &slot->readback_memory));
    VK_CHECK(vkBindBufferMemory(p->device, slot->readback, slot->readback_memory, 0));
    void *mapped = nullptr;
    VK_CHECK(vkMapMemory(p->device, slot->readback_memory, 0, VK_WHOLE_SIZE, 0, &mapped));
    slot->readback_pixels = (uint8_t *)mapped;
}

static void record_color_readback(VkCommandBuffer command, VkImage image, VkBuffer readback) {
    VkImageMemoryBarrier to_source{};
    to_source.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_source.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_source.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_source.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    to_source.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_source.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_source.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_source.image = image;
    to_source.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_source);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {1, 1, 1};
    vkCmdCopyImageToBuffer(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        readback, 1, &region);
    VkMemoryBarrier host{};
    host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &host, 0, nullptr, 0, nullptr);
    VkImageMemoryBarrier to_present = to_source;
    to_present.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_present.dstAccessMask = 0;
    to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_present);
}

static int verify_readback(Presenter *p, const FrameSlot *slot) {
    VkMappedMemoryRange range{};
    range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    range.memory = slot->readback_memory;
    range.offset = 0;
    range.size = VK_WHOLE_SIZE;
    VK_CHECK(vkInvalidateMappedMemoryRanges(p->device, 1, &range));
    if (std::memcmp(slot->readback_pixels, slot->expected_color, COLOR_BYTES) == 0) return 1;
    const uint8_t *got = slot->readback_pixels;
    const uint8_t *want = slot->expected_color;
    lab_probe_fprintf(stderr, "present frame %llu color mismatch: expected %u,%u,%u,%u got %u,%u,%u,%u\n",
        (unsigned long long)slot->validation_frame, want[0], want[1], want[2], want[3],
        got[0], got[1], got[2], got[3]);
    return 0;
}

int main(int argc, char **argv) {
    lab_probe_log_start("vulkan-present.log");
    lab_probe_puts("present_stage=open_video");
    const double duration_s = parse_duration(argc, argv);
#ifdef LAB_KIT_VULKAN
    REQUIRE(ps4kit::video_out_open());
    const uint64_t flips_start = ps4kit::flip_count();
#endif
    PFN_vkGetInstanceProcAddr gipa = get_instance_proc_addr();
    vkCreateInstance = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    REQUIRE(vkCreateInstance);
    const char *extensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME,
    };
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Asset-free present probe";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo instance_info{};
    instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instance_info.pApplicationInfo = &app;
    instance_info.enabledExtensionCount = 2;
    instance_info.ppEnabledExtensionNames = extensions;
    VkInstance instance = VK_NULL_HANDLE;
    VK_CHECK(vkCreateInstance(&instance_info, nullptr, &instance));
    load_instance(gipa, instance);

    uint32_t device_count = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &device_count, nullptr));
    REQUIRE(device_count);
    VkPhysicalDevice *devices = (VkPhysicalDevice *)std::calloc(device_count, sizeof(*devices));
    REQUIRE(devices);
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &device_count, devices));
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    uint32_t family = UINT32_MAX, timestamp_bits = 0;
    VkHeadlessSurfaceCreateInfoEXT surface_info{};
    surface_info.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VK_CHECK(vkCreateHeadlessSurfaceEXT(instance, &surface_info, nullptr, &surface));
    for (uint32_t i = 0; i < device_count && !physical; ++i) {
        uint32_t families = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &families, nullptr);
        VkQueueFamilyProperties *queues = (VkQueueFamilyProperties *)std::calloc(families, sizeof(*queues));
        REQUIRE(queues);
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &families, queues);
        for (uint32_t j = 0; j < families; ++j) {
            VkBool32 supported = VK_FALSE;
            if (!queues[j].queueCount || !(queues[j].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            if (vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], j, surface, &supported) != VK_SUCCESS ||
                !supported) continue;
            physical = devices[i];
            family = j;
            timestamp_bits = queues[j].timestampValidBits;
            vkGetPhysicalDeviceProperties(physical, &props);
            break;
        }
        std::free(queues);
    }
    std::free(devices);
    REQUIRE(physical && family != UINT32_MAX);
    Presenter presenter{};
    if (timestamp_bits >= 64) presenter.timestamp_mask = UINT64_MAX;
    else if (timestamp_bits) presenter.timestamp_mask = (UINT64_C(1) << timestamp_bits) - 1;
    presenter.timestamp_period_ns = props.limits.timestampPeriod;

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    const char *device_extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo device_info{};
    device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_info.queueCreateInfoCount = 1;
    device_info.pQueueCreateInfos = &queue_info;
    device_info.enabledExtensionCount = 1;
    device_info.ppEnabledExtensionNames = device_extensions;
    VK_CHECK(vkCreateDevice(physical, &device_info, nullptr, &presenter.device));
    load_device(presenter.device);
    vkGetDeviceQueue(presenter.device, family, 0, &presenter.queue);
    create_swapchain(&presenter, physical, surface);
    VkPhysicalDeviceMemoryProperties memory_properties{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory_properties);
    if (presenter.timestamp_mask) {
        VkQueryPoolCreateInfo query_info{};
        query_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        query_info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query_info.queryCount = FRAMES_IN_FLIGHT * 2;
        VK_CHECK(vkCreateQueryPool(presenter.device, &query_info, nullptr, &presenter.timestamps));
    }
    for (unsigned i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        FrameSlot *slot = &presenter.slots[i];
        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool_info.queueFamilyIndex = family;
        VK_CHECK(vkCreateCommandPool(presenter.device, &pool_info, nullptr, &slot->pool));
        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = slot->pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(presenter.device, &allocate_info, &slot->command));
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VK_CHECK(vkCreateFence(presenter.device, &fence_info, nullptr, &slot->fence));
        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VK_CHECK(vkCreateSemaphore(presenter.device, &semaphore_info, nullptr, &slot->acquired));
        VK_CHECK(vkCreateSemaphore(presenter.device, &semaphore_info, nullptr, &slot->rendered));
        create_readback(&presenter, memory_properties, slot);
    }
    lab_probe_printf("present_config mode=%s device=%s width=%u height=%u format=%d images=%u "
        "frames_in_flight=%d duration_s=%.1f timestamps=%s color_readback=yes phase_trace=1\n",
#ifdef LAB_KIT_VULKAN
        "kit-videoout",
#else
        "hosted-headless",
#endif
        props.deviceName, presenter.extent.width, presenter.extent.height, (int)presenter.format,
        presenter.image_count, (int)FRAMES_IN_FLIGHT, duration_s,
        presenter.timestamps ? "yes" : "no");

    int overflow = 0;
    const size_t heap_start = heap_used_mib(&overflow);
    static uint64_t intervals[MAX_INTERVALS];
    // Keep the longest gaps even after the percentile buffer fills. Defer
    // all trace I/O until the queue drains to avoid perturbing the next frame.
    struct Gap {
        uint64_t frame, end_ns, interval_ns, fence_ns, retire_ns, acquire_ns,
            record_ns, submit_ns, present_ns;
    } trace[TRACE_SIZE]{};
    uint64_t frame_count = 0, interval_count = 0, long_gaps = 0, acquire_suboptimal = 0;
    uint64_t present_suboptimal = 0;
    PhaseStats wait_fence{}, acquire{}, record{}, submit{}, present{}, gpu{}, interval_all{};
    PhaseStats window_wait_fence{}, window_acquire{}, window_record{}, window_submit{},
        window_present{}, window_gpu{}, window_interval{};
    LabPresentCounters correlation{};
    lab_present_counters_init(&correlation);
    uint64_t start = now_ns();
    uint64_t last_present_return = 0;
    uint64_t next_report = start + REPORT_INTERVAL_NS;
    uint64_t window_frames = 0;
    uint64_t color_checks = 0, color_mismatches = 0;
    int failed = 0;
    uint64_t elapsed = 0;
    for (;;) {
        elapsed = now_ns() - start;
        if (elapsed >= (uint64_t)(duration_s * 1e9)) break;
        FrameSlot *slot = &presenter.slots[frame_count % FRAMES_IN_FLIGHT];
        unsigned slot_index = (unsigned)(frame_count % FRAMES_IN_FLIGHT);
        uint64_t frame_gpu_ns = 0;
        uint64_t t0 = now_ns();
        VK_CHECK(vkWaitForFences(presenter.device, 1, &slot->fence, VK_TRUE, UINT64_MAX));
        const uint64_t fence_done = now_ns();
        if (slot->in_flight) {
            uint64_t gpu_ns = 0;
            read_gpu_time(&presenter, slot_index, &gpu_ns);
            if (presenter.timestamps) {
                frame_gpu_ns = gpu_ns;
                add(&gpu, gpu_ns);
                add(&window_gpu, gpu_ns);
            }
            if (slot->validate) {
                ++color_checks;
                if (!verify_readback(&presenter, slot)) {
                    ++color_mismatches;
                    failed = 1;
                }
                slot->validate = 0;
            }
            slot->in_flight = 0;
            if (failed) break;
        }
        VK_CHECK(vkResetFences(presenter.device, 1, &slot->fence));
        uint64_t t1 = now_ns();
        uint64_t wait_fence_ns = t1 - t0;
        const uint64_t fence_ns = fence_done - t0;
        const uint64_t retire_ns = t1 - fence_done;
        add(&wait_fence, wait_fence_ns);
        add(&window_wait_fence, wait_fence_ns);
        uint32_t image = 0;
        t0 = now_ns();
        VkResult acquired = vkAcquireNextImageKHR(presenter.device, presenter.swapchain, UINT64_MAX,
            slot->acquired, VK_NULL_HANDLE, &image);
        if (acquired == VK_SUBOPTIMAL_KHR) ++acquire_suboptimal;
        else if (acquired != VK_SUCCESS) {
            lab_probe_fprintf(stderr, "vkAcquireNextImageKHR returned %d at frame %llu\n", acquired,
                (unsigned long long)frame_count);
            failed = 1;
            break;
        }
        t1 = now_ns();
        uint64_t acquire_ns = t1 - t0;
        add(&acquire, acquire_ns);
        add(&window_acquire, acquire_ns);
        REQUIRE(image < presenter.image_count);
        t0 = now_ns();
        VK_CHECK(vkResetCommandPool(presenter.device, slot->pool, 0));
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(slot->command, &begin_info));
        if (presenter.timestamps) {
            vkCmdResetQueryPool(slot->command, presenter.timestamps, slot_index * 2, 2);
            vkCmdWriteTimestamp(slot->command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                presenter.timestamps, slot_index * 2);
        }
        const float *color = kClearColors[frame_count % 6];
        VkClearValue clear{};
        clear.color.float32[0] = color[0];
        clear.color.float32[1] = color[1];
        clear.color.float32[2] = color[2];
        clear.color.float32[3] = color[3];
        VkRenderPassBeginInfo render_info{};
        render_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render_info.renderPass = presenter.pass;
        render_info.framebuffer = presenter.framebuffers[image];
        render_info.renderArea.extent = presenter.extent;
        render_info.clearValueCount = 1;
        render_info.pClearValues = &clear;
        vkCmdBeginRenderPass(slot->command, &render_info, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(slot->command);
        if (presenter.timestamps) {
            vkCmdWriteTimestamp(slot->command, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                presenter.timestamps, slot_index * 2 + 1);
        }
        const bool validate = frame_count < VALIDATION_FRAMES;
        if (validate) record_color_readback(slot->command, presenter.images[image], slot->readback);
        VK_CHECK(vkEndCommandBuffer(slot->command));
        t1 = now_ns();
        uint64_t record_ns = t1 - t0;
        add(&record, record_ns);
        add(&window_record, record_ns);
        // The render pass layout transition starts before color attachment work.
        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.waitSemaphoreCount = 1;
        submit_info.pWaitSemaphores = &slot->acquired;
        submit_info.pWaitDstStageMask = &wait_stage;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &slot->command;
        submit_info.signalSemaphoreCount = 1;
        submit_info.pSignalSemaphores = &slot->rendered;
        t0 = now_ns();
        VK_CHECK(vkQueueSubmit(presenter.queue, 1, &submit_info, slot->fence));
        slot->in_flight = 1;
        slot->validate = validate;
        if (validate) {
            expected_color(presenter.format, (unsigned)(frame_count % 6), slot->expected_color);
            slot->validation_frame = frame_count;
        }
        t1 = now_ns();
        uint64_t submit_ns = t1 - t0;
        add(&submit, submit_ns);
        add(&window_submit, submit_ns);
        VkPresentInfoKHR present_info{};
        present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present_info.waitSemaphoreCount = 1;
        present_info.pWaitSemaphores = &slot->rendered;
        present_info.swapchainCount = 1;
        present_info.pSwapchains = &presenter.swapchain;
        present_info.pImageIndices = &image;
        t0 = now_ns();
        VkResult presented = vkQueuePresentKHR(presenter.queue, &present_info);
        if (presented == VK_SUBOPTIMAL_KHR) ++present_suboptimal;
        else if (presented != VK_SUCCESS) {
            lab_probe_fprintf(stderr, "vkQueuePresentKHR returned %d at frame %llu\n", presented,
                (unsigned long long)frame_count);
            failed = 1;
            break;
        }
        t1 = now_ns();
        uint64_t present_ns = t1 - t0;
        ++frame_count;
        ++window_frames;
        add(&present, present_ns);
        add(&window_present, present_ns);
        uint64_t gap = 0;
        if (last_present_return) {
            gap = t1 - last_present_return;
            add(&interval_all, gap);
            add(&window_interval, gap);
            if (gap > LAB_PRESENT_LONG_FRAME_NS) ++long_gaps;
            if (gap > trace[TRACE_SIZE - 1].interval_ns) {
                unsigned pos = TRACE_SIZE - 1;
                while (pos && gap > trace[pos - 1].interval_ns) {
                    trace[pos] = trace[pos - 1];
                    --pos;
                }
                trace[pos] = {frame_count, t1 - start, gap, fence_ns, retire_ns,
                    acquire_ns, record_ns, submit_ns, present_ns};
            }
            if (interval_count < MAX_INTERVALS) intervals[interval_count++] = gap;
        }
        last_present_return = t1;
        LabPresentSample sample{};
        sample.cpu_ns = record_ns + submit_ns;
        sample.gpu_ns = frame_gpu_ns;
        sample.wait_ns = wait_fence_ns + acquire_ns + present_ns;
        sample.interval_ns = gap;
        lab_present_counters_record(&correlation, &sample);
        if (t1 >= next_report) {
            size_t heap = heap_used_mib(&overflow);
            double seconds = (double)(t1 - start) / 1e9;
            lab_probe_printf("present_second=%.1f frames=%llu fps=%.1f interval_ms=%.2f "
                "record_us=%.1f submit_us=%.1f present_us=%.1f gpu_ms=%.2f acquire_us=%.1f "
                "fence_wait_us=%.1f heap_mib=%zu",
                seconds, (unsigned long long)window_frames,
                window_interval.count
                    ? (double)window_interval.count * 1e9 / (double)window_interval.total_ns : 0.0,
                mean_us(window_interval) / 1000.0, mean_us(window_record),
                mean_us(window_submit), mean_us(window_present),
                window_gpu.count ? (double)window_gpu.total_ns / window_gpu.count / 1e6 : 0.0,
                mean_us(window_acquire), mean_us(window_wait_fence), heap);
#ifdef LAB_KIT_VULKAN
            ps4kit::FlipInfo flip{};
            if (ps4kit::flip_info(&flip))
                lab_probe_printf(" shown=%lld pending=%d gpu_pending=%d current_buffer=%d",
                    (long long)flip.shown, flip.pending, flip.gpu_pending, flip.current_buffer);
#endif
            lab_probe_printf("\n");
            std::fflush(stdout);
            window_frames = 0;
            window_wait_fence = {};
            window_acquire = {};
            window_record = {};
            window_submit = {};
            window_present = {};
            window_gpu = {};
            window_interval = {};
            next_report = t1 + REPORT_INTERVAL_NS;
        }
    }
    for (unsigned i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        FrameSlot *slot = &presenter.slots[i];
        if (!slot->in_flight) continue;
        VK_CHECK(vkWaitForFences(presenter.device, 1, &slot->fence, VK_TRUE, UINT64_MAX));
        if (slot->validate) {
            ++color_checks;
            if (!verify_readback(&presenter, slot)) {
                ++color_mismatches;
                failed = 1;
            }
            slot->validate = 0;
        }
        uint64_t gpu_ns = 0;
        read_gpu_time(&presenter, i, &gpu_ns);
        if (presenter.timestamps) add(&gpu, gpu_ns);
        slot->in_flight = 0;
    }
    VK_CHECK(vkDeviceWaitIdle(presenter.device));
    if (!color_checks) failed = 1;
    elapsed = now_ns() - start;
    const size_t heap_end = heap_used_mib(&overflow);
    double mean_interval_ms = mean_us(interval_all) / 1000.0;
    double p50 = 0, p95 = 0, p99 = 0, maximum = 0;
    if (interval_count) {
        std::sort(intervals, intervals + interval_count);
        p50 = (double)intervals[interval_count * 50 / 100] / 1e6;
        p95 = (double)intervals[interval_count * 95 / 100] / 1e6;
        p99 = (double)intervals[interval_count * 99 / 100] / 1e6;
        maximum = (double)interval_all.max_ns / 1e6;
    }
    for (const Gap &g : trace) {
        if (!g.interval_ns) break;
        const uint64_t measured = g.fence_ns + g.retire_ns + g.acquire_ns +
            g.record_ns + g.submit_ns + g.present_ns;
        REQUIRE(measured <= g.interval_ns);
        lab_probe_printf("present_gap frame=%llu end_ns=%llu interval_ns=%llu "
            "fence_ns=%llu retire_ns=%llu acquire_ns=%llu record_ns=%llu "
            "submit_ns=%llu present_ns=%llu other_ns=%llu\n",
            (unsigned long long)g.frame, (unsigned long long)g.end_ns,
            (unsigned long long)g.interval_ns, (unsigned long long)g.fence_ns,
            (unsigned long long)g.retire_ns, (unsigned long long)g.acquire_ns,
            (unsigned long long)g.record_ns, (unsigned long long)g.submit_ns,
            (unsigned long long)g.present_ns, (unsigned long long)(g.interval_ns - measured));
    }
    double fps = elapsed ? (double)frame_count * 1e9 / (double)elapsed : 0.0;
    lab_probe_printf("present_correlation frames=%llu gaps=%llu long_gaps=%llu "
        "cpu_bound=%llu gpu_bound=%llu wait_bound=%llu unexplained=%llu "
        "worst_interval_ms=%.2f worst_counter_ms=%.2f\n",
        (unsigned long long)correlation.frames, (unsigned long long)correlation.gaps,
        (unsigned long long)correlation.long_gaps, (unsigned long long)correlation.cpu_bound,
        (unsigned long long)correlation.gpu_bound, (unsigned long long)correlation.wait_bound,
        (unsigned long long)correlation.unexplained,
        (double)correlation.worst_interval_ns / 1e6,
        (double)correlation.worst_counter_ns / 1e6);
    lab_probe_printf("present_summary frames=%llu seconds=%.3f fps=%.2f mean_interval_ms=%.2f "
        "p50_ms=%.2f p95_ms=%.2f p99_ms=%.2f max_ms=%.2f long_gaps_25ms=%llu "
        "record_us=%.1f submit_us=%.1f present_us=%.1f acquire_us=%.1f fence_wait_us=%.1f "
        "gpu_ms=%.2f gpu_max_ms=%.2f acquire_suboptimal=%llu present_suboptimal=%llu "
        "color_checks=%llu color_mismatches=%llu heap_start_mib=%zu heap_end_mib=%zu",
        (unsigned long long)frame_count, (double)elapsed / 1e9, fps, mean_interval_ms,
        p50, p95, p99, maximum, (unsigned long long)long_gaps,
        mean_us(record), mean_us(submit), mean_us(present), mean_us(acquire), mean_us(wait_fence),
        gpu.count ? (double)gpu.total_ns / gpu.count / 1e6 : 0.0,
        (double)gpu.max_ns / 1e6, (unsigned long long)acquire_suboptimal,
        (unsigned long long)present_suboptimal, (unsigned long long)color_checks,
        (unsigned long long)color_mismatches, heap_start, heap_end);
#ifdef LAB_KIT_VULKAN
    uint64_t flips = ps4kit::flip_count() - flips_start;
    ps4kit::FlipInfo flip{};
    bool have_flip = ps4kit::flip_info(&flip);
    ps4kit::PresentStats stats = ps4kit::present_stats();
    lab_probe_printf(" flips=%llu shown=%lld present_fps=%.2f acquire_wait_ms_per_s=%.2f "
        "longest_frame_ms=%.2f acquire_timeouts=%u vblank_rate=%.2f",
        (unsigned long long)flips, have_flip ? (long long)(flip.shown - (int64_t)flips_start) : -1LL,
        stats.flips_per_second, stats.acquire_wait_ms_per_second, stats.longest_frame_ms,
        stats.acquire_timeouts, ps4kit::vblank_rate());
#endif
    lab_probe_printf("\n");
    std::fflush(stdout);

    for (unsigned i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        FrameSlot *slot = &presenter.slots[i];
        vkUnmapMemory(presenter.device, slot->readback_memory);
        vkDestroyBuffer(presenter.device, slot->readback, nullptr);
        vkFreeMemory(presenter.device, slot->readback_memory, nullptr);
        vkDestroySemaphore(presenter.device, slot->rendered, nullptr);
        vkDestroySemaphore(presenter.device, slot->acquired, nullptr);
        vkDestroyFence(presenter.device, slot->fence, nullptr);
        vkDestroyCommandPool(presenter.device, slot->pool, nullptr);
    }
    if (presenter.timestamps) vkDestroyQueryPool(presenter.device, presenter.timestamps, nullptr);
    for (uint32_t i = 0; i < presenter.image_count; ++i) {
        vkDestroyFramebuffer(presenter.device, presenter.framebuffers[i], nullptr);
        vkDestroyImageView(presenter.device, presenter.views[i], nullptr);
    }
    std::free(presenter.framebuffers);
    std::free(presenter.views);
    std::free(presenter.images);
    vkDestroyRenderPass(presenter.device, presenter.pass, nullptr);
    vkDestroySwapchainKHR(presenter.device, presenter.swapchain, nullptr);
    vkDestroyDevice(presenter.device, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    vkDestroyInstance(instance, nullptr);
    if (failed || !frame_count) return 1;
    lab_probe_puts("PASS swapchain presentation and timing");
    return 0;
}
