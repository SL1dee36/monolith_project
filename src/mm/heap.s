.intel_syntax noprefix

/* ---------- Константы ---------- */
.set HEAP_SIZE,       0x100000      /* 1 MiB статического пула */
.set HEADER_SIZE,     24            /* size(8) + next(8) + prev(8) */
.set ALIGNMENT,       16
.set MIN_SPLIT_SIZE,  32            /* минимальный полезный остаток при разбиении */

/* ---------- Статический буфер кучи (BSS) ---------- */
.section .bss
.align 16
heap_buffer:
    .skip HEAP_SIZE
heap_buffer_end:

/* ---------- Указатель на голову списка свободных блоков ---------- */
.section .data
.align 8
free_list_head:
    .quad 0

.section .text

/* ============================================================
 * void heap_init(void)
 * Инициализирует кучу одним свободным блоком, покрывающим весь буфер.
 * ============================================================ */
.global heap_init
heap_init:
    lea rax, [rip + heap_buffer]
    mov qword ptr [rax + 0], HEAP_SIZE   /* block->size */
    mov qword ptr [rax + 8], 0           /* block->next */
    mov qword ptr [rax + 16], 0          /* block->prev */
    mov [rip + free_list_head], rax
    ret

/* ============================================================
 * void *kmalloc(size_t size)
 * Вход:  RDI = size
 * Выход: RAX = указатель на данные или 0
 * ============================================================ */
.global kmalloc
kmalloc:
    push rbx
    push r12
    push r13
    push r14
    push r15

    /* Проверка инициализации */
    cmp qword ptr [rip + free_list_head], 0
    je .kmalloc_fail

    test rdi, rdi
    jz .kmalloc_fail

    /* Выравнивание запрошенного размера вверх до 16 байт */
    add rdi, ALIGNMENT - 1
    and rdi, -ALIGNMENT

    /* needed = aligned_size + HEADER_SIZE */
    lea r13, [rdi + HEADER_SIZE]

    /* Поиск первого подходящего свободного блока (first-fit) */
    mov rbx, [rip + free_list_head]
    xor r12, r12                  /* prev = NULL */
.search_loop:
    test rbx, rbx
    jz .kmalloc_fail
    mov rax, [rbx]                /* block->size */
    cmp rax, r13
    jae .found
    mov r12, rbx
    mov rbx, [rbx + 8]            /* next */
    jmp .search_loop

.found:
    /* Проверяем, стоит ли разбивать блок */
    mov rcx, r13
    add rcx, HEADER_SIZE + MIN_SPLIT_SIZE
    cmp rax, rcx
    jb .no_split

    /* ---------- Разбиение ---------- */
    lea r14, [rbx + r13]          /* new_block = block + needed */
    sub rax, r13                  /* new_size = block->size - needed */
    mov [r14 + 0], rax            /* new_block->size */
    mov rcx, [rbx + 8]            /* block->next */
    mov [r14 + 8], rcx            /* new_block->next */
    mov rcx, [rbx + 16]           /* block->prev */
    mov [r14 + 16], rcx           /* new_block->prev */

    /* Обновление связей соседей в new_block */
    mov rcx, [r14 + 8]
    test rcx, rcx
    jz .split_no_next
    mov [rcx + 16], r14           /* next->prev = new_block */
.split_no_next:
    mov rcx, [r14 + 16]
    test rcx, rcx
    jz .split_no_prev
    mov [rcx + 8], r14            /* prev->next = new_block */
    jmp .split_done
.split_no_prev:
    mov [rip + free_list_head], r14
.split_done:
    mov [rbx + 0], r13            /* block->size = needed (теперь занят) */
    jmp .return_ptr

    /* ---------- Без разбиения: удаляем блок из списка ---------- */
.no_split:
    mov rcx, [rbx + 8]            /* next */
    mov rdx, [rbx + 16]           /* prev */
    test rdx, rdx
    jz .no_split_no_prev
    mov [rdx + 8], rcx
    jmp .no_split_check_next
.no_split_no_prev:
    mov [rip + free_list_head], rcx
.no_split_check_next:
    test rcx, rcx
    jz .return_ptr
    mov [rcx + 16], rdx

.return_ptr:
    lea rax, [rbx + HEADER_SIZE]
    jmp .kmalloc_done

.kmalloc_fail:
    xor eax, eax

.kmalloc_done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

/* ============================================================
 * void kfree(void *ptr)
 * Вход: RDI = указатель на данные (может быть NULL)
 * ============================================================ */
.global kfree
kfree:
    push rbx
    push r12
    push r13
    push r14
    push r15

    test rdi, rdi
    jz .kfree_done

    /* block = ptr - HEADER_SIZE */
    sub rdi, HEADER_SIZE

    /* ---------- Вставка блока в список свободных (по возрастанию адреса) ---------- */
    mov rbx, [rip + free_list_head]
    xor r12, r12                  /* prev = NULL */
.insert_loop:
    test rbx, rbx
    jz .insert_here
    cmp rbx, rdi
    ja .insert_here
    mov r12, rbx
    mov rbx, [rbx + 8]
    jmp .insert_loop

.insert_here:
    mov [rdi + 8], rbx            /* block->next = current */
    mov [rdi + 16], r12           /* block->prev = prev */
    test r12, r12
    jz .insert_head
    mov [r12 + 8], rdi            /* prev->next = block */
    jmp .insert_check_next
.insert_head:
    mov [rip + free_list_head], rdi
.insert_check_next:
    test rbx, rbx
    jz .coalesce
    mov [rbx + 16], rdi           /* current->prev = block */

.coalesce:
    /* ---------- Слияние со следующим блоком ---------- */
    mov rax, [rdi]                /* block->size */
    lea rcx, [rdi + rax]          /* block_end */
    cmp rcx, [rdi + 8]            /* block->next */
    jne .no_coalesce_next
    mov rdx, [rdi + 8]            /* next */
    mov rax, [rdx]                /* next->size */
    add [rdi], rax                /* block->size += next->size */
    mov rcx, [rdx + 8]            /* next->next */
    mov [rdi + 8], rcx
    test rcx, rcx
    jz .no_coalesce_next
    mov [rcx + 16], rdi           /* next->next->prev = block */
.no_coalesce_next:

    /* ---------- Слияние с предыдущим блоком ---------- */
    mov r12, [rdi + 16]           /* prev */
    test r12, r12
    jz .kfree_done
    mov rax, [r12]                /* prev->size */
    lea rcx, [r12 + rax]          /* prev_end */
    cmp rcx, rdi
    jne .kfree_done
    mov rax, [rdi]                /* block->size */
    add [r12], rax                /* prev->size += block->size */
    mov rcx, [rdi + 8]            /* block->next */
    mov [r12 + 8], rcx
    test rcx, rcx
    jz .kfree_done
    mov [rcx + 16], r12           /* block->next->prev = prev */

.kfree_done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret