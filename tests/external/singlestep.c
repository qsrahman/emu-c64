/* Checks the CPU against SingleStepTests/65x02 "6502" vectors: registers, memory and every bus
 * cycle. Files may be truncated; each complete test case at the start of a file is used. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "cpu/cpu6502.h"
#include "cpu/opcodes.h"
#include "memory/memory.h"

#define FILE_LIMIT (16u * 1024u * 1024u)
#define MAX_CYCLES 16

typedef struct Machine {
    C64Ram* ram;
    unsigned count;
    struct {
        C64Word address;
        C64Byte value;
        bool write;
    } log[MAX_CYCLES];
} Machine;

static void record(Machine* m, C64Word address, C64Byte value, bool write) {
    if (m->count < MAX_CYCLES) {
        m->log[m->count].address = address;
        m->log[m->count].value = value;
        m->log[m->count].write = write;
    }
    m->count++;
}

static C64Byte bus_read(void* context, C64Word address, C64BusSource source) {
    Machine* m = context;
    const C64Byte value = c64_ram_read(m->ram, address);
    (void)source;
    record(m, address, value, false);
    return value;
}

static void bus_write(void* context, C64Word address, C64Byte value, C64BusSource source) {
    Machine* m = context;
    (void)source;
    c64_ram_write(m->ram, address, value);
    record(m, address, value, true);
}

static unsigned number(const cJSON* object, const char* name) {
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, name);
    return item != NULL ? (unsigned)item->valueint : 0;
}

static unsigned element(const cJSON* array, int index) {
    const cJSON* item = cJSON_GetArrayItem(array, index);
    return item != NULL ? (unsigned)item->valueint : 0;
}

/* Returns true if the CPU matches the case. */
static bool run_case(Machine* m, C64Cpu* cpu, const cJSON* test) {
    const cJSON* initial = cJSON_GetObjectItemCaseSensitive(test, "initial");
    const cJSON* final = cJSON_GetObjectItemCaseSensitive(test, "final");
    const cJSON* cycles = cJSON_GetObjectItemCaseSensitive(test, "cycles");
    const cJSON* entry;
    const cJSON* cycle;
    C64CpuState state;
    unsigned i = 0;
    bool ok;

    cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(initial, "ram")) {
        c64_ram_write(m->ram, (C64Word)element(entry, 0), (C64Byte)element(entry, 1));
    }
    state.pc = (C64Word)number(initial, "pc");
    state.sp = (C64Byte)number(initial, "s");
    state.a = (C64Byte)number(initial, "a");
    state.x = (C64Byte)number(initial, "x");
    state.y = (C64Byte)number(initial, "y");
    state.p = (C64Byte)number(initial, "p");
    c64_cpu_set_state(cpu, &state);
    m->count = 0;
    (void)c64_cpu_step(cpu);
    c64_cpu_get_state(cpu, &state);

    ok = state.pc == number(final, "pc") && state.sp == number(final, "s") &&
         state.a == number(final, "a") && state.x == number(final, "x") &&
         state.y == number(final, "y") &&
         state.p == ((number(final, "p") | C64_FLAG_U) & ~C64_FLAG_B) &&
         m->count == (unsigned)cJSON_GetArraySize(cycles) && m->count <= MAX_CYCLES;
    cJSON_ArrayForEach(cycle, cycles) {
        const cJSON* kind = cJSON_GetArrayItem(cycle, 2);
        ok = ok && m->log[i].address == element(cycle, 0) && m->log[i].value == element(cycle, 1) &&
             cJSON_IsString(kind) && m->log[i].write == (strcmp(kind->valuestring, "write") == 0);
        i++;
    }
    cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(final, "ram")) {
        ok = ok && c64_ram_read(m->ram, (C64Word)element(entry, 0)) == element(entry, 1);
    }
    return ok;
}

static char* read_file(const char* path) {
    FILE* file = fopen(path, "rb");
    char* text;
    size_t length;

    if (file == NULL) {
        return NULL;
    }
    text = malloc(FILE_LIMIT);
    if (text != NULL) {
        length = fread(text, 1, FILE_LIMIT - 1, file);
        text[length] = '\0';
    }
    (void)fclose(file);
    return text;
}

int main(int argc, char** argv) {
    static Machine machine;
    C64Error error = { 0 };
    C64Bus bus = { bus_read, bus_write, &machine };
    C64Cpu* cpu;
    unsigned long cases = 0;
    unsigned long failures = 0;
    unsigned opcodes = 0;
    unsigned skipped = 0;
    unsigned missing = 0;

    if (argc != 2) {
        (void)fprintf(stderr, "usage: c64_singlestep DIRECTORY\n");
        return EXIT_FAILURE;
    }
    machine.ram = c64_ram_create(&error);
    cpu = machine.ram != NULL ? c64_cpu_create(&bus, &error) : NULL;
    if (cpu == NULL) {
        (void)fprintf(stderr, "%s\n", error.message);
        c64_ram_destroy(machine.ram);
        return EXIT_FAILURE;
    }

    for (unsigned value = 0; value < 256; value++) {
        char path[1024];
        char* text;
        const char* cursor;
        unsigned long in_file = 0;
        unsigned long bad = 0;

        /* Not modeled: unstable opcodes, and the exact bus pattern of a jammed chip. */
        if (c64_opcode_is_unstable((C64Byte)value) ||
            c64_opcode((C64Byte)value).mnemonic == C64_OP_JAM) {
            skipped++;
            continue;
        }
        (void)snprintf(path, sizeof path, "%s/%02x.json", argv[1], value);
        text = read_file(path);
        cursor = text != NULL ? strchr(text, '{') : NULL;
        while (cursor != NULL) {
            const char* end = NULL;
            cJSON* test = cJSON_ParseWithOpts(cursor, &end, 0);
            if (test == NULL) {
                break; /* the truncated tail */
            }
            if (!run_case(&machine, cpu, test)) {
                const cJSON* name = cJSON_GetObjectItemCaseSensitive(test, "name");
                if (bad++ == 0) {
                    (void)printf("$%02X FAILED, first on \"%s\"\n", value,
                                 cJSON_IsString(name) ? name->valuestring : "?");
                }
            }
            cJSON_Delete(test);
            in_file++;
            cursor = strchr(end, '{');
        }
        free(text);
        if (in_file == 0) {
            missing++;
        } else {
            opcodes++;
        }
        cases += in_file;
        failures += bad;
    }

    (void)printf("%u opcodes, %lu cases, %lu failed, %u opcodes not modeled, %u without data\n",
                 opcodes, cases, failures, skipped, missing);
    c64_cpu_destroy(cpu);
    c64_ram_destroy(machine.ram);
    return failures == 0 && missing == 0 && cases > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
