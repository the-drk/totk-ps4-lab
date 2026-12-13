// Original synthetic dispatch consumer: no pinned runtime source is modified.
// A lease covers lookup AND the complete call, not merely loading a slot.
#include "native_vm16.h"
#include "vm_epoch.h"
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { READERS = 4, ROUNDS = 200, SECOND = 4096 / sizeof(uint64_t) };
static LabNativeVm16 *vm;
static LabVmEpoch *epoch;
static unsigned ending, patching, ready, held, release_call, coordinator_started, coordinator_done;
static uint64_t completed[READERS];
typedef uint64_t (*Fn)(uint64_t);
static uint64_t version;

static void check(int ok) { if (!ok) abort(); }
static uint64_t function_a(uint64_t input) {
    check(!__atomic_load_n(&patching, __ATOMIC_ACQUIRE));
    return input ^ UINT64_C(0xa1b2c3d4);
}
static uint64_t function_b(uint64_t input) {
    check(!__atomic_load_n(&patching, __ATOMIC_ACQUIRE));
    return input ^ UINT64_C(0x5e6f7081);
}
static uint64_t holding_function(uint64_t input) {
    __atomic_store_n(&held, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&release_call, __ATOMIC_ACQUIRE)) sched_yield();
    check(!__atomic_load_n(&patching, __ATOMIC_ACQUIRE));
    return input;
}

static void *held_reader(void *unused) {
    (void)unused;
    lab_vm_epoch_enter(epoch);
    Fn *table = lab_vm16_base(vm);
    check(table[0](42) == 42);
    lab_vm_epoch_leave(epoch);
    return NULL;
}

static void *coordinator(void *unused) {
    (void)unused;
    __atomic_store_n(&coordinator_started, 1, __ATOMIC_RELEASE);
    lab_vm_epoch_begin(epoch);
    // This must only become visible after holding_function has returned.
    __atomic_store_n(&coordinator_done, 1, __ATOMIC_RELEASE);
    lab_vm_epoch_end(epoch);
    return NULL;
}

static void *reader(void *raw) {
    size_t index = (size_t)(uintptr_t)raw;
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        lab_vm_epoch_enter(epoch);
        Fn *table = lab_vm16_base(vm);
        // Version and slots are ordinary data, published by the epoch mutex.
        uint64_t generation = version;
        Fn expected = generation & 1 ? function_b : function_a;
        check(table[0] == expected && table[SECOND] == expected);
        uint64_t input = generation + index;
        check(table[0](input) == expected(input));
        check(table[SECOND](input) == expected(input));
        uint64_t *neighbor = (uint64_t *)((unsigned char *)table + LAB_VM16_PAGE);
        check(*neighbor == UINT64_C(0x1122334455667788));
        __atomic_add_fetch(&completed[index], 1, __ATOMIC_RELEASE);
        lab_vm_epoch_leave(epoch);
    }
    return NULL;
}

int main(void) {
    _Static_assert(sizeof(Fn) == sizeof(uint64_t), "x86-64 function-pointer slots");
    epoch = lab_vm_epoch_new();
    vm = lab_vm16_reserve(0, 2 * LAB_VM16_PAGE, 0);
    check(epoch && vm && lab_vm16_commit(vm, 0, 2 * LAB_VM16_PAGE));
    Fn *table = lab_vm16_base(vm);
    table[0] = holding_function;
    *(uint64_t *)((unsigned char *)table + LAB_VM16_PAGE) = UINT64_C(0x1122334455667788);
    check(lab_vm16_protect(vm, 0, 2 * LAB_VM16_PAGE, LAB_VM16_READ));

    pthread_t hold_thread, coordinator_thread;
    check(!pthread_create(&hold_thread, NULL, held_reader, NULL));
    while (!__atomic_load_n(&held, __ATOMIC_ACQUIRE)) sched_yield();
    check(!pthread_create(&coordinator_thread, NULL, coordinator, NULL));
    while (!__atomic_load_n(&coordinator_started, __ATOMIC_ACQUIRE)) sched_yield();
    // Repeated observations while the callback is held, independent of timing.
    for (unsigned i = 0; i < 1000; ++i) {
        check(!__atomic_load_n(&coordinator_done, __ATOMIC_ACQUIRE));
        sched_yield();
    }
    __atomic_store_n(&release_call, 1, __ATOMIC_RELEASE);
    check(!pthread_join(hold_thread, NULL) && !pthread_join(coordinator_thread, NULL));
    check(__atomic_load_n(&coordinator_done, __ATOMIC_ACQUIRE));

    lab_vm_epoch_begin(epoch);
    check(lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_RW));
    table[0] = table[SECOND] = function_a;
    check(lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_READ));
    lab_vm_epoch_end(epoch);
    pthread_t threads[READERS];
    for (uintptr_t i = 0; i < READERS; ++i)
        check(!pthread_create(&threads[i], NULL, reader, (void *)i));
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != READERS) sched_yield();
    for (unsigned round = 1; round <= ROUNDS; ++round) {
        lab_vm_epoch_begin(epoch);
        __atomic_store_n(&patching, 1, __ATOMIC_RELEASE);
        check(lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_RW));
        size_t state_end;
        check(lab_vm16_state(vm, LAB_VM16_PAGE, &state_end) == LAB_VM16_READ);
        Fn next = round & 1 ? function_b : function_a;
        table[0] = next;
        sched_yield(); // deliberately widen the inconsistent two-slot interval
        table[SECOND] = next;
        version = round;
        check(lab_vm16_protect(vm, 0, LAB_VM16_PAGE, LAB_VM16_READ));
        check(lab_vm16_state(vm, 0, &state_end) == LAB_VM16_READ);
        __atomic_store_n(&patching, 0, __ATOMIC_RELEASE);
        uint64_t before[READERS];
        for (unsigned i = 0; i < READERS; ++i)
            before[i] = __atomic_load_n(&completed[i], __ATOMIC_ACQUIRE);
        lab_vm_epoch_end(epoch);
        // Every reader must finish a task after each reseal; no vacuous stress pass.
        for (unsigned i = 0; i < READERS; ++i)
            while (__atomic_load_n(&completed[i], __ATOMIC_ACQUIRE) == before[i]) sched_yield();
    }
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < READERS; ++i) check(!pthread_join(threads[i], NULL));
    check(lab_vm16_free(vm));
    lab_vm_epoch_free(epoch);
    puts("PASS dispatch consumer: full-call leases, four readers, 200 two-slot native-page patches, neighboring page unchanged");
    return 0;
}
