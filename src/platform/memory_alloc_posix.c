// Original narrow runtime allocation/protection backend. No fixed reservations,
// commit/decommit, write watch, fault recovery or executable mappings.
#include "platform.h"
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct Allocation Allocation;
struct Allocation { uintptr_t base; size_t bytes; Allocation *next; };
static Allocation *allocations;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static void checked(int rc) { if (rc) abort(); }
static size_t page_size(void) {
    long value = sysconf(_SC_PAGESIZE);
    if (value <= 0 || ((unsigned long)value & ((unsigned long)value - 1))) return 0;
    return (size_t)value;
}
void *plat_mem_alloc(size_t bytes) {
    size_t page = page_size();
    if (!page || !bytes || bytes > SIZE_MAX - (page - 1)) return NULL;
    size_t rounded = (bytes + page - 1) & ~(page - 1);
    Allocation *entry = malloc(sizeof(*entry));
    if (!entry) return NULL;
    void *base = mmap(NULL, rounded, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) { free(entry); return NULL; }
    entry->base = (uintptr_t)base;
    entry->bytes = rounded;
    checked(pthread_mutex_lock(&gate));
    entry->next = allocations;
    allocations = entry;
    checked(pthread_mutex_unlock(&gate));
    // The pinned allocation API intentionally retains allocations until exit.
    // The registry likewise stays alive: there is no public free operation.
    return base;
}
int plat_mem_protect(uint64_t address, uint64_t bytes, int protection) {
    int native;
    switch (protection) {
    case PLAT_PROT_NONE: native = PROT_NONE; break;
    case PLAT_PROT_READ: native = PROT_READ; break;
    case PLAT_PROT_RW: native = PROT_READ | PROT_WRITE; break;
    default: return 0;
    }
    size_t page = page_size();
    // Do not silently round a runtime's 4 KiB request to a 16 KiB console page:
    // that could change neighboring guest permissions. Unsupported ranges fail.
    if (!page || !bytes || address > UINTPTR_MAX || bytes > SIZE_MAX
        || address % page || bytes % page || address > UINT64_MAX - bytes) return 0;
    checked(pthread_mutex_lock(&gate));
    int result = 0;
    for (Allocation *entry = allocations; entry; entry = entry->next) {
        if (address >= entry->base && address - entry->base < entry->bytes
            && bytes <= entry->bytes - (address - entry->base)) {
            result = mprotect((void *)(uintptr_t)address, (size_t)bytes, native) == 0;
            break;
        }
    }
    checked(pthread_mutex_unlock(&gate));
    return result;
}
void plat_commit_info(double *process, double *used, double *limit) {
    // The upstream API explicitly permits -1 when unavailable. Do not describe
    // mmap reservations, resident bytes or this registry as system commit charge.
    if (process) *process = -1;
    if (used) *used = -1;
    if (limit) *limit = -1;
}
