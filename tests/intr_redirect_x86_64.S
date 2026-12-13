// Controlled redirect fixture: both PCs have the same untouched SysV stack.
// No C prologue, sanitizer frame, or live callee-saved register is bypassed.
.text
.globl lab_intr_redirect_wait
.type lab_intr_redirect_wait,@function
lab_intr_redirect_wait:
    movl $1, (%rdi)
.Lwait:
    pause
    jmp .Lwait
.size lab_intr_redirect_wait, .-lab_intr_redirect_wait
.globl lab_intr_redirect_return
.type lab_intr_redirect_return,@function
lab_intr_redirect_return:
    ret
.size lab_intr_redirect_return, .-lab_intr_redirect_return
.section .note.GNU-stack,"",@progbits
