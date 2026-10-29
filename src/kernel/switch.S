.section .text

.global context_switch
context_switch:
    /* %rdi = указатель на uint64_t, куда записать текущий RSP */
    /* %rsi = значение RSP следующего потока */

    push %r15
    push %r14
    push %r13
    push %r12
    push %rbx
    push %rbp

    /* Сохраняем текущий указатель стека */
    mov %rsp, (%rdi)

    /* Переключаемся на стек целевого потока */
    mov %rsi, %rsp

    pop %rbp
    pop %rbx
    pop %r12
    pop %r13
    pop %r14
    pop %r15

    ret

.global thread_trampoline_stub
thread_trampoline_stub:
    /* Новый поток запускается с разрешенными прерываниями */
    sti

    /* %r12 хранит указатель на функцию, %r13 хранит указатель на аргумент */
    mov %r13, %rdi
    call *%r12

    /* Завершение потока при возврате из функции */
    call sched_thread_exit
