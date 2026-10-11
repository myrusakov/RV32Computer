cmake_minimum_required(VERSION 3.20)

project(riscv32-emulator VERSION 0.1.0 LANGUAGES CXX)

option(RISCV32_EMULATOR_BUILD_TESTS "Build emulator tests" ON)
if(NOT DEFINED RISCV32_GUEST_OPTIMIZATION)
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(RISCV32_GUEST_OPTIMIZATION_DEFAULT "-O0")
    else()
        set(RISCV32_GUEST_OPTIMIZATION_DEFAULT "-O2")
    endif()
    set(RISCV32_GUEST_OPTIMIZATION "${RISCV32_GUEST_OPTIMIZATION_DEFAULT}" CACHE STRING
        "Optimization level for bare-metal RISC-V guests")
endif()
set_property(CACHE RISCV32_GUEST_OPTIMIZATION PROPERTY STRINGS -O0 -Og -O1 -O2 -O3 -Os -Oz)

add_library(riscv32-core
    src/elf_loader.cpp
    src/machine.cpp
)
target_include_directories(riscv32-core PUBLIC include)
target_compile_features(riscv32-core PUBLIC cxx_std_17)

function(riscv32_enable_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

riscv32_enable_warnings(riscv32-core)

add_executable(riscv32-emulator
    src/display_window.cpp
    src/main.cpp
)
target_link_libraries(riscv32-emulator PRIVATE riscv32-core)
if(WIN32)
    target_link_libraries(riscv32-emulator PRIVATE gdi32 user32 winmm)
endif()
riscv32_enable_warnings(riscv32-emulator)

find_program(RISCV_GCC NAMES riscv64-unknown-elf-gcc riscv32-unknown-elf-gcc)
find_program(RISCV_CLANG NAMES clang)
find_program(RISCV_LLD NAMES ld.lld)

if(RISCV_GCC)
    set(RISCV_GUEST_COMPILER ${RISCV_GCC})
    set(RISCV_GUEST_TARGET_OPTIONS)
elseif(RISCV_CLANG AND RISCV_LLD)
    set(RISCV_GUEST_COMPILER ${RISCV_CLANG})
    set(RISCV_GUEST_TARGET_OPTIONS --target=riscv32-unknown-elf -fuse-ld=lld)
endif()

if(RISCV_GUEST_COMPILER)
    function(riscv32_add_guest target_name output_name source_file guest_isa)
        set(output_path ${CMAKE_CURRENT_BINARY_DIR}/guest/${output_name}.elf)
        set(temp_path ${CMAKE_CURRENT_BINARY_DIR}/guest/tmp/${output_name})
        add_custom_command(
            OUTPUT ${output_path}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/guest
            COMMAND ${CMAKE_COMMAND} -E make_directory ${temp_path}
            COMMAND ${CMAKE_COMMAND} -E env
                TMP=${temp_path}
                TEMP=${temp_path}
                ${RISCV_GUEST_COMPILER}
                ${RISCV_GUEST_TARGET_OPTIONS}
                -march=${guest_isa} -mabi=ilp32 -mcmodel=medany -msmall-data-limit=0
                ${RISCV32_GUEST_OPTIMIZATION}
                -ffreestanding -fno-pic -fno-pie -nostdlib
                -ffunction-sections -fdata-sections
                ${ARGN}
                -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/guest/${output_name}.map
                -T ${CMAKE_CURRENT_SOURCE_DIR}/guest/linker.ld
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/start.S
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/runtime.S
                ${CMAKE_CURRENT_SOURCE_DIR}/${source_file}
                -o ${output_path}
            DEPENDS guest/linker.ld guest/start.S guest/runtime.S ${source_file}
            VERBATIM
        )
        add_custom_target(${target_name} DEPENDS ${output_path})
    endfunction()

    riscv32_add_guest(riscv32-hello hello guest/main.c rv32i)
    riscv32_add_guest(riscv32-framebuffer-demo framebuffer-demo guest/framebuffer_demo.c rv32i)
    riscv32_add_guest(riscv32-blitter-demo-cpu blitter-demo-cpu guest/blitter_demo.c rv32i)
    riscv32_add_guest(riscv32-blitter-demo blitter-demo guest/blitter_demo.c rv32i -DUSE_BLITTER=1)
    riscv32_add_guest(riscv32-input-demo input-demo guest/input_demo.c rv32i)
    riscv32_add_guest(riscv32-runtime-test runtime-test guest/runtime_test.c rv32i)
    riscv32_add_guest(riscv32-timer-interrupt-demo timer-interrupt-demo guest/timer_interrupt_demo.c rv32i_zicsr)
    riscv32_add_guest(riscv32-block-storage-demo block-storage-demo guest/block_storage_demo.c rv32i)

    set(RISCV32_BLOCK_STORAGE_TEST_IMAGE ${CMAKE_CURRENT_BINARY_DIR}/guest/block-storage-test.img)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/guest)
    file(WRITE ${RISCV32_BLOCK_STORAGE_TEST_IMAGE} "RV32 block storage test sector")

    # This target is deliberately separate from the RV32I baseline. Its ELF
    # requires the emulator's explicit --enable-m option.
    riscv32_add_guest(riscv32-framebuffer-demo-m framebuffer-demo-m guest/framebuffer_demo.c rv32im)
else()
    message(STATUS "RISC-V bare-metal GCC or Clang with LLD not found; the riscv32-hello target is unavailable")
endif()

if(RISCV32_EMULATOR_BUILD_TESTS)
    enable_testing()
    add_executable(riscv32-tests
        tests/test_main.cpp
    )
    target_link_libraries(riscv32-tests PRIVATE riscv32-core)
    riscv32_enable_warnings(riscv32-tests)
    add_test(NAME riscv32-tests COMMAND riscv32-tests)

    if(TARGET riscv32-runtime-test)
        add_dependencies(riscv32-tests riscv32-runtime-test riscv32-blitter-demo riscv32-timer-interrupt-demo
            riscv32-block-storage-demo)
        add_test(
            NAME riscv32-runtime-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/runtime-test.elf
                --mhz unlimited
                --max-instructions 1000000
        )
        set_tests_properties(riscv32-runtime-test PROPERTIES
            PASS_REGULAR_EXPRESSION "RV32I runtime multiplication OK"
            TIMEOUT 5
        )
        add_test(
            NAME riscv32-blitter-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/blitter-demo.elf
                --mhz unlimited
                --max-frames 2
                --stats
        )
        set_tests_properties(riscv32-blitter-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "Commands[ ]+6"
            TIMEOUT 5
        )
        add_test(
            NAME riscv32-timer-interrupt-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/timer-interrupt-demo.elf
                --mhz 10
                --turbo
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-timer-interrupt-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "Timer interrupts OK"
            TIMEOUT 5
        )
        add_test(
            NAME riscv32-block-storage-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/block-storage-demo.elf
                --disk ${RISCV32_BLOCK_STORAGE_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-block-storage-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "Block storage read OK"
            TIMEOUT 5
        )
    endif()
endif()

find_program(CLANG_FORMAT_EXECUTABLE NAMES clang-format)
if(CLANG_FORMAT_EXECUTABLE)
    set(RISCV32_FORMAT_FILES
        include/riscv32/elf_loader.h
        include/riscv32/display_window.h
        include/riscv32/machine.h
        src/display_window.cpp
        src/elf_loader.cpp
        src/machine.cpp
        src/main.cpp
        tests/test_main.cpp
        guest/main.c
        guest/framebuffer_demo.c
        guest/blitter_demo.c
        guest/input_demo.c
        guest/runtime_test.c
        guest/timer_interrupt_demo.c
        guest/block_storage_demo.c
    )

    add_custom_target(riscv32-format
        COMMAND ${CLANG_FORMAT_EXECUTABLE} --style=file -i ${RISCV32_FORMAT_FILES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        VERBATIM
    )
    add_custom_target(riscv32-format-check
        COMMAND ${CLANG_FORMAT_EXECUTABLE} --style=file --dry-run --Werror ${RISCV32_FORMAT_FILES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        VERBATIM
    )
endif()
