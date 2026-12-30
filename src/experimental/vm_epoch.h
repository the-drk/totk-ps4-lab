#ifndef LAB_VM_EPOCH_H
#define LAB_VM_EPOCH_H
typedef struct LabVmEpoch LabVmEpoch;
LabVmEpoch *lab_vm_epoch_new(void);
// Enter once per bounded task, not once per store. A pointer user holds the
// lease through its last access/fault handler; do not wait on the coordinator.
void lab_vm_epoch_enter(LabVmEpoch *epoch);
// Take the gate mutex but never wait for a closed epoch to reopen. A zero
// result lets a worker defer new work and resume a suspended lease holder.
int lab_vm_epoch_try_enter(LabVmEpoch *epoch);
void lab_vm_epoch_leave(LabVmEpoch *epoch);
// Coordinator closes admission and waits for existing tasks. It must hold no
// lease itself. Once returned, mapping/reset operations are quiescent until end.
void lab_vm_epoch_begin(LabVmEpoch *epoch);
void lab_vm_epoch_end(LabVmEpoch *epoch);
// All participants must have stopped; no concurrent entrants or coordinators.
void lab_vm_epoch_free(LabVmEpoch *epoch);
#endif
