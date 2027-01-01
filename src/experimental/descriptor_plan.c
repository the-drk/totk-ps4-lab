#include "descriptor_plan.h"

#include <stddef.h>
#include <string.h>

static bool lab_descriptor_special(uint16_t binding) {
    return binding == 18 || binding == 19
        || binding == LAB_DESCRIPTOR_GMAP_BINDING;
}

LabDescriptorResult lab_descriptor_plan(const LabBinding *binds,
    uint32_t count, uint8_t set, LabDescriptorPlan *plan) {
    if (!plan) return LAB_DESCRIPTOR_INVALID;
    memset(plan, 0, sizeof(*plan));
    if ((!binds && count != 0) || count > LAB_DESCRIPTOR_MAX_BINDINGS)
        return LAB_DESCRIPTOR_INVALID;
    for (uint32_t i = 0; i < count; i++) {
        const LabBinding *b = &binds[i];
        if (b->set != set) continue;
        bool ubo = b->type == LAB_DESCRIPTOR_UNIFORM_BUFFER;
        if ((b->type == LAB_DESCRIPTOR_COMBINED_IMAGE_SAMPLER
                && b->binding >= 32)
            || (ubo && b->binding < 17)
            || b->type == LAB_DESCRIPTOR_STORAGE_BUFFER)
            plan->regular[plan->nregular++] = (uint8_t)i;
        else if (ubo && lab_descriptor_special(b->binding))
            plan->deferred[plan->ndeferred++] = (uint8_t)i;
    }
    return LAB_DESCRIPTOR_OK;
}
