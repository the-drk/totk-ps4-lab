// Synthetic requests through the pinned IPC dispatcher and real kernel handles.
#include "ipc.h"
#include "kernel.h"
#include "native_vm16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "kernel IPC line %d: %s\n", __LINE__, #expr); abort(); \
} } while (0)

static uint32_t svc(Cpu *cpu, unsigned id, uint64_t x0, uint64_t x1, uint64_t x2, uint64_t x3) {
    cpu->x[0] = x0; cpu->x[1] = x1; cpu->x[2] = x2; cpu->x[3] = x3;
    rt_svc(cpu, id, cpu->pc);
    return (uint32_t)cpu->x[0];
}

static void cmif(uint32_t *message, uint32_t type, uint32_t command, uint32_t payload) {
    memset(message, 0, IPC_MSG_BYTES);
    message[0] = type;
    message[1] = 9;
    message[4] = UINT32_C(0x49434653);
    message[6] = command;
    message[8] = payload;
}

static void echo(IpcSession *session, const IpcRequest *request, IpcResponse *reply) {
    CHECK(request->cmd == 7 && session->state);
    uint32_t data;
    memcpy(&data, ipc_arg(request, 0, sizeof(data)), sizeof(data));
    ++*(unsigned *)session->state;
    IPC_OUT(reply, data);
}

static void released(void *state) {
    ++*(unsigned *)state;
}

void lab_kernel16_ipc(Cpu *cpu) {
    uint32_t *tlr = (uint32_t *)(uintptr_t)cpu->tpidrro;
    uint32_t *user = mem_kernel_alloc(LAB_VM16_PAGE, LAB_VM16_PAGE);
    const uint64_t address = (uintptr_t)user;
    const uint64_t initial_releases = ipc_sessions_released();
    memcpy(user, "sm:", sizeof("sm:"));
    CHECK(!svc(cpu, 0x1f, 0, address, 0, 0));
    uint32_t sm = (uint32_t)cpu->x[1];
    cmif(tlr, 4, 0, 0);
    CHECK(!svc(cpu, 0x21, sm, 0, 0, 0));
    CHECK(tlr[4] == UINT32_C(0x4f434653) && !tlr[6]);
    CHECK(!svc(cpu, 0x16, sm, 0, 0, 0));
    CHECK(ipc_sessions_live() == 0 && ipc_sessions_released() == initial_releases + 1);

    unsigned calls = 0;
    uint32_t original = ipc_session_new("lab:echo", echo, &calls, released);
    cmif(tlr, 5, 2, 0); // CloneCurrentObject
    CHECK(!svc(cpu, 0x21, original, 0, 0, 0));
    CHECK(tlr[1] >> 31 && tlr[2] == 1u << 5 && tlr[4] == UINT32_C(0x4f434653) && !tlr[6]);
    uint32_t clone = tlr[3];
    CHECK(clone && clone != original && ipc_sessions_live() == 1);
    CHECK(!svc(cpu, 0x16, original, 0, 0, 0));
    CHECK(svc(cpu, 0x21, original, 0, 0, 0) == IPC_R_BAD_HANDLE && !calls);

    cmif(user, 4, 7, UINT32_C(0xcafe2048));
    CHECK(!svc(cpu, 0x22, address, IPC_MSG_BYTES, clone, 0));
    CHECK(user[4] == UINT32_C(0x4f434653) && !user[6] && user[8] == UINT32_C(0xcafe2048));
    memset(tlr, 0, IPC_MSG_BYTES);
    tlr[0] = 16 + 7; // TIPC
    tlr[1] = 1;
    tlr[2] = UINT32_C(0x1234abcd);
    CHECK(!svc(cpu, 0x21, clone, 0, 0, 0));
    CHECK(!tlr[2] && tlr[3] == UINT32_C(0x1234abcd) && calls == 2);
    CHECK(!svc(cpu, 0x16, clone, 0, 0, 0));
    CHECK(calls == 3 && ipc_sessions_live() == 0 && ipc_sessions_released() == initial_releases + 2);

    CHECK(!svc(cpu, 0x15, 0, address, LAB_VM16_PAGE, 1));
    uint32_t transfer = (uint32_t)cpu->x[1];
    IpcTransferMemory *memory = kern_handle_get(transfer, KERN_TMEM);
    CHECK(memory && memory->addr == address && memory->size == LAB_VM16_PAGE && memory->perm == 1);
    CHECK(svc(cpu, 0x21, transfer, 0, 0, 0) == IPC_R_BAD_HANDLE);
    CHECK(!svc(cpu, 0x16, transfer, 0, 0, 0));
    CHECK(svc(cpu, 0x16, transfer, 0, 0, 0) == KERN_R_BAD_HANDLE);
    mem_kernel_free(user, LAB_VM16_PAGE);
    puts("PASS pinned IPC CMIF, TIPC, session lifetime and transfer-memory handles");
}
