/* What the machine does with the KERNAL's and BASIC's memory: typing, finding the prompt and loading
 * programs the way LOAD would. */
#include <stddef.h>

#include "core/error.h"
#include "machine/machine_internal.h"
#include "media/prg.h"

/* Where the KERNAL keeps typed characters and their number. */
#define KEY_BUFFER 0x0277u
#define KEY_COUNT 0x00C6u
/* KERNAL and BASIC variables that loading a program involves. */
#define MESSAGE_FLAG 0x009Du /* $80 while BASIC is in direct mode */
#define MESSAGE_DIRECT_MODE 0x80u
#define BASIC_VARIABLES 0x002Du
#define BASIC_ARRAYS 0x002Fu
#define BASIC_ARRAYS_END 0x0031u
#define LOAD_END 0x00AEu
#define KEY_BUFFER_SIZE 10u

static void write_pointer(C64Machine* machine, C64Word address, C64Word value) {
    c64_ram_write(machine->ram, address, (C64Byte)value);
    c64_ram_write(machine->ram, (C64Word)(address + 1), (C64Byte)(value >> 8));
}

size_t c64_machine_type_text(C64Machine* machine, const uint8_t* petscii, size_t length) {
    size_t count;

    if (machine == NULL || petscii == NULL || !machine->powered ||
        c64_ram_read(machine->ram, KEY_COUNT) != 0) {
        return 0;
    }
    count = length < KEY_BUFFER_SIZE ? length : KEY_BUFFER_SIZE;
    for (size_t i = 0; i < count; i++) {
        c64_ram_write(machine->ram, (C64Word)(KEY_BUFFER + i), petscii[i]);
    }
    c64_ram_write(machine->ram, KEY_COUNT, (C64Byte)count);
    return count;
}

bool c64_machine_basic_ready(const C64Machine* machine) {
    return machine != NULL && machine->powered &&
           c64_ram_read(machine->ram, MESSAGE_FLAG) == MESSAGE_DIRECT_MODE;
}

C64Result c64_machine_load_prg(C64Machine* machine, const void* bytes, size_t length,
                               C64Program* out, C64Error* error) {
    C64Program program;
    const C64Byte* data;
    C64Result result;
    C64Word end;

    if (machine == NULL || !machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    result = c64_prg_read(bytes, length, &program, &data, error);
    if (result != C64_RESULT_OK) {
        return result;
    }
    result = c64_ram_load(machine->ram, program.address, data, program.length, error);
    if (result != C64_RESULT_OK) {
        return result;
    }
    /* What LOAD leaves behind. A program ending at $FFFF wraps to 0, as it would there. */
    end = (C64Word)(program.address + program.length);
    write_pointer(machine, LOAD_END, end);
    if (program.basic) {
        write_pointer(machine, BASIC_VARIABLES, end);
        write_pointer(machine, BASIC_ARRAYS, end);
        write_pointer(machine, BASIC_ARRAYS_END, end);
    }
    if (out != NULL) {
        *out = program;
    }
    return C64_RESULT_OK;
}
