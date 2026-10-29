.section .text

.global gdt_load_table
gdt_load_table:
    lgdt (%rdi)
    ret

.global gdt_flush_segments
gdt_flush_segments:
    mov %di, %ds
    mov %di, %es
    mov %di, %ss
    mov %di, %fs
    mov %di, %gs

    /* Перезагрузка регистра CS селектором ядра (0x08) через 64-битный far return (lretq) */
    push $0x08
    lea .reload_code_segment(%rip), %rax
    push %rax
    lretq

.reload_code_segment:
    ret

.global gdt_load_task_register
gdt_load_task_register:
    ltr %di
    ret
