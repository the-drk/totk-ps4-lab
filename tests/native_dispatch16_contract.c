#include "native_dispatch16.h"
#include "native_vm16.h"
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <stdio.h>
enum { SLOTS = 3 * LAB_VM16_PAGE / sizeof(uint32_t), OTHER = LAB_VM16_PAGE / sizeof(uint32_t), READERS = 4 };
static LabDispatch16 *table;
static unsigned ending;
static uint64_t completed[READERS];
static void check(int ok) { if (!ok) abort(); }
static void *reader(void *raw) {
    size_t index = (size_t)(uintptr_t)raw;
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        const uint32_t *slots = lab_dispatch16_enter(table);
        check(slots[0] == slots[OTHER] && (slots[0] == 1 || slots[0] == 2));
        check(slots[2 * OTHER] == 77);
        __atomic_add_fetch(&completed[index], 1, __ATOMIC_RELEASE);
        lab_dispatch16_leave(table);
    }
    return NULL;
}
int main(void) {
    uint32_t *initial = calloc(SLOTS, sizeof(*initial)); check(initial != NULL);
    initial[0] = initial[OTHER] = 1; initial[2 * OTHER] = 77;
    check(!lab_dispatch16_new(NULL, SLOTS));
    check(!lab_dispatch16_new(initial, SIZE_MAX));
    table = lab_dispatch16_new(initial, SLOTS); free(initial); check(table != NULL);
    check(lab_dispatch16_patch(table, NULL, 0));
    LabDispatch16Patch bad[] = {{0, 1, 2}, {0, 1, 2}};
    check(!lab_dispatch16_patch(table, bad, 2));
    bad[1].slot = SLOTS; check(!lab_dispatch16_patch(table, bad, 2));
    bad[1].slot = OTHER; bad[1].expected = 9; check(!lab_dispatch16_patch(table, bad, 2));
    bad[1].expected = 1; bad[1].replacement = 0; check(!lab_dispatch16_patch(table, bad, 2));
    const uint32_t *slots = lab_dispatch16_enter(table); check(slots[0] == 1 && slots[OTHER] == 1);
    lab_dispatch16_leave(table);
    pthread_t threads[READERS];
    for (uintptr_t i = 0; i < READERS; ++i) check(!pthread_create(&threads[i], NULL, reader, (void *)i));
    uint32_t previous = 1;
    for (unsigned round = 0; round < 200; ++round) {
        uint64_t before[READERS];
        uint32_t next = previous == 1 ? 2 : 1;
        LabDispatch16Patch batch[] = {{0, previous, next}, {OTHER, previous, next}};
        check(lab_dispatch16_patch(table, batch, 2)); previous = next;
        for (unsigned i = 0; i < READERS; ++i) before[i] = __atomic_load_n(&completed[i], __ATOMIC_ACQUIRE);
        for (unsigned i = 0; i < READERS; ++i)
            while (__atomic_load_n(&completed[i], __ATOMIC_ACQUIRE) == before[i]) sched_yield();
    }
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < READERS; ++i) check(!pthread_join(threads[i], NULL));
    lab_dispatch16_free(table);
    puts("PASS native dispatch API: validated batches, four readers, 200 cross-page transactions, unchanged third page");
    return 0;
}
