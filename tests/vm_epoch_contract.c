// Synchronization-only contract suitable for TSan (no deliberate VM faults).
#include "vm_epoch.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sched.h>
static LabVmEpoch *epoch;
static uint64_t values[4], checkpoints;
static unsigned ending, ready;
static unsigned waiting, entered;
static uint64_t published;
static void *blocked_entrant(void *unused) {
    (void)unused;
    __atomic_store_n(&waiting, 1, __ATOMIC_RELEASE);
    lab_vm_epoch_enter(epoch);
    if (published != UINT64_C(0x987654321abcdef0)) abort();
    __atomic_store_n(&entered, 1, __ATOMIC_RELEASE);
    lab_vm_epoch_leave(epoch);
    return NULL;
}
static void admission_contract(void) {
    lab_vm_epoch_begin(epoch);
    pthread_t entrant;
    if (pthread_create(&entrant, NULL, blocked_entrant, NULL)) abort();
    while (!__atomic_load_n(&waiting, __ATOMIC_ACQUIRE)) sched_yield();
    for (unsigned i = 0; i < 1000; ++i) {
        if (__atomic_load_n(&entered, __ATOMIC_ACQUIRE)) abort();
        sched_yield();
    }
    published = UINT64_C(0x987654321abcdef0);
    lab_vm_epoch_end(epoch);
    if (pthread_join(entrant, NULL) || !__atomic_load_n(&entered, __ATOMIC_ACQUIRE)) abort();
}
static void *worker(void *raw) {
    size_t index = (size_t)(uintptr_t)raw;
    __atomic_add_fetch(&ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&ending, __ATOMIC_ACQUIRE)) {
        lab_vm_epoch_enter(epoch);
        ++values[index];
        lab_vm_epoch_leave(epoch);
    }
    return NULL;
}
static void *coordinator(void *unused) {
    (void)unused;
    uint64_t previous[4] = {0};
    for (unsigned round = 0; round < 500; ++round) {
        lab_vm_epoch_begin(epoch);
        for (unsigned i = 0; i < 4; ++i) {
            if (values[i] < previous[i]) abort();
            previous[i] = values[i];
        }
        ++checkpoints;
        lab_vm_epoch_end(epoch);
    }
    return NULL;
}
int main(void) {
    epoch = lab_vm_epoch_new();
    if (!epoch) abort();
    admission_contract();
    pthread_t workers[4], controllers[2];
    for (uintptr_t i = 0; i < 4; ++i) if (pthread_create(&workers[i], NULL, worker, (void *)i)) abort();
    while (__atomic_load_n(&ready, __ATOMIC_ACQUIRE) != 4) {}
    for (unsigned i = 0; i < 2; ++i) if (pthread_create(&controllers[i], NULL, coordinator, NULL)) abort();
    for (unsigned i = 0; i < 2; ++i) if (pthread_join(controllers[i], NULL)) abort();
    __atomic_store_n(&ending, 1, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 4; ++i) if (pthread_join(workers[i], NULL)) abort();
    if (checkpoints != 1000) abort();
    lab_vm_epoch_free(epoch);
    puts("PASS epoch synchronization: four ordinary-data writers, two serialized coordinators, 1000 checkpoints");
    return 0;
}
