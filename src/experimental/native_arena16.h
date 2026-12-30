// Fixed, precommitted guest storage. This is not a general VM replacement.
#ifndef LAB_NATIVE_ARENA16_H
#define LAB_NATIVE_ARENA16_H
#include <stdint.h>
#include <stddef.h>

typedef struct LabArena16 LabArena16;
typedef struct {
    size_t live, occupied, peak; // allocation count, current and peak rounded bytes
} LabArenaStats16;

// Own the exact nonzero 16 KiB-aligned range below 2^39 until destruction.
LabArena16 *lab_arena16_create(uintptr_t base, size_t bytes);
// Thread-safe suballocation. Zeroed on each allocation. Power-of-two alignment
// up to 64 KiB. No changes to page permissions while pointers are live.
void *lab_arena16_alloc(LabArena16 *arena, size_t bytes, size_t alignment);
// Caller must retire all users before releasing the original pointer and size.
int lab_arena16_release(LabArena16 *arena, void *ptr, size_t bytes);
LabArenaStats16 lab_arena16_stats(LabArena16 *arena);
// Quiescent owner only. Refuses destruction with outstanding allocations.
int lab_arena16_destroy(LabArena16 *arena);
#endif
