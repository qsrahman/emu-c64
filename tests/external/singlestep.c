/* Checks the CPU against SingleStepTests/65x02 "6502" vectors: registers, memory and every bus
 * cycle. Files may be truncated; each complete test case at the start of a file is used. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "m6502.h"
#include "opcodes.h"

#define FILE_LIMIT (16u * 1024u * 1024u)
#define MAX_CYCLES 16

typedef struct Machine {
    uint8_t memory[65536];
    unsigned count;
    struct {
        uint16_t address;
        uint8_t value;
        bool write;
    } log[MAX_CYCLES];
} Machine;

static void record(Machine* m, uint16_t address, uint8_t value, bool write) {
    if (m->count < MAX_CYCLES) {
        m->log[m->count].address = address;
        m->log[m->count].value = value;
        m->log[m->count].write = write;
    }
    m->count++;
}

static uint8_t bus_read(void* context, uint16_t address) {
    Machine* m = context;
    const uint8_t value = m->memory[address];
    record(m, address, value, false);
    return value;
}

static void bus_write(void* context, uint16_t address, uint8_t value) {
    Machine* m = context;
    m->memory[address] = value;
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
static bool run_case(Machine* m, M6502* cpu, const cJSON* test) {
    const cJSON* initial = cJSON_GetObjectItemCaseSensitive(test, "initial");
    const cJSON* final = cJSON_GetObjectItemCaseSensitive(test, "final");
    const cJSON* cycles = cJSON_GetObjectItemCaseSensitive(test, "cycles");
    const cJSON* entry;
    const cJSON* cycle;
    M6502State state;
    unsigned i = 0;
    bool ok;

    cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(initial, "ram")) {
        m->memory[(uint16_t)element(entry, 0)] = (uint8_t)element(entry, 1);
    }
    state.pc = (uint16_t)number(initial, "pc");
    state.sp = (uint8_t)number(initial, "s");
    state.a = (uint8_t)number(initial, "a");
    state.x = (uint8_t)number(initial, "x");
    state.y = (uint8_t)number(initial, "y");
    state.p = (uint8_t)number(initial, "p");
    m6502_set_state(cpu, &state);
    m->count = 0;
    (void)m6502_step(cpu);
    m6502_get_state(cpu, &state);

    ok = state.pc == number(final, "pc") && state.sp == number(final, "s") &&
         state.a == number(final, "a") && state.x == number(final, "x") &&
         state.y == number(final, "y") &&
         state.p == ((number(final, "p") | M6502_FLAG_U) & ~M6502_FLAG_B) &&
         m->count == (unsigned)cJSON_GetArraySize(cycles) && m->count <= MAX_CYCLES;
    cJSON_ArrayForEach(cycle, cycles) {
        const cJSON* kind = cJSON_GetArrayItem(cycle, 2);
        ok = ok && m->log[i].address == element(cycle, 0) && m->log[i].value == element(cycle, 1) &&
             cJSON_IsString(kind) && m->log[i].write == (strcmp(kind->valuestring, "write") == 0);
        i++;
    }
    cJSON_ArrayForEach(entry, cJSON_GetObjectItemCaseSensitive(final, "ram")) {
        ok = ok && m->memory[(uint16_t)element(entry, 0)] == element(entry, 1);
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
    const M6502Bus bus = { bus_read, bus_write, NULL, &machine };
    M6502* cpu;
    unsigned long cases = 0;
    unsigned long failures = 0;
    unsigned opcodes = 0;
    unsigned skipped = 0;
    unsigned missing = 0;

    if (argc != 2) {
        (void)fprintf(stderr, "usage: c64_singlestep DIRECTORY\n");
        return EXIT_FAILURE;
    }
    cpu = m6502_create(&bus);
    if (cpu == NULL) {
        (void)fprintf(stderr, "could not create the CPU\n");
        return EXIT_FAILURE;
    }

    for (unsigned value = 0; value < 256; value++) {
        char path[1024];
        char* text;
        const char* cursor;
        unsigned long in_file = 0;
        unsigned long bad = 0;

        /* Not modeled: the exact bus pattern of a jammed chip. */
        if (m6502_opcode((uint8_t)value).mnemonic == M6502_OP_JAM) {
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
    m6502_destroy(cpu);
    return failures == 0 && missing == 0 && cases > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
