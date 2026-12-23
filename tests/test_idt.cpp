#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>

extern "C" {
#include "idt/idt.h"
#include "idt/irq.h"

// Заглушки символов, предоставляемых ассемблером и подсистемой IRQ.
void *isr_stub_table[IDT_ENTRIES] = {};
void idt_load(const idtr_t *idtr) {
    (void)idtr;
}
void irq_init(void) {
}
}

namespace {
unsigned calls;
unsigned other_calls;
interrupt_frame_t *last_frame;
uint64_t last_vector;

// Обработчики фиксируют факт вызова и переданный кадр прерывания.
void CountingHandler(interrupt_frame_t *frame) {
    ++calls;
    last_frame = frame;
    last_vector = frame->vector;
}

void OtherHandler(interrupt_frame_t *frame) {
    (void)frame;
    ++other_calls;
}

class IdtTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Сбрасываем регистрации через публичный API, не вызывая idt_init.
        for (unsigned i = 0; i < IDT_ENTRIES; ++i) {
            idt_register_handler(static_cast<uint8_t>(i), nullptr);
        }
        calls = other_calls = 0;
        last_frame = nullptr;
        last_vector = 0;
    }
};

// Проверяем размер и смещения полей аппаратного дескриптора.
TEST_F(IdtTest, DescriptorLayout) {
    EXPECT_EQ(sizeof(idt_entry_t), 16U);
    EXPECT_EQ(IDT_ENTRIES, 256);
    EXPECT_EQ(offsetof(idt_entry_t, isr_low), 0U);
    EXPECT_EQ(offsetof(idt_entry_t, kernel_cs), 2U);
    EXPECT_EQ(offsetof(idt_entry_t, ist), 4U);
    EXPECT_EQ(offsetof(idt_entry_t, type_attributes), 5U);
    EXPECT_EQ(offsetof(idt_entry_t, isr_mid), 6U);
    EXPECT_EQ(offsetof(idt_entry_t, isr_high), 8U);
    EXPECT_EQ(offsetof(idt_entry_t, reserved), 12U);
}

// Проверяем формат операнда инструкции lidt.
TEST_F(IdtTest, IdtrLayout) {
    EXPECT_EQ(sizeof(idtr_t), 10U);
    EXPECT_EQ(offsetof(idtr_t, limit), 0U);
    EXPECT_EQ(offsetof(idtr_t, base), 2U);
}

// Проверяем ABI кадра прерывания, включая все регистры общего назначения.
TEST_F(IdtTest, FrameLayout) {
    EXPECT_EQ(sizeof(interrupt_frame_t), 176U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rax), 0U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rbx), 8U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rcx), 16U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rdx), 24U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rsi), 32U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rdi), 40U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rbp), 48U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r8), 56U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r9), 64U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r10), 72U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r11), 80U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r12), 88U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r13), 96U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r14), 104U);
    EXPECT_EQ(offsetof(interrupt_frame_t, r15), 112U);
    EXPECT_EQ(offsetof(interrupt_frame_t, vector), 120U);
    EXPECT_EQ(offsetof(interrupt_frame_t, error_code), 128U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rip), 136U);
    EXPECT_EQ(offsetof(interrupt_frame_t, cs), 144U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rflags), 152U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rsp), 160U);
    EXPECT_EQ(offsetof(interrupt_frame_t, ss), 168U);
}

// Проверяем точные значения атрибутов шлюзов.
TEST_F(IdtTest, GateAttributes) {
    EXPECT_EQ(IDT_GATE_INTERRUPT, 0x8e);
    EXPECT_EQ(IDT_GATE_TRAP, 0x8f);
    EXPECT_EQ(IDT_GATE_USER, 0xee);
}

// Проверяем безопасный вызов API для всех векторов и значений IST.
// Содержимое приватной таблицы IDT здесь недоступно для проверки.
TEST_F(IdtTest, DescriptorSettersSmoke) {
    auto *address = reinterpret_cast<void *>(uintptr_t{0xDEADBEEFCAFEF00DULL});
    for (unsigned i = 0; i < IDT_ENTRIES; ++i) {
        idt_set_descriptor(static_cast<uint8_t>(i), address, IDT_GATE_INTERRUPT);
        for (unsigned ist = 0; ist < 256; ++ist) {
            idt_set_descriptor_ist(static_cast<uint8_t>(i), address, IDT_GATE_TRAP,
                                   static_cast<uint8_t>(ist));
        }
    }
}

// Проверяем повторную доставку одного и того же кадра.
TEST_F(IdtTest, DispatchRegisteredHandler) {
    idt_register_handler(0x40, CountingHandler);
    interrupt_frame_t frame{};
    frame.vector = 0x40;
    frame.rip = 0xFFFF800000001234ULL;
    frame.rax = 0xAAAA;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(last_frame, &frame);
    EXPECT_EQ(last_vector, 0x40U);
    isr_handler(&frame);
    EXPECT_EQ(calls, 2U);
}

// Проверяем отсутствие вызова обработчика для пустого кадра.
TEST_F(IdtTest, NullFrame) {
    idt_register_handler(0x40, CountingHandler);
    isr_handler(nullptr);
    EXPECT_EQ(calls, 0U);
}

// Необработанные внешние векторы не должны вызывать панику.
TEST_F(IdtTest, UnregisteredExternalVectors) {
    interrupt_frame_t frame{};
    for (unsigned i = 32; i < IDT_ENTRIES; ++i) {
        frame.vector = i;
        isr_handler(&frame);
    }
    EXPECT_EQ(calls, 0U);
}

// Проверяем регистрацию и доставку для каждого допустимого вектора.
TEST_F(IdtTest, AllVectors) {
    interrupt_frame_t frame{};
    for (unsigned i = 0; i < IDT_ENTRIES; ++i) {
        SCOPED_TRACE(i);
        idt_register_handler(static_cast<uint8_t>(i), CountingHandler);
        frame.vector = i;
        isr_handler(&frame);
        EXPECT_EQ(calls, i + 1U);
        EXPECT_EQ(last_vector, i);
        EXPECT_EQ(last_frame, &frame);
    }
}

// Проверяем независимость регистраций соседних векторов.
TEST_F(IdtTest, IndependentHandlers) {
    idt_register_handler(0x40, CountingHandler);
    idt_register_handler(0x41, OtherHandler);
    interrupt_frame_t frame{};
    frame.vector = 0x40;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(other_calls, 0U);
    frame.vector = 0x41;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(other_calls, 1U);
}

// Повторная регистрация заменяет прежний обработчик.
TEST_F(IdtTest, ReplaceHandler) {
    idt_register_handler(0x40, CountingHandler);
    idt_register_handler(0x40, OtherHandler);
    interrupt_frame_t frame{};
    frame.vector = 0x40;
    isr_handler(&frame);
    EXPECT_EQ(calls, 0U);
    EXPECT_EQ(other_calls, 1U);
}

// Регистрация nullptr снимает обработчик внешнего прерывания.
TEST_F(IdtTest, RemoveHandler) {
    idt_register_handler(0xff, CountingHandler);
    idt_register_handler(0xff, nullptr);
    interrupt_frame_t frame{};
    frame.vector = 0xff;
    isr_handler(&frame);
    EXPECT_EQ(calls, 0U);
}

// Зарегистрированные исключения передаются обработчику без паники.
TEST_F(IdtTest, RegisteredExceptions) {
    idt_register_handler(6, CountingHandler);
    idt_register_handler(14, CountingHandler);
    interrupt_frame_t frame{};
    frame.vector = 6;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    frame.vector = 14;
    frame.error_code = 2;
    isr_handler(&frame);
    EXPECT_EQ(calls, 2U);
    EXPECT_EQ(last_vector, 14U);
    EXPECT_EQ(last_frame, &frame);
}
} // namespace
