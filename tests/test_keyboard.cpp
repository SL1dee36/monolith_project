/**
 * @file test_keyboard.cpp
 * @brief Модульные host-тесты драйвера клавиатуры PS/2 (`src/drivers/keyboard.c`).
 *
 * @details
 * Зачем нужен этот файл:
 *   Проверяет декодирование скан-кодов (Scan Code Set 1), обработку модификаторов
 *   (`Shift`, `Caps Lock`, `Ctrl`, `Alt`), расширенных клавиш с префиксом `0xE0`
 *   (стрелки, навигация), переполнение и очистку кольцевого буфера, а также строгий
 *   порядок аппаратных операций (`read` -> `eoi`).
 *
 * Как устроены моки (заглушки):
 *   - `inb()` возвращает подготовленный тестом скан-код и записывает факт чтения в журнал.
 *   - `irq_register()`, `irq_enable()` и `irq_eoi()` перехватывают вызовы IRQ-слоя,
 *     позволяя тестам напрямую вызывать обработчик клавиатуры и проверять отправку EOI.
 */

#include <gtest/gtest.h>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

// Интерфейсы C подключаются без изменения имён при линковке с ядром.
extern "C" {
#include "drivers/keyboard.h"
#include "arch/io.h"
#include "idt/idt.h"
#include "idt/irq.h"
}

// Состояние имитируемого оборудования и журнал вызовов.
namespace {
isr_handler_t handler; // Зарегистрированный обработчик IRQ1.
uint8_t scancode; // Байт, возвращаемый портом PS/2.
bool irq_enabled; // Имитируемое состояние флага IF.
std::vector<std::string> events; // Порядок аппаратных операций.
std::vector<uint8_t> eois; // Номера подтверждённых IRQ.
std::vector<uint16_t> reads; // Адреса прочитанных портов.
// Храним номера линий регистрации и разрешения отдельно.
uint8_t registered_irq;
uint8_t enabled_irq;
// Диагностические сообщения сохраняются для проверки без реального UART.
std::vector<std::string> messages;
}

// Подмена аппаратного ввода и функций контроллера прерываний.
extern "C" uint8_t inb(uint16_t port) {
    // Фиксируем адрес порта и возвращаем подготовленный скан-код Set 1.
    reads.push_back(port);
    events.push_back("read");
    return scancode;
}
// Сохраняем обработчик для вызова из теста.
extern "C" bool irq_register(uint8_t irq, isr_handler_t callback) {
    registered_irq = irq;
    handler = callback;
    events.push_back("register");
    // Заглушка принимает только номера линий стандартного PIC (0–15).
    return irq < 16;
}
// Запоминаем разрешение линии IRQ.
extern "C" bool irq_enable(uint8_t irq) {
    enabled_irq = irq;
    events.push_back("enable_irq");
    return irq < 16;
}
// Регистрируем подтверждение завершения прерывания.
extern "C" bool irq_eoi(uint8_t irq) {
    eois.push_back(irq);
    events.push_back("eoi");
    return irq < 16;
}
// Сохраняем диагностический вывод без обращения к UART.
extern "C" void serial_print(const char *str) {
    messages.emplace_back(str);
    // Общий журнал позволяет проверить место вывода относительно чтения и EOI.
    events.push_back("print");
}
// Возвращаем состояние IF без выполнения инструкций процессора.
extern "C" bool interrupts_are_enabled(void) {
    events.push_back("query");
    return irq_enabled;
}
// Имитируем CLI.
extern "C" void interrupts_disable(void) {
    events.push_back("disable");
    irq_enabled = false;
}
// Имитируем STI.
extern "C" void interrupts_enable(void) {
    events.push_back("enable");
    irq_enabled = true;
}

class KeyboardTest : public ::testing::Test {
protected:
    // Перед каждым тестом сбрасываем моки и состояние драйвера.
    void SetUp() override {
        // Начинаем без обработчика, чтобы обнаружить пропущенную регистрацию.
        handler = nullptr;
        irq_enabled = true;
        events.clear();
        reads.clear();
        eois.clear();
        // 0xff служит маркером отсутствия вызова IRQ API.
        registered_irq = enabled_irq = 0xff;
        messages.clear();
        // Инициализация драйвера очищает кольцевой буфер и модификаторы.
        keyboard_init();
        ASSERT_NE(handler, nullptr);
    }

    // Вызов зарегистрированного IRQ1 вместо реального аппаратного прерывания.
    void Feed(std::initializer_list<uint8_t> codes) {
        for (auto code : codes) {
            // Каждый байт имитирует отдельное аппаратное прерывание IRQ1.
            scancode = code;
            // Кадр не нужен: обработчик клавиатуры не использует его содержимое.
            handler(nullptr);
        }
    }

    // Проверяем порядок символов и отсутствие лишних данных в буфере.
    void ExpectText(const std::string &expected) {
        for (unsigned char ch : expected) {
            // Перед чтением убеждаемся, что очередной ожидаемый символ доступен.
            ASSERT_TRUE(keyboard_has_data());
            EXPECT_EQ(keyboard_getchar(), ch);
        }
        // Проверяем отсутствие лишних символов и признак пустого буфера.
        EXPECT_FALSE(keyboard_has_data());
        EXPECT_EQ(keyboard_getchar(), -1);
    }
};

// Проверяем регистрацию обработчика IRQ1 до разрешения линии IRQ.
TEST_F(KeyboardTest, RegistersAndUnmasksIrq1) {
    // Проверяем номер линии IRQ, а не вектор IDT 0x21.
    EXPECT_EQ(registered_irq, 1);
    EXPECT_EQ(enabled_irq, 1);
    EXPECT_EQ(events, (std::vector<std::string>{"register", "enable_irq"}));
}

// Пустой буфер возвращает -1 без изменения состояния прерываний.
TEST_F(KeyboardTest, EmptyBuffer) {
    // Исключаем события инициализации из проверки пустого чтения.
    events.clear();
    ExpectText("");
    EXPECT_TRUE(events.empty());
}

// Проверяем все 26 букв US-раскладки в нижнем регистре.
TEST_F(KeyboardTest, NormalLetters) {
    // Скан-коды расположены в порядке трёх буквенных рядов клавиатуры.
    Feed({0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
          0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
          0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32});
    ExpectText("qwertyuiopasdfghjklzxcvbnm");
}

// Проверяем цифры и знаки препинания без модификаторов.
TEST_F(KeyboardTest, DigitsAndPunctuation) {
    Feed({2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x1a, 0x1b,
          0x27, 0x28, 0x29, 0x2b, 0x33, 0x34, 0x35});
    ExpectText("1234567890-=[];'`\\,./");
}

// Проверяем ASCII-коды Backspace, Tab, Enter и пробела.
TEST_F(KeyboardTest, ControlCharacters) {
    // Проверяем управляющие символы, а не текстовые названия клавиш.
    Feed({0x0e, 0x0f, 0x1c, 0x39});
    ExpectText("\b\t\n ");
}

// Коды отпускания клавиш не должны добавлять символы.
TEST_F(KeyboardTest, ReleaseCodesIgnored) {
    // В Set 1 старший бит отличает отпускание от нажатия обычной клавиши.
    Feed({0x1e, 0x9e, 0x30, 0xb0});
    ExpectText("ab");
}

// Проверяем независимые нажатия и отпускания обеих клавиш Shift.
TEST_F(KeyboardTest, LeftAndRightShift) {
    // Поочерёдно нажимаем и отпускаем левый и правый Shift.
    Feed({0x2a, 0x1e, 0xaa, 0x1e, 0x36, 0x30, 0xb6, 0x30});
    ExpectText("AaBb");
}

// Проверяем верхний ряд цифр и пунктуацию при удержании Shift.
TEST_F(KeyboardTest, ShiftedSymbols) {
    // Удерживаем Shift на протяжении всей последовательности символов.
    Feed({0x2a, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x1a, 0x1b,
          0x27, 0x28, 0x29, 0x2b, 0x33, 0x34, 0x35, 0xaa});
    ExpectText("!@#$%^&*()_+{}:\"~|<>?");
}

// Caps Lock переключается при нажатии, но не при отпускании.
TEST_F(KeyboardTest, CapsLockToggleAndRelease) {
    // 0xba — отпускание Caps Lock; второе нажатие отключает режим.
    Feed({0x3a, 0x1e, 0xba, 0x30, 0x3a, 0x1e});
    ExpectText("ABa");
}

// Shift временно инвертирует регистр букв при активном Caps Lock.
TEST_F(KeyboardTest, ShiftWithCapsLock) {
    // При активном Caps Lock нажатие Shift даёт строчную букву.
    Feed({0x3a, 0x2a, 0x1e, 0xaa, 0x1e});
    ExpectText("aA");
}

// Ctrl и Alt не добавляют символы в текущей реализации.
TEST_F(KeyboardTest, CtrlAndAltDoNotEmitCharacters) {
    // Модификаторы не попадают в FIFO; обычная буква остаётся доступной.
    Feed({0x1d, 0x38, 0x1e, 0x9d, 0xb8});
    ExpectText("a");
}

// Неизвестные и неподдерживаемые скан-коды игнорируются.
TEST_F(KeyboardTest, UnsupportedCodesIgnored) {
    Feed({0, 0x01, 0x3b, 0x7f, 0xff});
    ExpectText("");
}

// Расширенные make/break-коды игнорируются; обычный ввод восстанавливается.
TEST_F(KeyboardTest, ExtendedMakeAndBreakIgnored) {
    // E0 48 и E0 C8 — нажатие и отпускание стрелки вверх.
    Feed({0xe0, 0x48, 0xe0, 0xc8, 0x1e});
    ExpectText("a");
}

// Каждый IRQ читает порт 0x60 и затем подтверждается через IRQ API.
TEST_F(KeyboardTest, EveryIrqReadsLogsAndAcknowledges) {
    // Убираем события регистрации, оставляя только операции обработчика.
    events.clear();
    // Проверяем также байты, которые не приводят к появлению символа.
    Feed({0x1e, 0x9e, 0xe0, 0x48, 0x3a});
    EXPECT_EQ(reads, std::vector<uint16_t>(5, 0x60));
    EXPECT_EQ(eois, std::vector<uint8_t>(5, 1));
    EXPECT_EQ(messages, std::vector<std::string>(5, "IRQ1\n"));
    // Для каждого IRQ ожидаем чтение, диагностический вывод и EOI.
    std::vector<std::string> expected;
    for (int i = 0; i < 5; ++i) {
        expected.insert(expected.end(), {"read", "print", "eoi"});
    }
    EXPECT_EQ(events, expected);
}

// При заполнении буфера новый символ отбрасывается без потери старых.
TEST_F(KeyboardTest, FullBufferDropsNewest) {
    // Заполняем все доступные позиции одинаковым символом.
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    // Попытка добавить b в полный буфер не должна вытеснять первый символ.
    Feed({0x30});
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE, 'a'));
}

// Чередуем чтение и запись после заполнения для проверки кольцевого FIFO.
TEST_F(KeyboardTest, WraparoundPreservesFifo) {
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    // Освобождаем по одной позиции и записываем b в начало кольца.
    for (int i = 0; i < 100; ++i) {
        ASSERT_EQ(keyboard_getchar(), 'a');
        Feed({0x30});
    }
    // Сначала должны читаться оставшиеся a, затем добавленные b.
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE - 100, 'a') + std::string(100, 'b'));
}

// Модификатор должен обновляться даже при заполненном буфере.
TEST_F(KeyboardTest, ModifierUpdatedWhileFull) {
    for (int i = 0; i < KEYBOARD_BUFFER_SIZE; ++i) {
        Feed({0x1e});
    }
    // Shift должен изменить состояние, даже если свободных позиций нет.
    Feed({0x2a});
    // Освобождаем одну позицию для символа с учётом нового состояния Shift.
    ASSERT_EQ(keyboard_getchar(), 'a');
    Feed({0x30, 0xaa});
    ExpectText(std::string(KEYBOARD_BUFFER_SIZE - 1, 'a') + "B");
}

// Повторная инициализация очищает буфер, модификаторы и префикс E0.
TEST_F(KeyboardTest, ReinitClearsBufferAndModifiersAndPrefix) {
    // Оставляем символ, активный Shift и незавершённый префикс E0.
    Feed({0x1e, 0x2a, 0xe0});
    keyboard_init();
    EXPECT_FALSE(keyboard_has_data());
    // После сброса обычный код не должен считаться расширенным или сдвинутым.
    Feed({0x1e});
    ExpectText("a");
    // Отдельно проверяем сброс активного Caps Lock.
    Feed({0x3a, 0xaa});
    keyboard_init();
    Feed({0x1e});
    ExpectText("a");
}

// После чтения символа исходное разрешённое состояние IF восстанавливается.
TEST_F(KeyboardTest, RestoresEnabledInterrupts) {
    Feed({0x1e});
    // Исключаем операции IRQ из журнала проверки критической секции.
    events.clear();
    EXPECT_EQ(keyboard_getchar(), 'a');
    EXPECT_TRUE(irq_enabled);
    // При IF=1 ожидаем временный запрет и последующее разрешение прерываний.
    EXPECT_EQ(events, (std::vector<std::string>{"query", "disable", "enable"}));
}

// Если IF был сброшен, чтение не должно разрешать прерывания.
TEST_F(KeyboardTest, PreservesDisabledInterrupts) {
    Feed({0x1e});
    // Имитируем вызов чтения при уже запрещённых прерываниях.
    irq_enabled = false;
    events.clear();
    EXPECT_EQ(keyboard_getchar(), 'a');
    EXPECT_FALSE(irq_enabled);
    // При IF=0 достаточно проверки флага; CLI и STI не ожидаются.
    EXPECT_EQ(events, (std::vector<std::string>{"query"}));
}

// Caps Lock не должен изменять цифры.
TEST_F(KeyboardTest, CapsLockDoesNotShiftDigits) {
    // Регрессионный тест отключён: текущая логика Caps Lock влияет на цифры.
    Feed({0x3a, 2});
    ExpectText("1");
}

// Отпускание одного Shift не должно сбрасывать второй.
TEST_F(KeyboardTest, ReleasingOneShiftPreservesOther) {
    // Регрессионный тест отключён: драйвер хранит общий флаг для обеих Shift.
    Feed({0x2a, 0x36, 0xaa, 0x1e});
    ExpectText("A");
}
