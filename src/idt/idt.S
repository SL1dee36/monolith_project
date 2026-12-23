.altmacro

.macro ISR_NOERRCODE vec
.global isr_stub_\vec
isr_stub_\vec:
    push $0
    push $\vec
    jmp isr_common_stub
.endm

.macro ISR_ERRCODE vec
.global isr_stub_\vec
isr_stub_\vec:
    push $\vec
    jmp isr_common_stub
.endm

.section .text

ISR_NOERRCODE 0
ISR_NOERRCODE 1
ISR_NOERRCODE 2
ISR_NOERRCODE 3
ISR_NOERRCODE 4
ISR_NOERRCODE 5
ISR_NOERRCODE 6
ISR_NOERRCODE 7
ISR_ERRCODE   8
ISR_NOERRCODE 9
ISR_ERRCODE   10
ISR_ERRCODE   11
ISR_ERRCODE   12
ISR_ERRCODE   13
ISR_ERRCODE   14
ISR_NOERRCODE 15
ISR_NOERRCODE 16
ISR_ERRCODE   17
ISR_NOERRCODE 18
ISR_NOERRCODE 19
ISR_NOERRCODE 20
ISR_ERRCODE   21
ISR_NOERRCODE 22
ISR_NOERRCODE 23
ISR_NOERRCODE 24
ISR_NOERRCODE 25
ISR_NOERRCODE 26
ISR_NOERRCODE 27
ISR_NOERRCODE 28
ISR_ERRCODE   29
ISR_ERRCODE   30
ISR_NOERRCODE 31

.set i, 32
.rept 224
    ISR_NOERRCODE %i
    .set i, i + 1
.endr

.global isr_common_stub
isr_common_stub:
    push %r15
    push %r14
    push %r13
    push %r12
    push %r11
    push %r10
    push %r9
    push %r8
    push %rbp
    push %rdi
    push %rsi
    push %rdx
    push %rcx
    push %rbx
    push %rax

    cld

    /* Передаём указатель на interrupt_frame_t. */
    movq %rsp, %rdi

    /* Сохраняем исходную вершину стека. */
    movq %rsp, %rbx

    /* Выравнивание согласно System V AMD64 ABI. */
    andq $-16, %rsp

    call isr_handler

    /* Возвращаемся к сохранённому кадру. */
    movq %rbx, %rsp

    pop %rax
    pop %rbx
    pop %rcx
    pop %rdx
    pop %rsi
    pop %rdi
    pop %rbp
    pop %r8
    pop %r9
    pop %r10
    pop %r11
    pop %r12
    pop %r13
    pop %r14
    pop %r15

    add $16, %rsp
    iretq

.global idt_load
idt_load:
    lidt (%rdi)
    ret

.macro TABLE_ENTRY vec
    .quad isr_stub_\vec
.endm

.section .rodata
.global isr_stub_table
isr_stub_table:
.set j, 0
.rept 256
    TABLE_ENTRY %j
    .set j, j + 1
.endr
