#include "kernel/panic.h"
#include "arch/x86_64/idt.h"
#include "arch/x86_64/cpu.h"
#include "lib/kprintf.h"

static void panic_dump_instruction_context(const interrupt_frame_t *frame) {
    kprintf("RIP: %p  CS: %x  RFLAGS: %x\n", (void *)frame->rip, (uint64_t)frame->cs, frame->rflags);
    kprintf("RSP: %p  SS: %x  CR3: %p\n", (void *)frame->rsp, (uint64_t)frame->ss, (void *)cpu_read_cr3());
    if (frame->vector_number == 14) {
        kprintf("CR2 (Page Fault Address): %p\n", (void *)cpu_read_cr2());
    }
}

static void panic_dump_general_registers(const interrupt_frame_t *frame) {
    kprintf("RAX: %p  RBX: %p  RCX: %p\n", (void *)frame->rax, (void *)frame->rbx, (void *)frame->rcx);
    kprintf("RDX: %p  RSI: %p  RDI: %p\n", (void *)frame->rdx, (void *)frame->rsi, (void *)frame->rdi);
    kprintf("RBP: %p  R8:  %p  R9:  %p\n", (void *)frame->rbp, (void *)frame->r8, (void *)frame->r9);
    kprintf("R10: %p  R11: %p  R12: %p\n", (void *)frame->r10, (void *)frame->r11, (void *)frame->r12);
    kprintf("R13: %p  R14: %p  R15: %p\n", (void *)frame->r13, (void *)frame->r14, (void *)frame->r15);
}

void kernel_panic(const char *panic_message, const interrupt_frame_t *frame) {
    cpu_disable_interrupts();
    kprintf("\n======================= KERNEL PANIC =======================\n");
    kprintf("Message: %s\n", panic_message != NULL ? panic_message : "Explicit Kernel Panic");

    if (frame != NULL) {
        kprintf("Vector:  %u  ErrorCode: %x\n", frame->vector_number, frame->error_code);
        panic_dump_instruction_context(frame);
        panic_dump_general_registers(frame);
    }

    kprintf("System halted.\n");
    kprintf("============================================================\n");
    cpu_hang();
}

void panic(const char *panic_message) {
    kernel_panic(panic_message, NULL);
}
