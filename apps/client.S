.text
.global _start
_start:
    movq $41, 0x401ff8     # last complete word on the data page
    mov $1, %eax
    mov $0x401ffc, %edi     # crosses the end of the data page
    int $52
    cmp $-1, %rax
    jne 1f
    mov $0x402000, %edi    # first address outside the data page
    mov $1, %eax
    int $52
    cmp $-1, %rax
    jne 1f
    mov $0x401ff8, %edi
    mov $1, %eax
    int $52
    test %rax, %rax
    jne 1f
    mov $3, %eax           # yield to server
    int $52
    cmpq $41, 0x401ff8
    jne 1f
    mov $2, %eax
    int $52
    cmpq $42, 0x401ff8
    jne 1f
    mov 0x406000, %rax     # only the server maps this page
1:  ud2
