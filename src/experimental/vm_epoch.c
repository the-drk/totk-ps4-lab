#include "vm_epoch.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdint.h>
struct LabVmEpoch {
    pthread_mutex_t gate;
    pthread_cond_t changed;
    size_t users;
    int closed;
    pthread_t owner;
};
static void checked(int result) { if (result) abort(); }
LabVmEpoch *lab_vm_epoch_new(void) {
    LabVmEpoch *epoch = calloc(1, sizeof(*epoch));
    if (!epoch) return NULL;
    if (pthread_mutex_init(&epoch->gate, NULL)) { free(epoch); return NULL; }
    if (pthread_cond_init(&epoch->changed, NULL)) {
        checked(pthread_mutex_destroy(&epoch->gate)); free(epoch); return NULL;
    }
    return epoch;
}
static int enter(LabVmEpoch *epoch, int wait) {
    if (!epoch) abort();
    checked(pthread_mutex_lock(&epoch->gate));
    if (!wait && epoch->closed) {
        checked(pthread_mutex_unlock(&epoch->gate));
        return 0;
    }
    while (epoch->closed) checked(pthread_cond_wait(&epoch->changed, &epoch->gate));
    if (epoch->users == SIZE_MAX) abort();
    ++epoch->users;
    checked(pthread_mutex_unlock(&epoch->gate));
    return 1;
}
void lab_vm_epoch_enter(LabVmEpoch *epoch) { (void)enter(epoch, 1); }
int lab_vm_epoch_try_enter(LabVmEpoch *epoch) { return enter(epoch, 0); }
void lab_vm_epoch_leave(LabVmEpoch *epoch) {
    if (!epoch) abort();
    checked(pthread_mutex_lock(&epoch->gate));
    if (!epoch->users) abort();
    if (!--epoch->users) checked(pthread_cond_broadcast(&epoch->changed));
    checked(pthread_mutex_unlock(&epoch->gate));
}
void lab_vm_epoch_begin(LabVmEpoch *epoch) {
    if (!epoch) abort();
    checked(pthread_mutex_lock(&epoch->gate));
    while (epoch->closed) checked(pthread_cond_wait(&epoch->changed, &epoch->gate));
    epoch->closed = 1;
    epoch->owner = pthread_self();
    while (epoch->users) checked(pthread_cond_wait(&epoch->changed, &epoch->gate));
    checked(pthread_mutex_unlock(&epoch->gate));
}
void lab_vm_epoch_end(LabVmEpoch *epoch) {
    if (!epoch) abort();
    checked(pthread_mutex_lock(&epoch->gate));
    if (!epoch->closed || !pthread_equal(epoch->owner, pthread_self())) abort();
    epoch->closed = 0;
    checked(pthread_cond_broadcast(&epoch->changed));
    checked(pthread_mutex_unlock(&epoch->gate));
}
void lab_vm_epoch_free(LabVmEpoch *epoch) {
    if (!epoch) return;
    checked(pthread_mutex_lock(&epoch->gate));
    if (epoch->users || epoch->closed) abort();
    checked(pthread_mutex_unlock(&epoch->gate));
    checked(pthread_cond_destroy(&epoch->changed));
    checked(pthread_mutex_destroy(&epoch->gate));
    free(epoch);
}
