#include "kernel/shell.h"
#include "kernel/sched.h"
#include "kernel/panic.h"
#include "drivers/console.h"
#include "drivers/keyboard.h"
#include "drivers/pit.h"
#include "arch/x86_64/io.h"
#include "arch/x86_64/cpu.h"
#include "mm/pmm.h"
#include "lib/kprintf.h"
#include "lib/string.h"

#define SHELL_MAX_LINE_LENGTH 128
#define SHELL_MAX_ARGUMENTS   16
#define SHELL_PROMPT          "monolith> "

typedef int (*shell_command_handler_t)(int argument_count, char **argument_vector);

struct shell_command_descriptor {
    const char *command_name;
    const char *command_description;
    shell_command_handler_t command_handler;
};

static int command_help(int argument_count, char **argument_vector);
static int command_clear(int argument_count, char **argument_vector);
static int command_echo(int argument_count, char **argument_vector);
static int command_meminfo(int argument_count, char **argument_vector);
static int command_threads(int argument_count, char **argument_vector);
static int command_sleep(int argument_count, char **argument_vector);
static int command_reboot(int argument_count, char **argument_vector);
static int command_panic(int argument_count, char **argument_vector);

static const struct shell_command_descriptor command_registry[] = {
    { "help",    "Display list of available commands",        command_help },
    { "clear",   "Clear screen console",                     command_clear },
    { "echo",    "Print line of text to console",            command_echo },
    { "meminfo", "Display physical memory allocation stats", command_meminfo },
    { "threads", "List active kernel threads",               command_threads },
    { "sleep",   "Sleep for specified milliseconds",         command_sleep },
    { "reboot",  "Reboot system via 8042 controller",        command_reboot },
    { "panic",   "Trigger intentional kernel panic",         command_panic }
};

static int command_help(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    kprintf("Available Monolith Shell Commands:\n");
    size_t command_count = sizeof(command_registry) / sizeof(command_registry[0]);
    for (size_t index = 0; index < command_count; index++) {
        kprintf("  %s - %s\n",
                command_registry[index].command_name,
                command_registry[index].command_description);
    }
    return 0;
}

static int command_clear(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    console_clear_screen();
    return 0;
}

static int command_echo(int argument_count, char **argument_vector) {
    for (int index = 1; index < argument_count; index++) {
        kprintf("%s ", argument_vector[index]);
    }
    kprintf("\n");
    return 0;
}

static int command_meminfo(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    size_t total_frames = pmm_get_total_frames();
    size_t free_frames = pmm_get_free_frames();
    size_t used_frames = pmm_get_used_frames();

    uint64_t total_megabytes = (total_frames * PMM_FRAME_SIZE) / (1024 * 1024);
    uint64_t free_megabytes = (free_frames * PMM_FRAME_SIZE) / (1024 * 1024);
    uint64_t used_megabytes = (used_frames * PMM_FRAME_SIZE) / (1024 * 1024);

    kprintf("Physical Memory (PMM) Statistics:\n");
    kprintf("  Total RAM: %u MB (%u frames)\n", (uint32_t)total_megabytes, (uint32_t)total_frames);
    kprintf("  Used RAM:  %u MB (%u frames)\n", (uint32_t)used_megabytes, (uint32_t)used_frames);
    kprintf("  Free RAM:  %u MB (%u frames)\n", (uint32_t)free_megabytes, (uint32_t)free_frames);
    return 0;
}

static int command_threads(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    sched_print_threads();
    return 0;
}

static uint64_t parse_string_to_uint(const char *string_pointer) {
    uint64_t result_value = 0;
    while (*string_pointer >= '0' && *string_pointer <= '9') {
        result_value = result_value * 10 + (uint64_t)(*string_pointer - '0');
        string_pointer++;
    }
    return result_value;
}

static int command_sleep(int argument_count, char **argument_vector) {
    if (argument_count < 2) {
        kprintf("Usage: sleep <milliseconds>\n");
        return 1;
    }
    uint64_t sleep_duration_ms = parse_string_to_uint(argument_vector[1]);
    kprintf("Sleeping for %u ms...\n", (uint32_t)sleep_duration_ms);
    sleep_ms(sleep_duration_ms);
    kprintf("Awake.\n");
    return 0;
}

static int command_reboot(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    kprintf("Rebooting system...\n");
    port_byte_out(0x64, 0xFE);
    cpu_hang();
    return 0;
}

static int command_panic(int argument_count, char **argument_vector) {
    (void)argument_count;
    (void)argument_vector;
    panic("User requested kernel panic from ksh");
    return 0;
}

static int tokenize_command_line(char *command_line, char **argument_vector) {
    int argument_count = 0;
    char *cursor = command_line;

    while (*cursor != '\0' && argument_count < SHELL_MAX_ARGUMENTS) {
        while (*cursor == ' ' || *cursor == '\t') {
            *cursor++ = '\0';
        }
        if (*cursor == '\0') {
            break;
        }
        argument_vector[argument_count++] = cursor;
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
            cursor++;
        }
    }
    return argument_count;
}

static void execute_command(int argument_count, char **argument_vector) {
    if (argument_count == 0) {
        return;
    }
    size_t command_count = sizeof(command_registry) / sizeof(command_registry[0]);
    for (size_t index = 0; index < command_count; index++) {
        if (strcmp(argument_vector[0], command_registry[index].command_name) == 0) {
            command_registry[index].command_handler(argument_count, argument_vector);
            return;
        }
    }
    kprintf("ksh: command not found: '%s'. Type 'help' for commands.\n", argument_vector[0]);
}

void shell_thread_entry(void *thread_argument) {
    (void)thread_argument;
    char line_buffer[SHELL_MAX_LINE_LENGTH];
    char *argument_vector[SHELL_MAX_ARGUMENTS];

    kprintf("\nMonolith Interactive Kernel Shell (ksh) ready.\n");
    kprintf("Type 'help' to see available commands.\n\n");

    while (true) {
        kprintf(SHELL_PROMPT);
        size_t line_length = console_readline(line_buffer, sizeof(line_buffer));
        if (line_length == 0) {
            continue;
        }
        int argument_count = tokenize_command_line(line_buffer, argument_vector);
        execute_command(argument_count, argument_vector);
    }
}

void shell_initialize(void) {
    thread_creation_parameters_t shell_thread_parameters = {
        .name = "kernel_shell",
        .entry_point = shell_thread_entry,
        .argument = NULL
    };
    sched_create_thread(&shell_thread_parameters);
    kprintf("[OK] Shell: ksh thread registered\n");
}
