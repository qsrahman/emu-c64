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
    SECTION_DRIVE,
    SECTION_COUNT
} Section;

/* The sections this build knows. A section it does not know is skipped only if it is optional.
 * `always` is for those every state has; the drive's is there only if a drive was, but a build
 * that does not know it must refuse the state, as the loaded drive's state would be lost. */
static const struct {
    uint32_t id;
    uint16_t version; /* written; older ones of a section with `oldest` are read too */
    bool required;
    bool always;
    uint16_t oldest; /* 0 means only `version` */
} known[SECTION_COUNT] = {
    [SECTION_PROFILE] = { FOURCC('P', 'R', 'O', 'F'), 1, true, true, 0 },
    [SECTION_CPU] = { FOURCC('C', 'P', 'U', ' '), 2, true, true, 1 },
    [SECTION_PORT] = { FOURCC('P', 'O', 'R', 'T'), C64_PORT_STATE_VERSION, true, true, 0 },
    [SECTION_RAM] = { FOURCC('R', 'A', 'M', ' '), 1, true, true, 0 },
    [SECTION_COLOR] = { FOURCC('C', 'R', 'A', 'M'), 1, true, true, 0 },
    [SECTION_VIC] = { FOURCC('V', 'I', 'C', ' '), C64_VICII_STATE_VERSION, true, true, 1 },
    [SECTION_CIA1] = { FOURCC('C', 'I', 'A', '1'), C64_CIA_STATE_VERSION, true, true, 1 },
    [SECTION_CIA2] = { FOURCC('C', 'I', 'A', '2'), C64_CIA_STATE_VERSION, true, true, 1 },
    [SECTION_SID] = { FOURCC('S', 'I', 'D', ' '), C64_SID_STATE_VERSION, true, true, 1 },
    [SECTION_THUMBNAIL] = { FOURCC('T', 'H', 'M', 'B'), 1, false, false, 0 },
    [SECTION_DRIVE] = { FOURCC('D', 'R', 'V', 'E'), 4, true, false, 1 },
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
    c64_state_put_bool(writer, s->nmi_ready);
}

static void put_drive(const C64Machine* m, C64StateWriter* writer) {
    const C64Drive1541* drive = &m->drive;
    M6502Snapshot cpu;

    c64_state_put_bytes(writer, m->drive_fingerprint, sizeof m->drive_fingerprint);
    c64_state_put_u32(writer, m->drive_phase);
    m6502_get_snapshot(drive->cpu, &cpu);
    put_cpu(&cpu, writer);
    c64_state_put_bytes(writer, drive->ram, sizeof drive->ram);
    c64_via_save_state(&drive->via[0], writer);
    c64_via_save_state(&drive->via[1], writer);
    c64_state_put_u16(writer, (uint16_t)drive->half_track);
    c64_state_put_u8(writer, (uint8_t)drive->phase_offset);
    c64_state_put_u16(writer, (uint16_t)drive->position);
    c64_state_put_u8(writer, (uint8_t)drive->countdown);
    c64_state_put_bool(writer, drive->sync);
    c64_state_put_u32(writer, drive->sensor_hold_cycles);
    c64_state_put_bool(writer, drive->sensor_hold_value);
    c64_state_put_bool(writer, drive->disk != NULL);
    if (drive->disk != NULL) {
        c64_drive_disk_save_state(drive->disk, writer);
    }
    /* Added in version 3 of the section. */
    c64_via_save_delays(&drive->via[0], writer);
    c64_via_save_delays(&drive->via[1], writer);
    c64_state_put_u8(writer, m->computer_lines_before);
    /* Added in version 4. */
    c64_state_put_u8(writer, drive->data_bus);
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

    if (m->drive_attached) {
        start = begin_section(writer, SECTION_DRIVE);
        put_drive(m, writer);
        end_section(writer, start);
        count++;
    }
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

    if (machine == NULL || !machine->powered || thumbnail_length > C64_STATE_MAX_THUMBNAIL) {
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
        uint16_t version;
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
            const uint16_t oldest =
                known[which].oldest != 0 ? known[which].oldest : known[which].version;
            if (version < oldest || version > known[which].version) {
                return c64_error_set(error, C64_RESULT_UNSUPPORTED_FORMAT,
                                     "a section is version %u, and this app reads version %u",
                                     (unsigned)version, (unsigned)known[which].version);
            }
            parsed->section[which].data = data + position;
            parsed->section[which].length = section_length;
            parsed->section[which].present = true;
            parsed->section[which].version = version;
        }
        position += section_length;
    }
    if (position != length) {
        return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the save state has extra bytes");
    }
    for (unsigned s = 0; s < SECTION_COUNT; s++) {
        if (known[s].always && !parsed->section[s].present) {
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

/* version is that of the section holding the CPU: CPU or DRVE. */
static void get_cpu(C64StateReader* reader, M6502Snapshot* s, uint16_t version) {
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
    /* Version 1 did not poll NMI apart from latching it. */
    s->nmi_ready = version >= 2 ? c64_state_get_bool(reader) : s->nmi_pending;
}

static C64Result damaged(C64Error* error, const char* part) {
    return c64_error_set(error, C64_RESULT_CORRUPT_DATA, "the %s state is damaged", part);
}

#define MAX_CLOCK_HZ 1100000u /* above both machine clocks: the drive's phase is below the clock */

/* The drive's state, read into this and applied only when everything else has been checked. */
typedef struct DriveState {
    uint32_t phase;
    M6502Snapshot cpu;
    C64Byte ram[C64_DRIVE1541_RAM_SIZE];
    C64Via via[2];
    C64Byte data_bus; /* from version 4 */
    unsigned half_track, phase_offset, position, countdown;
    bool sync;
    unsigned sensor_hold_cycles;
    bool sensor_hold_value;
    bool has_lines_before; /* from version 3 of the section */
    uint8_t lines_before;
    C64DriveDisk* disk; /* owned until applied */
} DriveState;

static C64Result get_drive(const C64Machine* machine, const Parsed* parsed, DriveState* out,
                           C64Error* error) {
    C64StateReader reader = section_reader(parsed, SECTION_DRIVE);
    uint8_t fingerprint[C64_SHA256_SIZE];

    c64_state_get_bytes(&reader, fingerprint, sizeof fingerprint);
    if (!machine->drive_rom_loaded) {
        return c64_error_set(error, C64_RESULT_MISSING_FIRMWARE,
                             "the state has a disk drive, which needs the 1541 ROM");
    }
    if (memcmp(fingerprint, machine->drive_fingerprint, sizeof fingerprint) != 0) {
        return c64_error_set(error, C64_RESULT_INCOMPATIBLE,
                             "the 1541 ROM differs from the one the state was saved with");
    }
    memset(out, 0, sizeof *out);
    out->phase = c64_state_get_u32(&reader);
    get_cpu(&reader, &out->cpu, parsed->section[SECTION_DRIVE].version);
    c64_state_get_bytes(&reader, out->ram, sizeof out->ram);
    for (unsigned i = 0; i < 2; i++) {
        out->via[i] = machine->drive.via[i];
        if (!c64_via_load_state(&out->via[i], &reader)) {
            return damaged(error, "drive");
        }
    }
    out->half_track = c64_state_get_u16(&reader);
    out->phase_offset = c64_state_get_u8_max(&reader, 3);
    out->position = c64_state_get_u16(&reader);
    out->countdown = c64_state_get_u8(&reader);
    out->sync = c64_state_get_bool(&reader);
    out->sensor_hold_cycles = c64_state_get_u32(&reader);
    out->sensor_hold_value = c64_state_get_bool(&reader);
    if (c64_state_get_bool(&reader)) {
        out->disk = c64_drive_disk_load_state(&reader);
        if (out->disk == NULL) {
            return damaged(error, "disk");
        }
    }
    if (parsed->section[SECTION_DRIVE].version >= 3) {
        c64_via_load_delays(&out->via[0], &reader);
        c64_via_load_delays(&out->via[1], &reader);
        out->has_lines_before = true;
        out->lines_before = c64_state_get_u8_max(&reader, C64_IEC_ATN | C64_IEC_CLK | C64_IEC_DATA);
    }
    out->data_bus =
        parsed->section[SECTION_DRIVE].version >= 4 ? c64_state_get_u8(&reader) : 0;
    if (!c64_state_reader_done(&reader) || !m6502_snapshot_is_valid(&out->cpu) ||
        out->phase >= MAX_CLOCK_HZ || out->half_track > C64_DRIVE1541_MAX_HALF_TRACK ||
        out->position >= C64_GCR_MAX_TRACK_BYTES || out->countdown == 0 ||
        out->countdown > c64_gcr_cycles_per_byte(0) ||
        out->sensor_hold_cycles > C64_DRIVE1541_SENSOR_HOLD_CYCLES) {
        free(out->disk);
        out->disk = NULL;
        return damaged(error, "drive");
    }
    return C64_RESULT_OK;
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
    DriveState drive = { 0 };

    if (machine == NULL) {
        return c64_error_set(error, C64_RESULT_INVALID_ARGUMENT, "no machine");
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
    get_cpu(&reader, &cpu, parsed.section[SECTION_CPU].version);
    if (!c64_state_reader_done(&reader) || !m6502_snapshot_is_valid(&cpu)) {
        return damaged(error, "CPU");
    }
    if (parsed.section[SECTION_PORT].length != (parsed.section[SECTION_PORT].version > 1 ? 4 : 3) ||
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
    if (!c64_vicii_load_state(&vic, &reader, parsed.section[SECTION_VIC].version) ||
        !c64_state_reader_done(&reader)) {
        return damaged(error, "VIC-II");
    }
    for (unsigned i = 0; i < 2; i++) {
        cia[i] = machine->cia[i];
        reader = section_reader(&parsed, i == 0 ? SECTION_CIA1 : SECTION_CIA2);
        const uint16_t version = parsed.section[i == 0 ? SECTION_CIA1 : SECTION_CIA2].version;
        if (!c64_cia_load_state(&cia[i], &reader, version) || !c64_state_reader_done(&reader)) {
            return damaged(error, i == 0 ? "CIA 1" : "CIA 2");
        }
    }
    sid = machine->sid;
    reader = section_reader(&parsed, SECTION_SID);
    if (!c64_sid_load_state(&sid, &reader, parsed.section[SECTION_SID].version) ||
        !c64_state_reader_done(&reader)) {
        return damaged(error, "SID");
    }
    if (parsed.section[SECTION_DRIVE].present) {
        result = get_drive(machine, &parsed, &drive, error);
        if (result != C64_RESULT_OK) {
            return result;
        }
    }

    /* 3. Commit. Nothing below can fail. */
    (void)m6502_set_snapshot(machine->cpu, &cpu);
    reader = section_reader(&parsed, SECTION_PORT);
    c64_port_load_state(machine->port, &reader, parsed.section[SECTION_PORT].version);
    reader = section_reader(&parsed, SECTION_RAM);
    c64_ram_load_state(machine->ram, &reader);
    memcpy(machine->color, parsed.section[SECTION_COLOR].data, sizeof machine->color);
    machine->vic = vic;
    machine->cia[0] = cia[0];
    machine->cia[1] = cia[1];
    machine->sid = sid;
    machine->cycles = info.cycles;
    /* The state says whether there is a drive: a state saved without one detaches it. */
    machine->drive_attached = parsed.section[SECTION_DRIVE].present;
    if (machine->drive_attached) {
        C64Drive1541* const target = &machine->drive;

        (void)m6502_set_snapshot(target->cpu, &drive.cpu);
        memcpy(target->ram, drive.ram, sizeof target->ram);
        target->via[0] = drive.via[0];
        target->via[1] = drive.via[1];
        target->data_bus = drive.data_bus;
        target->half_track = drive.half_track;
        target->phase_offset = drive.phase_offset;
        target->position = drive.position;
        target->countdown = drive.countdown;
        target->sync = drive.sync;
        target->sensor_hold_cycles = drive.sensor_hold_cycles;
        target->sensor_hold_value = drive.sensor_hold_value;
        c64_drive_set_disk_silently(target, drive.disk);
        machine->drive_phase = drive.phase;
    } else {
        c64_drive_set_disk_silently(&machine->drive, NULL);
    }
    machine->trace.access = C64_BUS_NONE;
    machine->powered = true;
    machine_update_banking(machine);
    machine_sync_iec(machine);
    machine->computer_lines_before = machine->drive_attached && drive.has_lines_before
                                         ? drive.lines_before
                                         : machine->iec.pulled[C64_IEC_COMPUTER];
    c64_iec_pull(&machine->iec, C64_IEC_DRIVE,
                 machine->drive_attached
                     ? c64_drive_pulled_lines(&machine->drive, c64_iec_lines(&machine->iec))
                     : 0);
    return C64_RESULT_OK;
}
