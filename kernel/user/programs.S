# The kernel copies each position-independent program to user VA 0x400000.
# int 52 uses RAX for the operation and RDI for a one-word message buffer.
.section .rodata
.global client, client_end, server, server_end
client:
    movq $41, 0x401000
    mov $1, %eax
    mov $0x401ffc, %edi     # crosses the end of the data page
    int $52
    cmp $-1, %rax
    jne 1f
    mov $0x401000, %edi
    mov $1, %eax
    int $52
    test %rax, %rax
    jne 1f
    mov $3, %eax           # yield to server
    int $52
    cmpq $41, 0x401000
    jne 1f
    mov $2, %eax
    int $52
    cmpq $42, 0x401000
    jne 1f
    mov 0x406000, %rax     # only the server maps this page
1:  ud2
client_end:
server:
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
server_end:
.section .note.GNU-stack,"",@progbits
