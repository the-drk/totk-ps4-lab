#define _POSIX_C_SOURCE 200809L
#ifdef LAB_KIT_VULKAN
#define VK_NO_PROTOTYPES
#endif
#include "probe_log.h"
#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef LAB_HOST_REPLAY_THREADS
#include <pthread.h>
#endif

#define VK_CHECK(expr) do { VkResult code = (expr); if (code != VK_SUCCESS) { \
    lab_probe_fprintf(stderr, "%s returned %d\n", #expr, code); exit(1); \
} } while (0)
#define REQUIRE(expr) do { if (!(expr)) { \
    lab_probe_fprintf(stderr, "Vulkan draw probe line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

#ifdef LAB_KIT_VULKAN
#include "vulkan_kit_dispatch.h"
enum { use_binary_semaphore = 0 };
#else
enum { use_binary_semaphore = 1 };
#endif

#include "draw_probe_vert.h"
#include "draw_probe_frag.h"
#include "draw_probe_block.h"
#include "draw_probe_comp.h"
#include "draw_probe_tex.h"
#include "vulkan_nvn_texture.h"
#include "texture_cache.h"
#include "block_transfer.h"
#include "pipeline_warmup.h"
#ifdef LAB_HOST_PIPELINE_CACHE
#include "pipeline_cache_file.h"
#ifdef LAB_PERSISTENT_PIPELINE_CACHE
#include "platform.h"
#endif
#endif
#include "recorder_ring.h"
#include "staging_pressure.h"
#include "upload_lifecycle.h"
enum { SIDE = 64, PIXEL_BYTES = SIDE * SIDE * 4 };
enum { UNIFORM_REWRITES = 38, UNIFORM_SLOTS = 1 + UNIFORM_REWRITES, UNIFORM_BYTES = 16 };
static const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
static const VkFormat bc1_format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
static const VkFormat depth_format = VK_FORMAT_D32_SFLOAT;
static const VkFormatFeatureFlags color_features_required =
    VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
    VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
    VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
static const VkFormatFeatureFlags depth_features_required =
    VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
static const VkShaderStageFlags draw_stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

typedef struct {
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties properties;
    VkFormatFeatureFlags color_features, depth_features;
    uint32_t family, timestamp_bits;
} DeviceChoice;

static DeviceChoice select_device(VkInstance instance) {
    uint32_t count = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, NULL));
    REQUIRE(count);
    VkPhysicalDevice *devices = calloc(count, sizeof(*devices));
    REQUIRE(devices);
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, devices));
    DeviceChoice choice = {0};
    for (uint32_t i = 0; i < count && !choice.physical; ++i) {
        VkFormatProperties formats;
        vkGetPhysicalDeviceFormatProperties(devices[i], format, &formats);
        if ((formats.optimalTilingFeatures & color_features_required) != color_features_required) continue;
        VkFormatFeatureFlags color_features = formats.optimalTilingFeatures;
        vkGetPhysicalDeviceFormatProperties(devices[i], depth_format, &formats);
        if ((formats.optimalTilingFeatures & depth_features_required) != depth_features_required) continue;
        VkFormatFeatureFlags depth_features = formats.optimalTilingFeatures;
        uint32_t families = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &families, NULL);
        VkQueueFamilyProperties *queues = calloc(families, sizeof(*queues));
        REQUIRE(queues);
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &families, queues);
        VkQueueFlags queue_flags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
        for (uint32_t j = 0; j < families; ++j) {
            if (queues[j].queueCount && (queues[j].queueFlags & queue_flags) == queue_flags &&
                queues[j].timestampValidBits) {
                choice.physical = devices[i];
                choice.color_features = color_features;
                choice.depth_features = depth_features;
                choice.family = j;
                choice.timestamp_bits = queues[j].timestampValidBits;
                vkGetPhysicalDeviceProperties(devices[i], &choice.properties);
                break;
            }
        }
        free(queues);
    }
    free(devices);
    REQUIRE(choice.physical && choice.timestamp_bits <= 64);
    return choice;
}

static void report_capabilities(const DeviceChoice *choice) {
    const VkPhysicalDeviceLimits *limits = &choice->properties.limits;
    lab_probe_printf("device_formats color=%d color_features=0x%x color_required=0x%x "
        "depth=%d depth_features=0x%x depth_required=0x%x\n",
        (int)format, choice->color_features, (unsigned)color_features_required,
        (int)depth_format, choice->depth_features, (unsigned)depth_features_required);
    lab_probe_printf("device_limits push_constants=%u sampled_images=%u samplers=%u "
        "storage_buffers=%u uniform_buffers=%u descriptor_sets=%u color_attachments=%u "
        "image_2d=%u framebuffer=%ux%u uniform_offset_alignment=%llu\n",
        limits->maxPushConstantsSize,
        limits->maxPerStageDescriptorSampledImages, limits->maxPerStageDescriptorSamplers,
        limits->maxPerStageDescriptorStorageBuffers, limits->maxPerStageDescriptorUniformBuffers,
        limits->maxBoundDescriptorSets, limits->maxColorAttachments, limits->maxImageDimension2D,
        limits->maxFramebufferWidth, limits->maxFramebufferHeight,
        (unsigned long long)limits->minUniformBufferOffsetAlignment);
}

static VkDeviceMemory allocate(VkDevice device, VkPhysicalDevice physical,
    VkMemoryRequirements requirements, VkMemoryPropertyFlags required) {
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (UINT32_C(1) << i)) ||
            (memory.memoryTypes[i].propertyFlags & required) != required) continue;
        VkMemoryAllocateInfo info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize = requirements.size, .memoryTypeIndex = i,
        };
        VkDeviceMemory result;
        VK_CHECK(vkAllocateMemory(device, &info, NULL, &result));
        return result;
    }
    REQUIRE(0 && "required Vulkan memory type unavailable");
    return VK_NULL_HANDLE;
}

static VkShaderModule load_shader(VkDevice device, const uint32_t *words, size_t length) {
    VkShaderModuleCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = length, .pCode = words};
    VkShaderModule shader;
    VK_CHECK(vkCreateShaderModule(device, &info, NULL, &shader));
    return shader;
}

static VkPipeline make_pipeline(VkDevice device, VkPipelineLayout layout, VkRenderPass pass, bool blocks) {
    VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = load_shader(device, lab_probe_vert, sizeof(lab_probe_vert)), .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = blocks ? load_shader(device, lab_probe_block, sizeof(lab_probe_block))
                          : load_shader(device, lab_probe_frag, sizeof(lab_probe_frag)), .pName = "main"},
    };
    VkPipelineVertexInputStateCreateInfo input = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, SIDE, SIDE, 0, 1};
    VkRect2D rectangle = {{0, 0}, {SIDE, SIDE}};
    VkPipelineViewportStateCreateInfo area = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .pViewports = &viewport, .scissorCount = 1, .pScissors = &rectangle};
    VkPipelineRasterizationStateCreateInfo raster = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo samples = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState channels = {
        .blendEnable = !blocks,
        .srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    VkPipelineColorBlendStateCreateInfo blend = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &channels};
    VkDynamicState scissor = VK_DYNAMIC_STATE_SCISSOR;
    VkPipelineDynamicStateCreateInfo dynamic = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 1, .pDynamicStates = &scissor};
    VkPipelineDepthStencilStateCreateInfo depth = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = !blocks, .depthWriteEnable = !blocks, .depthCompareOp = VK_COMPARE_OP_LESS};
    VkGraphicsPipelineCreateInfo info = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &input, .pInputAssemblyState = &assembly,
        .pViewportState = &area, .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pColorBlendState = &blend, .pDepthStencilState = &depth, .pDynamicState = &dynamic,
        .layout = layout, .renderPass = pass};
    VkPipeline pipeline;
    VK_CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
    for (size_t i = 0; i < 2; ++i) vkDestroyShaderModule(device, stages[i].module, NULL);
    return pipeline;
}

static uint64_t now_ns(void) {
    struct timespec time;
    REQUIRE(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

typedef struct {
    VkDevice device;
    VkQueue queue;
    VkImage image;
    VkBuffer readback;
    VkDeviceMemory readback_memory;
    VkFramebuffer framebuffer;
    VkRenderPass pass;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkCommandBuffer draw, copy;
    VkFence fence;
    VkSemaphore rendered;
    VkQueryPool timestamps;
    unsigned char *pixels;
    VkBuffer uniforms;
    VkDeviceMemory uniform_memory;
    VkDescriptorSetLayout uniform_layout;
    VkDescriptorPool uniform_pool;
    VkDescriptorSet uniform_set;
    unsigned char *uniform_mapping;
    uint32_t uniform_stride;
} Probe;

static void create_uniforms(Probe *probe, DeviceChoice choice) {
    VkDeviceSize alignment = choice.properties.limits.minUniformBufferOffsetAlignment;
    REQUIRE(alignment && alignment <= UINT32_MAX / UNIFORM_SLOTS);
    probe->uniform_stride = (uint32_t)((UNIFORM_BYTES + alignment - 1) / alignment * alignment);
    VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = (VkDeviceSize)probe->uniform_stride * UNIFORM_SLOTS, .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT};
    VK_CHECK(vkCreateBuffer(probe->device, &info, NULL, &probe->uniforms));
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(probe->device, probe->uniforms, &requirements);
    probe->uniform_memory = allocate(probe->device, choice.physical, requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    VK_CHECK(vkBindBufferMemory(probe->device, probe->uniforms, probe->uniform_memory, 0));
    void *mapped;
    VK_CHECK(vkMapMemory(probe->device, probe->uniform_memory, 0, VK_WHOLE_SIZE, 0, &mapped));
    probe->uniform_mapping = mapped;

    VkDescriptorSetLayoutBinding binding = {.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
        .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, .pBindings = &binding};
    VK_CHECK(vkCreateDescriptorSetLayout(probe->device, &layout, NULL, &probe->uniform_layout));
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1};
    VkDescriptorPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &size};
    VK_CHECK(vkCreateDescriptorPool(probe->device, &pool, NULL, &probe->uniform_pool));
    VkDescriptorSetAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = probe->uniform_pool, .descriptorSetCount = 1, .pSetLayouts = &probe->uniform_layout};
    VK_CHECK(vkAllocateDescriptorSets(probe->device, &allocation, &probe->uniform_set));
    VkDescriptorBufferInfo buffer = {probe->uniforms, 0, UNIFORM_BYTES};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = probe->uniform_set, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .pBufferInfo = &buffer};
    vkUpdateDescriptorSets(probe->device, 1, &write, 0, NULL);
}

static void bind_snapshot(const Probe *probe, unsigned slot, uint32_t shift) {
    REQUIRE(slot < UNIFORM_SLOTS);
    uint32_t offset = probe->uniform_stride * slot;
    uint32_t uniform[UNIFORM_BYTES / sizeof(uint32_t)] = {shift, 0, 0, 0};
    memcpy(probe->uniform_mapping + offset, uniform, sizeof(uniform));
    vkCmdBindDescriptorSets(probe->draw, VK_PIPELINE_BIND_POINT_GRAPHICS, probe->layout,
        0, 1, &probe->uniform_set, 1, &offset);
}

static unsigned pixel_index(unsigned draw, unsigned sample) {
    return (draw * 17 + sample) % (SIDE * SIDE);
}

static unsigned color_pattern(unsigned draw, unsigned sample) {
    return 1 + (draw + sample) % 7;
}

static void draw_pixel(const Probe *probe, unsigned pixel, unsigned pattern, float depth) {
    VkRect2D scissor = {{(int32_t)(pixel % SIDE), (int32_t)(pixel / SIDE)}, {1, 1}};
    vkCmdSetScissor(probe->draw, 0, 1, &scissor);
    float state[] = {(float)(pattern & 1), (float)((pattern >> 1) & 1),
                     (float)((pattern >> 2) & 1), 1, depth};
    vkCmdPushConstants(probe->draw, probe->layout, draw_stages, 0, sizeof(state), state);
    vkCmdDraw(probe->draw, 3, 1, 0, 0);
}

static void run_frame(const Probe *probe, DeviceChoice choice, unsigned draws, unsigned sample,
    unsigned rewrites) {
    uint64_t begin = now_ns();
    VK_CHECK(vkResetFences(probe->device, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(probe->draw, 0));
    VkCommandBufferBeginInfo command_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(probe->draw, &command_info));
    vkCmdResetQueryPool(probe->draw, probe->timestamps, 0, 2);
    vkCmdWriteTimestamp(probe->draw, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, probe->timestamps, 0);
    VkClearValue clear[] = {{.color = {.float32 = {0, 0, 0, 1}}}, {.depthStencil = {1, 0}}};
    VkRenderPassBeginInfo render = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = probe->pass, .framebuffer = probe->framebuffer,
        .renderArea = {{0, 0}, {SIDE, SIDE}}, .clearValueCount = 2, .pClearValues = clear};
    vkCmdBeginRenderPass(probe->draw, &render, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(probe->draw, VK_PIPELINE_BIND_POINT_GRAPHICS, probe->pipeline);
    unsigned snapshots = 0;
    if (draws) {
        REQUIRE(rewrites < draws && rewrites <= UNIFORM_REWRITES);
        unsigned current = UNIFORM_SLOTS;
        for (unsigned i = 0; i < draws; ++i) {
            unsigned epoch = i * (rewrites + 1) / draws;
            if (current != epoch) {
                bind_snapshot(probe, epoch, epoch + (rewrites ? sample : 0));
                current = epoch;
                ++snapshots;
            }
            draw_pixel(probe, pixel_index(i, sample), color_pattern(i, sample), 0.5f);
        }
        REQUIRE(snapshots == rewrites + 1);
    } else {
        bind_snapshot(probe, 0, 0);
        // Red plus nearer green gives yellow. Farther blue must be rejected.
        draw_pixel(probe, 0, 1, 0.5f);
        draw_pixel(probe, 0, 2, 0.25f);
        draw_pixel(probe, 0, 4, 0.75f);
    }
    vkCmdEndRenderPass(probe->draw);
    vkCmdWriteTimestamp(probe->draw, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, probe->timestamps, 1);
    VkImageMemoryBarrier image_barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = probe->image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(probe->draw, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &image_barrier);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    // The previous frame's fence retired all buffer reads. Flush the new
    // snapshots before submit, including on non-coherent host-visible memory.
    VkMappedMemoryRange uniforms = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->uniform_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &uniforms));
    uint64_t record = now_ns() - begin;
    VkPipelineStageFlags transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submits[] = {
        {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &probe->draw,
         .signalSemaphoreCount = 1, .pSignalSemaphores = &probe->rendered},
        {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &probe->copy,
         .waitSemaphoreCount = 1, .pWaitSemaphores = &probe->rendered, .pWaitDstStageMask = &transfer},
    };
    begin = now_ns();
    if (use_binary_semaphore) {
        VK_CHECK(vkQueueSubmit(probe->queue, 2, submits, probe->fence));
    } else {
        // Both commands run on the same queue. The image barrier in the
        // first command orders its attachment writes before the second copy.
        VkCommandBuffer commands[] = {probe->draw, probe->copy};
        VkSubmitInfo ordered = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 2, .pCommandBuffers = commands};
        VK_CHECK(vkQueueSubmit(probe->queue, 1, &ordered, probe->fence));
    }
    uint64_t submission = now_ns() - begin;
    begin = now_ns();
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    uint64_t wait = now_ns() - begin;
    uint64_t ticks[2];
    VK_CHECK(vkGetQueryPoolResults(probe->device, probe->timestamps, 0, 2,
        sizeof(ticks), ticks, sizeof(*ticks), VK_QUERY_RESULT_64_BIT));
    uint64_t mask = UINT64_MAX >> (64 - choice.timestamp_bits);
    double device_time = ((ticks[1] - ticks[0]) & mask) * (double)choice.properties.limits.timestampPeriod;
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .offset = 0, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &range));
    unsigned char expected[SIDE * SIDE] = {0};
    unsigned char alpha[SIDE * SIDE];
    memset(alpha, 255, sizeof(alpha));
    if (!draws) expected[0] = 3;
    for (unsigned i = 0; i < draws; ++i) {
        unsigned shift = rewrites ? i * (rewrites + 1) / draws + sample : 0;
        unsigned pixel = pixel_index(i, sample);
        expected[pixel] = (unsigned char)(1 + (color_pattern(i, sample) - 1 + shift) % 7);
        if (shift) alpha[pixel] = (unsigned char)(128 + shift);
    }
    for (unsigned i = 0; i < SIDE * SIDE; ++i) {
        unsigned pattern = expected[i];
        unsigned char color[] = {pattern & 1 ? 255 : 0, pattern & 2 ? 255 : 0,
                                 pattern & 4 ? 255 : 0, alpha[i]};
        if (memcmp(probe->pixels + i * 4, color, sizeof(color))) {
            lab_probe_fprintf(stderr, "draw count %u, sample %u, pixel %u does not match RGBA oracle\n",
                draws, sample, i);
            exit(1);
        }
    }
    if (!draws) {
        lab_probe_puts("PASS depth and additive blend readback");
        return;
    }
    lab_probe_printf("draws=%u sample=%u uniform_rewrites=%u record_ns=%llu submit_ns=%llu render_device_ns=%.0f fence_wait_ns=%llu\n",
        draws, sample, rewrites, (unsigned long long)record, (unsigned long long)submission,
        device_time, (unsigned long long)wait);
}

static void record_copy(const Probe *probe) {
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK_CHECK(vkBeginCommandBuffer(probe->copy, &begin));
    VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {SIDE, SIDE, 1}};
    vkCmdCopyImageToBuffer(probe->copy, probe->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        probe->readback, 1, &copy);
    VkMemoryBarrier host_barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(probe->copy, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &host_barrier, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(probe->copy));
}

#ifdef LAB_PINNED_NVN_TEXTURE
static void copy_texture_box(const Probe *probe, VkImage image, VkImageLayout old_layout,
    const VkBufferImageCopy *region, size_t mapped_bytes) {
    REQUIRE(mapped_bytes <= PIXEL_BYTES);
    memset(probe->pixels, 0xE3, mapped_bytes);
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &range));
    VK_CHECK(vkResetFences(probe->device, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(probe->draw, 0));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(probe->draw, &begin));
    if (old_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        VkImageMemoryBarrier to_copy = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .oldLayout = old_layout, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(probe->draw,
            VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_copy);
    }
    vkCmdCopyImageToBuffer(probe->draw, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        probe->readback, 1, region);
    VkMemoryBarrier host_barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(probe->draw, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host_barrier, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &probe->draw};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &submit, probe->fence));
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &range));
}

enum { RGBA_WRITEBACK_ROW_TEXELS = 20, RGBA_WRITEBACK_PITCH = RGBA_WRITEBACK_ROW_TEXELS * 4 };

static void run_render_target_writeback(const Probe *probe) {
    enum { WIDTH = 17, HEIGHT = 17 };
    // The preceding graphics frame's fence retired the draw and full readback.
    const VkBufferImageCopy region = {.bufferRowLength = RGBA_WRITEBACK_ROW_TEXELS,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {WIDTH, HEIGHT, 1}};
    copy_texture_box(probe, probe->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        &region, RGBA_WRITEBACK_PITCH * HEIGHT);
    lab_nvn_verify_render_target_writeback(probe->pixels, RGBA_WRITEBACK_PITCH, WIDTH, HEIGHT);
    lab_probe_puts("PASS Vulkan render target to NVN writeback: rgba8=17x17 pitch=80");
}
#endif

static void run_compute(const Probe *probe) {
    enum { WORDS = PIXEL_BYTES / 4, LOCAL_SIZE = 32 };
    VkDescriptorSetLayoutBinding binding = {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo set_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, .pBindings = &binding};
    VkDescriptorSetLayout set_layout;
    VK_CHECK(vkCreateDescriptorSetLayout(probe->device, &set_info, NULL, &set_layout));
    VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &size};
    VkDescriptorPool pool;
    VK_CHECK(vkCreateDescriptorPool(probe->device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo set_alloc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &set_layout};
    VkDescriptorSet set;
    VK_CHECK(vkAllocateDescriptorSets(probe->device, &set_alloc, &set));
    VkDescriptorBufferInfo buffer = {probe->readback, 0, PIXEL_BYTES};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = set, .dstBinding = 0, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &buffer};
    vkUpdateDescriptorSets(probe->device, 1, &write, 0, NULL);
    VkPipelineLayoutCreateInfo layout_info = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &set_layout};
    VkPipelineLayout layout;
    VK_CHECK(vkCreatePipelineLayout(probe->device, &layout_info, NULL, &layout));
    VkShaderModule module = load_shader(probe->device, lab_probe_comp, sizeof(lab_probe_comp));
    VkComputePipelineCreateInfo pipeline_info = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = layout, .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main"}};
    VkPipeline pipeline;
    VK_CHECK(vkCreateComputePipelines(probe->device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline));
    vkDestroyShaderModule(probe->device, module, NULL);
    VkCommandBufferBeginInfo info = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(probe->draw, &info));
    vkCmdBindPipeline(probe->draw, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(probe->draw, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, NULL);
    vkCmdDispatch(probe->draw, WORDS / LOCAL_SIZE, 1, 1);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(probe->draw, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &host, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &probe->draw};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &submit, probe->fence));
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &range));
    for (uint32_t i = 0; i < WORDS; ++i) {
        uint32_t value;
        memcpy(&value, probe->pixels + i * sizeof(value), sizeof(value));
        REQUIRE(value == ((i * 17u) ^ 0x105Au));
    }
    vkDestroyPipeline(probe->device, pipeline, NULL);
    vkDestroyPipelineLayout(probe->device, layout, NULL);
    vkDestroyDescriptorPool(probe->device, pool, NULL);
    vkDestroyDescriptorSetLayout(probe->device, set_layout, NULL);
    lab_probe_puts("PASS storage-buffer compute readback");
}

static int report_extensions(VkPhysicalDevice physical) {
    uint32_t count = 0;
    VK_CHECK(vkEnumerateDeviceExtensionProperties(physical, NULL, &count, NULL));
    int has_host_mem = 0;
    if (count) {
        VkExtensionProperties *exts = calloc(count, sizeof(*exts));
        REQUIRE(exts);
        VK_CHECK(vkEnumerateDeviceExtensionProperties(physical, NULL, &count, exts));
        for (uint32_t i = 0; i < count; ++i) {
            if (!strcmp(exts[i].extensionName, "VK_EXT_external_memory_host"))
                has_host_mem = 1;
        }
        free(exts);
    }
    lab_probe_printf("device_extensions=%u ext_external_memory_host=%s\n", count, has_host_mem ? "yes" : "no");
    return has_host_mem;
}

static void run_layered_transfer(const Probe *probe, DeviceChoice choice, VkFormat fmt,
    unsigned b, VkBuffer direct, VkDeviceMemory imported_memory);

static void run_host_memory_import(const Probe *probe, DeviceChoice choice, VkBool32 bc,
    PFN_vkGetMemoryHostPointerPropertiesEXT get_host_pointer_properties) {
    if (!get_host_pointer_properties) {
        lab_probe_puts("SKIP host-memory import: VK_EXT_external_memory_host unavailable");
        return;
    }
    VkPhysicalDeviceExternalMemoryHostPropertiesEXT host_props = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &host_props};
    vkGetPhysicalDeviceProperties2(choice.physical, &properties);
    VkDeviceSize alignment = host_props.minImportedHostPointerAlignment;
    REQUIRE(alignment && !(alignment & (alignment - 1)));
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    size_t size = ((size_t)PIXEL_BYTES + (size_t)alignment - 1) / (size_t)alignment * (size_t)alignment;
    VkExternalMemoryBufferCreateInfo external = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT};
    VkBufferCreateInfo imported_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = &external, .size = size, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VkBuffer imported = VK_NULL_HANDLE;
    VK_CHECK(vkCreateBuffer(probe->device, &imported_info, NULL, &imported));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(probe->device, imported, &req);
    REQUIRE(req.size <= SIZE_MAX - (alignment - 1));
    size = (req.size + alignment - 1) / alignment * alignment;
    uint8_t *host = NULL;
    REQUIRE(posix_memalign((void **)&host, (size_t)alignment, size) == 0 && host);
    uint8_t expected[PIXEL_BYTES];
    for (size_t i = 0; i < sizeof(expected); ++i)
        expected[i] = (uint8_t)((i * 29u + 7u) ^ (i >> 3));
    VkMemoryHostPointerPropertiesEXT host_pointer = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
    VK_CHECK(get_host_pointer_properties(probe->device,
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, host, &host_pointer));
    REQUIRE(host_pointer.memoryTypeBits);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(choice.physical, &memory);
    uint32_t type = 0;
    while (type < memory.memoryTypeCount &&
        !((host_pointer.memoryTypeBits & req.memoryTypeBits & (UINT32_C(1) << type)) &&
          (memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)))
        ++type;
    REQUIRE(type < memory.memoryTypeCount);
    VkImportMemoryHostPointerInfoEXT import = {
        .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT,
        .pHostPointer = host};
    VkMemoryAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &import, .allocationSize = size, .memoryTypeIndex = type};
    VkDeviceMemory imported_memory = VK_NULL_HANDLE;
    VkResult allocated;
#ifdef LAB_HOST_REPLAY_THREADS
    // Exercise the console import rejection on the hosted driver.
    const char *reject = getenv("TOTK_LAB_REJECT_HOST_IMPORT");
    if (reject && !strcmp(reject, "1")) allocated = VK_ERROR_UNKNOWN;
    else
#endif
        allocated = vkAllocateMemory(probe->device, &alloc, NULL, &imported_memory);
    if (allocated == VK_ERROR_UNKNOWN || allocated == VK_ERROR_INVALID_EXTERNAL_HANDLE) {
        // The staging path ran independently before this optional import.
        lab_probe_printf("SKIP host-memory import: allocation rejected vk_result=%d "
            "alignment=%llu size=%zu memory_type=%u fallback=staged\n",
            (int)allocated, (unsigned long long)alignment, size, type);
        vkDestroyBuffer(probe->device, imported, NULL);
        free(host);
        return;
    }
    VK_CHECK(allocated);
    VK_CHECK(vkBindBufferMemory(probe->device, imported, imported_memory, 0));
    void *mapped = NULL;
    VK_CHECK(vkMapMemory(probe->device, imported_memory, 0, VK_WHOLE_SIZE, 0, &mapped));
    memcpy(mapped, expected, sizeof(expected));
    VkMappedMemoryRange flush = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = imported_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &flush));
    vkUnmapMemory(probe->device, imported_memory);
    VK_CHECK(vkResetFences(probe->device, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(probe->draw, 0));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(probe->draw, &begin));
    VkBufferCopy region = {.srcOffset = 0, .dstOffset = 0, .size = PIXEL_BYTES};
    vkCmdCopyBuffer(probe->draw, imported, probe->readback, 1, &region);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &probe->draw};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &submit, probe->fence));
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VkMappedMemoryRange read_range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &read_range));
    REQUIRE(memcmp(probe->pixels, expected, sizeof(expected)) == 0);
    if (bc) {
        run_layered_transfer(probe, choice, bc1_format, 8, imported, imported_memory);
        run_layered_transfer(probe, choice, VK_FORMAT_BC3_UNORM_BLOCK, 16, imported, imported_memory);
    }
    vkDestroyBuffer(probe->device, imported, NULL);
    vkFreeMemory(probe->device, imported_memory, NULL);
    free(host);
    lab_probe_printf("host_import_min_alignment=%llu host_memory_import=PASS\n",
        (unsigned long long)alignment);
}

enum { BC1_BLOCK = 4, BC1_BYTES = 8, BC1_IMAGE_BYTES = (SIDE / BC1_BLOCK) * (SIDE / BC1_BLOCK) * BC1_BYTES,
    BC1_ROW_BYTES = SIDE / BC1_BLOCK * BC1_BYTES,
    BC1_PATCH_X = 28, BC1_PATCH_Y = 36 };

typedef struct {
    uint8_t encoded[BC1_BYTES];
    uint8_t pixels[BC1_BLOCK * BC1_BLOCK * 4];
} Bc1RenderPatch;

#ifdef LAB_PINNED_NVN_TEXTURE
// The fixture only needs an exact opaque, two-endpoint BC1 block. Reject
// colors that would need quantization or palette interpolation.
static bool encode_exact_bc1(Bc1RenderPatch *patch) {
    uint16_t colors[BC1_BLOCK * BC1_BLOCK];
    uint16_t low = UINT16_MAX, high = 0;
    for (unsigned i = 0; i < BC1_BLOCK * BC1_BLOCK; ++i) {
        const uint8_t *rgba = &patch->pixels[i * 4];
        const unsigned r = rgba[0] >> 3, g = rgba[1] >> 2, b = rgba[2] >> 3;
        if (rgba[0] != ((r << 3) | (r >> 2)) || rgba[1] != ((g << 2) | (g >> 4))
            || rgba[2] != ((b << 3) | (b >> 2)) || rgba[3] != 255) return false;
        colors[i] = (uint16_t)((r << 11) | (g << 5) | b);
        if (colors[i] < low) low = colors[i];
        if (colors[i] > high) high = colors[i];
    }
    uint32_t selectors = 0;
    for (unsigned i = 0; i < BC1_BLOCK * BC1_BLOCK; ++i) {
        if (colors[i] == high) continue;
        if (colors[i] != low) return false;
        selectors |= UINT32_C(1) << (2 * i);
    }
    patch->encoded[0] = (uint8_t)high;
    patch->encoded[1] = (uint8_t)(high >> 8);
    patch->encoded[2] = (uint8_t)low;
    patch->encoded[3] = (uint8_t)(low >> 8);
    for (unsigned i = 0; i < 4; ++i)
        patch->encoded[4 + i] = (uint8_t)(selectors >> (8 * i));
    return true;
}

static void resolve_rendered_bc1_patch(const Probe *probe, Bc1RenderPatch *patch) {
    // The fenced RGBA writeback left a 17x17 region with an 80-byte row pitch.
    enum { PADDED_BC1_PITCH = 16 };
    for (unsigned row = 0; row < BC1_BLOCK; ++row)
        memcpy(patch->pixels + row * BC1_BLOCK * 4,
            probe->pixels + row * RGBA_WRITEBACK_PITCH, BC1_BLOCK * 4);
    REQUIRE(encode_exact_bc1(patch));
    // The draw placed yellow in the first pixel and left the rest black.
    const uint8_t reference_block[BC1_BYTES] = {0xe0, 0xff, 0, 0, 0x54, 0x55, 0x55, 0x55};
    REQUIRE(!memcmp(patch->encoded, reference_block, BC1_BYTES));

    uint8_t reference[BC1_IMAGE_BYTES] = {0};
    const LabTextureRect box = {BC1_PATCH_X, BC1_PATCH_Y, BC1_BLOCK, BC1_BLOCK};
    const size_t offset = box.y / BC1_BLOCK * BC1_ROW_BYTES + box.x / BC1_BLOCK * BC1_BYTES;
    memcpy(reference + offset, reference_block, BC1_BYTES);
    uint8_t padded[PADDED_BC1_PITCH];
    memset(padded, 0xE3, sizeof(padded));
    memcpy(padded, patch->encoded, BC1_BYTES);
    lab_nvn_roundtrip_bc1_writeback(padded, sizeof(padded), box, reference);
    memcpy(patch->encoded, padded, BC1_BYTES);
}
#endif

static void stage_bc1(uint8_t *staging, uint8_t expected[PIXEL_BYTES],
    const Bc1RenderPatch *rendered_patch) {
    static const uint16_t endpoints[] = {0xF800, 0x07E0, 0x001F, 0x0000};
    static const uint8_t colors[][4] = {{255, 0, 0, 255}, {0, 255, 0, 255},
        {0, 0, 255, 255}, {0, 0, 0, 255}};
    for (unsigned y = 0; y < SIDE; y += BC1_BLOCK) {
        for (unsigned x = 0; x < SIDE; x += BC1_BLOCK) {
            unsigned palette = (x / BC1_BLOCK + 2 * y / BC1_BLOCK) % 3;
            uint16_t first = endpoints[palette], second = endpoints[palette + 1];
            uint8_t *block = staging + ((y / BC1_BLOCK) * (SIDE / BC1_BLOCK) + x / BC1_BLOCK) * BC1_BYTES;
            block[0] = (uint8_t)first;
            block[1] = (uint8_t)(first >> 8);
            block[2] = (uint8_t)second;
            block[3] = (uint8_t)(second >> 8);
            for (unsigned row = 0; row < BC1_BLOCK; ++row) {
                block[4 + row] = (row & 1) ? 0x11 : 0x44;
                for (unsigned col = 0; col < BC1_BLOCK; ++col)
                    memcpy(expected + ((y + row) * SIDE + x + col) * 4u,
                        colors[palette + ((row + col) & 1)], 4);
            }
        }
    }

    const uint8_t yellow_block[BC1_BYTES] = {0xe0, 0xff};
    static const uint8_t yellow[4] = {255, 255, 0, 255};
    memcpy(staging + BC1_IMAGE_BYTES, rendered_patch ? rendered_patch->encoded : yellow_block,
        BC1_BYTES);
    for (unsigned row = 0; row < BC1_BLOCK; ++row) {
        for (unsigned col = 0; col < BC1_BLOCK; ++col) {
            const unsigned pixel = row * BC1_BLOCK + col;
            memcpy(expected + ((BC1_PATCH_Y + row) * SIDE + BC1_PATCH_X + col) * 4u,
                rendered_patch ? rendered_patch->pixels + pixel * 4u : yellow, 4);
        }
    }
}

static void stage_rgba(void *mapped, uint8_t expected[PIXEL_BYTES]) {
    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < SIDE; ++x) {
            size_t off = (size_t)(y * SIDE + x) * 4u;
            expected[off + 0] = (uint8_t)(x * 4u);
            expected[off + 1] = (uint8_t)(y * 4u);
            expected[off + 2] = (uint8_t)((x ^ y) * 3u);
            expected[off + 3] = (uint8_t)(255u - (x + y));
        }
    }
#ifdef LAB_PINNED_NVN_TEXTURE
    lab_nvn_texture_stage(mapped, expected, PIXEL_BYTES);
#else
    memcpy(mapped, expected, PIXEL_BYTES);
#endif
}

// Three non-overlapping windows in one allocation. The GPU populates the
// middle window via one handle and reads it via a distinct alias.
static void run_layered_transfer(const Probe *probe, DeviceChoice choice, VkFormat fmt,
    unsigned b, VkBuffer direct, VkDeviceMemory imported_memory) {
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(choice.physical, fmt, &props);
    const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((props.optimalTilingFeatures & needed) != needed) {
        lab_probe_printf("SKIP layered transfer format=%d missing transfer support\n", (int)fmt);
        return;
    }
    enum { LAYERS = 3, WINDOW = 768, TOTAL = WINDOW * 3 };
    LabBlockTransfer p;
    REQUIRE(lab_block_transfer(&p, 9, 5, LAYERS, b, 64, 256, WINDOW));
    REQUIRE(p.allocation == WINDOW);
    VkDevice d = probe->device;
    VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = TOTAL,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer writer, reader;
    VK_CHECK(vkCreateBuffer(d, &info, NULL, &writer));
    VK_CHECK(vkCreateBuffer(d, &info, NULL, &reader));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d, writer, &req);
    VkDeviceMemory memory = allocate(d, choice.physical, req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    VK_CHECK(vkBindBufferMemory(d, writer, memory, 0));
    VK_CHECK(vkBindBufferMemory(d, reader, memory, 0));
    void *mapping;
    VK_CHECK(vkMapMemory(d, memory, 0, VK_WHOLE_SIZE, 0, &mapping));
    uint8_t *bytes = mapping, expected[TOTAL];
    memset(bytes, 0xa5, TOTAL);
    memset(expected, 0xa5, TOTAL);
    VkBufferCopy rows[LAYERS * 2];
    for (unsigned i = 0; i < LAYERS * 2; ++i) {
        const size_t offset = (i / 2) * p.layer + (i % 2) * p.row;
        const unsigned count = 3 * b;
        // Rotate the source layers so a straight copy cannot satisfy the oracle.
        const unsigned src = (i + 2) % (LAYERS * 2) * count;
        rows[i] = (VkBufferCopy){src, WINDOW + offset, count};
        for (unsigned j = 0; j < count; ++j) {
            uint8_t value = (uint8_t)(src + j + 19 * (src / count));
            expected[src + j] = bytes[src + j] = value;
            expected[WINDOW + offset + j] = expected[2 * WINDOW + offset + j] = value;
        }
    }
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = memory, .size = VK_WHOLE_SIZE};
    if (direct) {
        // Supply the same padded payload directly from imported host memory.
        // Leave the middle staging window untouched to detect fallback.
        void *host_map;
        VK_CHECK(vkMapMemory(d, imported_memory, 0, VK_WHOLE_SIZE, 0, &host_map));
        memcpy(host_map, expected + WINDOW, WINDOW);
        VkMappedMemoryRange flush = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .memory = imported_memory, .size = VK_WHOLE_SIZE};
        VK_CHECK(vkFlushMappedMemoryRanges(d, 1, &flush));
        vkUnmapMemory(d, imported_memory);
        memset(expected + WINDOW, 0xa5, WINDOW);
    }
    VK_CHECK(vkFlushMappedMemoryRanges(d, 1, &range));
    VkImageCreateInfo image_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = fmt, .extent = {9, 5, 1},
        .mipLevels = 1, .arrayLayers = LAYERS, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkImage image;
    VK_CHECK(vkCreateImage(d, &image_info, NULL, &image));
    vkGetImageMemoryRequirements(d, image, &req);
    VkDeviceMemory local = allocate(d, choice.physical, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkBindImageMemory(d, image, local, 0));

    VkCommandBuffer cmd = probe->draw;
    VK_CHECK(vkResetFences(d, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(cmd, 0));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
    if (!direct) vkCmdCopyBuffer(cmd, writer, writer, LAYERS * 2, rows);
    // A buffer-scoped dependency on writer would miss reads through reader.
    VkMemoryBarrier alias = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
    VkImageMemoryBarrier transition = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .image = image,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, LAYERS}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 1, &alias, 0, NULL, 1, &transition);
    VkBufferImageCopy region = {.bufferOffset = WINDOW, .bufferRowLength = p.row_texels,
        .bufferImageHeight = p.layer_rows, .imageExtent = image_info.extent,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, LAYERS}};
    if (direct) region.bufferOffset = 0;
    vkCmdCopyBufferToImage(cmd, direct ? direct : reader, image, transition.newLayout, 1, &region);
    transition.oldLayout = transition.newLayout;
    transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    transition.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, NULL, 0, NULL, 1, &transition);
    region.bufferOffset = 2 * WINDOW;
    vkCmdCopyImageToBuffer(cmd, image, transition.newLayout, writer, 1, &region);
    alias.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &alias, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &cmd};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &submit, probe->fence));
    VK_CHECK(vkWaitForFences(d, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VK_CHECK(vkInvalidateMappedMemoryRanges(d, 1, &range));
    REQUIRE(!memcmp(bytes, expected, TOTAL));
#ifdef LAB_PINNED_NVN_TEXTURE
    lab_nvn_layered_blocks(bytes + 2 * WINDOW, b);
    REQUIRE(!memcmp(bytes, expected, TOTAL));
#endif
    vkUnmapMemory(d, memory);
    vkDestroyImage(d, image, NULL);
    vkFreeMemory(d, local, NULL);
    vkDestroyBuffer(d, reader, NULL);
    vkDestroyBuffer(d, writer, NULL);
    vkFreeMemory(d, memory, NULL);
    lab_probe_printf("PASS layered Vulkan %s block_bytes=%u layers=3 checked=%u\n",
        direct ? "import" : "alias", b, TOTAL);
}

static void check_sampled_image(const Probe *probe, VkImage texture, VkFormat texture_format,
    unsigned level, unsigned layer, unsigned width, unsigned height, const uint8_t *expected) {
    REQUIRE(width && height && width <= SIDE && height <= SIDE);
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VkImageViewCreateInfo view_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = texture, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = texture_format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, layer, 1}};
    VkImageView tex_view = VK_NULL_HANDLE;
    VK_CHECK(vkCreateImageView(probe->device, &view_info, NULL, &tex_view));
    VkSamplerCreateInfo sampler_info = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSampler sampler = VK_NULL_HANDLE;
    VK_CHECK(vkCreateSampler(probe->device, &sampler_info, NULL, &sampler));
    VkDescriptorSetLayoutBinding bindings[2] = {
        {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
        {.binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
    };
    VkDescriptorSetLayoutCreateInfo set_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings};
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorSetLayout(probe->device, &set_info, NULL, &set_layout));
    VkDescriptorPoolSize pool_sizes[2] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    };
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = pool_sizes};
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorPool(probe->device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo set_alloc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &set_layout};
    VkDescriptorSet set = VK_NULL_HANDLE;
    VK_CHECK(vkAllocateDescriptorSets(probe->device, &set_alloc, &set));
    VkDescriptorImageInfo desc_image = {.sampler = sampler, .imageView = tex_view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkDescriptorBufferInfo desc_buf = {probe->readback, 0, PIXEL_BYTES};
    VkWriteDescriptorSet writes[2] = {
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = 0,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .pImageInfo = &desc_image},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .dstBinding = 1,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
         .pBufferInfo = &desc_buf},
    };
    vkUpdateDescriptorSets(probe->device, 2, writes, 0, NULL);
    VkPipelineLayoutCreateInfo layout_info = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &set_layout};
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreatePipelineLayout(probe->device, &layout_info, NULL, &layout));
    VkShaderModule module = load_shader(probe->device, lab_probe_tex, sizeof(lab_probe_tex));
    VkComputePipelineCreateInfo pipe_info = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = layout, .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main"}};
    VkPipeline pipeline = VK_NULL_HANDLE;
    VK_CHECK(vkCreateComputePipelines(probe->device, VK_NULL_HANDLE, 1, &pipe_info, NULL, &pipeline));
    vkDestroyShaderModule(probe->device, module, NULL);

    VK_CHECK(vkResetFences(probe->device, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(probe->draw, 0));
    VK_CHECK(vkBeginCommandBuffer(probe->draw, &begin));
    vkCmdBindPipeline(probe->draw, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(probe->draw, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, NULL);
    vkCmdDispatch(probe->draw, (width + 7) / 8, (height + 7) / 8, 1);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(probe->draw, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &host, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    VkSubmitInfo sample_submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &probe->draw};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &sample_submit, probe->fence));
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VkMappedMemoryRange read_range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &read_range));
    if (memcmp(probe->pixels, expected, width * height * 4)) {
        lab_probe_fprintf(stderr, "texture readback mismatch for Vulkan format %d\n", (int)texture_format);
        exit(1);
    }

    vkDestroyPipeline(probe->device, pipeline, NULL);
    vkDestroyPipelineLayout(probe->device, layout, NULL);
    vkDestroyDescriptorPool(probe->device, pool, NULL);
    vkDestroyDescriptorSetLayout(probe->device, set_layout, NULL);
    vkDestroySampler(probe->device, sampler, NULL);
    vkDestroyImageView(probe->device, tex_view, NULL);
}

// A packed block is one integer attachment texel. Use a buffer bridge so
// neither a compressed color attachment nor mutable-format views are needed.
static void block_transition(VkCommandBuffer cmd, VkImage image, unsigned levels,
    unsigned layers, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
    VkPipelineStageFlags before, VkPipelineStageFlags after) {
    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = src, .dstAccessMask = dst, .oldLayout = from, .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, layers}};
    vkCmdPipelineBarrier(cmd, before, after, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void block_bridge(VkCommandBuffer cmd, VkBuffer scratch, VkImage src, VkImage dst,
    const VkBufferImageCopy *in, const VkBufferImageCopy *out) {
    vkCmdCopyImageToBuffer(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, scratch, 1, in);
    VkMemoryBarrier ready = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 1, &ready, 0, NULL, 0, NULL);
    vkCmdCopyBufferToImage(cmd, scratch, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, out);
}

static bool block_supported(VkPhysicalDevice device, const VkImageCreateInfo *info) {
    VkImageFormatProperties props;
    VkResult result = vkGetPhysicalDeviceImageFormatProperties(device, info->format,
        info->imageType, info->tiling, info->usage, info->flags, &props);
    if (result == VK_ERROR_FORMAT_NOT_SUPPORTED) return false;
    VK_CHECK(result);
    return props.maxArrayLayers >= info->arrayLayers && props.maxMipLevels >= info->mipLevels &&
        props.maxExtent.width >= info->extent.width && props.maxExtent.height >= info->extent.height &&
        (props.sampleCounts & info->samples);
}

static void run_block_pass(const Probe *probe, DeviceChoice choice, unsigned b, unsigned level) {
    enum { LAYERS = 3, LEVELS = 2, SCRATCH = 2048, OUTPUT = 4096 };
    REQUIRE((b == 8 || b == 16) && level < LEVELS);
    VkDevice device = probe->device;
    VkCommandBuffer cmd = probe->draw;
    unsigned w = 18 >> level, h = 10 >> level;
    unsigned cols = (w + 3) / 4, rows = (h + 3) / 4;
    VkImageCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .extent = {18, 10, 1}, .mipLevels = LEVELS,
        .arrayLayers = LAYERS, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .format = b == 8 ? bc1_format : VK_FORMAT_BC3_UNORM_BLOCK,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT};
    VkImageCreateInfo target = bc;
    target.extent = (VkExtent3D){cols, rows, 1};
    target.arrayLayers = target.mipLevels = 1;
    target.format = b == 8 ? VK_FORMAT_R32G32_UINT : VK_FORMAT_R32G32B32A32_UINT;
    target.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (!block_supported(choice.physical, &bc) || !block_supported(choice.physical, &target)) {
        lab_probe_printf("SKIP GPU block pass bytes=%u mip=%u unsupported image usage\n", b, level);
        return;
    }
    VkImage images[2];
    VkDeviceMemory memory[2];
    for (unsigned i = 0; i < 2; ++i) {
        VK_CHECK(vkCreateImage(device, i ? &target : &bc, NULL, &images[i]));
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, images[i], &req);
        memory[i] = allocate(device, choice.physical, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VK_CHECK(vkBindImageMemory(device, images[i], memory[i], 0));
    }
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = images[1], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = target.format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    VK_CHECK(vkCreateImageView(device, &vi, NULL, &view));
    VkAttachmentDescription attachment = {.format = target.format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1, .pColorAttachments = &ref};
    VkRenderPassCreateInfo pi = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &attachment, .subpassCount = 1, .pSubpasses = &sub};
    VkRenderPass pass;
    VK_CHECK(vkCreateRenderPass(device, &pi, NULL, &pass));
    VkFramebufferCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = pass, .attachmentCount = 1, .pAttachments = &view,
        .width = cols, .height = rows, .layers = 1};
    VkFramebuffer fb;
    VK_CHECK(vkCreateFramebuffer(device, &fi, NULL, &fb));
    VkPipeline pipeline = make_pipeline(device, probe->layout, pass, true);

    // Seed each block green with a distinct unused second endpoint. Validate
    // every byte of both mips and all layers independently of sampled color.
    VkBufferImageCopy regions[LEVELS * LAYERS];
    uint8_t reference[SCRATCH] = {0};
    size_t total = 0;
    for (unsigned i = 0; i < LEVELS * LAYERS; ++i) {
        unsigned mip = i / LAYERS;
        VkExtent3D size = {18u >> mip, 10u >> mip, 1};
        regions[i] = (VkBufferImageCopy){.bufferOffset = total, .imageExtent = size,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, i % LAYERS, 1}};
        unsigned blocks = ((size.width + 3) / 4) * ((size.height + 3) / 4);
        REQUIRE(total + blocks * b <= SCRATCH);
        for (unsigned k = 0; k < blocks; ++k, total += b) {
            if (b == 16) reference[total] = 255;
            uint8_t *color = reference + total + b - 8;
            color[0] = 0xe0;
            color[1] = 7;
            color[2] = (uint8_t)(1 + total / b);
        }
    }
    REQUIRE(OUTPUT + total <= PIXEL_BYTES);
    memcpy(probe->pixels, reference, total);
    memset(probe->pixels + OUTPUT, 0xcd, total);
    VkMappedMemoryRange mapped = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = probe->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(device, 1, &mapped));
    VkBufferImageCopy selected = regions[level * LAYERS + 1];
    // The bottom-right block is clipped along both edges at each level.
    uint8_t *last = reference + selected.bufferOffset + (cols * rows - 1) * b;
    memset(last, 0, b);
    if (b == 16) last[0] = 128;
    last[b - 7] = 0xf8;
    selected.bufferOffset = SCRATCH;
    VkBufferImageCopy packed = {.bufferOffset = SCRATCH, .imageExtent = target.extent,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}};
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkResetFences(device, 1, &probe->fence));
    VK_CHECK(vkResetCommandBuffer(cmd, 0));
    VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
    const VkPipelineStageFlags transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    const VkPipelineStageFlags color = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const VkImageLayout src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    const VkImageLayout dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkAccessFlags read = VK_ACCESS_TRANSFER_READ_BIT, write = VK_ACCESS_TRANSFER_WRITE_BIT;
    for (unsigned i = 0; i < 2; ++i)
        block_transition(cmd, images[i], i ? 1 : LEVELS, i ? 1 : LAYERS,
            VK_IMAGE_LAYOUT_UNDEFINED, dst, 0, write, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, transfer);
    vkCmdCopyBufferToImage(cmd, probe->readback, images[0], dst, LEVELS * LAYERS, regions);
    block_transition(cmd, images[0], LEVELS, LAYERS, dst, src, write, read, transfer, transfer);
    block_bridge(cmd, probe->readback, images[0], images[1], &selected, &packed);
    block_transition(cmd, images[1], 1, 1, dst, ref.layout, write,
        VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, transfer, color);
    VkRenderPassBeginInfo render = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = pass, .framebuffer = fb, .renderArea = {{0, 0}, {cols, rows}}};
    vkCmdBeginRenderPass(cmd, &render, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    VkRect2D scissor = {{(int32_t)cols - 1, (int32_t)rows - 1}, {1, 1}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    uint32_t state[5] = {b, 0, 0, 0, 0};
    vkCmdPushConstants(cmd, probe->layout, draw_stages, 0, sizeof(state), state);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    block_transition(cmd, images[1], 1, 1, ref.layout, src,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, read, color, transfer);
    block_transition(cmd, images[0], LEVELS, LAYERS, src, dst, read, write, transfer, transfer);
    block_bridge(cmd, probe->readback, images[1], images[0], &packed, &selected);
    block_transition(cmd, images[0], LEVELS, LAYERS, dst, src, write, read, transfer, transfer);
    for (unsigned i = 0; i < LEVELS * LAYERS; ++i) regions[i].bufferOffset += OUTPUT;
    vkCmdCopyImageToBuffer(cmd, images[0], src, probe->readback, LEVELS * LAYERS, regions);
    block_transition(cmd, images[0], LEVELS, LAYERS, src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        read, VK_ACCESS_SHADER_READ_BIT, transfer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = write, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd, transfer, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &cmd};
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &submit, probe->fence));
    VK_CHECK(vkWaitForFences(device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    VK_CHECK(vkInvalidateMappedMemoryRanges(device, 1, &mapped));
    REQUIRE(!memcmp(probe->pixels + OUTPUT, reference, total));
#ifdef LAB_PINNED_NVN_TEXTURE
    if (level == 1) {
        // Repack the actual GPU result into the padded 9x5 NVN fixture
        // before the sampler dispatch overwrites the readback buffer.
        uint8_t padded[3 * 256];
        memset(padded, 0xa5, sizeof(padded));
        for (unsigned i = 0; i < LAYERS; ++i) {
            size_t start = regions[LAYERS + i].bufferOffset;
            for (unsigned y = 0; y < rows; ++y)
                memcpy(padded + i * 256 + y * 64, probe->pixels + start + y * cols * b, cols * b);
        }
        lab_nvn_layered_blocks(padded, b);
        lab_probe_printf("PASS GPU block NVN roundtrip bytes=%u mip=1 layers=3\n", b);
    }
#endif
    uint8_t pixels[18 * 10 * 4];
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
        bool changed = x / 4 == cols - 1 && y / 4 == rows - 1;
        uint8_t *pixel = pixels + (y * w + x) * 4;
        pixel[0] = changed ? 255 : 0;
        pixel[1] = changed ? 0 : 255;
        pixel[2] = 0;
        pixel[3] = changed && b == 16 ? 128 : 255;
    }
    check_sampled_image(probe, images[0], bc.format, level, 1, w, h, pixels);
    vkDestroyPipeline(device, pipeline, NULL);
    vkDestroyFramebuffer(device, fb, NULL);
    vkDestroyRenderPass(device, pass, NULL);
    vkDestroyImageView(device, view, NULL);
    for (unsigned i = 0; i < 2; ++i) {
        vkDestroyImage(device, images[i], NULL);
        vkFreeMemory(device, memory[i], NULL);
    }
    lab_probe_printf("PASS GPU block pass bytes=%u mip=%u layer=1 blocks=63 sampled=%u\n", b, level, w * h);
}

static void run_texture_upload(const Probe *probe, DeviceChoice choice, int compressed,
    int copy_bc1_back, const Bc1RenderPatch *rendered_patch) {
    const VkFormat texture_format = compressed ? bc1_format : format;
    const size_t staging_bytes = compressed ? BC1_ROW_BYTES : PIXEL_BYTES;
    VkBufferCreateInfo staging_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = staging_bytes, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    VkBuffer staging = VK_NULL_HANDLE;
    VK_CHECK(vkCreateBuffer(probe->device, &staging_info, NULL, &staging));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(probe->device, staging, &req);
    VkDeviceMemory staging_mem = allocate(probe->device, choice.physical, req,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    VK_CHECK(vkBindBufferMemory(probe->device, staging, staging_mem, 0));
    void *mapped = NULL;
    VK_CHECK(vkMapMemory(probe->device, staging_mem, 0, VK_WHOLE_SIZE, 0, &mapped));
    uint8_t expected[PIXEL_BYTES];
    uint8_t bc1_source[BC1_IMAGE_BYTES + BC1_BYTES];
    if (compressed) stage_bc1(bc1_source, expected, rendered_patch);
    else stage_rgba(mapped, expected);
    VkMappedMemoryRange flush_range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = staging_mem, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &flush_range));

    // 2. Optimal-tiling 2D texture transitioned UNDEFINED -> TRANSFER_DST -> SHADER_READ_ONLY.
    VkImageCreateInfo img_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = texture_format, .extent = {SIDE, SIDE, 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
            (copy_bc1_back ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0)};
    VkImage texture = VK_NULL_HANDLE;
    VK_CHECK(vkCreateImage(probe->device, &img_info, NULL, &texture));
    vkGetImageMemoryRequirements(probe->device, texture, &req);
    VkDeviceMemory tex_mem = allocate(probe->device, choice.physical, req,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkBindImageMemory(probe->device, texture, tex_mem, 0));

    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VkSubmitInfo upload_submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &probe->draw};
    const unsigned copies = compressed ? SIDE / BC1_BLOCK + 1 : 1;
    for (unsigned copy = 0; copy < copies; ++copy) {
        const int patch = compressed && copy + 1 == copies;
        if (compressed) {
            memcpy(mapped, bc1_source + (patch ? BC1_IMAGE_BYTES : copy * BC1_ROW_BYTES),
                patch ? BC1_BYTES : BC1_ROW_BYTES);
            VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &flush_range));
        }
        VK_CHECK(vkResetFences(probe->device, 1, &probe->fence));
        VK_CHECK(vkResetCommandBuffer(probe->draw, 0));
        VK_CHECK(vkBeginCommandBuffer(probe->draw, &begin));
        if (copy == 0 || patch) {
            VkImageMemoryBarrier to_dst = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .srcAccessMask = patch ? VK_ACCESS_TRANSFER_WRITE_BIT : 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = patch ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = texture, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(probe->draw,
                patch ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_dst);
        }
        VkBufferImageCopy region = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageOffset = {patch ? BC1_PATCH_X : 0, patch ? BC1_PATCH_Y : copy * BC1_BLOCK, 0},
            .imageExtent = {patch ? BC1_BLOCK : SIDE, compressed ? BC1_BLOCK : SIDE, 1}};
        vkCmdCopyBufferToImage(probe->draw, staging, texture,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        if (copy + 1 == copies) break;
        // The next block row overwrites the same staging allocation.
        VK_CHECK(vkEndCommandBuffer(probe->draw));
        VK_CHECK(vkQueueSubmit(probe->queue, 1, &upload_submit, probe->fence));
        VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));
    }
    VkImageMemoryBarrier to_sample = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = texture, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(probe->draw, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &to_sample);
    VK_CHECK(vkEndCommandBuffer(probe->draw));
    VK_CHECK(vkQueueSubmit(probe->queue, 1, &upload_submit, probe->fence));
    VK_CHECK(vkWaitForFences(probe->device, 1, &probe->fence, VK_TRUE, UINT64_C(10000000000)));

    // Fence retired the upload: scrub and retire the staging buffer before sampling.
    memset(mapped, 0, staging_bytes);
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &flush_range));
    vkUnmapMemory(probe->device, staging_mem);
    vkDestroyBuffer(probe->device, staging, NULL);
    vkFreeMemory(probe->device, staging_mem, NULL);

    check_sampled_image(probe, texture, texture_format, 0, 0, SIDE, SIDE, expected);
#ifdef LAB_PINNED_NVN_TEXTURE
    if (copy_bc1_back) {
        const LabTextureRect box = {28, 28, 12, 12};
        const VkBufferImageCopy region = {.bufferRowLength = 16,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageOffset = {(int32_t)box.x, (int32_t)box.y, 0},
            .imageExtent = {box.w, box.h, 1}};
        const size_t row_bytes = region.bufferRowLength / BC1_BLOCK * BC1_BYTES;
        // Build the encoded-byte oracle independently of the Vulkan readback.
        memcpy(bc1_source + BC1_PATCH_Y / BC1_BLOCK * BC1_ROW_BYTES
                + BC1_PATCH_X / BC1_BLOCK * BC1_BYTES,
            bc1_source + BC1_IMAGE_BYTES, BC1_BYTES);
        copy_texture_box(probe, texture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            &region, row_bytes * (box.h / BC1_BLOCK));
        lab_nvn_roundtrip_bc1_writeback(probe->pixels, row_bytes, box, bc1_source);
        lab_probe_puts("PASS Vulkan BC1 to NVN writeback: blocks=3x3 pitch=32");
    }
#endif
    vkDestroyImage(probe->device, texture, NULL);
    vkFreeMemory(probe->device, tex_mem, NULL);
    if (rendered_patch)
        lab_probe_puts("PASS rendered RGBA to BC1 through NVN storage and Vulkan sampling");
    if (compressed) {
        lab_probe_printf("PASS BC1 bounded staging and sampler readback: buffer=%zu image=%u copies=%u\n",
            staging_bytes, (unsigned)BC1_IMAGE_BYTES, copies);
    } else {
        lab_probe_puts("PASS staged texture upload, layout transition, sampler readback and fence-gated retirement");
#ifdef LAB_PINNED_NVN_TEXTURE
        lab_probe_puts("PASS pinned NVN boxed update and block-linear conversion through Vulkan sampling");
#endif
    }
}

enum { REPLAY_SLOTS = 2, REPLAY_FRAMES = 4 };

typedef struct {
    VkImage texture;
    VkDeviceMemory texture_memory;
    VkImageView view;
    VkBuffer staging;
    VkDeviceMemory staging_memory;
    unsigned char *staging_mapping;
    VkBuffer readback;
    VkDeviceMemory readback_memory;
    unsigned char *readback_pixels;
    VkDescriptorSet set;
    VkCommandPool command_pool;
    VkCommandBuffer command;
    VkFence fence;
    unsigned char *guest_linear;
#ifdef LAB_PINNED_NVN_TEXTURE
    uint8_t *guest_blocked;
#endif
    unsigned char expected[PIXEL_BYTES];
} ReplaySlot;

static void replay_pattern(unsigned char *out, unsigned seed) {
    for (unsigned y = 0; y < SIDE; ++y) {
        for (unsigned x = 0; x < SIDE; ++x) {
            size_t off = (size_t)(y * SIDE + x) * 4u;
            out[off + 0] = (unsigned char)(x * 4u + seed);
            out[off + 1] = (unsigned char)(y * 4u + seed * 3u);
            out[off + 2] = (unsigned char)((x ^ y) * 3u + seed * 5u);
            out[off + 3] = (unsigned char)(255u - (x + y) - seed);
        }
    }
}

typedef struct {
    VkBufferImageCopy regions[LAB_TEXTURE_MAX_RECTS];
    uint32_t count;
    size_t bytes;
} ReplayUpload;

static uintptr_t replay_address(const ReplaySlot *slot) {
    return (uintptr_t)slot->guest_linear;
}

static ReplayUpload prepare_replay_upload(LabTextureCache *cache, ReplaySlot *slot) {
    LabTextureRect rects[LAB_TEXTURE_MAX_RECTS];
    ReplayUpload upload = {0};
    REQUIRE(lab_texture_cache_plan_upload(cache, replay_address(slot), rects,
        LAB_TEXTURE_MAX_RECTS, &upload.count) == LAB_TEXTURE_OK);
    if (upload.count) memset(slot->staging_mapping, 0, PIXEL_BYTES);
    for (uint32_t i = 0; i < upload.count; ++i) {
        const LabTextureRect *rect = &rects[i];
        const size_t pitch = rect->w * 4u;
        const size_t bytes = pitch * rect->h;
        REQUIRE(bytes <= PIXEL_BYTES - upload.bytes);
        uint8_t *dst = slot->staging_mapping + upload.bytes;
#ifdef LAB_PINNED_NVN_TEXTURE
        lab_nvn_replay_texture_copy(slot->guest_blocked, dst, pitch, *rect, true, NULL, NULL);
#else
        for (uint32_t row = 0; row < rect->h; ++row)
            memcpy(dst + row * pitch,
                slot->guest_linear + ((rect->y + row) * SIDE + rect->x) * 4u, pitch);
#endif
        upload.regions[i] = (VkBufferImageCopy){
            .bufferOffset = upload.bytes,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageOffset = {(int32_t)rect->x, (int32_t)rect->y, 0},
            .imageExtent = {rect->w, rect->h, 1},
        };
        upload.bytes += bytes;
    }
    memcpy(slot->expected, slot->guest_linear, PIXEL_BYTES);
    return upload;
}

typedef struct {
    LabTextureCache *cache;
    uintptr_t address;
} ReplayDirtyContext;

static void mark_replay_dirty(void *context, const LabTextureRect *rect) {
    ReplayDirtyContext *target = context;
    REQUIRE(lab_texture_cache_store(target->cache, target->address, rect) == LAB_TEXTURE_OK);
}

static void write_replay_patch(LabTextureCache *cache, ReplaySlot *slot,
    const LabTextureRect *rect, uint8_t value) {
    ReplayDirtyContext dirty = {cache, replay_address(slot)};
    const size_t pitch = rect->w * 4u;
    uint8_t *rows = slot->guest_linear + (rect->y * SIDE + rect->x) * 4u;
    for (uint32_t row = 0; row < rect->h; ++row)
        memset(rows + row * SIDE * 4u, value + row, pitch);
#ifdef LAB_PINNED_NVN_TEXTURE
    lab_nvn_replay_texture_copy(slot->guest_blocked, rows, SIDE * 4u,
        *rect, false, mark_replay_dirty, &dirty);
#else
    mark_replay_dirty(&dirty, rect);
#endif
}

static void record_replay_upload(const Probe *probe, const ReplaySlot *slot,
    VkImageLayout old_layout, const ReplayUpload *upload) {
    VkMappedMemoryRange flush_range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = slot->staging_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &flush_range));
    VkImageMemoryBarrier to_dst = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = old_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
            ? VK_ACCESS_SHADER_READ_BIT : 0,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = old_layout, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = slot->texture, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(slot->command,
        old_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
            ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &to_dst);
    vkCmdCopyBufferToImage(slot->command, slot->staging, slot->texture,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, upload->count, upload->regions);
    VkImageMemoryBarrier to_sample = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = slot->texture, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(slot->command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &to_sample);
}

static void record_replay_frame(const Probe *probe, const ReplaySlot *slot,
    VkPipeline pipeline, VkPipelineLayout layout, VkImageLayout old_layout,
    const ReplayUpload *upload) {
    VK_CHECK(vkResetCommandBuffer(slot->command, 0));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_CHECK(vkBeginCommandBuffer(slot->command, &begin));
    if (upload->count) record_replay_upload(probe, slot, old_layout, upload);
    vkCmdBindPipeline(slot->command, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(slot->command, VK_PIPELINE_BIND_POINT_COMPUTE, layout,
        0, 1, &slot->set, 0, NULL);
    vkCmdDispatch(slot->command, SIDE / 8, SIDE / 8, 1);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(slot->command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
    VK_CHECK(vkEndCommandBuffer(slot->command));
}

static VkResult submit_replay(const Probe *probe, LabTextureCache *cache,
    const ReplaySlot *slot, bool inject_allocation_failure) {
    const VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &slot->command};
    VkResult result = inject_allocation_failure ? VK_ERROR_OUT_OF_DEVICE_MEMORY
        : vkQueueSubmit(probe->queue, 1, &submit, slot->fence);
    if (result == VK_SUCCESS)
        REQUIRE(lab_texture_cache_submit_upload(cache, replay_address(slot)) == LAB_TEXTURE_OK);
    return result;
}

#ifdef LAB_HOST_REPLAY_THREADS
typedef struct {
    const Probe *probe;
    const ReplaySlot *slot;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    const ReplayUpload *upload;
} ReplayRecording;

static void *record_initial_replay(void *arg) {
    const ReplayRecording *job = arg;
    record_replay_frame(job->probe, job->slot, job->pipeline, job->layout,
        VK_IMAGE_LAYOUT_UNDEFINED, job->upload);
    return NULL;
}
#endif

static void verify_replay_frame(const Probe *probe, LabTextureCache *cache,
    const ReplaySlot *slot, unsigned frame) {
    VK_CHECK(vkWaitForFences(probe->device, 1, &slot->fence, VK_TRUE, UINT64_C(10000000000)));
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = slot->readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkInvalidateMappedMemoryRanges(probe->device, 1, &range));
    if (memcmp(slot->readback_pixels, slot->expected, PIXEL_BYTES)) {
        lab_probe_fprintf(stderr, "replay frame %u descriptor readback mismatch\n", frame);
        exit(1);
    }
    REQUIRE(lab_texture_cache_end_use(cache, replay_address(slot)) == LAB_TEXTURE_OK);
}

#ifdef LAB_HOST_PIPELINE_CACHE
static LabPipelineCacheIdentity cache_identity(const VkPhysicalDeviceProperties *props,
    const LabPipelineKey *recipe) {
    const uint64_t recipe_fields[] = {recipe->build, recipe->shader, recipe->state};
    return (LabPipelineCacheIdentity){
        .build = lab_pipeline_hash_bytes(recipe_fields, sizeof(recipe_fields)),
        .driver = recipe->driver ^ lab_pipeline_cache_checksum(props->pipelineCacheUUID, VK_UUID_SIZE),
        .gpu = ((uint64_t)props->vendorID << 32) | props->deviceID,
    };
}

#ifdef LAB_PERSISTENT_PIPELINE_CACHE
static size_t read_persistent_cache(const char *path, const VkPhysicalDeviceProperties *props,
    const LabPipelineCacheIdentity *identity, uint8_t *artifact, size_t capacity,
    const uint8_t **blob) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    size_t used = fread(artifact, 1, capacity, file);
    int complete = fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !complete) return 0;
    size_t bytes;
    if (lab_pipeline_cache_decode(artifact, used, identity, blob, &bytes)
            != LAB_PIPELINE_CACHE_OK || bytes < sizeof(VkPipelineCacheHeaderVersionOne)) return 0;
    VkPipelineCacheHeaderVersionOne header;
    memcpy(&header, *blob, sizeof(header));
    if (header.headerSize != sizeof(header)
        || header.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE
        || header.vendorID != props->vendorID || header.deviceID != props->deviceID
        || memcmp(header.pipelineCacheUUID, props->pipelineCacheUUID, VK_UUID_SIZE)) return 0;
    return bytes;
}

static void publish_persistent_cache(const char *path, VkDevice device, VkPipelineCache cache,
    const LabPipelineCacheIdentity *identity) {
    uint8_t driver[LAB_PIPELINE_CACHE_MAX_BLOB];
    size_t bytes = sizeof(driver);
    if (vkGetPipelineCacheData(device, cache, &bytes, driver) != VK_SUCCESS) {
        lab_probe_puts("persistent_pipeline_cache=unavailable");
        return;
    }
    uint8_t artifact[LAB_PIPELINE_CACHE_HEADER_BYTES + LAB_PIPELINE_CACHE_MAX_BLOB];
    size_t used = lab_pipeline_cache_encode(artifact, sizeof(artifact), identity, driver, bytes);
    REQUIRE(used);
    // Persistence is optional. A storage failure must leave replay usable.
    lab_probe_puts(plat_file_write_atomic(path, artifact, used)
        ? "persistent_pipeline_cache=published"
        : "persistent_pipeline_cache=publication_failed");
}
#endif

static VkPipelineCache reload_driver_cache(VkDevice device, VkPipelineCache source,
    const VkPhysicalDeviceProperties *props, const LabPipelineKey *recipe) {
    size_t bytes = 0;
    VK_CHECK(vkGetPipelineCacheData(device, source, &bytes, NULL));
    if (bytes > LAB_PIPELINE_CACHE_MAX_BLOB) {
        lab_probe_printf("pipeline_cache_roundtrip=skipped size=%zu limit=%u\n", bytes,
            (unsigned)LAB_PIPELINE_CACHE_MAX_BLOB);
        return VK_NULL_HANDLE;
    }
    uint8_t driver_data[LAB_PIPELINE_CACHE_MAX_BLOB];
    REQUIRE(bytes >= sizeof(VkPipelineCacheHeaderVersionOne));
    VK_CHECK(vkGetPipelineCacheData(device, source, &bytes, driver_data));
    REQUIRE(bytes >= sizeof(VkPipelineCacheHeaderVersionOne));

    const LabPipelineCacheIdentity identity = cache_identity(props, recipe);
    uint8_t artifact[LAB_PIPELINE_CACHE_HEADER_BYTES + LAB_PIPELINE_CACHE_MAX_BLOB];
    const size_t encoded = lab_pipeline_cache_encode(artifact, sizeof(artifact), &identity,
        driver_data, bytes);
    REQUIRE(encoded);
    FILE *file = tmpfile();
    REQUIRE(file && fwrite(artifact, 1, encoded, file) == encoded && !fflush(file));
    REQUIRE(!fseek(file, 0, SEEK_SET));
    memset(artifact, 0, sizeof(artifact));
    REQUIRE(fread(artifact, 1, encoded, file) == encoded && fgetc(file) == EOF && !ferror(file));
    REQUIRE(!fclose(file));

    const uint8_t *blob = NULL;
    size_t blob_bytes = 0;
    LabPipelineCacheIdentity stale = identity;
    stale.build ^= 1;
    REQUIRE(lab_pipeline_cache_decode(artifact, encoded, &stale, &blob, &blob_bytes)
        == LAB_PIPELINE_CACHE_STALE_BUILD && !blob && !blob_bytes);
    artifact[encoded - 1] ^= 1;
    REQUIRE(lab_pipeline_cache_decode(artifact, encoded, &identity, &blob, &blob_bytes)
        == LAB_PIPELINE_CACHE_BAD_BLOB && !blob && !blob_bytes);
    artifact[encoded - 1] ^= 1;
    REQUIRE(lab_pipeline_cache_decode(artifact, encoded, &identity, &blob, &blob_bytes)
        == LAB_PIPELINE_CACHE_OK && blob_bytes == bytes && !memcmp(blob, driver_data, bytes));
    VkPipelineCacheHeaderVersionOne header;
    memcpy(&header, blob, sizeof(header));
    REQUIRE(header.headerSize == sizeof(header)
        && header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE
        && header.vendorID == props->vendorID && header.deviceID == props->deviceID
        && !memcmp(header.pipelineCacheUUID, props->pipelineCacheUUID, VK_UUID_SIZE));
    VkPipelineCacheCreateInfo load = {.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize = blob_bytes, .pInitialData = blob};
    VkPipelineCache restored = VK_NULL_HANDLE;
    VK_CHECK(vkCreatePipelineCache(device, &load, NULL, &restored));
    lab_probe_printf("pipeline_cache_blob_bytes=%zu pipeline_cache_payload_bytes=%zu\n",
        blob_bytes, blob_bytes - sizeof(header));
    return restored;
}
#endif

#ifdef LAB_HOST_PIPELINE_CACHE
#include "romfs_index.h"
// Train on two successful traversals, then reclaim every byte. Only a
// generation-checked read of both dependencies can announce a recipe.
static void hint_replay_pipeline(LabPipelineWarmup *warmup, const LabPipelineKey *recipe,
                                 const uint64_t state[2]) {
    const LabRomfsSourceEntry files[] = {
        {"tex/shader-id", 0, 8}, {"other", 8, 8}, {"tex/state", 16, 16}
    };
    uint8_t data[32] = {0};
    memcpy(data, &recipe->shader, 8);
    memcpy(data + 16, state, 16);
    LabRomfsIndex index = {0};
    REQUIRE(lab_romfs_index_build(&index, data, sizeof(data), recipe->build, files, 3)
        == LAB_ROMFS_OK);
    index.cache.policy = LAB_RESOURCE_LEARN_ORDER;
    for (unsigned pass = 0; pass < 3; ++pass) {
        lab_resource_sequence_end(&index.cache);
        lab_resource_cache_reclaim(&index.cache, 0);
        lab_resource_cache_reclaim(&index.cache, 24);
        size_t bytes;
        uint64_t shader;
        uint8_t fixed[16];
        REQUIRE(lab_romfs_index_read_cached(&index, data, sizeof(data), recipe->build,
            files[0].path, (uint8_t *)&shader, sizeof(shader), &bytes) == LAB_ROMFS_OK && bytes == 8);
        if (pass == 2) {
            REQUIRE(index.cache.prefetched_bytes == 16);
            REQUIRE(lab_romfs_index_read_cached(&index, data, sizeof(data), recipe->build + 1,
                files[2].path, fixed, sizeof(fixed), &bytes) == LAB_ROMFS_STALE);
            data[16] ^= 1;
            REQUIRE(lab_romfs_index_read_cached(&index, data, sizeof(data), recipe->build,
                files[2].path, fixed, sizeof(fixed), &bytes) == LAB_ROMFS_CORRUPT);
            data[16] ^= 1;
        }
        REQUIRE(lab_romfs_index_read_cached(&index, data, sizeof(data), recipe->build,
            files[2].path, fixed, sizeof(fixed), &bytes) == LAB_ROMFS_OK && bytes == 16);
        if (pass == 2) {
            LabPipelineKey key = lab_pipeline_key(recipe->build, recipe->driver,
                shader, lab_pipeline_hash_bytes(fixed, bytes));
            REQUIRE(lab_pipeline_warmup_request(warmup, &key, LAB_PIPELINE_RESOURCE_HINT));
        }
    }
    REQUIRE(index.cache.hits == 1 && index.cache.misses == 5 &&
        index.cache.useful_prefetch_bytes == 16 && !index.cache.wasted_prefetch_bytes &&
        index.cache.backing_bytes == 72);
}
#endif

#ifdef LAB_VIDEO_REPLAY
#include "codec_fixture.h"
typedef struct {
    const Probe *probe;
    LabTextureCache *cache;
    ReplaySlot *slots;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    unsigned frames;
} VideoReplay;

static bool replay_video(void *context, const uint8_t *rgba, size_t bytes,
                         uint64_t pts, uint64_t retired) {
    VideoReplay *video = context;
    ReplaySlot *slot = &video->slots[video->frames % REPLAY_SLOTS];
    REQUIRE(bytes == PIXEL_BYTES && retired >= pts && retired - pts < LAB_GRAIN);
    // Both slots were retired by the descriptor test. Each subsequent picture
    // waits for readback before its source, descriptors or staging may be reused.
    VK_CHECK(vkResetFences(video->probe->device, 1, &slot->fence));
    memcpy(slot->guest_linear, rgba, bytes);
    const LabTextureRect full = {0, 0, SIDE, SIDE};
    ReplayDirtyContext dirty = {video->cache, replay_address(slot)};
#ifdef LAB_PINNED_NVN_TEXTURE
    lab_nvn_replay_texture_copy(slot->guest_blocked, slot->guest_linear, SIDE * 4u,
        full, false, mark_replay_dirty, &dirty);
#else
    mark_replay_dirty(&dirty, &full);
#endif
    const ReplayUpload upload = prepare_replay_upload(video->cache, slot);
    REQUIRE(upload.count == 1 && upload.bytes == bytes);
    record_replay_frame(video->probe, slot, video->pipeline, video->layout,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, &upload);
    VK_CHECK(submit_replay(video->probe, video->cache, slot, false));
    verify_replay_frame(video->probe, video->cache, slot, video->frames);
    REQUIRE(!memcmp(slot->readback_pixels, rgba, bytes));
    ++video->frames;
    return true;
}
#endif

static void run_descriptor_replay(const Probe *probe, DeviceChoice choice) {
    VkDescriptorSetLayoutBinding bindings[2] = {
        {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
        {.binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
    };
    VkDescriptorSetLayoutCreateInfo set_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, .pBindings = bindings};
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorSetLayout(probe->device, &set_info, NULL, &set_layout));
    VkDescriptorPoolSize pool_sizes[2] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, REPLAY_SLOTS},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, REPLAY_SLOTS},
    };
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = REPLAY_SLOTS, .poolSizeCount = 2, .pPoolSizes = pool_sizes};
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorPool(probe->device, &pool_info, NULL, &pool));
    VkPipelineLayoutCreateInfo layout_info = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &set_layout};
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreatePipelineLayout(probe->device, &layout_info, NULL, &layout));
    // Key the synthetic replay pipeline recipe by build identity, device driver,
    // prepared SPIR-V and fixed state. A cold request builds once; a warm request
    // must hit the same recipe without another build.
    const VkPhysicalDeviceProperties *props = &choice.properties;
    uint64_t driver_fields[3] = {props->vendorID, props->deviceID, props->driverVersion};
    uint64_t driver_hash = lab_pipeline_hash_bytes(driver_fields, sizeof(driver_fields))
        ^ lab_pipeline_hash_bytes(props->deviceName, strlen(props->deviceName));
    uint64_t state_fields[2] = {(uint64_t)format, (uint64_t)SIDE};
    uint64_t build_hash = lab_pipeline_hash_bytes(
        "totk-ps4-lab/pipeline-recipe/1", sizeof("totk-ps4-lab/pipeline-recipe/1") - 1);
    LabPipelineKey recipe_key = lab_pipeline_key(build_hash, driver_hash,
        lab_pipeline_hash_bytes(lab_probe_tex, sizeof(lab_probe_tex)),
        lab_pipeline_hash_bytes(state_fields, sizeof(state_fields)));
    LabPipelineWarmup warmup;
    lab_pipeline_warmup_init(&warmup, build_hash);
    // Simulate a burst of predictions followed by a resource hint and
    // the required replay recipe. This tick can build only one pipeline.
    LabPipelineKey hint = recipe_key;
    for (unsigned i = 1; i <= LAB_PIPELINE_WARMUP_QUEUE; ++i) {
        hint.state = recipe_key.state ^ i;
        REQUIRE(lab_pipeline_warmup_request(&warmup, &hint, LAB_PIPELINE_PREDICTED));
    }
    hint.state = recipe_key.state ^ (LAB_PIPELINE_WARMUP_QUEUE + 1);
    REQUIRE(!lab_pipeline_warmup_request(&warmup, &hint, LAB_PIPELINE_PREDICTED));
    REQUIRE(lab_pipeline_warmup_request(&warmup, &hint, LAB_PIPELINE_RESOURCE_HINT));
#ifdef LAB_HOST_PIPELINE_CACHE
    hint_replay_pipeline(&warmup, &recipe_key, state_fields);
#endif
    REQUIRE(lab_pipeline_warmup_enqueue(&warmup, &recipe_key));
#ifdef LAB_HOST_PIPELINE_CACHE
    REQUIRE(warmup.promoted == 1 && warmup.coalesced == 1);
    lab_probe_puts("PASS resource-driven pipeline promotion: learned_bytes=16 wasted=0 promotions=1");
#endif
    LabPipelineKey queued_key = {0};
    REQUIRE(lab_pipeline_warmup_next(&warmup, &queued_key));
    REQUIRE(queued_key.build == recipe_key.build && queued_key.driver == recipe_key.driver &&
        queued_key.shader == recipe_key.shader && queued_key.state == recipe_key.state);
    REQUIRE(warmup.rejected == 1 && warmup.displaced == 2 && warmup.queued == 3);
    uint32_t cached_recipe = 0;
    REQUIRE(!lab_pipeline_warmup_lookup(&warmup, &queued_key, &cached_recipe));
    VkShaderModule module = load_shader(probe->device, lab_probe_tex, sizeof(lab_probe_tex));
    VkComputePipelineCreateInfo pipe_info = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout = layout, .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main"}};
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineCache cache = VK_NULL_HANDLE;
#ifdef LAB_HOST_PIPELINE_CACHE
    VkPipelineCacheCreateInfo initial = {.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
#ifdef LAB_PERSISTENT_PIPELINE_CACHE
    const char *cache_path = getenv("TOTK_LAB_PIPELINE_CACHE");
    const LabPipelineCacheIdentity identity = cache_identity(props, &recipe_key);
    uint8_t artifact[LAB_PIPELINE_CACHE_HEADER_BYTES + LAB_PIPELINE_CACHE_MAX_BLOB];
    if (cache_path && *cache_path) {
        const uint8_t *blob = NULL;
        initial.initialDataSize = read_persistent_cache(cache_path, props, &identity,
            artifact, sizeof(artifact), &blob);
        if (initial.initialDataSize) initial.pInitialData = blob;
        lab_probe_puts(initial.initialDataSize ? "persistent_pipeline_cache=loaded"
                                     : "persistent_pipeline_cache=cold");
    }
#endif
    VK_CHECK(vkCreatePipelineCache(probe->device, &initial, NULL, &cache));
#endif
    VK_CHECK(vkCreateComputePipelines(probe->device, cache, 1, &pipe_info, NULL, &pipeline));
    VkPipeline clean_pipeline = pipeline;
#ifdef LAB_HOST_PIPELINE_CACHE
    VkPipelineCache restored = reload_driver_cache(probe->device, cache, props, &recipe_key);
    if (restored) {
        VK_CHECK(vkCreateComputePipelines(probe->device, restored, 1, &pipe_info, NULL, &clean_pipeline));
        vkDestroyPipelineCache(probe->device, restored, NULL);
    }
#endif
    vkDestroyShaderModule(probe->device, module, NULL);
    REQUIRE(lab_pipeline_warmup_publish(&warmup, &queued_key, 1));
    REQUIRE(lab_pipeline_warmup_lookup(&warmup, &recipe_key, &cached_recipe)
        && cached_recipe == 1);
    lab_probe_printf("PASS pipeline warmup priority: rejected=%llu displaced=%llu required_builds=%llu deferred=%u\n",
        (unsigned long long)warmup.rejected, (unsigned long long)warmup.displaced,
        (unsigned long long)warmup.consumed, warmup.queued);
    lab_probe_printf("pipeline_warmup_queue=%u pipeline_cold_misses=%llu pipeline_warm_hits=%llu\n",
        (unsigned)LAB_PIPELINE_WARMUP_QUEUE, (unsigned long long)warmup.misses,
        (unsigned long long)warmup.hits);
    VkSamplerCreateInfo sampler_info = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSampler sampler = VK_NULL_HANDLE;
    VK_CHECK(vkCreateSampler(probe->device, &sampler_info, NULL, &sampler));
    VkCommandPoolCreateInfo command_pool_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = choice.family};
    ReplaySlot slots[REPLAY_SLOTS] = {{0}};
    LabTextureCache textures;
    lab_texture_cache_init(&textures);
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i) {
        ReplaySlot *slot = &slots[i];
        VkImageCreateInfo img_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = {SIDE, SIDE, 1},
            .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
        VK_CHECK(vkCreateImage(probe->device, &img_info, NULL, &slot->texture));
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(probe->device, slot->texture, &req);
        slot->texture_memory = allocate(probe->device, choice.physical, req,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VK_CHECK(vkBindImageMemory(probe->device, slot->texture, slot->texture_memory, 0));
        VkImageViewCreateInfo view_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = slot->texture, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VK_CHECK(vkCreateImageView(probe->device, &view_info, NULL, &slot->view));
        VkBufferCreateInfo staging_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = PIXEL_BYTES, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
        VK_CHECK(vkCreateBuffer(probe->device, &staging_info, NULL, &slot->staging));
        vkGetBufferMemoryRequirements(probe->device, slot->staging, &req);
        slot->staging_memory = allocate(probe->device, choice.physical, req,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        VK_CHECK(vkBindBufferMemory(probe->device, slot->staging, slot->staging_memory, 0));
        void *mapped = NULL;
        VK_CHECK(vkMapMemory(probe->device, slot->staging_memory, 0, VK_WHOLE_SIZE, 0, &mapped));
        slot->staging_mapping = mapped;
        VkBufferCreateInfo read_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = PIXEL_BYTES,
            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        VK_CHECK(vkCreateBuffer(probe->device, &read_info, NULL, &slot->readback));
        vkGetBufferMemoryRequirements(probe->device, slot->readback, &req);
        slot->readback_memory = allocate(probe->device, choice.physical, req,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        VK_CHECK(vkBindBufferMemory(probe->device, slot->readback, slot->readback_memory, 0));
        mapped = NULL;
        VK_CHECK(vkMapMemory(probe->device, slot->readback_memory, 0, VK_WHOLE_SIZE, 0, &mapped));
        slot->readback_pixels = mapped;
        VkDescriptorSetAllocateInfo set_alloc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &set_layout};
        VK_CHECK(vkAllocateDescriptorSets(probe->device, &set_alloc, &slot->set));
        VkDescriptorImageInfo desc_image = {.sampler = sampler, .imageView = slot->view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo desc_buf = {slot->readback, 0, PIXEL_BYTES};
        VkWriteDescriptorSet writes[2] = {
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = slot->set, .dstBinding = 0,
             .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
             .pImageInfo = &desc_image},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = slot->set, .dstBinding = 1,
             .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
             .pBufferInfo = &desc_buf},
        };
        vkUpdateDescriptorSets(probe->device, 2, writes, 0, NULL);
        VK_CHECK(vkCreateCommandPool(probe->device, &command_pool_info, NULL, &slot->command_pool));
        VkCommandBufferAllocateInfo command_alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = slot->command_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        VK_CHECK(vkAllocateCommandBuffers(probe->device, &command_alloc, &slot->command));
        VkFenceCreateInfo fence_info = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VK_CHECK(vkCreateFence(probe->device, &fence_info, NULL, &slot->fence));
    }

#ifdef LAB_HOST_REPLAY_THREADS
    LabRecorderRing recorder_ring;
    lab_recorder_ring_init(&recorder_ring, REPLAY_SLOTS);
    uint32_t ring_sequence = 0;
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i)
        REQUIRE(lab_recorder_ring_handoff(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
            && ring_sequence == i);
    // A full bounded ring rejects the next handoff without dropping queued work.
    REQUIRE(lab_recorder_ring_handoff(&recorder_ring, &ring_sequence) == LAB_RECORDER_FULL
        && recorder_ring.backpressure == 1);
#endif
    const unsigned seeds[REPLAY_SLOTS] = {0x11u, 0x27u};
    ReplayUpload full_uploads[REPLAY_SLOTS];
#ifdef LAB_HOST_REPLAY_THREADS
    ReplayRecording recordings[REPLAY_SLOTS];
    pthread_t recorders[REPLAY_SLOTS];
#endif
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i) {
        ReplaySlot *slot = &slots[i];
        slot->guest_linear = malloc(PIXEL_BYTES);
        REQUIRE(slot->guest_linear);
        replay_pattern(slot->guest_linear, seeds[i]);
#ifdef LAB_PINNED_NVN_TEXTURE
        slot->guest_blocked = lab_nvn_replay_texture_create(slot->guest_linear, PIXEL_BYTES);
#endif
        LabTextureEntry *entry;
        REQUIRE(lab_texture_cache_acquire(&textures, replay_address(slot), SIDE, SIDE, 1,
            &entry) == LAB_TEXTURE_OK);
        full_uploads[i] = prepare_replay_upload(&textures, slot);
        REQUIRE(full_uploads[i].count == 1 && full_uploads[i].bytes == PIXEL_BYTES);
#ifdef LAB_HOST_REPLAY_THREADS
        recordings[i] = (ReplayRecording){probe, &slots[i], pipeline, layout, &full_uploads[i]};
        REQUIRE(pthread_create(&recorders[i], NULL, record_initial_replay, &recordings[i]) == 0);
#else
        record_replay_frame(probe, &slots[i], pipeline, layout,
            VK_IMAGE_LAYOUT_UNDEFINED, &full_uploads[i]);
#endif
    }
#ifdef LAB_HOST_REPLAY_THREADS
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i)
        REQUIRE(pthread_join(recorders[i], NULL) == 0);
#endif
    // Command-pool ownership returns to this thread before ordered submission.
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i) {
        VK_CHECK(submit_replay(probe, &textures, &slots[i], false));
    }
#ifdef LAB_HOST_REPLAY_THREADS
    for (unsigned i = 0; i < REPLAY_SLOTS; ++i) {
        REQUIRE(lab_recorder_ring_next(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
            && ring_sequence == i);
        REQUIRE(lab_recorder_ring_submit(&recorder_ring, i) == LAB_RECORDER_OK);
    }
#endif
    // Guest writes can arrive while the preceding GPU snapshot still owns
    // the image and staging allocation. They affect the next submission only.
    const LabTextureRect first_patch = {LAB_TEXTURE_PATCH_X, LAB_TEXTURE_PATCH_Y,
        LAB_TEXTURE_PATCH_WIDTH, LAB_TEXTURE_PATCH_HEIGHT};
    const LabTextureRect second_patch = {52, 31, 2, 2};
    write_replay_patch(&textures, &slots[0], &first_patch, 0xCB);
    write_replay_patch(&textures, &slots[0], &second_patch, 0x73);
    LabTextureRect blocked_upload[LAB_TEXTURE_MAX_RECTS];
    uint32_t blocked_count;
    REQUIRE(lab_texture_cache_upload(&textures, replay_address(&slots[0]), blocked_upload,
        LAB_TEXTURE_MAX_RECTS, &blocked_count) == LAB_TEXTURE_BUSY && blocked_count == 0);
    REQUIRE(lab_texture_cache_release(&textures, replay_address(&slots[0])) == LAB_TEXTURE_BUSY);

    // Retire slot 0, then reuse its texture, staging buffer and descriptor set.
    verify_replay_frame(probe, &textures, &slots[0], 0);
    VK_CHECK(vkResetFences(probe->device, 1, &slots[0].fence));
#ifdef LAB_HOST_REPLAY_THREADS
    REQUIRE(lab_recorder_ring_complete_fence(&recorder_ring, 0) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_reuse(&recorder_ring, 0) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_handoff(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
        && ring_sequence == 2);
#endif
    LabStaging replay_staging;
    LabUpload replay_upload;
    uint64_t stage_offset = 0;
    uint64_t optional_offset = 0;
    uint64_t staging_reclaimed = 0;
    uint64_t timeline_destroyed = 0;
    unsigned upload_batch = 0;
    unsigned flushed_batch = 0;
    bool upload_done = false;
    lab_staging_init(&replay_staging);
    REQUIRE(lab_staging_reserve(&replay_staging, 64, 1, 128, 64, 0) == LAB_STAGING_OK);
    lab_upload_init(&replay_upload);
    REQUIRE(lab_upload_fail_step(&replay_upload, LAB_UPLOAD_STEP_SUBMIT, true) == LAB_UPLOAD_OK);
    REQUIRE(lab_staging_new_op(&replay_staging) == LAB_STAGING_OK);
    REQUIRE(lab_upload_begin(&replay_upload, &upload_batch) == LAB_UPLOAD_OK);
    const ReplayUpload abandoned = prepare_replay_upload(&textures, &slots[0]);
    REQUIRE(lab_staging_stage(&replay_staging, abandoned.bytes, 16, &stage_offset) == LAB_STAGING_OK
        && stage_offset == 0);
    REQUIRE(lab_upload_stage(&replay_upload, abandoned.bytes) == LAB_UPLOAD_OK);
    record_replay_frame(probe, &slots[0], pipeline, layout,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, &abandoned);
    const uint64_t uploads_before_retry = textures.uploads;
    REQUIRE(submit_replay(probe, &textures, &slots[0], true) == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    REQUIRE(lab_upload_flush(&replay_upload, &flushed_batch) == LAB_UPLOAD_FAULT);
    REQUIRE(replay_upload.inflight == 0 && !replay_upload.open && replay_upload.faults == 1);
    REQUIRE(lab_staging_end_op(&replay_staging) == LAB_STAGING_OK);
    REQUIRE(textures.uploads == uploads_before_retry);
    REQUIRE(lab_texture_cache_end_use(&textures, replay_address(&slots[0])) == LAB_TEXTURE_PENDING);
    REQUIRE(lab_texture_cache_plan_upload(&textures, replay_address(&slots[1]), blocked_upload,
        LAB_TEXTURE_MAX_RECTS, &blocked_count) == LAB_TEXTURE_BUSY && blocked_count == 0);

    // Change one dirty rectangle after rejection. The retry must stage the
    // new bytes and retain the other rectangle from the abandoned recording.
    write_replay_patch(&textures, &slots[0], &first_patch, 0x93);
    REQUIRE(lab_upload_fail_step(&replay_upload, LAB_UPLOAD_STEP_NONE, false) == LAB_UPLOAD_OK);
    REQUIRE(lab_staging_new_op(&replay_staging) == LAB_STAGING_OK);
    REQUIRE(lab_upload_begin(&replay_upload, &upload_batch) == LAB_UPLOAD_OK);
    const ReplayUpload patch_upload = prepare_replay_upload(&textures, &slots[0]);
    REQUIRE(patch_upload.count == 2 && patch_upload.bytes ==
        (first_patch.w * first_patch.h + second_patch.w * second_patch.h) * 4u);
    REQUIRE(lab_staging_stage(&replay_staging, patch_upload.bytes, 16, &stage_offset) == LAB_STAGING_OK);
    REQUIRE(lab_staging_try(&replay_staging, 80, 16, &optional_offset) == LAB_STAGING_SHORT);
    REQUIRE(lab_staging_stage(&replay_staging, 80, 16, &stage_offset) == LAB_STAGING_OK
        && replay_staging.spare_touched);
    REQUIRE(lab_upload_stage(&replay_upload, patch_upload.bytes) == LAB_UPLOAD_OK);
    record_replay_frame(probe, &slots[0], pipeline, layout,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, &patch_upload);
    REQUIRE(abandoned.count == patch_upload.count && abandoned.bytes == patch_upload.bytes);
    VK_CHECK(submit_replay(probe, &textures, &slots[0], false));
    REQUIRE(lab_upload_flush(&replay_upload, &flushed_batch) == LAB_UPLOAD_OK
        && replay_upload.inflight == 1);
    REQUIRE(textures.uploads == uploads_before_retry + 1);
#ifdef LAB_HOST_REPLAY_THREADS
    REQUIRE(lab_recorder_ring_next(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
        && ring_sequence == 2);
    REQUIRE(lab_recorder_ring_submit(&recorder_ring, 2) == LAB_RECORDER_OK);
#endif
    // Slot 1 remained submitted during slot 0's retirement and reuse.
    verify_replay_frame(probe, &textures, &slots[1], 1);
    verify_replay_frame(probe, &textures, &slots[0], 2);
    REQUIRE(lab_upload_complete(&replay_upload, flushed_batch) == LAB_UPLOAD_OK);
    REQUIRE(lab_upload_poll(&replay_upload, flushed_batch, &upload_done) == LAB_UPLOAD_OK
        && upload_done);
    REQUIRE(lab_upload_collect(&replay_upload, &timeline_destroyed) == LAB_UPLOAD_OK);
    const bool spare_touched = replay_staging.spare_touched;
    REQUIRE(lab_staging_end_op(&replay_staging) == LAB_STAGING_OK);
    REQUIRE(lab_staging_trim(&replay_staging, &staging_reclaimed) == LAB_STAGING_OK);
    REQUIRE(replay_upload.freed == 1 && replay_upload.retired == 1
        && replay_upload.faults == 1 && replay_upload.submits == 2
        && spare_touched && !replay_staging.spare_touched
        && replay_staging.short_allocs == 1);
    lab_probe_puts("PASS Vulkan replay upload retry: rejected=1 rectangles=2 bytes=52 retired=1");
    lab_probe_printf("PASS Vulkan replay staging and upload lifecycle: "
        "faults=%u submits=%u freed=%u retired=%u spare_touched=%u short_opt=%u reclaimed=%llu\n",
        replay_upload.faults, replay_upload.submits, replay_upload.freed,
        replay_upload.retired, spare_touched ? 1u : 0u,
        replay_staging.short_allocs, (unsigned long long)staging_reclaimed);
#ifdef LAB_HOST_REPLAY_THREADS
    REQUIRE(lab_recorder_ring_complete_fence(&recorder_ring, 1) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_reuse(&recorder_ring, 1) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_complete_fence(&recorder_ring, 2) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_reuse(&recorder_ring, 2) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_handoff(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
        && ring_sequence == 3);
#endif

    // Clear stale readback so the clean frame must actually sample the resident image.
    memset(slots[0].readback_pixels, 0, PIXEL_BYTES);
    VkMappedMemoryRange clean_readback = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
        .memory = slots[0].readback_memory, .size = VK_WHOLE_SIZE};
    VK_CHECK(vkFlushMappedMemoryRanges(probe->device, 1, &clean_readback));
    VK_CHECK(vkResetFences(probe->device, 1, &slots[0].fence));
    const ReplayUpload clean_upload = prepare_replay_upload(&textures, &slots[0]);
    REQUIRE(clean_upload.count == 0 && clean_upload.bytes == 0);
    record_replay_frame(probe, &slots[0], clean_pipeline, layout,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, &clean_upload);
    VK_CHECK(submit_replay(probe, &textures, &slots[0], false));
#ifdef LAB_HOST_REPLAY_THREADS
    REQUIRE(lab_recorder_ring_next(&recorder_ring, &ring_sequence) == LAB_RECORDER_OK
        && ring_sequence == 3);
    REQUIRE(lab_recorder_ring_submit(&recorder_ring, 3) == LAB_RECORDER_OK);
#endif
    verify_replay_frame(probe, &textures, &slots[0], 3);
#ifdef LAB_HOST_PIPELINE_CACHE
#ifdef LAB_PERSISTENT_PIPELINE_CACHE
    if (cache_path && *cache_path)
        publish_persistent_cache(cache_path, probe->device, cache, &identity);
#endif
    vkDestroyPipelineCache(probe->device, cache, NULL);
    if (clean_pipeline != pipeline) {
        lab_probe_puts("PASS Vulkan pipeline cache file roundtrip and readback");
        vkDestroyPipeline(probe->device, clean_pipeline, NULL);
    }
#endif
#ifdef LAB_HOST_REPLAY_THREADS
    REQUIRE(lab_recorder_ring_complete_fence(&recorder_ring, 3) == LAB_RECORDER_OK);
    REQUIRE(lab_recorder_ring_reuse(&recorder_ring, 3) == LAB_RECORDER_OK);
    REQUIRE(recorder_ring.order_count == 4 && recorder_ring.order[0] == 0
        && recorder_ring.order[1] == 1 && recorder_ring.order[2] == 2
        && recorder_ring.order[3] == 3);
    REQUIRE(recorder_ring.backpressure == 1 && recorder_ring.reused == 4
        && recorder_ring.fences == 4 && recorder_ring.fence_refusals == 0
        && recorder_ring.reuse_refusals == 0);
    lab_probe_printf("recorder_ring_capacity=%u recorder_ring_backpressure=%llu "
        "recorder_ring_fence_reused=%llu\n", (unsigned)REPLAY_SLOTS,
        (unsigned long long)recorder_ring.backpressure,
        (unsigned long long)recorder_ring.reused);
    lab_probe_puts("PASS bounded producer and recorder handoff with full-ring backpressure");
#endif
    lab_probe_printf("replay_slots=%u replay_frames=%u replay_reuse_after_retire=yes\n",
        (unsigned)REPLAY_SLOTS, (unsigned)REPLAY_FRAMES);
    REQUIRE(textures.uploads == 3 && textures.evictions == 0);
    lab_probe_puts("PASS dirty texture rectangle and clean resident replay");
#ifdef LAB_PINNED_NVN_TEXTURE
    lab_probe_puts("PASS pinned NVN texel entry points and cache-driven Vulkan upload");
#endif
    lab_probe_printf("PASS cache-driven Vulkan texture replay: full=%d dirty_regions=%u dirty_bytes=%zu clean=%u\n",
        REPLAY_SLOTS, patch_upload.count, patch_upload.bytes, clean_upload.count);
#ifdef LAB_HOST_REPLAY_THREADS
    lab_probe_puts("PASS independent replay recording threads and ordered queue submission");
#endif

#ifdef LAB_VIDEO_REPLAY
    VideoReplay video = {probe, &textures, slots, pipeline, layout, 0};
    lab_codec_fixture(replay_video, &video);
    REQUIRE(video.frames == 60 && textures.uploads == 3 + video.frames && !textures.evictions);
    lab_probe_puts("PASS audio-paced VP9 Vulkan replay: frames=60 bytes=983040");
#endif

    for (unsigned i = 0; i < REPLAY_SLOTS; ++i) {
        ReplaySlot *slot = &slots[i];
        REQUIRE(lab_texture_cache_release(&textures, replay_address(slot)) == LAB_TEXTURE_OK);
        free(slot->guest_linear);
#ifdef LAB_PINNED_NVN_TEXTURE
        free(slot->guest_blocked);
#endif
        vkDestroyFence(probe->device, slot->fence, NULL);
        vkDestroyCommandPool(probe->device, slot->command_pool, NULL);
        vkUnmapMemory(probe->device, slot->readback_memory);
        vkDestroyBuffer(probe->device, slot->readback, NULL);
        vkFreeMemory(probe->device, slot->readback_memory, NULL);
        vkUnmapMemory(probe->device, slot->staging_memory);
        vkDestroyBuffer(probe->device, slot->staging, NULL);
        vkFreeMemory(probe->device, slot->staging_memory, NULL);
        vkDestroyImageView(probe->device, slot->view, NULL);
        vkDestroyImage(probe->device, slot->texture, NULL);
        vkFreeMemory(probe->device, slot->texture_memory, NULL);
    }
    vkDestroySampler(probe->device, sampler, NULL);
    vkDestroyPipeline(probe->device, pipeline, NULL);
    vkDestroyPipelineLayout(probe->device, layout, NULL);
    vkDestroyDescriptorPool(probe->device, pool, NULL);
    vkDestroyDescriptorSetLayout(probe->device, set_layout, NULL);
    lab_probe_puts("PASS double-buffered descriptors and replay-slot reuse after fence");
}

int main(void) {
    lab_probe_log_start("vulkan-draw.log");
    lab_probe_puts("draw_stage=load_vulkan");
#ifdef LAB_KIT_VULKAN
    kit_load_global();
#endif
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Asset-free draw probe", .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance_info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance instance;
    VK_CHECK(vkCreateInstance(&instance_info, NULL, &instance));
#ifdef LAB_KIT_VULKAN
    kit_load_instance(instance);
#endif
    lab_probe_puts("draw_stage=select_device");
    DeviceChoice choice = select_device(instance);
    lab_probe_printf("device=%s driver=%u timestamp_bits=%u timestamp_period_ns=%.3f\n",
        choice.properties.deviceName, choice.properties.driverVersion, choice.timestamp_bits,
        choice.properties.limits.timestampPeriod);
    report_capabilities(&choice);
    VkPhysicalDeviceFeatures features;
    vkGetPhysicalDeviceFeatures(choice.physical, &features);
    VkFormatProperties bc1_properties;
    vkGetPhysicalDeviceFormatProperties(choice.physical, bc1_format, &bc1_properties);
    const VkFormatFeatureFlags bc1_required = VK_FORMAT_FEATURE_TRANSFER_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    const VkBool32 bc1 = features.textureCompressionBC
        && (bc1_properties.optimalTilingFeatures & bc1_required) == bc1_required;
    VkPhysicalDeviceFeatures enabled = {.textureCompressionBC = bc1};
    lab_probe_printf("bc1_sampling=%s bc1_features=0x%x\n", bc1 ? "supported" : "unavailable",
        bc1_properties.optimalTilingFeatures);
    int has_host_memory = report_extensions(choice.physical);
    static const char *host_memory_extension = "VK_EXT_external_memory_host";
    float priority = 1;
    VkDeviceQueueCreateInfo queue_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = choice.family, .queueCount = 1, .pQueuePriorities = &priority};
    VkDeviceCreateInfo device_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue_info,
        .enabledExtensionCount = has_host_memory ? 1u : 0u,
        .ppEnabledExtensionNames = has_host_memory ? &host_memory_extension : NULL,
        .pEnabledFeatures = &enabled};
    Probe probe = {0};
    VK_CHECK(vkCreateDevice(choice.physical, &device_info, NULL, &probe.device));
#ifdef LAB_KIT_VULKAN
    kit_load_device(probe.device);
#endif
    PFN_vkGetMemoryHostPointerPropertiesEXT get_host_pointer_properties = NULL;
    if (has_host_memory)
        get_host_pointer_properties = (PFN_vkGetMemoryHostPointerPropertiesEXT)
            vkGetDeviceProcAddr(probe.device, "vkGetMemoryHostPointerPropertiesEXT");
    vkGetDeviceQueue(probe.device, choice.family, 0, &probe.queue);
    VkImageCreateInfo image_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = {SIDE, SIDE, 1},
        .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VK_CHECK(vkCreateImage(probe.device, &image_info, NULL, &probe.image));
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(probe.device, probe.image, &requirements);
    VkDeviceMemory image_memory = allocate(probe.device, choice.physical, requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkBindImageMemory(probe.device, probe.image, image_memory, 0));
    VkBufferCreateInfo buffer_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = PIXEL_BYTES, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VK_CHECK(vkCreateBuffer(probe.device, &buffer_info, NULL, &probe.readback));
    vkGetBufferMemoryRequirements(probe.device, probe.readback, &requirements);
    probe.readback_memory = allocate(probe.device, choice.physical, requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    VK_CHECK(vkBindBufferMemory(probe.device, probe.readback, probe.readback_memory, 0));
    void *mapping;
    VK_CHECK(vkMapMemory(probe.device, probe.readback_memory, 0, VK_WHOLE_SIZE, 0, &mapping));
    probe.pixels = mapping;
    VkImageViewCreateInfo view_info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = probe.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    VK_CHECK(vkCreateImageView(probe.device, &view_info, NULL, &view));
    VkImage depth_image;
    image_info.format = depth_format;
    image_info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    VK_CHECK(vkCreateImage(probe.device, &image_info, NULL, &depth_image));
    vkGetImageMemoryRequirements(probe.device, depth_image, &requirements);
    VkDeviceMemory depth_memory = allocate(probe.device, choice.physical, requirements,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkBindImageMemory(probe.device, depth_image, depth_memory, 0));
    view_info.image = depth_image;
    view_info.format = depth_format;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    VkImageView depth_view;
    VK_CHECK(vkCreateImageView(probe.device, &view_info, NULL, &depth_view));
    VkAttachmentDescription attachments[] = {{.format = format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
        {.format = depth_format, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
         .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
         .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
         .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}};
    VkAttachmentReference color = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depth = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1, .pColorAttachments = &color, .pDepthStencilAttachment = &depth};
    VkRenderPassCreateInfo pass_info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 2, .pAttachments = attachments, .subpassCount = 1, .pSubpasses = &subpass};
    VK_CHECK(vkCreateRenderPass(probe.device, &pass_info, NULL, &probe.pass));
    VkImageView views[] = {view, depth_view};
    VkFramebufferCreateInfo framebuffer_info = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = probe.pass, .attachmentCount = 2, .pAttachments = views, .width = SIDE, .height = SIDE, .layers = 1};
    VK_CHECK(vkCreateFramebuffer(probe.device, &framebuffer_info, NULL, &probe.framebuffer));
    VkPushConstantRange color_range = {.stageFlags = draw_stages, .offset = 0, .size = 5 * sizeof(float)};
    create_uniforms(&probe, choice);
    VkPipelineLayoutCreateInfo layout_info = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &probe.uniform_layout,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &color_range};
    VK_CHECK(vkCreatePipelineLayout(probe.device, &layout_info, NULL, &probe.layout));
    probe.pipeline = make_pipeline(probe.device, probe.layout, probe.pass, false);
    VkCommandPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = choice.family};
    VkCommandPool pool;
    VK_CHECK(vkCreateCommandPool(probe.device, &pool_info, NULL, &pool));
    VkCommandBufferAllocateInfo command_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 2};
    VkCommandBuffer commands[2];
    VK_CHECK(vkAllocateCommandBuffers(probe.device, &command_info, commands));
    probe.draw = commands[0];
    probe.copy = commands[1];
    record_copy(&probe);
    VkFenceCreateInfo fence_info = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK_CHECK(vkCreateFence(probe.device, &fence_info, NULL, &probe.fence));
    if (use_binary_semaphore) {
        VkSemaphoreCreateInfo semaphore_info = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(probe.device, &semaphore_info, NULL, &probe.rendered));
    }
    VkQueryPoolCreateInfo query_info = {.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2};
    VK_CHECK(vkCreateQueryPool(probe.device, &query_info, NULL, &probe.timestamps));
    run_compute(&probe);
    run_texture_upload(&probe, choice, 0, 0, NULL);
#ifndef LAB_PINNED_NVN_TEXTURE
    if (bc1) run_texture_upload(&probe, choice, 1, 0, NULL);
#endif
    if (bc1) {
        run_layered_transfer(&probe, choice, bc1_format, 8, VK_NULL_HANDLE, VK_NULL_HANDLE);
        run_layered_transfer(&probe, choice, VK_FORMAT_BC3_UNORM_BLOCK, 16, VK_NULL_HANDLE, VK_NULL_HANDLE);
        for (unsigned mip = 0; mip < 2; ++mip) {
            run_block_pass(&probe, choice, 8, mip);
            run_block_pass(&probe, choice, 16, mip);
        }
    } else lab_probe_puts("SKIP layered transfers without BC support");
    run_descriptor_replay(&probe, choice);
    run_host_memory_import(&probe, choice, bc1, get_host_pointer_properties);
    run_frame(&probe, choice, 0, 0, 0);
#ifdef LAB_PINNED_NVN_TEXTURE
    run_render_target_writeback(&probe);
    if (bc1) {
        Bc1RenderPatch patch;
        resolve_rendered_bc1_patch(&probe, &patch);
        const int copy_bc1_back =
            (bc1_properties.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) != 0;
        run_texture_upload(&probe, choice, 1, copy_bc1_back, &patch);
    }
#endif
    const unsigned draws[] = {100, 500, 1000, 2500};
    for (size_t i = 0; i < sizeof(draws) / sizeof(*draws); ++i) {
        for (unsigned sample = 0; sample < 3; ++sample) {
            run_frame(&probe, choice, draws[i], sample, 0);
            if (draws[i] >= 1000) run_frame(&probe, choice, draws[i], sample, UNIFORM_REWRITES);
        }
    }

    vkDestroyQueryPool(probe.device, probe.timestamps, NULL);
    if (probe.rendered) vkDestroySemaphore(probe.device, probe.rendered, NULL);
    vkDestroyFence(probe.device, probe.fence, NULL);
    vkDestroyCommandPool(probe.device, pool, NULL);
    vkDestroyPipeline(probe.device, probe.pipeline, NULL);
    vkDestroyPipelineLayout(probe.device, probe.layout, NULL);
    vkDestroyDescriptorPool(probe.device, probe.uniform_pool, NULL);
    vkDestroyDescriptorSetLayout(probe.device, probe.uniform_layout, NULL);
    vkUnmapMemory(probe.device, probe.uniform_memory);
    vkDestroyBuffer(probe.device, probe.uniforms, NULL);
    vkFreeMemory(probe.device, probe.uniform_memory, NULL);
    vkDestroyFramebuffer(probe.device, probe.framebuffer, NULL);
    vkDestroyRenderPass(probe.device, probe.pass, NULL);
    vkDestroyImageView(probe.device, depth_view, NULL);
    vkDestroyImage(probe.device, depth_image, NULL);
    vkFreeMemory(probe.device, depth_memory, NULL);
    vkDestroyImageView(probe.device, view, NULL);
    vkDestroyImage(probe.device, probe.image, NULL);
    vkFreeMemory(probe.device, image_memory, NULL);
    vkUnmapMemory(probe.device, probe.readback_memory);
    vkDestroyBuffer(probe.device, probe.readback, NULL);
    vkFreeMemory(probe.device, probe.readback_memory, NULL);
    vkDestroyDevice(probe.device, NULL);
    vkDestroyInstance(instance, NULL);
    lab_probe_puts("PASS offscreen Vulkan draw and readback");
    return 0;
}
