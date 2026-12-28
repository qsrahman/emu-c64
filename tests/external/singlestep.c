/* Checks the CPU against SingleStepTests/65x02 "6502" vectors: registers, memory and every bus
 * cycle. Files may be truncated; each complete test case at the start of a file is used. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "m6502.h"

#define FILE_LIMIT (16u * 1024u * 1024u)
#define MAX_CYCLES 16
#define FLAG_B 0x10u
#define FLAG_U 0x20u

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

static uint8_t bus_read(void* context, uint16_t address, m6502_access_kind_t kind) {
    Machine* m = context;
    (void)kind;
    const uint8_t value = m->memory[address];
    record(m, address, value, false);
    return value;
}

static void bus_write(void* context, uint16_t address, uint8_t value, m6502_access_kind_t kind) {
    Machine* m = context;
    (void)kind;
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
static bool run_case(Machine* m, m6502_t* cpu, const m6502_bus_t* bus, const cJSON* test) {
    const cJSON* initial = cJSON_GetObjectItemCaseSensitive(test, "initial");
    const cJSON* final = cJSON_GetObjectItemCaseSensitive(test, "final");
    const cJSON* cycles = cJSON_GetObjectItemCaseSensitive(test, "cycles");
    const cJSON* entry;
    const cJSON* cycle;
    m6502_registers_t state;
    m6502_step_result_t step;
    m6502_tick_result_t tick;
    bool jammed;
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
    /* Registers can be set only between instructions, and not on a jammed CPU: start afresh. */
    if (m6502_init(cpu, bus, NULL) != M6502_OK || m6502_set_registers(cpu, &state) != M6502_OK) {
        return false;
    }
    m->count = 0;
    (void)m6502_step_instruction(cpu, &step);
    /* A step ends where the CPU jams; the case goes on with the locked reads. */
    (void)m6502_is_jammed(cpu, &jammed);
    for (unsigned guard = 0;
         jammed && guard < MAX_CYCLES && m->count < (unsigned)cJSON_GetArraySize(cycles); guard++) {
        (void)m6502_tick(cpu, NULL, &tick);
    }
    (void)m6502_get_registers(cpu, &state);

    ok = state.pc == number(final, "pc") && state.sp == number(final, "s") &&
         state.a == number(final, "a") && state.x == number(final, "x") &&
         state.y == number(final, "y") &&
         state.p == ((number(final, "p") | FLAG_U) & ~FLAG_B) &&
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
    const m6502_bus_t bus = { .context = &machine, .read = bus_read, .write = bus_write };
    m6502_t cpu;
    unsigned long cases = 0;
    unsigned long failures = 0;
    unsigned opcodes = 0;
    unsigned missing = 0;

    if (argc != 2) {
        (void)fprintf(stderr, "usage: c64_singlestep DIRECTORY\n");
        return EXIT_FAILURE;
    }

    for (unsigned value = 0; value < 256; value++) {
        char path[1024];
        char* text;
        const char* cursor;
        unsigned long in_file = 0;
        unsigned long bad = 0;

        (void)snprintf(path, sizeof path, "%s/%02x.json", argv[1], value);
        text = read_file(path);
        cursor = text != NULL ? strchr(text, '{') : NULL;
        while (cursor != NULL) {
            const char* end = NULL;
            cJSON* test = cJSON_ParseWithOpts(cursor, &end, 0);
            if (test == NULL) {
                break; /* the truncated tail */
            }
            if (!run_case(&machine, &cpu, &bus, test)) {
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

    (void)printf("%u opcodes, %lu cases, %lu failed, %u without data\n", opcodes, cases, failures,
                 missing);
    return failures == 0 && missing == 0 && cases > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
