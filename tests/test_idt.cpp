/**
 * @file test_idt.cpp
 * @brief Модульные host-тесты диспетчера прерываний и структуры IDT (`src/idt/idt.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет размер и раскладку 16-байтной записи `idt_entry_t` (x86-64), регистрацию
 *   и снятие обработчиков (`idt_register_handler`) и маршрутизацию кадра `interrupt_frame_t`
 *   в `isr_handler()`.
 *
 * Как устроены моки (заглушки):
 *   - Символ `idt_load` заглушён (в пользовательском пространстве Ring 3 нельзя выполнить
 *     привилегированную инструкцию `lidt`), а `isr_stub_table` и `irq_init` заменены
 *     пустыми заглушками, чтобы тестировать C-логику `idt.c` изолированно от ассемблера.
 */

#include <gtest/gtest.h>
#include <cstddef>
#include <cstdint>

// C ABI обеспечивает совпадение имён символов с объектным файлом ядра.
extern "C" {
#include "idt/idt.h"
#include "idt/irq.h"

// Заглушки символов, предоставляемых ассемблером и подсистемой IRQ.
// Таблица заглушек заменяет адреса ассемблерных точек входа ISR.
void *isr_stub_table[IDT_ENTRIES] = {};
// Не выполняем привилегированную инструкцию lidt в пользовательском процессе.
void idt_load(const idtr_t *idtr) {
    (void)idtr;
}
// Инициализация IRQ не входит в область ответственности этих тестов.
void irq_init(void) {
}
}

namespace {
// Счётчики позволяют различать вызовы двух независимых обработчиков.
unsigned calls;
unsigned other_calls;
// Сохраняем адрес исходного кадра и номер доставленного вектора.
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
        // Очищаем наблюдаемое состояние после удаления всех регистраций.
        calls = other_calls = 0;
        last_frame = nullptr;
        last_vector = 0;
    }
};

// Проверяем размер и смещения полей аппаратного дескриптора.
TEST_F(IdtTest, DescriptorLayout) {
    // В режиме x86-64 один дескриптор занимает 16 байт.
    EXPECT_EQ(sizeof(idt_entry_t), 16U);
    EXPECT_EQ(IDT_ENTRIES, 256);
    // Смещения проверяют отсутствие нежелательного выравнивания между полями.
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
    // База следует сразу за двухбайтовым пределом без промежуточного заполнения.
    EXPECT_EQ(offsetof(idtr_t, limit), 0U);
    EXPECT_EQ(offsetof(idtr_t, base), 2U);
}

// Проверяем ABI кадра прерывания, включая все регистры общего назначения.
TEST_F(IdtTest, FrameLayout) {
    EXPECT_EQ(sizeof(interrupt_frame_t), 176U);
    // Порядок сохранённых регистров должен соответствовать ассемблерному ABI.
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
    // После регистров располагаются номер вектора и код ошибки.
    EXPECT_EQ(offsetof(interrupt_frame_t, vector), 120U);
    EXPECT_EQ(offsetof(interrupt_frame_t, error_code), 128U);
    // Проверяем расположение полей состояния, необходимого для возврата из ISR.
    EXPECT_EQ(offsetof(interrupt_frame_t, rip), 136U);
    EXPECT_EQ(offsetof(interrupt_frame_t, cs), 144U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rflags), 152U);
    EXPECT_EQ(offsetof(interrupt_frame_t, rsp), 160U);
    EXPECT_EQ(offsetof(interrupt_frame_t, ss), 168U);
}

// Проверяем точные значения атрибутов шлюзов.
TEST_F(IdtTest, GateAttributes) {
    // 0x8e и 0x8f различаются типом шлюза; 0xee допускает вызов из ring 3.
    EXPECT_EQ(IDT_GATE_INTERRUPT, 0x8e);
    EXPECT_EQ(IDT_GATE_TRAP, 0x8f);
    EXPECT_EQ(IDT_GATE_USER, 0xee);
}

// Проверяем безопасный вызов API для всех векторов и значений IST.
// Содержимое приватной таблицы IDT здесь недоступно для проверки.
TEST_F(IdtTest, DescriptorSettersSmoke) {
    // Адрес используется только как значение для заполнения дескриптора.
    auto *address = reinterpret_cast<void *>(uintptr_t{0xDEADBEEFCAFEF00DULL});
    for (unsigned i = 0; i < IDT_ENTRIES; ++i) {
        idt_set_descriptor(static_cast<uint8_t>(i), address, IDT_GATE_INTERRUPT);
        // Перебираем весь диапазон uint8_t, включая значения вне трёх бит IST.
        for (unsigned ist = 0; ist < 256; ++ist) {
            idt_set_descriptor_ist(static_cast<uint8_t>(i), address, IDT_GATE_TRAP,
                                   static_cast<uint8_t>(ist));
        }
    }
}

// Проверяем повторную доставку одного и того же кадра.
TEST_F(IdtTest, DispatchRegisteredHandler) {
    idt_register_handler(0x40, CountingHandler);
    // Создаём синтетический кадр без фактического аппаратного прерывания.
    interrupt_frame_t frame{};
    frame.vector = 0x40;
    frame.rip = 0xFFFF800000001234ULL;
    frame.rax = 0xAAAA;
    isr_handler(&frame);
    // Проверяем число вызовов и передачу именно исходного указателя.
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(last_frame, &frame);
    EXPECT_EQ(last_vector, 0x40U);
    // Повторная доставка не должна удалять регистрацию.
    isr_handler(&frame);
    EXPECT_EQ(calls, 2U);
}

// Проверяем отсутствие вызова обработчика для пустого кадра.
TEST_F(IdtTest, NullFrame) {
    idt_register_handler(0x40, CountingHandler);
    // Даже при наличии регистрации пустой указатель не должен разыменовываться.
    isr_handler(nullptr);
    EXPECT_EQ(calls, 0U);
}

// Необработанные внешние векторы не должны вызывать панику.
TEST_F(IdtTest, UnregisteredExternalVectors) {
    interrupt_frame_t frame{};
    // Векторы 0–31 исключены: необработанные исключения могут вызвать панику.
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
        // При ошибке GoogleTest покажет номер проверяемого вектора.
        SCOPED_TRACE(i);
        idt_register_handler(static_cast<uint8_t>(i), CountingHandler);
        frame.vector = i;
        isr_handler(&frame);
        // Счётчик растёт на единицу после каждой доставки.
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
    // Первый вектор должен вызвать только первый обработчик.
    frame.vector = 0x40;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(other_calls, 0U);
    // Второй вектор не должен повторно вызывать первый обработчик.
    frame.vector = 0x41;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    EXPECT_EQ(other_calls, 1U);
}

// Повторная регистрация заменяет прежний обработчик.
TEST_F(IdtTest, ReplaceHandler) {
    idt_register_handler(0x40, CountingHandler);
    // Новая регистрация для того же индекса заменяет старую.
    idt_register_handler(0x40, OtherHandler);
    interrupt_frame_t frame{};
    frame.vector = 0x40;
    isr_handler(&frame);
    EXPECT_EQ(calls, 0U);
    EXPECT_EQ(other_calls, 1U);
}

// Регистрация nullptr снимает обработчик внешнего прерывания.
TEST_F(IdtTest, RemoveHandler) {
    // Используем последний допустимый вектор таблицы IDT.
    idt_register_handler(0xff, CountingHandler);
    // Снятие регистрации проверяем на внешнем векторе, а не исключении.
    idt_register_handler(0xff, nullptr);
    interrupt_frame_t frame{};
    frame.vector = 0xff;
    isr_handler(&frame);
    EXPECT_EQ(calls, 0U);
}

// Зарегистрированные исключения передаются обработчику без паники.
TEST_F(IdtTest, RegisteredExceptions) {
    // Вектор 6 соответствует #UD, вектор 14 — #PF.
    idt_register_handler(6, CountingHandler);
    idt_register_handler(14, CountingHandler);
    interrupt_frame_t frame{};
    frame.vector = 6;
    isr_handler(&frame);
    EXPECT_EQ(calls, 1U);
    // Для второго исключения задаём также ненулевой код ошибки.
    frame.vector = 14;
    frame.error_code = 2;
    isr_handler(&frame);
    EXPECT_EQ(calls, 2U);
    EXPECT_EQ(last_vector, 14U);
    EXPECT_EQ(last_frame, &frame);
}
} // namespace
