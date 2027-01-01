#ifndef LAB_DESCRIPTOR_PLAN_H
#define LAB_DESCRIPTOR_PLAN_H

#include <stdbool.h>
#include <stdint.h>

// Hosted model for splitting one descriptor set's bindings into a regular pass
// and a deferred pass. Index entries refer into the caller's binding array and
// keep input order in each pass. Bindings that match neither pass are skipped.
// The input array is never changed. This is a synthetic metadata plan, not a
// Vulkan descriptor-set writer or a shader reflection parser.
enum {
    LAB_DESCRIPTOR_MAX_BINDINGS = 96,
    LAB_DESCRIPTOR_GMAP_BINDING = 20,
};

enum {
    LAB_DESCRIPTOR_COMBINED_IMAGE_SAMPLER,
    LAB_DESCRIPTOR_UNIFORM_BUFFER,
    LAB_DESCRIPTOR_STORAGE_BUFFER,
    LAB_DESCRIPTOR_STORAGE_IMAGE,
    LAB_DESCRIPTOR_SAMPLER,
};

typedef enum {
    LAB_DESCRIPTOR_OK,
    LAB_DESCRIPTOR_INVALID,
} LabDescriptorResult;

typedef struct {
    uint8_t set;
    uint16_t binding;
    uint8_t type;
} LabBinding;

typedef struct {
    uint8_t regular[LAB_DESCRIPTOR_MAX_BINDINGS];
    uint8_t deferred[LAB_DESCRIPTOR_MAX_BINDINGS];
    uint32_t nregular;
    uint32_t ndeferred;
} LabDescriptorPlan;

// Clear the plan and split bindings for one set. Regular bindings are combined
// image samplers with binding >= 32, uniform buffers with binding < 17 and all
// storage buffers. Deferred bindings are uniform buffers at binding 18, 19 or
// LAB_DESCRIPTOR_GMAP_BINDING. Other bindings are ignored.
LabDescriptorResult lab_descriptor_plan(const LabBinding *binds,
    uint32_t count, uint8_t set, LabDescriptorPlan *plan);

#endif
