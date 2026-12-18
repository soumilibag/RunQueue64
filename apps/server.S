.text
.global _start
_start:
    cmpq $0, 0x401000
    jne 1f
    movq $73, 0x406000
    mov $0x401000, %edi
    mov $2, %eax
    int $52
    cmpq $41, 0x401000
    jne 1f
    incq 0x401000
    mov $1, %eax
    int $52
    test %rax, %rax
    jne 1f
    mov $3, %eax
    int $52
    cmpq $73, 0x406000
    jne 1f
    xor %eax, %eax
    int $52
1:  ud2
