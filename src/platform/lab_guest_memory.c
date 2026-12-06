#include "lab_guest_memory.h"
#include "lab_vm.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

struct LabGuestMemory {
    LabVm *backing;
    pthread_mutex_t lock;
    LabGuestPermission pages[LAB_VM_MAX_BYTES / 4096];
    unsigned char dirty[LAB_VM_MAX_BYTES / 4096];
    uint64_t generations[LAB_VM_MAX_BYTES / 4096];
    uint64_t epoch;
};

static uint64_t next_epoch;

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
    // A recreated region must never accept a monitor from a freed allocation
    // whose allocator address happened to be reused. Exhaustion fails closed.
    memory->epoch = __atomic_add_fetch(&next_epoch, 1, __ATOMIC_RELAXED);
    if (!memory->epoch) abort();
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
    for (size_t i = (size_t)(offset / 4096); i < (offset + bytes) / 4096; ++i) {
        if (memory->generations[i] == UINT64_MAX) abort();
        ++memory->generations[i];
        memory->pages[i] = permission;
    }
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

static void changed(LabGuestMemory *memory, uint64_t offset, size_t bytes) {
    size_t first = (size_t)(offset / 4096), last = (size_t)((offset + bytes - 1) / 4096);
    for (size_t i = first; i <= last; ++i) {
        if (memory->generations[i] == UINT64_MAX) abort();
        ++memory->generations[i];
        memory->dirty[i] = 1;
    }
}

int lab_guest_write(LabGuestMemory *memory, uint64_t offset, const void *in, size_t bytes) {
    if (!memory || !in) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, bytes, 1);
    if (ok) {
        memcpy((unsigned char *)lab_vm_base(memory->backing) + offset, in, bytes);
        changed(memory, offset, bytes);
    }
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_writev(LabGuestMemory *memory, const LabGuestWrite *writes, size_t count) {
    if (!memory || !writes || !count || count > LAB_GUEST_MAX_SEGMENTS) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = 1;
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!writes[i].data || !accessible(memory, writes[i].offset, writes[i].bytes, 1)
            || writes[i].bytes > LAB_VM_MAX_BYTES - total) { ok = 0; break; }
        total += writes[i].bytes;
    }
    if (ok) {
        for (size_t i = 0; i < count; ++i) {
            memcpy((unsigned char *)lab_vm_base(memory->backing) + writes[i].offset,
                   writes[i].data, writes[i].bytes);
            changed(memory, writes[i].offset, writes[i].bytes);
        }
    }
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

size_t lab_guest_page_count(const LabGuestMemory *memory) {
    return memory ? lab_vm_size(memory->backing) / 4096 : 0;
}

int lab_guest_dirty_snapshot(LabGuestMemory *memory, unsigned char *out, size_t capacity, int clear) {
    if (!memory || !out || capacity < lab_guest_page_count(memory) || (clear != 0 && clear != 1)) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    size_t count = lab_guest_page_count(memory);
    memcpy(out, memory->dirty, count);
    if (clear) memset(memory->dirty, 0, count);
    checked(pthread_mutex_unlock(&memory->lock));
    return 1;
}

static uint64_t read64(LabGuestMemory *memory, uint64_t offset) {
    const unsigned char *p = (const unsigned char *)lab_vm_base(memory->backing) + offset;
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= (uint64_t)p[i] << (i * 8);
    return value;
}

static void write64(LabGuestMemory *memory, uint64_t offset, uint64_t value) {
    unsigned char *p = (unsigned char *)lab_vm_base(memory->backing) + offset;
    for (unsigned i = 0; i < 8; ++i) p[i] = (unsigned char)(value >> (i * 8));
    changed(memory, offset, 8);
}

int lab_guest_load64(LabGuestMemory *memory, uint64_t offset, uint64_t *value) {
    if (!memory || !value || offset % 8) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, 8, 0);
    if (ok) *value = read64(memory, offset);
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_compare_exchange64(LabGuestMemory *memory, uint64_t offset,
                                  uint64_t *expected, uint64_t desired, int *exchanged) {
    if (!memory || !expected || !exchanged || offset % 8) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, 8, 1);
    if (ok) {
        uint64_t actual = read64(memory, offset);
        *exchanged = actual == *expected;
        if (*exchanged) write64(memory, offset, desired);
        else *expected = actual;
    }
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_exclusive_load64(LabGuestMemory *memory, uint64_t offset,
                               LabGuestMonitor *monitor, uint64_t *value) {
    if (!monitor) return 0;
    monitor->valid = 0;
    if (!memory || !value || offset % 8) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, 8, 0);
    if (ok) {
        *value = read64(memory, offset);
        *monitor = (LabGuestMonitor){(uintptr_t)memory, offset, memory->generations[offset / 4096], memory->epoch, 1};
    }
    checked(pthread_mutex_unlock(&memory->lock));
    return ok;
}

int lab_guest_exclusive_store64(LabGuestMemory *memory, uint64_t offset,
                                LabGuestMonitor *monitor, uint64_t value, int *stored) {
    if (!monitor) return 0;
    LabGuestMonitor saved = *monitor;
    monitor->valid = 0;
    if (!memory || !stored || offset % 8) return 0;
    checked(pthread_mutex_lock(&memory->lock));
    int ok = accessible(memory, offset, 8, 1);
    if (ok) {
        *stored = saved.valid && saved.owner == (uintptr_t)memory && saved.offset == offset
            && saved.epoch == memory->epoch && saved.generation == memory->generations[offset / 4096];
        if (*stored) write64(memory, offset, value);
    }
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
