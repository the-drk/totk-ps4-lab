// Seed every SysV callee-saved GPR across a real suspended/migrated call.
.text
.globl lab_fiber_check_registers
.type lab_fiber_check_registers,@function
lab_fiber_check_registers:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $8, %rsp
    movl $0x13579bdf, %ebx
    movl $0x2468ace0, %ebp
    movl $0x12345678, %r12d
    movl $0x23456789, %r13d
    movl $0x3456789a, %r14d
    movl $0x456789ab, %r15d
    call plat_fiber_switch
    xorl %eax, %eax
    cmpq $0x13579bdf, %rbx
    jne .Ldone
    cmpq $0x2468ace0, %rbp
    jne .Ldone
    cmpq $0x12345678, %r12
    jne .Ldone
    cmpq $0x23456789, %r13
    jne .Ldone
    cmpq $0x3456789a, %r14
    jne .Ldone
    cmpq $0x456789ab, %r15
    jne .Ldone
    movl $1, %eax
.Ldone:
    addq $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size lab_fiber_check_registers, .-lab_fiber_check_registers
.section .note.GNU-stack,"",@progbits
