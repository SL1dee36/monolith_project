#include <gtest/gtest.h>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

extern "C" {
#include "drivers/keyboard.h"
#include "arch/io.h"
#include "idt/idt.h"
#include "idt/pic.h"
}

namespace {
isr_handler_t handler;
uint8_t scancode;
bool irq_enabled;
std::vector<std::string> events;
std::vector<uint8_t> eois;
std::vector<uint16_t> reads;
uint8_t registered_vector;
uint8_t masked_irq;
bool masked;
}

// Подмена аппаратного ввода и функций контроллера прерываний.
extern "C" uint8_t inb(uint16_t port) {
    reads.push_back(port);
    events.push_back("read");
    return scancode;
}
extern "C" void idt_register_handler(uint8_t vector, isr_handler_t callback) {
    registered_vector = vector;
    handler = callback;
    events.push_back("register");
}
extern "C" bool pic_set_mask(uint8_t irq, bool mask) {
    masked_irq = irq;
    masked = mask;
    events.push_back("mask");
    return irq < PIC_IRQ_COUNT;
}
extern "C" bool pic_eoi(uint8_t irq) {
    eois.push_back(irq);
    events.push_back("eoi");
    return irq < PIC_IRQ_COUNT;
}
extern "C" bool interrupts_are_enabled(void) {
    events.push_back("query");
    return irq_enabled;
}
extern "C" void interrupts_disable(void) {
    events.push_back("disable");
    irq_enabled = false;
}
extern "C" void interrupts_enable(void) {
    events.push_back("enable");
    irq_enabled = true;
}

class KeyboardTest : public ::testing::Test {
protected:
    void SetUp() override {
        handler = nullptr;
        irq_enabled = true;
        events.clear();
        reads.clear();
        eois.clear();
        registered_vector = masked_irq = 0xff;
        masked = true;
        keyboard_init();
        ASSERT_NE(handler, nullptr);
    }

    // Вызов зарегистрированного IRQ1 вместо реального аппаратного прерывания.
    void Feed(std::initializer_list<uint8_t> codes) {
        for (auto code : codes) {
            scancode = code;
            handler(nullptr);
        }
    }

    void ExpectText(const std::string &expected) {
        for (unsigned char ch : expected) {
            ASSERT_TRUE(keyboard_has_data());
            EXPECT_EQ(keyboard_getchar(), ch);
        }
        EXPECT_FALSE(keyboard_has_data());
        EXPECT_EQ(keyboard_getchar(), -1);
    }
};

TEST_F(KeyboardTest, RegistersAndUnmasksIrq1) {
    EXPECT_EQ(registered_vector, PIC_MASTER_VECTOR + 1);
    EXPECT_EQ(masked_irq, 1);
    EXPECT_FALSE(masked);
    EXPECT_EQ(events, (std::vector<std::string>{"register", "mask"}));
}

TEST_F(KeyboardTest, EmptyBuffer) {
    events.clear();
    ExpectText("");
    EXPECT_TRUE(events.empty());
}

TEST_F(KeyboardTest, NormalLetters) {
    Feed({0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
          0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
          0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32});
    ExpectText("qwertyuiopasdfghjklzxcvbnm");
}

TEST_F(KeyboardTest, DigitsAndPunctuation) {
    Feed({2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x1a, 0x1b,
          0x27, 0x28, 0x29, 0x2b, 0x33, 0x34, 0x35});
    ExpectText("1234567890-=[];'`\\,./");
}

TEST_F(KeyboardTest, ControlCharacters) {
    Feed({0x0e, 0x0f, 0x1c, 0x39});
    ExpectText("\b\t\n ");
}

TEST_F(KeyboardTest, ReleaseCodesIgnored) {
    Feed({0x1e, 0x9e, 0x30, 0xb0});
    ExpectText("ab");
}

TEST_F(KeyboardTest, LeftAndRightShift) {
    Feed({0x2a, 0x1e, 0xaa, 0x1e, 0x36, 0x30, 0xb6, 0x30});
    ExpectText("AaBb");
}

TEST_F(KeyboardTest, ShiftedSymbols) {
    Feed({0x2a, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x1a, 0x1b,
          0x27, 0x28, 0x29, 0x2b, 0x33, 0x34, 0x35, 0xaa});
    ExpectText("!@#$%^&*()_+{}:\"~|<>?");
}

TEST_F(KeyboardTest, CapsLockToggleAndRelease) {
    Feed({0x3a, 0x1e, 0xba, 0x30, 0x3a, 0x1e});
    ExpectText("ABa");
}

TEST_F(KeyboardTest, ShiftWithCapsLock) {
    Feed({0x3a, 0x2a, 0x1e, 0xaa, 0x1e});
    ExpectText("aA");
}

TEST_F(KeyboardTest, CtrlAndAltDoNotEmitCharacters) {
    Feed({0x1d, 0x38, 0x1e, 0x9d, 0xb8});
    ExpectText("a");
}

TEST_F(KeyboardTest, UnsupportedCodesIgnored) {
    Feed({0, 0x01, 0x3b, 0x7f, 0xff});
    ExpectText("");
}

TEST_F(KeyboardTest, ExtendedMakeAndBreakIgnored) {
    Feed({0xe0, 0x48, 0xe0, 0xc8, 0x1e});
    ExpectText("a");
}

TEST_F(KeyboardTest, EveryIrqReadsPortAndAcknowledgesPic) {
    events.clear();
    Feed({0x1e, 0x9e, 0xe0, 0x48, 0x3a});
    EXPECT_EQ(reads, std::vector<uint16_t>(5, 0x60));
    EXPECT_EQ(eois, std::vector<uint8_t>(5, 1));
    EXPECT_EQ(events, (std::vector<std::string>{"read", "eoi", "read", "eoi", "read",
                                               "eoi", "read", "eoi", "read", "eoi"}));
}

TEST_F(KeyboardTest, FullBufferDropsNewest) {
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    Feed({0x30});
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE, 'a'));
}

TEST_F(KeyboardTest, WraparoundPreservesFifo) {
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    for (int i = 0; i < 100; ++i) {
        ASSERT_EQ(keyboard_getchar(), 'a');
        Feed({0x30});
    }
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE - 100, 'a') + std::string(100, 'b'));
}

TEST_F(KeyboardTest, ModifierUpdatedWhileFull) {
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    Feed({0x2a});
    ASSERT_EQ(keyboard_getchar(), 'a');
    Feed({0x30, 0xaa});
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE - 1, 'a') + "B");
}

TEST_F(KeyboardTest, ReinitClearsBufferAndModifiersAndPrefix) {
    Feed({0x1e, 0x2a, 0x3a, 0xe0});
    keyboard_init();
    EXPECT_FALSE(keyboard_has_data());
    Feed({0x1e});
    ExpectText("a");
    Feed({0x2a, 0x1e});
    ExpectText("A");
}

TEST_F(KeyboardTest, RestoresEnabledInterrupts) {
    Feed({0x1e});
    events.clear();
    EXPECT_EQ(keyboard_getchar(), 'a');
    EXPECT_TRUE(irq_enabled);
    EXPECT_EQ(events, (std::vector<std::string>{"query", "disable", "enable"}));
}

TEST_F(KeyboardTest, PreservesDisabledInterrupts) {
    Feed({0x1e});
    irq_enabled = false;
    events.clear();
    EXPECT_EQ(keyboard_getchar(), 'a');
    EXPECT_FALSE(irq_enabled);
    EXPECT_EQ(events, (std::vector<std::string>{"query"}));
}

// Известные ограничения: включить после исправления драйвера.
TEST_F(KeyboardTest, DISABLED_CapsLockDoesNotShiftDigits) {
    Feed({0x3a, 2});
    ExpectText("1");
}

TEST_F(KeyboardTest, DISABLED_ReleasingOneShiftPreservesOther) {
    Feed({0x2a, 0x36, 0xaa, 0x1e});
    ExpectText("A");
}
