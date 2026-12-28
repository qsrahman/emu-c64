# Unity is vendored (third_party/README.md) and built without the first-party warning flags.
add_library(c64_unity STATIC ${PROJECT_SOURCE_DIR}/third_party/unity/unity.c)
target_include_directories(c64_unity SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/unity)

add_executable(c64_core_tests
    unit/test_main.c
    unit/test_foundation.c
    unit/test_port6510.c
    unit/test_state.c
    unit/test_pla.c
    unit/test_machine.c
    unit/test_vicii.c
    unit/test_video.c
    unit/test_cia.c
    unit/test_via.c
    unit/test_drive.c
    unit/test_gcr.c
    unit/test_sid.c
    unit/test_d64.c
    unit/test_t64.c
    unit/test_debug.c)
target_link_libraries(c64_core_tests PRIVATE c64_core c64_unity)
# The tests reach past the public API into the component headers.
target_include_directories(c64_core_tests PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_core_tests)

add_test(NAME c64_core_tests COMMAND c64_core_tests)

# The CPU alone: this executable links the m6502 library and Unity, and no C64 code. These tests
# were written for the CPU emu-c64 used before mos65xx (docs/proposal-mos65xx-cpu.md) and call its
# API, so they are not built. They are kept until mos65xx's CI runs the same data sets, and are
# then removed (decision 3). mos65xx's own tests cover the library.
if(FALSE)
add_executable(m6502_tests
    m6502/test_main.c
    m6502/harness.c
    m6502/test_api.c
    m6502/test_snapshot.c
    m6502/test_opcodes.c
    m6502/test_behavior.c
    m6502/test_undocumented.c
    m6502/test_decimal.c)
target_link_libraries(m6502_tests PRIVATE m6502 c64_unity)
c64_target_defaults(m6502_tests)
add_test(NAME m6502_tests COMMAND m6502_tests)
endif()
add_test(NAME core_boundary
    COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_core_boundary.cmake)

# External CPU suites. They link only the m6502 library. Nothing is downloaded here: fetch the
# data first (docs/cpu-6510.md), then point these cache variables at it.
add_executable(c64_klaus external/klaus.c)
target_link_libraries(c64_klaus PRIVATE m6502)
c64_target_defaults(c64_klaus)
set(C64_KLAUS_BIN "" CACHE FILEPATH "6502_functional_test.bin")
if(C64_KLAUS_BIN)
    add_test(NAME klaus_functional COMMAND c64_klaus ${C64_KLAUS_BIN})
endif()

add_executable(c64_klaus_interrupt external/klaus_interrupt.c)
target_link_libraries(c64_klaus_interrupt PRIVATE m6502)
c64_target_defaults(c64_klaus_interrupt)
set(C64_INTERRUPT_BIN "" CACHE FILEPATH "interrupt.bin from external/build_interrupt_test.cmake")
if(C64_INTERRUPT_BIN)
    add_test(NAME klaus_interrupt COMMAND c64_klaus_interrupt ${C64_INTERRUPT_BIN})
endif()

add_executable(c64_seddon external/seddon.c)
target_link_libraries(c64_seddon PRIVATE m6502)
c64_target_defaults(c64_seddon)
set(C64_SEDDON_IMAGE "" CACHE FILEPATH "6502-tests-generic.20221022T231937.dat from tom-seddon/6502-tests")
if(C64_SEDDON_IMAGE)
    add_test(NAME seddon COMMAND c64_seddon ${C64_SEDDON_IMAGE})
endif()

add_library(c64_cjson STATIC ${PROJECT_SOURCE_DIR}/third_party/cjson/cJSON.c)
target_include_directories(c64_cjson SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/cjson)
# Vendored code calls sprintf, which Apple's headers deprecate.
target_compile_options(c64_cjson PRIVATE -Wno-deprecated-declarations)
add_executable(c64_singlestep external/singlestep.c)
target_link_libraries(c64_singlestep PRIVATE m6502 c64_cjson)
c64_target_defaults(c64_singlestep)
set(C64_SINGLESTEP_DIR "" CACHE PATH "Vectors fetched by tests/external/fetch_singlestep.cmake")
if(C64_SINGLESTEP_DIR)
    add_test(NAME singlestep COMMAND c64_singlestep ${C64_SINGLESTEP_DIR})
endif()

# Boots the user's own firmware to BASIC. Never downloaded or committed.
add_executable(c64_boot external/boot.c)
target_link_libraries(c64_boot PRIVATE c64_core)
target_include_directories(c64_boot PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_boot)
set(C64_ROM_DIR "" CACHE PATH "A ROM directory holding c64/basic.rom, kernal.rom and chargen.rom")
if(C64_ROM_DIR)
    add_test(NAME boot_basic COMMAND c64_boot ${C64_ROM_DIR})
endif()

# The headless frame runner (docs/development.md).
add_executable(c64_frame external/frame.c)
target_link_libraries(c64_frame PRIVATE c64_core)
target_include_directories(c64_frame PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_frame)

# Scripted input and pictures, for trying software (docs/development.md).
add_executable(c64_play external/play.c)
target_link_libraries(c64_play PRIVATE c64_core)
target_include_directories(c64_play PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_play)
# The serial bus, asked through BASIC. With the real 1541 ROM (C64_ROM_DIR/drive1541/1541.rom) the
# program opens the drive's command channel and prints its status message, so the drive's DOS has
# to have booted and taken part in the whole handshake. Without a drive, opening a file on device 8
# must fail the way a C64 does. (Reading the command channel of a missing drive is not tried: the
# KERNAL waits for a talker that never comes.)
set(C64_STATUS_PROGRAM "type=10 open15,8,15|20 input#15,a,b$,c,d|30 print b$|40 close15|run|")
set(C64_OPEN_PROGRAM "type=open1,8,15,\"i\"|")
if(C64_ROM_DIR)
    add_test(NAME no_drive_is_not_present
        COMMAND c64_play ${C64_ROM_DIR} - wait=100 ${C64_OPEN_PROGRAM} wait=200 text=1)
    set_tests_properties(no_drive_is_not_present PROPERTIES
        PASS_REGULAR_EXPRESSION "DEVICE NOT PRESENT")
    if(EXISTS ${C64_ROM_DIR}/drive1541/1541.rom)
        add_test(NAME drive_dos_answers
            COMMAND c64_play ${C64_ROM_DIR} - --drive wait=100 ${C64_STATUS_PROGRAM} wait=400 text=1)
        set_tests_properties(drive_dos_answers PROPERTIES
            PASS_REGULAR_EXPRESSION "CBM DOS V2.6 1541")
        # The drive's DOS on a disk: the blank disk's directory, a SAVE and the directory again,
        # which writes GCR sectors the head puts on the track and reads back, and a protected disk
        # which DOS refuses to write.
        add_test(NAME drive_dos_lists_a_blank_disk
            COMMAND c64_play ${C64_ROM_DIR} - --blank wait=100 "type=load\"$\",8|" wait=500
                "type=list|" wait=60 text=1)
        set_tests_properties(drive_dos_lists_a_blank_disk PROPERTIES
            PASS_REGULAR_EXPRESSION "\"BLANK +\" 00 2A.*664 BLOCKS FREE")
        add_test(NAME drive_dos_saves_and_reads_back
            COMMAND c64_play ${C64_ROM_DIR} - --blank wait=100 "type=10 print 1|"
                "type=save\"HI\",8|" wait=900 "type=load\"$\",8|" wait=500 "type=list|" wait=60
                text=1)
        set_tests_properties(drive_dos_saves_and_reads_back PROPERTIES
            PASS_REGULAR_EXPRESSION "\"HI\" +PRG.*663 BLOCKS FREE")
        # A state taken in the middle of a SAVE, with the drive's DOS and the half-written disk in
        # it, finishes the job when it is loaded.
        add_test(NAME drive_state_resumes_a_save
            COMMAND c64_play ${C64_ROM_DIR} - --blank wait=100 "type=10 print 1|"
                "type=save\"HI\",8|" wait=40 savestate=${CMAKE_CURRENT_BINARY_DIR}/drive_test.state
                wait=900 loadstate=${CMAKE_CURRENT_BINARY_DIR}/drive_test.state wait=900
                "type=load\"$\",8|" wait=500 "type=list|" wait=60 text=1)
        set_tests_properties(drive_state_resumes_a_save PROPERTIES
            PASS_REGULAR_EXPRESSION "\"HI\" +PRG.*663 BLOCKS FREE")
        add_test(NAME drive_dos_refuses_to_write_a_protected_disk
            COMMAND c64_play ${C64_ROM_DIR} - --blank --protect wait=100
                "type=10 open15,8,15|20 input#15,a,b$,c,d|30 print b$|" "type=save\"HI\",8|" wait=900
                "type=run|" wait=300 text=1)
        set_tests_properties(drive_dos_refuses_to_write_a_protected_disk PROPERTIES
            PASS_REGULAR_EXPRESSION "WRITE PROTECT ON")
    endif()
endif()

# A long run with random input on the user's own firmware (docs/development.md).
add_executable(c64_soak external/soak.c)
target_link_libraries(c64_soak PRIVATE c64_core)
target_include_directories(c64_soak PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_soak)
if(C64_ROM_DIR)
    add_test(NAME soak_short COMMAND c64_soak ${C64_ROM_DIR} --seconds 30)
    add_test(NAME soak_short_drive COMMAND c64_soak ${C64_ROM_DIR} --seconds 30 --drive --seed 7)
endif()

# The frame exchange under two threads.
find_package(Threads REQUIRED)
add_executable(c64_frames_stress external/frames_stress.c)
target_link_libraries(c64_frames_stress PRIVATE c64_core Threads::Threads)
target_include_directories(c64_frames_stress PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_frames_stress)
add_test(NAME frames_stress COMMAND c64_frames_stress)

# The audio sample ring under two threads.
add_executable(c64_audio_stress external/audio_stress.c)
target_link_libraries(c64_audio_stress PRIVATE c64_core Threads::Threads)
target_include_directories(c64_audio_stress PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_audio_stress)
add_test(NAME audio_stress COMMAND c64_audio_stress)

# Runs single programs of the VICE test suite for testbench.py.
add_executable(c64_testbench external/testbench.c)
target_link_libraries(c64_testbench PRIVATE c64_core)
target_include_directories(c64_testbench PRIVATE ${C64_CORE_DIR})
c64_target_defaults(c64_testbench)
