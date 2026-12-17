/* Saving and loading the machine. The container is explained in docs/save-states.md. */
#include <stdlib.h>
#include <string.h>

#include "core/error.h"
#include "core/state_io.h"
#include "machine/machine_internal.h"

#define MAGIC "EMUC64ST"
#define MAGIC_SIZE 8u
#define HEADER_SIZE 24u         /* magic, version, reserved, section count, total size, CRC */
#define HEADER_CRC_SPAN 20u     /* the header bytes the CRC covers */
#define SECTION_HEADER_SIZE 16u /* id, version, flags, length, CRC */
#define MAX_SECTIONS 64u
#define FLAG_REQUIRED 0x0001u

#define FOURCC(a, b, c, d) \
    ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

typedef enum Section {
    SECTION_PROFILE,
    SECTION_CPU,
    SECTION_PORT,
    SECTION_RAM,
    SECTION_COLOR,
    SECTION_VIC,
    SECTION_CIA1,
    SECTION_CIA2,
    SECTION_SID,
    SECTION_THUMBNAIL,
    SECTION_COUNT
} Section;

/* The sections this build knows. A section it does not know is skipped only if it is optional. */
static const struct {
    uint32_t id;
    uint16_t version;
    bool required;
} known[SECTION_COUNT] = {
    [SECTION_PROFILE] = { FOURCC('P', 'R', 'O', 'F'), 1, true },
    [SECTION_CPU] = { FOURCC('C', 'P', 'U', ' '), 1, true },
    [SECTION_PORT] = { FOURCC('P', 'O', 'R', 'T'), 1, true },
    [SECTION_RAM] = { FOURCC('R', 'A', 'M', ' '), 1, true },
    [SECTION_COLOR] = { FOURCC('C', 'R', 'A', 'M'), 1, true },
    [SECTION_VIC] = { FOURCC('V', 'I', 'C', ' '), 1, true },
    [SECTION_CIA1] = { FOURCC('C', 'I', 'A', '1'), 1, true },
    [SECTION_CIA2] = { FOURCC('C', 'I', 'A', '2'), 1, true },
    [SECTION_SID] = { FOURCC('S', 'I', 'D', ' '), 1, true },
    [SECTION_THUMBNAIL] = { FOURCC('T', 'H', 'M', 'B'), 1, false },
};

_Static_assert(C64_STATE_FORMAT_VERSION == 1, "the container below is format version 1");

/* ---- writing ---- */

typedef struct SectionStart {
    size_t header; /* where its header begins */
    size_t payload;
} SectionStart;

static SectionStart begin_section(C64StateWriter* writer, Section section) {
    SectionStart start = { .header = writer->size };

    c64_state_put_u32(writer, known[section].id);
    c64_state_put_u16(writer, known[section].version);
    c64_state_put_u16(writer, known[section].required ? FLAG_REQUIRED : 0u);
    c64_state_put_u32(writer, 0); /* length, below */
    c64_state_put_u32(writer, 0); /* CRC, below */
    start.payload = writer->size;
    return start;
}

static void end_section(C64StateWriter* writer, SectionStart start) {
    const size_t length = writer->size - start.payload;

    c64_state_patch_u32(writer, start.header + 8, (uint32_t)length);
    if (writer->data != NULL && !writer->overflow) {
        c64_state_patch_u32(writer, start.header + 12,
                            c64_crc32(writer->data + start.payload, length));
    }
}

static void put_cpu(const M6502Snapshot* s, C64StateWriter* writer) {
    c64_state_put_u16(writer, s->registers.pc);
    c64_state_put_u8(writer, s->registers.a);
    c64_state_put_u8(writer, s->registers.x);
    c64_state_put_u8(writer, s->registers.y);
    c64_state_put_u8(writer, s->registers.sp);
    c64_state_put_u8(writer, s->registers.p);
    c64_state_put_u64(writer, s->cycles);
    c64_state_put_u8(writer, s->sequence);
    c64_state_put_u8(writer, s->opcode);
    c64_state_put_u8(writer, s->step);
    c64_state_put_u8(writer, s->access_step);
    c64_state_put_bool(writer, s->accessing);
    c64_state_put_u16(writer, s->address);
    c64_state_put_u16(writer, s->base);
    c64_state_put_u8(writer, s->pointer);
    c64_state_put_u8(writer, s->data);
    c64_state_put_bool(writer, s->jammed);
    c64_state_put_bool(writer, s->held);
    c64_state_put_bool(writer, s->irq_line);
    c64_state_put_bool(writer, s->nmi_line);
    c64_state_put_bool(writer, s->rdy_held);
    c64_state_put_bool(writer, s->nmi_line_before);
    c64_state_put_bool(writer, s->nmi_pending);
    c64_state_put_bool(writer, s->prev_nmi_pending);
    c64_state_put_bool(writer, s->irq_ready);
    c64_state_put_bool(writer, s->prev_irq_ready);
}

/* Writes the whole state, or only measures it if the writer has no buffer. */
static void write_state(const C64Machine* m, const void* thumbnail, size_t thumbnail_length,
                        C64StateWriter* writer) {
    M6502Snapshot cpu;
    SectionStart start;
    uint32_t count = 0;

    c64_state_put_bytes(writer, MAGIC, MAGIC_SIZE);
    c64_state_put_u16(writer, C64_STATE_FORMAT_VERSION);
    c64_state_put_u16(writer, 0);
    c64_state_put_u32(writer, 0); /* section count, below */
    c64_state_put_u32(writer, 0); /* total size, below */
    c64_state_put_u32(writer, 0); /* header CRC, below */

    start = begin_section(writer, SECTION_PROFILE);
    c64_state_put_u8(writer, (uint8_t)m->model.video_standard);
    c64_state_put_u8(writer, (uint8_t)m->model.sid_model);
    c64_state_put_u64(writer, m->cycles);
    c64_state_put_bytes(writer, m->fingerprints, sizeof m->fingerprints);
    end_section(writer, start);

    start = begin_section(writer, SECTION_CPU);
    m6502_get_snapshot(m->cpu, &cpu);
    put_cpu(&cpu, writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_PORT);
    c64_port_save_state(m->port, writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_RAM);
    c64_ram_save_state(m->ram, writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_COLOR);
    c64_state_put_bytes(writer, m->color, sizeof m->color);
    end_section(writer, start);

    start = begin_section(writer, SECTION_VIC);
    c64_vicii_save_state(&m->vic, writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_CIA1);
    c64_cia_save_state(&m->cia[0], writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_CIA2);
    c64_cia_save_state(&m->cia[1], writer);
    end_section(writer, start);

    start = begin_section(writer, SECTION_SID);
    c64_sid_save_state(&m->sid, writer);
    end_section(writer, start);
    count = 9;

    if (thumbnail_length != 0) {
        start = begin_section(writer, SECTION_THUMBNAIL);
        c64_state_put_bytes(writer, thumbnail, thumbnail_length);
        end_section(writer, start);
        count++;
    }

    c64_state_patch_u32(writer, 12, count);
    c64_state_patch_u32(writer, 16, (uint32_t)writer->size);
    if (writer->data != NULL && !writer->overflow) {
        c64_state_patch_u32(writer, HEADER_CRC_SPAN, c64_crc32(writer->data, HEADER_CRC_SPAN));
    }
}

size_t c64_machine_state_size(const C64Machine* machine, size_t thumbnail_length) {
    C64StateWriter writer;

    if (machine == NULL || !machine->powered || machine->drive_attached ||
        thumbnail_length > C64_STATE_MAX_THUMBNAIL) {
        return 0;
    }
    c64_state_writer_init(&writer, NULL, 0);
    write_state(machine, NULL, thumbnail_length, &writer);
    return writer.size;
}

C64Result c64_machine_save_state(const C64Machine* machine, const void* thumbnail,
                                 size_t thumbnail_length, void* out, size_t capacity,
                                 size_t* written, C64Error* error) {
    C64StateWriter writer;
    size_t needed;

    if (machine == NULL || out == NULL || (thumbnail == NULL && thumbnail_length != 0) ||
        thumbnail_length > C64_STATE_MAX_THUMBNAIL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "invalid save arguments");
    }
    if (!machine->powered) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE, "the machine is off");
    }
    if (machine->drive_attached) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "save states do not include the disk drive yet");
    }
    needed = c64_machine_state_size(machine, thumbnail_length);
    if (needed > capacity) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT,
                             "the state needs %zu bytes and the buffer has %zu", needed, capacity);
    }
    c64_state_writer_init(&writer, out, capacity);
    write_state(machine, thumbnail, thumbnail_length, &writer);
    if (writer.overflow || writer.size != needed) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "the state changed size while saving");
    }
    if (written != NULL) {
        *written = writer.size;
    }
    return C64_RESULT_OK;
}

/* ---- reading the container ---- */

typedef struct Parsed {
    uint16_t format_version;
    struct {
        const uint8_t* data;
        uint32_t length;
        bool present;
    } section[SECTION_COUNT];
} Parsed;

/* Checks everything about the container and finds the sections. Nothing else is looked at. */
static C64Result parse_container(const void* bytes, size_t length, Parsed* parsed,
                                 C64Error* error) {
    const uint8_t* data = bytes;
    C64StateReader header;
    uint32_t count;
    uint32_t total;
    size_t position = HEADER_SIZE;

    memset(parsed, 0, sizeof *parsed);
    if (bytes == NULL || length < MAGIC_SIZE || memcmp(data, MAGIC, MAGIC_SIZE) != 0) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "this is not an Emu C64 save state");
    }
    if (length < HEADER_SIZE) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the save state is cut short");
    }
    c64_state_reader_init(&header, data + MAGIC_SIZE, HEADER_SIZE - MAGIC_SIZE);
    parsed->format_version = c64_state_get_u16(&header);
    (void)c64_state_get_u16(&header); /* reserved */
    count = c64_state_get_u32(&header);
    total = c64_state_get_u32(&header);
    if (c64_state_get_u32(&header) != c64_crc32(data, HEADER_CRC_SPAN)) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the save state's header is damaged");
    }
    if (parsed->format_version != C64_STATE_FORMAT_VERSION) {
        return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                             "the save state is format version %u, and this app reads version %u",
                             (unsigned)parsed->format_version, C64_STATE_FORMAT_VERSION);
    }
    if (total != length) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA,
                             "the save state is cut short or has extra bytes (%zu of %u)", length,
                             (unsigned)total);
    }
    if (count > MAX_SECTIONS) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA,
                             "the save state lists too many sections");
    }

    for (uint32_t i = 0; i < count; i++) {
        C64StateReader entry;
        uint32_t id;
        uint16_t version;
        uint16_t flags;
        uint32_t section_length;
        uint32_t crc;
        unsigned which = SECTION_COUNT;

        if (length - position < SECTION_HEADER_SIZE) {
            return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "a section header is cut short");
        }
        c64_state_reader_init(&entry, data + position, SECTION_HEADER_SIZE);
        id = c64_state_get_u32(&entry);
        version = c64_state_get_u16(&entry);
        flags = c64_state_get_u16(&entry);
        section_length = c64_state_get_u32(&entry);
        crc = c64_state_get_u32(&entry);
        position += SECTION_HEADER_SIZE;
        if (section_length > length - position) {
            return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "a section runs past the end");
        }
        if (c64_crc32(data + position, section_length) != crc) {
            return c64_error_set(error, C64_RESULT_CORRUPT_DATA,
                                 "a section's checksum is wrong, so the file is damaged");
        }
        for (unsigned s = 0; s < SECTION_COUNT; s++) {
            if (known[s].id == id) {
                which = s;
            }
        }
        if (which == SECTION_COUNT) {
            if ((flags & FLAG_REQUIRED) != 0) {
                return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                     "the save state needs a feature this app does not have");
            }
        } else {
            if (parsed->section[which].present) {
                return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "a section appears twice");
            }
            if (flags != (known[which].required ? FLAG_REQUIRED : 0u)) {
                return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "a section header is damaged");
            }
            if (version != known[which].version) {
                return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                     "a section is version %u, and this app reads version %u",
                                     (unsigned)version, (unsigned)known[which].version);
            }
            parsed->section[which].data = data + position;
            parsed->section[which].length = section_length;
            parsed->section[which].present = true;
        }
        position += section_length;
    }
    if (position != length) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the save state has extra bytes");
    }
    for (unsigned s = 0; s < SECTION_COUNT; s++) {
        if (known[s].required && !parsed->section[s].present) {
            return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "a section is missing");
        }
    }
    return C64_RESULT_OK;
}

static C64StateReader section_reader(const Parsed* parsed, Section section) {
    C64StateReader reader;

    c64_state_reader_init(&reader, parsed->section[section].data, parsed->section[section].length);
    return reader;
}

static C64Result read_profile(const Parsed* parsed, C64StateInfo* info, C64Error* error) {
    C64StateReader reader = section_reader(parsed, SECTION_PROFILE);

    memset(info, 0, sizeof *info);
    info->format_version = parsed->format_version;
    info->model.video_standard = (C64VideoStandard)c64_state_get_u8_max(&reader, C64_VIDEO_NTSC);
    info->model.sid_model = (C64SidModel)c64_state_get_u8_max(&reader, C64_SID_8580);
    info->cycles = c64_state_get_u64(&reader);
    c64_state_get_bytes(&reader, info->fingerprints, sizeof info->fingerprints);
    if (!c64_state_reader_done(&reader)) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the machine profile is damaged");
    }
    if (parsed->section[SECTION_THUMBNAIL].present) {
        if (parsed->section[SECTION_THUMBNAIL].length > C64_STATE_MAX_THUMBNAIL) {
            return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the thumbnail is too large");
        }
        info->thumbnail = parsed->section[SECTION_THUMBNAIL].data;
        info->thumbnail_length = parsed->section[SECTION_THUMBNAIL].length;
    }
    return C64_RESULT_OK;
}

C64Result c64_state_inspect(const void* bytes, size_t length, C64StateInfo* out, C64Error* error) {
    Parsed parsed;
    C64Result result;

    if (out == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no output");
    }
    memset(out, 0, sizeof *out);
    result = parse_container(bytes, length, &parsed, error);
    return result != C64_RESULT_OK ? result : read_profile(&parsed, out, error);
}

/* ---- loading ---- */

static void get_cpu(C64StateReader* reader, M6502Snapshot* s) {
    s->registers.pc = c64_state_get_u16(reader);
    s->registers.a = c64_state_get_u8(reader);
    s->registers.x = c64_state_get_u8(reader);
    s->registers.y = c64_state_get_u8(reader);
    s->registers.sp = c64_state_get_u8(reader);
    s->registers.p = c64_state_get_u8(reader);
    s->cycles = c64_state_get_u64(reader);
    s->sequence = c64_state_get_u8(reader);
    s->opcode = c64_state_get_u8(reader);
    s->step = c64_state_get_u8(reader);
    s->access_step = c64_state_get_u8(reader);
    s->accessing = c64_state_get_bool(reader);
    s->address = c64_state_get_u16(reader);
    s->base = c64_state_get_u16(reader);
    s->pointer = c64_state_get_u8(reader);
    s->data = c64_state_get_u8(reader);
    s->jammed = c64_state_get_bool(reader);
    s->held = c64_state_get_bool(reader);
    s->irq_line = c64_state_get_bool(reader);
    s->nmi_line = c64_state_get_bool(reader);
    s->rdy_held = c64_state_get_bool(reader);
    s->nmi_line_before = c64_state_get_bool(reader);
    s->nmi_pending = c64_state_get_bool(reader);
    s->prev_nmi_pending = c64_state_get_bool(reader);
    s->irq_ready = c64_state_get_bool(reader);
    s->prev_irq_ready = c64_state_get_bool(reader);
}

static C64Result damaged(C64Error* error, const char* part) {
    return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the %s state is damaged", part);
}

C64Result c64_machine_load_state(C64Machine* machine, const void* bytes, size_t length,
                                 C64Error* error) {
    static const char* const rom_names[] = { "BASIC", "KERNAL", "character" };
    Parsed parsed;
    C64StateInfo info;
    C64Result result;
    C64StateReader reader;
    M6502Snapshot cpu = { 0 };
    C64VicII vic;
    C64Cia cia[2];
    C64Sid sid;

    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
    }
    if (machine->drive_attached) {
        return c64_error_set(error, C64_RESULT_INVALID_STATE,
                             "save states do not include the disk drive yet");
    }
    /* 1. The container, then whether this machine can take it. Nothing is changed yet. */
    result = parse_container(bytes, length, &parsed, error);
    if (result == C64_RESULT_OK) {
        result = read_profile(&parsed, &info, error);
    }
    if (result != C64_RESULT_OK) {
        return result;
    }
    if (machine->loaded != 0x7u) {
        return c64_error_set(error, C64_RESULT_MISSING_FIRMWARE,
                             "BASIC, KERNAL and character ROMs are all required");
    }
    if (info.model.video_standard != machine->model.video_standard ||
        info.model.sid_model != machine->model.sid_model) {
        return c64_error_set(error, C64_RESULT_INCOMPATIBLE,
                             "the state was saved from a %s machine with a %s SID",
                             info.model.video_standard == C64_VIDEO_PAL ? "PAL" : "NTSC",
                             info.model.sid_model == C64_SID_6581 ? "6581" : "8580");
    }
    for (unsigned rom = 0; rom < 3; rom++) {
        if (memcmp(info.fingerprints[rom], machine->fingerprints[rom], C64_SHA256_SIZE) != 0) {
            return c64_error_set(error, C64_RESULT_INCOMPATIBLE,
                                 "the %s ROM differs from the one the state was saved with",
                                 rom_names[rom]);
        }
    }

    /* 2. Everything into temporaries. The chips load into copies of the live ones, so what is not
     * state (the model, the host's settings) keeps its value. */
    reader = section_reader(&parsed, SECTION_CPU);
    get_cpu(&reader, &cpu);
    if (!c64_state_reader_done(&reader) || !m6502_snapshot_is_valid(&cpu)) {
        return damaged(error, "CPU");
    }
    if (parsed.section[SECTION_PORT].length != 3 ||
        parsed.section[SECTION_RAM].length != C64_RAM_SIZE ||
        parsed.section[SECTION_COLOR].length != COLOR_RAM_SIZE) {
        return damaged(error, "memory");
    }
    for (unsigned i = 0; i < COLOR_RAM_SIZE; i++) {
        if (parsed.section[SECTION_COLOR].data[i] > 0x0Fu) {
            return damaged(error, "color RAM");
        }
    }
    vic = machine->vic;
    reader = section_reader(&parsed, SECTION_VIC);
    if (!c64_vicii_load_state(&vic, &reader) || !c64_state_reader_done(&reader)) {
        return damaged(error, "VIC-II");
    }
    for (unsigned i = 0; i < 2; i++) {
        cia[i] = machine->cia[i];
        reader = section_reader(&parsed, i == 0 ? SECTION_CIA1 : SECTION_CIA2);
        if (!c64_cia_load_state(&cia[i], &reader) || !c64_state_reader_done(&reader)) {
            return damaged(error, i == 0 ? "CIA 1" : "CIA 2");
        }
    }
    sid = machine->sid;
    reader = section_reader(&parsed, SECTION_SID);
    if (!c64_sid_load_state(&sid, &reader) || !c64_state_reader_done(&reader)) {
        return damaged(error, "SID");
    }

    /* 3. Commit. Nothing below can fail. */
    (void)m6502_set_snapshot(machine->cpu, &cpu);
    reader = section_reader(&parsed, SECTION_PORT);
    c64_port_load_state(machine->port, &reader);
    reader = section_reader(&parsed, SECTION_RAM);
    c64_ram_load_state(machine->ram, &reader);
    memcpy(machine->color, parsed.section[SECTION_COLOR].data, sizeof machine->color);
    machine->vic = vic;
    machine->cia[0] = cia[0];
    machine->cia[1] = cia[1];
    machine->sid = sid;
    machine->cycles = info.cycles;
    machine->trace.access = C64_BUS_NONE;
    machine->powered = true;
    machine_update_banking(machine);
    machine_sync_iec(machine);
    return C64_RESULT_OK;
}
