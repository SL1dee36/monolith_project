#include <gtest/gtest.h>
#include <cstdint>
#include <vector>

extern "C" {
#include "idt/pic.h"
#include "idt/idt.h"
#include "arch/io.h"
}

namespace {
constexpr uint16_t MasterCommand = 0x20;
constexpr uint16_t MasterData = 0x21;
constexpr uint16_t SlaveCommand = 0xa0;
constexpr uint16_t SlaveData = 0xa1;

enum class Operation { Read, Write, Query, Disable, Enable };

// Журнал сохраняет порядок операций, адреса портов и значения регистров.
struct Event {
    Operation operation;
    uint16_t port;
    uint8_t value;
    bool operator==(const Event &other) const {
        return operation == other.operation && port == other.port && value == other.value;
    }
};

std::vector<Event> events;
uint8_t master_mask;
uint8_t slave_mask;
uint8_t master_isr;
uint8_t slave_isr;
bool interrupt_flag;

Event Read(uint16_t port, uint8_t value) {
    return {Operation::Read, port, value};
}
Event Write(uint16_t port, uint8_t value) {
    return {Operation::Write, port, value};
}
Event Control(Operation operation, bool value) {
    return {operation, 0, static_cast<uint8_t>(value)};
}

// Эталонная последовательность ICW1–ICW4 с задержками и восстановлением масок.
std::vector<Event> RemapSequence(uint8_t master, uint8_t slave) {
    return {Read(MasterData, master), Read(SlaveData, slave),
            Write(MasterCommand, 0x11), Write(0x80, 0),
            Write(SlaveCommand, 0x11), Write(0x80, 0),
            Write(MasterData, 0x20), Write(0x80, 0),
            Write(SlaveData, 0x28), Write(0x80, 0),
            Write(MasterData, 0x04), Write(0x80, 0),
            Write(SlaveData, 0x02), Write(0x80, 0),
            Write(MasterData, 0x01), Write(0x80, 0),
            Write(SlaveData, 0x01), Write(0x80, 0),
            Write(MasterData, master), Write(SlaveData, slave)};
}
} // namespace

// Чтение имитируемых масок и ISR без выполнения инструкции inb.
extern "C" uint8_t inb(uint16_t port) {
    uint8_t value = 0;
    switch (port) {
        case MasterData: value = master_mask; break;
        case SlaveData: value = slave_mask; break;
        case MasterCommand: value = master_isr; break;
        case SlaveCommand: value = slave_isr; break;
        default: ADD_FAILURE() << "Unexpected input port: " << port; break;
    }
    events.push_back(Read(port, value));
    return value;
}

// Запись в порты обновляет маски; команды и задержки фиксируются в журнале.
extern "C" void outb(uint8_t value, uint16_t port) {
    events.push_back(Write(port, value));
    if (port == MasterData) {
        master_mask = value;
    } else if (port == SlaveData) {
        slave_mask = value;
    } else if (port != MasterCommand && port != SlaveCommand && port != 0x80) {
        ADD_FAILURE() << "Unexpected output port: " << port;
    }
}

// Подмена чтения IF и привилегированных инструкций cli/sti.
extern "C" bool interrupts_are_enabled(void) {
    events.push_back(Control(Operation::Query, interrupt_flag));
    return interrupt_flag;
}
extern "C" void interrupts_disable(void) {
    interrupt_flag = false;
    events.push_back(Control(Operation::Disable, false));
}
extern "C" void interrupts_enable(void) {
    interrupt_flag = true;
    events.push_back(Control(Operation::Enable, true));
}

class PicTest : public ::testing::Test {
protected:
    // Каждый тест начинает с независимого состояния оборудования и запрещённого IF.
    void SetUp() override {
        events.clear();
        master_mask = slave_mask = 0xff;
        master_isr = slave_isr = 0;
        interrupt_flag = false;
    }
};

// Проверяем полный порядок программирования и восстановления исходных масок.
TEST_F(PicTest, RemapSequenceAndMasks) {
    master_mask = 0x35;
    slave_mask = 0xa6;
    pic_remap();
    EXPECT_EQ(events, RemapSequence(0x35, 0xa6));
    EXPECT_EQ(master_mask, 0x35);
    EXPECT_EQ(slave_mask, 0xa6);
    EXPECT_FALSE(interrupt_flag);
}

// Маскирование всех линий должно записать 0xff в оба контроллера.
TEST_F(PicTest, MaskAll) {
    master_mask = slave_mask = 0;
    pic_mask_all();
    EXPECT_EQ(events, (std::vector<Event>{Write(MasterData, 0xff), Write(SlaveData, 0xff)}));
    EXPECT_EQ(master_mask, 0xff);
    EXPECT_EQ(slave_mask, 0xff);
}

// Инициализация сначала выполняет remap, затем запрещает все IRQ.
TEST_F(PicTest, InitRemapsThenMasks) {
    master_mask = 0x12;
    slave_mask = 0x34;
    auto expected = RemapSequence(master_mask, slave_mask);
    expected.push_back(Write(MasterData, 0xff));
    expected.push_back(Write(SlaveData, 0xff));
    pic_init();
    EXPECT_EQ(events, expected);
    EXPECT_EQ(master_mask, 0xff);
    EXPECT_EQ(slave_mask, 0xff);
}

// Все 16 линий: изменение одного бита без повреждения соседних масок.
TEST_F(PicTest, MaskEveryIrq) {
    for (unsigned irq = 0; irq < 16; ++irq) {
        SCOPED_TRACE(irq);
        master_mask = slave_mask = 0;
        ASSERT_TRUE(pic_set_mask(static_cast<uint8_t>(irq), true));
        EXPECT_EQ(master_mask, irq < 8 ? (1u << irq) : 0u);
        EXPECT_EQ(slave_mask, irq >= 8 ? (1u << (irq - 8)) : 0u);
    }
}

// Размаскирование каждой линии master не изменяет маску slave.
TEST_F(PicTest, UnmaskEveryMasterIrq) {
    for (unsigned irq = 0; irq < 8; ++irq) {
        SCOPED_TRACE(irq);
        master_mask = 0xff;
        slave_mask = 0xa5;
        ASSERT_TRUE(pic_set_mask(static_cast<uint8_t>(irq), false));
        EXPECT_EQ(master_mask, 0xffu ^ (1u << irq));
        EXPECT_EQ(slave_mask, 0xa5);
    }
}

// Размаскирование каждой линии slave автоматически разрешает каскад IRQ2.
TEST_F(PicTest, UnmaskEverySlaveIrq) {
    for (unsigned irq = 8; irq < 16; ++irq) {
        SCOPED_TRACE(irq);
        master_mask = slave_mask = 0xff;
        ASSERT_TRUE(pic_set_mask(static_cast<uint8_t>(irq), false));
        EXPECT_EQ(master_mask, 0xfb);
        EXPECT_EQ(slave_mask, 0xffu ^ (1u << (irq - 8)));
    }
}

// Маскирование slave не должно автоматически закрывать каскад IRQ2.
TEST_F(PicTest, MaskSlavePreservesCascade) {
    master_mask = 0xfb;
    slave_mask = 0x7f;
    ASSERT_TRUE(pic_set_mask(15, true));
    EXPECT_EQ(master_mask, 0xfb);
    EXPECT_EQ(slave_mask, 0xff);
}

// Повторное изменение маски сохраняет результат и соседние биты.
TEST_F(PicTest, RepeatedMaskOperations) {
    master_mask = 0xa5;
    ASSERT_TRUE(pic_set_mask(1, true));
    ASSERT_TRUE(pic_set_mask(1, true));
    EXPECT_EQ(master_mask, 0xa7);
    ASSERT_TRUE(pic_set_mask(1, false));
    ASSERT_TRUE(pic_set_mask(1, false));
    EXPECT_EQ(master_mask, 0xa5);
}

// Проверяем атомарную последовательность read-modify-write при IF=1.
TEST_F(PicTest, RestoresEnabledInterrupts) {
    interrupt_flag = true;
    ASSERT_TRUE(pic_set_mask(1, false));
    EXPECT_EQ(events, (std::vector<Event>{Control(Operation::Query, true),
        Control(Operation::Disable, false), Read(MasterData, 0xff),
        Write(MasterData, 0xfd), Control(Operation::Enable, true)}));
    EXPECT_TRUE(interrupt_flag);
}

// При исходном IF=0 запрещено выполнять sti после изменения маски.
TEST_F(PicTest, PreservesDisabledInterrupts) {
    ASSERT_TRUE(pic_set_mask(1, false));
    EXPECT_EQ(events, (std::vector<Event>{Control(Operation::Query, false),
        Control(Operation::Disable, false), Read(MasterData, 0xff), Write(MasterData, 0xfd)}));
    EXPECT_FALSE(interrupt_flag);
}

// Обе записи при размаскировании slave выполняются до восстановления IF.
TEST_F(PicTest, SlaveCascadeOperationOrder) {
    interrupt_flag = true;
    ASSERT_TRUE(pic_set_mask(15, false));
    EXPECT_EQ(events, (std::vector<Event>{Control(Operation::Query, true),
        Control(Operation::Disable, false), Read(SlaveData, 0xff), Write(SlaveData, 0x7f),
        Read(MasterData, 0xff), Write(MasterData, 0xfb), Control(Operation::Enable, true)}));
    EXPECT_TRUE(interrupt_flag);
}

// Все недопустимые IRQ отклоняются без доступа к оборудованию и IF.
TEST_F(PicTest, InvalidMaskIrqs) {
    interrupt_flag = true;
    for (unsigned irq = 16; irq <= 255; ++irq) {
        EXPECT_FALSE(pic_set_mask(static_cast<uint8_t>(irq), true));
        EXPECT_FALSE(pic_set_mask(static_cast<uint8_t>(irq), false));
    }
    EXPECT_TRUE(events.empty());
    EXPECT_TRUE(interrupt_flag);
}

// Младший байт результата принадлежит master, старший — slave.
TEST_F(PicTest, GetMaskByteOrder) {
    master_mask = 0x12;
    slave_mask = 0xa5;
    EXPECT_EQ(pic_get_mask(), 0xa512);
    EXPECT_EQ(events, (std::vector<Event>{Read(MasterData, 0x12), Read(SlaveData, 0xa5)}));
}

// Проверяем все возможные значения объединённой 16-битной маски.
TEST_F(PicTest, GetMaskAllValues) {
    for (unsigned mask = 0; mask <= 0xffff; ++mask) {
        master_mask = static_cast<uint8_t>(mask);
        slave_mask = static_cast<uint8_t>(mask >> 8);
        ASSERT_EQ(pic_get_mask(), mask);
        events.clear();
    }
}

// EOI для всех линий master отправляется только в master.
TEST_F(PicTest, MasterEoi) {
    for (uint8_t irq = 0; irq < 8; ++irq) {
        events.clear();
        ASSERT_TRUE(pic_eoi(irq));
        EXPECT_EQ(events, (std::vector<Event>{Write(MasterCommand, 0x20)}));
    }
}

// EOI для всех линий slave отправляется строго в порядке slave -> master.
TEST_F(PicTest, SlaveEoi) {
    for (uint8_t irq = 8; irq < 16; ++irq) {
        events.clear();
        ASSERT_TRUE(pic_eoi(irq));
        EXPECT_EQ(events, (std::vector<Event>{Write(SlaveCommand, 0x20),
                                             Write(MasterCommand, 0x20)}));
    }
}

// Недопустимые номера IRQ не должны вызывать запись EOI.
TEST_F(PicTest, InvalidEoiIrqs) {
    for (unsigned irq = 16; irq <= 255; ++irq) {
        EXPECT_FALSE(pic_eoi(static_cast<uint8_t>(irq)));
    }
    EXPECT_TRUE(events.empty());
}

// Прямое подтверждение master используется в том числе для ложного IRQ15.
TEST_F(PicTest, EoiMasterOnly) {
    pic_eoi_master();
    EXPECT_EQ(events, (std::vector<Event>{Write(MasterCommand, 0x20)}));
}

// Для IRQ7 проверяем все значения ISR и точный порядок OCW3, задержки и чтения.
TEST_F(PicTest, SpuriousIrq7) {
    for (unsigned value = 0; value <= 255; ++value) {
        master_isr = static_cast<uint8_t>(value);
        events.clear();
        EXPECT_EQ(pic_is_spurious(7), (value & 0x80u) == 0);
        EXPECT_EQ(events, (std::vector<Event>{Write(MasterCommand, 0x0b), Write(0x80, 0),
                                             Read(MasterCommand, master_isr)}));
    }
}

// Для IRQ15 используется только ISR slave; EOI здесь не отправляется.
TEST_F(PicTest, SpuriousIrq15) {
    for (unsigned value = 0; value <= 255; ++value) {
        slave_isr = static_cast<uint8_t>(value);
        events.clear();
        EXPECT_EQ(pic_is_spurious(15), (value & 0x80u) == 0);
        EXPECT_EQ(events, (std::vector<Event>{Write(SlaveCommand, 0x0b), Write(0x80, 0),
                                             Read(SlaveCommand, slave_isr)}));
    }
}

// Для остальных номеров IRQ проверка ложного прерывания не обращается к PIC.
TEST_F(PicTest, OtherIrqsAreNotSpurious) {
    for (unsigned irq = 0; irq <= 255; ++irq) {
        if (irq != 7 && irq != 15) {
            EXPECT_FALSE(pic_is_spurious(static_cast<uint8_t>(irq)));
        }
    }
    EXPECT_TRUE(events.empty());
}
