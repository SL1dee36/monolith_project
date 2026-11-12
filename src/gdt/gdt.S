/*
 * void gdt_load(const gdtr_t *gdtr, uint16_t code_sel, uint16_t data_sel)
 *   rdi = gdtr, si = code_sel, dx = data_sel  (System V AMD64)
 *
 * lgdt лишь меняет GDTR. Сегментные регистры держат кэшированные копии
 * старых дескрипторов (теневые части), поэтому каждый нужно перезагрузить,
 * иначе мы продолжим жить на таблице загрузчика.
 */

.section .text
.global gdt_load
.type gdt_load, @function
gdt_load:
    lgdt (%rdi)

    /* Данные. SS обязательно: от него зависит корректность iretq. */
    mov %dx, %ds
    mov %dx, %es
    mov %dx, %ss

    /*
     * FS/GS в ядре пока не используются. Загрузка null-селектора
     * в long mode допустима; базы (если понадобятся для per-CPU / TLS)
     * будут задаваться через MSR FS_BASE/GS_BASE, а не через GDT.
     */
    xor %eax, %eax
    mov %ax, %fs
    mov %ax, %gs

    /*
     * CS нельзя загрузить через mov. Нужна дальняя передача управления.
     * Собираем на стеке кадр для lretq: [rsp] = RIP, [rsp+8] = CS,
     * и "возвращаемся" на следующую инструкцию уже с новым CS.
     * Через lretq, а не ljmp: в 64-битном режиме ljmp с непосредственным
     * 64-битным адресом не существует.
     */
    movzwq %si, %rsi
    leaq 1f(%rip), %rax
    pushq %rsi
    pushq %rax
    lretq
1:
    ret
.size gdt_load, . - gdt_load

.section .note.GNU-stack, "", @progbits

