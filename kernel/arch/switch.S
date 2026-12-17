.text
.global install_tables
install_tables:
    lgdt (%rdi)
    pushq $8
    lea 1f(%rip), %rax
    push %rax
    lretq
1:  mov $16, %ax
    mov %ax, %ss
    mov %ax, %ds
    mov %ax, %es
    lidt (%rsi)
    ret

.global launch, timer, block_task, exit_task, park_task
.global user_call
user_call:
    pushq $5
    jmp save
park_task:
    pushq $4
    jmp save
block_task:
    pushq $2
    jmp save
exit_task:
    pushq $3
    jmp save
launch:
    pushq $0
    jmp save
timer:
    pushq $1
save:
    # IRQs can land between any two instructions. Preserve caller-saved
    # registers too. All kernel translation units disable SIMD and red zone.
    push %rax
    push %rbx
    push %rcx
    push %rdx
    push %rdi
    push %rsi
    push %rbp
    push %r8
    push %r9
    push %r10
    push %r11
    push %r12
    push %r13
    push %r14
    push %r15
    cld
    mov %rsp, %rdi
    and $-16, %rsp
    call dispatch
    mov %rax, %rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rbp
    pop %rsi
    pop %rdi
    pop %rdx
    pop %rcx
    pop %rbx
    pop %rax
    add $8, %rsp
    iretq

.altmacro
.macro exception n
fault_\n:
    .if !( (1 << \n) & 0x60227d00 )
    pushq $0
    .endif
    pushq $\n
    jmp panic_entry
.pushsection .rodata
    .quad fault_\n
.popsection
.endm
.section .rodata
.global faults
faults:
.text
.set n,0
.rept 32
    exception %n
    .set n,n+1
.endr
panic_entry:
    # Fault frames carry a vector and error word before RIP, CS and flags.
    testb $3, 24(%rsp)
    jz kernel_fault
    shlq $8, 8(%rsp)
    push %rax
    mov 8(%rsp), %rax
    or %rax, 16(%rsp)
    pop %rax
    add $8, %rsp
    shlq $8, (%rsp)
    orq $6, (%rsp)
    jmp save
kernel_fault:
    cmpq $3, (%rsp)
    jne fatal
    # INT3 saves the address of the following instruction.
    add $8, %rsp
    movq $7, (%rsp)
    jmp save
fatal:
    cld
    push %rax
    push %rbx
    push %rcx
    push %rdx
    push %rdi
    push %rsi
    push %rbp
    mov %rsp, %rdi
    and $-16, %rsp
    call panic
.section .note.GNU-stack,"",@progbits
