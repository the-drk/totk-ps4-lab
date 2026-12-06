#include "lab_guest_memory.h"
#include "lab_vm.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct LabGuestMemory {
    LabVm *backing;
    pthread_mutex_t lock;
    LabGuestPermission pages[LAB_VM_MAX_BYTES / 4096];
};

static void checked(int result) { if (result) abort(); }

LabGuestMemory *lab_guest_new(size_t bytes) {
    LabGuestMemory *memory = calloc(1, sizeof(*memory));
    if (!memory) return NULL;
    memory->backing = lab_vm_new(bytes);
    if (!memory->backing) { free(memory); return NULL; }
    if (!lab_vm_protect(memory->backing, 0, bytes, LAB_VM_RW)) {
        if (!lab_vm_free(memory->backing)) abort();
        free(memory);
        return NULL;
    }
    if (pthread_mutex_init(&memory->lock, NULL)) {
        if (!lab_vm_free(memory->backing)) abort();
        free(memory);
        return NULL;
    }
    return memory;
}

static int range(LabGuestMemory *memory, uint64_t offset, uint64_t bytes) {
    uint64_t capacity = lab_vm_size(memory->backing);
    return bytes && offset < capacity && bytes <= capacity - offset;
}

int lab_guest_protect(LabGuestMemory *memory, uint64_t offset, uint64_t bytes,
                      LabGuestPermission permission) {
    if (!memory || offset % 4096 || bytes % 4096 || !range(memory, offset, bytes)
        || (permission != LAB_GUEST_NONE && permission != LAB_GUEST_READ
            && permission != LAB_GUEST_RW)) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    for (size_t i = (size_t)(offset / 4096); i < (offset + bytes) / 4096; ++i)
        memory->pages[i] = permission;
    checked(pthread_mutex_unlock(&memory->lock));
    return 1;
}

static int accessible(LabGuestMemory *memory, uint64_t offset, size_t bytes, int write) {
    if (!range(memory, offset, bytes)) return 0;
    size_t first = (size_t)(offset / 4096), last = (size_t)((offset + bytes - 1) / 4096);
    for (size_t i = first; i <= last; ++i)
        if (write ? memory->pages[i] != LAB_GUEST_RW : memory->pages[i] == LAB_GUEST_NONE)
            return 0;
    return 1;
}

int lab_guest_read(LabGuestMemory *memory, uint64_t offset, void *out, size_t bytes) {
    if (!memory || !out) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, bytes, 0);
    if (ok) memcpy(out, (unsigned char *)lab_vm_base(memory->backing) + offset, bytes);
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_write(LabGuestMemory *memory, uint64_t offset, const void *in, size_t bytes) {
    if (!memory || !in) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, bytes, 1);
    if (ok) memcpy((unsigned char *)lab_vm_base(memory->backing) + offset, in, bytes);
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_free(LabGuestMemory *memory) {
    if (!memory) return 1;
    if (!lab_vm_free(memory->backing)) return 0;
    checked(pthread_mutex_destroy(&memory->lock));
    free(memory);
    return 1;
}
