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
    src/function_profiler.cpp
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
    src/audio_output.cpp
    src/display_window.cpp
    src/main.cpp
)
target_link_libraries(riscv32-emulator PRIVATE riscv32-core)
if(WIN32)
    target_link_libraries(riscv32-emulator PRIVATE gdi32 user32 winmm)
endif()
riscv32_enable_warnings(riscv32-emulator)

set(RISCV32_GUEST_TOOLCHAIN_ROOT "" CACHE PATH "Root directory of an optional RISC-V bare-metal toolchain")
if(NOT RISCV32_GUEST_TOOLCHAIN_ROOT)
    file(GLOB local_riscv_compilers
        "${CMAKE_CURRENT_SOURCE_DIR}/../.tools/xpack-riscv-none-elf-gcc-*/bin/riscv-none-elf-gcc.exe")
    if(local_riscv_compilers)
        list(SORT local_riscv_compilers COMPARE NATURAL ORDER DESCENDING)
        list(GET local_riscv_compilers 0 local_riscv_compiler)
        get_filename_component(local_riscv_bin_dir "${local_riscv_compiler}" DIRECTORY)
        get_filename_component(RISCV32_GUEST_TOOLCHAIN_ROOT "${local_riscv_bin_dir}" DIRECTORY)
        message(STATUS "Using project-local RISC-V toolchain: ${RISCV32_GUEST_TOOLCHAIN_ROOT}")
    endif()
endif()

set(riscv_toolchain_hints)
if(RISCV32_GUEST_TOOLCHAIN_ROOT)
    list(APPEND riscv_toolchain_hints "${RISCV32_GUEST_TOOLCHAIN_ROOT}/bin")
endif()

find_program(RISCV_GCC NAMES riscv-none-elf-gcc riscv64-unknown-elf-gcc riscv32-unknown-elf-gcc
    HINTS ${riscv_toolchain_hints})
find_program(RISCV_GXX NAMES riscv-none-elf-g++ riscv64-unknown-elf-g++ riscv32-unknown-elf-g++
    HINTS ${riscv_toolchain_hints})
find_program(RISCV_CLANG NAMES clang)
find_program(RISCV_CLANGXX NAMES clang++)
find_program(RISCV_LLD NAMES ld.lld)

if(RISCV_GCC)
    set(RISCV_GUEST_COMPILER ${RISCV_GCC})
    set(RISCV_GUEST_TARGET_OPTIONS)
    if(RISCV_GXX)
        set(RISCV_GUEST_CXX_COMPILER ${RISCV_GXX})
    endif()
elseif(RISCV_CLANG AND RISCV_LLD)
    set(RISCV_GUEST_COMPILER ${RISCV_CLANG})
    set(RISCV_GUEST_TARGET_OPTIONS --target=riscv32-unknown-elf -fuse-ld=lld)
    if(RISCV_CLANGXX)
        set(RISCV_GUEST_CXX_COMPILER ${RISCV_CLANGXX})
    endif()
endif()

if(RISCV_GUEST_COMPILER)
    function(riscv32_add_guest target_name output_name guest_isa)
        cmake_parse_arguments(GUEST "HOSTED_CXX;INCREMENTAL" "COMPILER;LINKER_SCRIPT" "SOURCES;OPTIONS;INCLUDE_DIRECTORIES;LIBRARIES" ${ARGN})
        if(NOT GUEST_SOURCES)
            message(FATAL_ERROR "riscv32_add_guest(${target_name}) requires SOURCES")
        endif()
        if(GUEST_COMPILER)
            set(guest_compiler ${GUEST_COMPILER})
        else()
            set(guest_compiler ${RISCV_GUEST_COMPILER})
        endif()
        if(GUEST_LINKER_SCRIPT)
            if(IS_ABSOLUTE "${GUEST_LINKER_SCRIPT}")
                set(guest_linker_script "${GUEST_LINKER_SCRIPT}")
            else()
                set(guest_linker_script "${CMAKE_CURRENT_SOURCE_DIR}/${GUEST_LINKER_SCRIPT}")
            endif()
        else()
            set(guest_linker_script "${CMAKE_CURRENT_SOURCE_DIR}/guest/linker.ld")
        endif()
        set(guest_source_paths)
        foreach(source_file IN LISTS GUEST_SOURCES)
            if(IS_ABSOLUTE "${source_file}")
                list(APPEND guest_source_paths "${source_file}")
            else()
                list(APPEND guest_source_paths "${CMAKE_CURRENT_SOURCE_DIR}/${source_file}")
            endif()
        endforeach()

        set(guest_include_options "-I${CMAKE_CURRENT_SOURCE_DIR}/../firmware")
        foreach(include_directory IN LISTS GUEST_INCLUDE_DIRECTORIES)
            list(APPEND guest_include_options "-I${include_directory}")
        endforeach()

        set(guest_language_options -ffreestanding)
        if(GUEST_HOSTED_CXX)
            set(guest_language_options)
        endif()

        set(output_path ${CMAKE_CURRENT_BINARY_DIR}/guest/${output_name}.elf)
        set(temp_path ${CMAKE_CURRENT_BINARY_DIR}/guest/tmp/${output_name})

        if(GUEST_INCREMENTAL)
            set(guest_object_directory ${temp_path}/objects)
            set(guest_compile_sources
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/start.S
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/runtime.S
                ${guest_source_paths})
            set(guest_object_paths)
            set(guest_source_index 0)

            if(CMAKE_GENERATOR MATCHES "Ninja")
                set_property(GLOBAL PROPERTY JOB_POOLS rv32_guest_compile=4)
                set(guest_job_pool_options JOB_POOL rv32_guest_compile)
            else()
                set(guest_job_pool_options)
            endif()

            foreach(guest_source IN LISTS guest_compile_sources)
                get_filename_component(guest_source_name ${guest_source} NAME)
                set(guest_object ${guest_object_directory}/${guest_source_index}-${guest_source_name}.o)
                set(guest_depfile ${guest_object}.d)
                set(guest_object_temp ${temp_path}/compiler-${guest_source_index})

                add_custom_command(
                    OUTPUT ${guest_object}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${guest_object_directory}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${guest_object_temp}
                    COMMAND ${CMAKE_COMMAND} -E env
                        TMP=${guest_object_temp}
                        TEMP=${guest_object_temp}
                        ${guest_compiler}
                        ${RISCV_GUEST_TARGET_OPTIONS}
                        -march=${guest_isa} -mabi=ilp32 -mcmodel=medany -msmall-data-limit=0
                        ${RISCV32_GUEST_OPTIMIZATION}
                        ${guest_language_options} -fno-pic -fno-pie -nostdlib
                        -ffunction-sections -fdata-sections
                        ${guest_include_options}
                        ${GUEST_OPTIONS}
                        -MMD -MF ${guest_depfile}
                        -c ${guest_source}
                        -o ${guest_object}
                    DEPENDS ${guest_source}
                    DEPFILE ${guest_depfile}
                    COMMENT "Compiling RV32 guest ${guest_source_name}"
                    ${guest_job_pool_options}
                    VERBATIM
                )

                list(APPEND guest_object_paths ${guest_object})
                math(EXPR guest_source_index "${guest_source_index} + 1")
            endforeach()

            add_custom_command(
                OUTPUT ${output_path}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/guest
                COMMAND ${CMAKE_COMMAND} -E env
                    TMP=${temp_path}
                    TEMP=${temp_path}
                    ${guest_compiler}
                    ${RISCV_GUEST_TARGET_OPTIONS}
                    -march=${guest_isa} -mabi=ilp32 -mcmodel=medany -msmall-data-limit=0
                    -fno-pic -fno-pie -nostdlib
                    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/guest/${output_name}.map
                    -T ${guest_linker_script}
                    ${guest_object_paths}
                    ${GUEST_LIBRARIES}
                    -o ${output_path}
                DEPENDS ${guest_linker_script} ${guest_object_paths}
                COMMENT "Linking RV32 guest ${output_name}.elf"
                VERBATIM
            )
        else()
            add_custom_command(
                OUTPUT ${output_path}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/guest
                COMMAND ${CMAKE_COMMAND} -E make_directory ${temp_path}
                COMMAND ${CMAKE_COMMAND} -E env
                    TMP=${temp_path}
                    TEMP=${temp_path}
                    ${guest_compiler}
                    ${RISCV_GUEST_TARGET_OPTIONS}
                    -march=${guest_isa} -mabi=ilp32 -mcmodel=medany -msmall-data-limit=0
                    ${RISCV32_GUEST_OPTIMIZATION}
                    ${guest_language_options} -fno-pic -fno-pie -nostdlib
                    -ffunction-sections -fdata-sections
                    ${guest_include_options}
                    ${GUEST_OPTIONS}
                    -Wl,--gc-sections -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/guest/${output_name}.map
                    -T ${guest_linker_script}
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest/start.S
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest/runtime.S
                    ${guest_source_paths}
                    ${GUEST_LIBRARIES}
                    -o ${output_path}
                DEPENDS ${guest_linker_script} guest/start.S guest/runtime.S ${guest_source_paths}
                COMMENT "Compiling and linking RV32 guest ${output_name}.elf"
                VERBATIM
            )
        endif()
        add_custom_target(${target_name} DEPENDS ${output_path})
    endfunction()

    riscv32_add_guest(riscv32-hello hello rv32i SOURCES guest/main.c)
    riscv32_add_guest(riscv32-framebuffer-demo framebuffer-demo rv32i SOURCES guest/framebuffer_demo.c)
    riscv32_add_guest(riscv32-blitter-demo-cpu blitter-demo-cpu rv32i SOURCES guest/blitter_demo.c)
    riscv32_add_guest(riscv32-blitter-demo blitter-demo rv32i SOURCES guest/blitter_demo.c OPTIONS -DUSE_BLITTER=1)
    riscv32_add_guest(riscv32-input-demo input-demo rv32i SOURCES guest/input_demo.c)
    riscv32_add_guest(riscv32-runtime-test runtime-test rv32i SOURCES guest/runtime_test.c)
    if(RISCV_GUEST_CXX_COMPILER)
        riscv32_add_guest(riscv32-cpp-runtime-test cpp-runtime-test rv32i
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            SOURCES guest/cpp_runtime_test.cpp guest/cpp_runtime.cpp guest/heap.cpp
            OPTIONS -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit)

        execute_process(
            COMMAND ${RISCV_GUEST_CXX_COMPILER} -march=rv32i -mabi=ilp32 -print-file-name=libstdc++.a
            OUTPUT_VARIABLE RISCV32_LIBSTDCXX
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(IS_ABSOLUTE "${RISCV32_LIBSTDCXX}" AND EXISTS "${RISCV32_LIBSTDCXX}" AND
           EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/src/engine/image.cpp")
            set(FHEROES2_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/src/engine")
            set(FHEROES2_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/src")
            set(FHEROES2_GAME_DIR "${FHEROES2_SOURCE_DIR}/fheroes2")
            file(GLOB FHEROES2_GAME_INCLUDE_CANDIDATES LIST_DIRECTORIES true "${FHEROES2_GAME_DIR}/*")
            set(FHEROES2_GAME_INCLUDE_DIRS)
            foreach(include_candidate IN LISTS FHEROES2_GAME_INCLUDE_CANDIDATES)
                if(IS_DIRECTORY "${include_candidate}")
                    list(APPEND FHEROES2_GAME_INCLUDE_DIRS "${include_candidate}")
                endif()
            endforeach()
            set(FHEROES2_IMAGE_BENCHMARK_SOURCES
                guest/fheroes2_image_benchmark.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ${FHEROES2_ENGINE_DIR}/image.cpp)
            set(FHEROES2_IMAGE_BENCHMARK_OPTIONS
                -std=c++17
                -fno-builtin
                -fno-rtti
                -fno-threadsafe-statics
                -fno-use-cxa-atexit
                -Wl,--no-warn-rwx-segments)
            set(FHEROES2_IMAGE_BENCHMARK_LIBRARIES
                -Wl,--start-group -lstdc++ -lsupc++ -lm -lc -lgcc -lnosys -Wl,--end-group)
            riscv32_add_guest(riscv32-fheroes2-image-benchmark fheroes2-image-benchmark rv32i
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_IMAGE_BENCHMARK_SOURCES}
                INCLUDE_DIRECTORIES ${FHEROES2_ENGINE_DIR}
                OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS}
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            riscv32_add_guest(riscv32-fheroes2-image-benchmark-blitter fheroes2-image-benchmark-blitter rv32i
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_IMAGE_BENCHMARK_SOURCES}
                INCLUDE_DIRECTORIES ${FHEROES2_ENGINE_DIR}
                OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DUSE_BLITTER_FRAME_COPY=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            riscv32_add_guest(riscv32-fheroes2-image-benchmark-blitter-fill-copy
                fheroes2-image-benchmark-blitter-fill-copy rv32i
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_IMAGE_BENCHMARK_SOURCES}
                INCLUDE_DIRECTORIES ${FHEROES2_ENGINE_DIR}
                OPTIONS
                    ${FHEROES2_IMAGE_BENCHMARK_OPTIONS}
                    -DUSE_BLITTER_FRAME_COPY=1
                    -DUSE_BLITTER_SCREEN_FILL=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            riscv32_add_guest(riscv32-fheroes2-image-benchmark-transform-blitter
                fheroes2-image-benchmark-transform-blitter rv32i
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_IMAGE_BENCHMARK_SOURCES}
                INCLUDE_DIRECTORIES ${FHEROES2_ENGINE_DIR}
                OPTIONS
                    ${FHEROES2_IMAGE_BENCHMARK_OPTIONS}
                    -DUSE_BLITTER_FRAME_COPY=1
                    -DUSE_BLITTER_SCREEN_FILL=1
                    -DUSE_BLITTER_TRANSFORM_COPY=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        else()
            message(STATUS "RISC-V libstdc++ or fheroes2 source not found; the image benchmark target is unavailable")
        endif()
    else()
        message(STATUS "RISC-V C++ compiler not found; the riscv32-cpp-runtime-test target is unavailable")
    endif()
    riscv32_add_guest(riscv32-timer-interrupt-demo timer-interrupt-demo rv32i_zicsr
        SOURCES guest/timer_interrupt_demo.c)
    riscv32_add_guest(riscv32-block-storage-demo block-storage-demo rv32i
        SOURCES guest/block_storage_demo.c ../firmware/block_storage.c)
    riscv32_add_guest(riscv32-block-storage-interrupt-demo block-storage-interrupt-demo rv32i_zicsr
        SOURCES guest/block_storage_interrupt_demo.c ../firmware/block_storage.c)

    set(RISCV32_BLOCK_STORAGE_TEST_IMAGE ${CMAKE_CURRENT_BINARY_DIR}/guest/block-storage-test.img)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/guest)
    file(WRITE ${RISCV32_BLOCK_STORAGE_TEST_IMAGE} "RV32 block storage test sector")

    enable_language(C)
    add_executable(riscv32-fat32-image-builder EXCLUDE_FROM_ALL
        tools/create_fat32_test_image.cpp
        tools/refresh_user_disk.cpp
        ../firmware/fat32.c
    )
    target_include_directories(riscv32-fat32-image-builder PRIVATE ../firmware)
    target_compile_features(riscv32-fat32-image-builder PRIVATE cxx_std_17)
    riscv32_enable_warnings(riscv32-fat32-image-builder)

    set(RISCV32_FAT32_TEST_IMAGE ${CMAKE_CURRENT_BINARY_DIR}/guest/fat32-test.img)
    add_custom_command(
        OUTPUT ${RISCV32_FAT32_TEST_IMAGE}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/guest
        COMMAND $<TARGET_FILE:riscv32-fat32-image-builder> ${RISCV32_FAT32_TEST_IMAGE}
        DEPENDS riscv32-fat32-image-builder tools/create_fat32_test_image.cpp
        VERBATIM
    )
    add_custom_target(riscv32-fat32-test-image DEPENDS ${RISCV32_FAT32_TEST_IMAGE})

    set(RISCV32_HEROES2_AGG_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/local-data/HEROES2.AGG")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/data/HEROES2.AGG")
        set(RISCV32_HEROES2_AGG_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/data/HEROES2.AGG")
    endif()
    set(RISCV32_HEROES2_AGG "${RISCV32_HEROES2_AGG_DEFAULT}" CACHE FILEPATH
        "Path to the user's original HEROES2.AGG for RV32 menu tests")
    set(expansion_default "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/data/HEROES2X.AGG")
        set(expansion_default "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/data/HEROES2X.AGG")
    endif()
    set(RISCV32_HEROES2X_AGG "${expansion_default}" CACHE FILEPATH "Optional HEROES2X.AGG for Price of Loyalty scenarios")
    option(RISCV32_HEROES2_PCM_MUSIC "Convert local DOS music tracks to PCM for the RV32 guest" ON)
    set(RISCV32_FHEROES2_DATA_IMAGE ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-data.img)
    if(EXISTS "${RISCV32_HEROES2_AGG}")
        file(GLOB RISCV32_HEROES2_MENU_MAPS CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.MP2"
            "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.mp2"
            "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.H2C"
            "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.h2c")
        set(RISCV32_HEROES2_EXPANSION_ARGUMENTS)
        if(RISCV32_HEROES2X_AGG)
            if(NOT EXISTS "${RISCV32_HEROES2X_AGG}")
                message(FATAL_ERROR "HEROES2X.AGG not found at ${RISCV32_HEROES2X_AGG}")
            endif()
            list(APPEND RISCV32_HEROES2_EXPANSION_ARGUMENTS --heroes2x-agg "${RISCV32_HEROES2X_AGG}")
            file(GLOB RISCV32_HEROES2_EXPANSION_MAPS CONFIGURE_DEPENDS
                "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.MX2"
                "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.mx2"
                "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.HXC"
                "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/*.hxc")
            list(APPEND RISCV32_HEROES2_MENU_MAPS ${RISCV32_HEROES2_EXPANSION_MAPS})
        endif()
        list(REMOVE_DUPLICATES RISCV32_HEROES2_MENU_MAPS)
        list(SORT RISCV32_HEROES2_MENU_MAPS)
        set(map_list "${CMAKE_CURRENT_BINARY_DIR}/fheroes2-maps.txt")
        list(JOIN RISCV32_HEROES2_MENU_MAPS "\n" map_list_content)
        file(GENERATE OUTPUT "${map_list}" CONTENT "${map_list_content}\n")

        set(music_tracks)
        if(RISCV32_HEROES2_PCM_MUSIC)
            find_program(RISCV32_FFMPEG ffmpeg)
            if(RISCV32_FFMPEG)
                file(GLOB dos_music CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/music/homm2_*.ogg")
                foreach(source_track IN LISTS dos_music)
                    get_filename_component(track_name "${source_track}" NAME_WE)
                    if(NOT track_name MATCHES "^homm2_([0-9][0-9])$")
                        continue()
                    endif()
                    string(REGEX REPLACE "^0" "" dos_track_number "${CMAKE_MATCH_1}")
                    math(EXPR track_number "${dos_track_number} + 1")
                    if(track_number LESS 10)
                        set(track_number "0${track_number}")
                    endif()
                    set(pcm_dir "${CMAKE_CURRENT_BINARY_DIR}/guest/music")
                    set(pcm_track "${pcm_dir}/TRACK${track_number}.PCM")
                    add_custom_command(
                        OUTPUT "${pcm_track}"
                        COMMAND ${CMAKE_COMMAND} -E make_directory "${pcm_dir}"
                        COMMAND "${RISCV32_FFMPEG}" -nostdin -v error -y -i "${source_track}" -vn
                            -ac 1 -ar 8000 -f u8 "${pcm_track}"
                        DEPENDS "${source_track}"
                        VERBATIM
                    )
                    list(APPEND music_tracks "${pcm_track}")
                endforeach()
            endif()
        endif()
        set(music_list "${CMAKE_CURRENT_BINARY_DIR}/fheroes2-music.txt")
        list(JOIN music_tracks "\n" music_list_content)
        file(GENERATE OUTPUT "${music_list}" CONTENT "${music_list_content}\n")
        add_custom_command(
            OUTPUT ${RISCV32_FHEROES2_DATA_IMAGE}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/guest
            COMMAND $<TARGET_FILE:riscv32-fat32-image-builder>
                ${RISCV32_FHEROES2_DATA_IMAGE}
                --heroes2-agg ${RISCV32_HEROES2_AGG}
                ${RISCV32_HEROES2_EXPANSION_ARGUMENTS}
                --map-list "${map_list}"
                --music-list "${music_list}"
            DEPENDS riscv32-fat32-image-builder tools/create_fat32_test_image.cpp ${RISCV32_HEROES2_AGG}
                "${map_list}" ${RISCV32_HEROES2_MENU_MAPS}
                "${music_list}" ${music_tracks}
                ${RISCV32_HEROES2X_AGG}
            VERBATIM
        )
        add_custom_target(riscv32-fheroes2-data-image DEPENDS ${RISCV32_FHEROES2_DATA_IMAGE})

        set(RISCV32_FHEROES2_USER_DATA_IMAGE ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-user-data.img)
        add_custom_command(
            OUTPUT ${RISCV32_FHEROES2_USER_DATA_IMAGE}
            COMMAND ${CMAKE_COMMAND}
                -DSOURCE_IMAGE=${RISCV32_FHEROES2_DATA_IMAGE}
                -DUSER_IMAGE=${RISCV32_FHEROES2_USER_DATA_IMAGE}
                -DIMAGE_BUILDER=$<TARGET_FILE:riscv32-fat32-image-builder>
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/initialize_user_disk.cmake
            DEPENDS ${RISCV32_FHEROES2_DATA_IMAGE} riscv32-fat32-image-builder cmake/initialize_user_disk.cmake
            VERBATIM
        )
        add_custom_target(riscv32-fheroes2-user-data-image DEPENDS ${RISCV32_FHEROES2_USER_DATA_IMAGE})
        message(STATUS "HEROES2.AGG menu test data: ${RISCV32_HEROES2_AGG}")
    else()
        message(STATUS
            "HEROES2.AGG was not found at ${RISCV32_HEROES2_AGG}; "
            "copy it there or set RISCV32_HEROES2_AGG to enable the real menu-asset test")
    endif()

    set(FHEROES2_RV32_PORT_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/cmake/rv32_port.cmake")
    if(TARGET riscv32-fheroes2-data-image AND EXISTS "${FHEROES2_RV32_PORT_MANIFEST}")
        include("${FHEROES2_RV32_PORT_MANIFEST}")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        set(FHEROES2_EMBEDDED_IMAGES "${CMAKE_CURRENT_BINARY_DIR}/guest/rv32_h2d_images.cpp")
        set(FHEROES2_H2D_ARCHIVE "${FHEROES2_RV32_ROOT}/files/data/resurrection.h2d")
        add_custom_command(
            OUTPUT "${FHEROES2_EMBEDDED_IMAGES}"
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_rv32_h2d.py"
                "${FHEROES2_H2D_ARCHIVE}" "${FHEROES2_EMBEDDED_IMAGES}"
            DEPENDS tools/embed_rv32_h2d.py "${FHEROES2_H2D_ARCHIVE}"
            VERBATIM
        )
        riscv32_add_guest(riscv32-fheroes2 fheroes2 rv32i_zicsr
            HOSTED_CXX INCREMENTAL
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                ${FHEROES2_RV32_PORT_SOURCES}
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                "${FHEROES2_RV32_SOURCE_ROOT}/platform/rv32/h2d.cpp"
                "${FHEROES2_EMBEDDED_IMAGES}"
            INCLUDE_DIRECTORIES
                ${FHEROES2_RV32_PORT_INCLUDE_DIRECTORIES}
                ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/guest
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/sdl_stub
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -frtti -DRV32_ENABLE_FILESYSTEM=1 -DFHEROES2_PLATFORM_RV32=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fheroes2 riscv32-fheroes2-user-data-image)

        riscv32_add_guest(riscv32-fheroes2-world-load-test fheroes2-world-load-test rv32i_zicsr
            HOSTED_CXX INCREMENTAL
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                ${FHEROES2_RV32_PORT_SOURCES}
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                "${FHEROES2_RV32_SOURCE_ROOT}/platform/rv32/h2d.cpp"
                "${FHEROES2_EMBEDDED_IMAGES}"
            INCLUDE_DIRECTORIES
                ${FHEROES2_RV32_PORT_INCLUDE_DIRECTORIES}
                ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/guest
                ${CMAKE_CURRENT_SOURCE_DIR}/guest/sdl_stub
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -frtti -DRV32_ENABLE_FILESYSTEM=1 -DFHEROES2_PLATFORM_RV32=1
                -DFHEROES2_RV32_WORLD_LOAD_TEST=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fheroes2-world-load-test riscv32-fheroes2-data-image)
    elseif(NOT EXISTS "${FHEROES2_RV32_PORT_MANIFEST}")
        message(STATUS "fheroes2 RV32 port manifest was not found; riscv32-fheroes2 is unavailable")
    endif()

    riscv32_add_guest(riscv32-fat32-demo fat32-demo rv32i
        SOURCES guest/fat32_demo.c ../firmware/fat32.c ../firmware/block_storage.c)
    add_dependencies(riscv32-fat32-demo riscv32-fat32-test-image)
    riscv32_add_guest(riscv32-fat32-pio-demo fat32-pio-demo rv32i
        SOURCES guest/fat32_demo.c ../firmware/fat32.c ../firmware/block_storage.c
        OPTIONS -DBLOCK_STORAGE_USE_PIO=1)
    add_dependencies(riscv32-fat32-pio-demo riscv32-fat32-test-image)

    if(DEFINED FHEROES2_IMAGE_BENCHMARK_OPTIONS)
        riscv32_add_guest(riscv32-fat32-write-demo fat32-write-demo rv32i
            HOSTED_CXX
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                guest/fat32_write_demo.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
            INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/guest
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fat32-write-demo riscv32-fat32-test-image)
    endif()

    if(DEFINED FHEROES2_ENGINE_DIR)
        riscv32_add_guest(riscv32-fheroes2-agg-file-test fheroes2-agg-file-test rv32i
            HOSTED_CXX
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                guest/fheroes2_agg_file_test.cpp
                guest/fheroes2_dir_rv32.cpp
                guest/fheroes2_system_rv32.cpp
                guest/fheroes2_logging_stubs.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                ${FHEROES2_ENGINE_DIR}/agg_file.cpp
                ${FHEROES2_ENGINE_DIR}/serialize.cpp
            INCLUDE_DIRECTORIES ${FHEROES2_ENGINE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/guest
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fheroes2-agg-file-test riscv32-fat32-test-image)

        riscv32_add_guest(riscv32-fheroes2-resource-init-test fheroes2-resource-init-test rv32i
            HOSTED_CXX
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                guest/fheroes2_resource_init_test.cpp
                guest/fheroes2_dir_rv32.cpp
                guest/fheroes2_system_rv32.cpp
                guest/fheroes2_logging_stubs.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                ${FHEROES2_ENGINE_DIR}/agg_file.cpp
                ${FHEROES2_ENGINE_DIR}/serialize.cpp
                ${FHEROES2_ENGINE_DIR}/tools.cpp
                ${FHEROES2_GAME_DIR}/agg/agg.cpp
                ${FHEROES2_GAME_DIR}/maps/maps_fileinfo.cpp
                ${FHEROES2_GAME_DIR}/kingdom/color.cpp
                ${FHEROES2_GAME_DIR}/system/players.cpp
                ${FHEROES2_GAME_DIR}/system/settings.cpp
            INCLUDE_DIRECTORIES
                ${FHEROES2_ENGINE_DIR}
                ${FHEROES2_GAME_INCLUDE_DIRS}
                ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/guest
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fheroes2-resource-init-test riscv32-fat32-test-image)

        riscv32_add_guest(riscv32-fheroes2-menu-assets-test fheroes2-menu-assets-test rv32i
            HOSTED_CXX
            COMPILER ${RISCV_GUEST_CXX_COMPILER}
            LINKER_SCRIPT guest/ram_linker.ld
            SOURCES
                guest/fheroes2_menu_assets_test.cpp
                guest/fheroes2_dir_rv32.cpp
                guest/fheroes2_system_rv32.cpp
                guest/fheroes2_logging_stubs.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                ${FHEROES2_ENGINE_DIR}/agg_file.cpp
                ${FHEROES2_ENGINE_DIR}/serialize.cpp
                ${FHEROES2_ENGINE_DIR}/tools.cpp
                ${FHEROES2_GAME_DIR}/agg/agg.cpp
                ${FHEROES2_GAME_DIR}/maps/maps_fileinfo.cpp
                ${FHEROES2_GAME_DIR}/kingdom/color.cpp
                ${FHEROES2_GAME_DIR}/system/players.cpp
                ${FHEROES2_GAME_DIR}/system/settings.cpp
            INCLUDE_DIRECTORIES
                ${FHEROES2_ENGINE_DIR}
                ${FHEROES2_GAME_INCLUDE_DIRS}
                ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/guest
            OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1
            LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
        add_dependencies(riscv32-fheroes2-menu-assets-test riscv32-fat32-test-image)
        if(TARGET riscv32-fheroes2-data-image)
            add_dependencies(riscv32-fheroes2-menu-assets-test riscv32-fheroes2-data-image)

            set(FHEROES2_MENU_RENDER_SOURCES
                guest/fheroes2_menu_render_test.cpp
                guest/fheroes2_dir_rv32.cpp
                guest/fheroes2_system_rv32.cpp
                guest/fheroes2_logging_stubs.cpp
                guest/cpp_runtime.cpp
                guest/heap.cpp
                guest/newlib_stubs.cpp
                ../firmware/filesystem.c
                ../firmware/fat32.c
                ../firmware/block_storage.c
                ${FHEROES2_ENGINE_DIR}/agg_file.cpp
                ${FHEROES2_ENGINE_DIR}/image.cpp
                ${FHEROES2_ENGINE_DIR}/image_palette.cpp
                ${FHEROES2_ENGINE_DIR}/image_tool.cpp
                ${FHEROES2_ENGINE_DIR}/serialize.cpp
                ${FHEROES2_ENGINE_DIR}/tools.cpp
                ${FHEROES2_GAME_DIR}/agg/agg.cpp
                ${FHEROES2_GAME_DIR}/maps/maps_fileinfo.cpp
                ${FHEROES2_GAME_DIR}/kingdom/color.cpp
                ${FHEROES2_GAME_DIR}/system/players.cpp
                ${FHEROES2_GAME_DIR}/system/settings.cpp)

            riscv32_add_guest(riscv32-fheroes2-menu-render-test fheroes2-menu-render-test rv32i_zicsr
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_MENU_RENDER_SOURCES}
                INCLUDE_DIRECTORIES
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest/sdl_stub
                    ${FHEROES2_ENGINE_DIR}
                    ${FHEROES2_GAME_INCLUDE_DIRS}
                    ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest
                OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            add_dependencies(riscv32-fheroes2-menu-render-test riscv32-fheroes2-data-image)

            riscv32_add_guest(riscv32-fheroes2-new-game-screen-test fheroes2-new-game-screen-test rv32i_zicsr
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_MENU_RENDER_SOURCES}
                INCLUDE_DIRECTORIES
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest/sdl_stub
                    ${FHEROES2_ENGINE_DIR}
                    ${FHEROES2_GAME_INCLUDE_DIRS}
                    ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest
                OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1 -DRV32_AUTO_OPEN_NEW_GAME_SCREEN=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            add_dependencies(riscv32-fheroes2-new-game-screen-test riscv32-fheroes2-data-image)

            riscv32_add_guest(riscv32-fheroes2-scenario-screen-test fheroes2-scenario-screen-test rv32i_zicsr
                HOSTED_CXX
                COMPILER ${RISCV_GUEST_CXX_COMPILER}
                LINKER_SCRIPT guest/ram_linker.ld
                SOURCES ${FHEROES2_MENU_RENDER_SOURCES}
                INCLUDE_DIRECTORIES
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest/sdl_stub
                    ${FHEROES2_ENGINE_DIR}
                    ${FHEROES2_GAME_INCLUDE_DIRS}
                    ${RISCV32_GUEST_TOOLCHAIN_ROOT}/include
                    ${CMAKE_CURRENT_SOURCE_DIR}/guest
                OPTIONS ${FHEROES2_IMAGE_BENCHMARK_OPTIONS} -DRV32_ENABLE_FILESYSTEM=1 -DRV32_AUTO_OPEN_SCENARIO_SCREEN=1
                LIBRARIES ${FHEROES2_IMAGE_BENCHMARK_LIBRARIES})
            add_dependencies(riscv32-fheroes2-scenario-screen-test riscv32-fheroes2-data-image)
        endif()
    endif()

    # This target is deliberately separate from the RV32I baseline. Its ELF
    # requires the emulator's explicit --enable-m option.
    riscv32_add_guest(riscv32-framebuffer-demo-m framebuffer-demo-m rv32im SOURCES guest/framebuffer_demo.c)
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
            riscv32-block-storage-demo riscv32-block-storage-interrupt-demo riscv32-fat32-demo
            riscv32-fat32-pio-demo)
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
        add_test(
            NAME riscv32-block-storage-interrupt-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/block-storage-interrupt-demo.elf
                --disk ${RISCV32_BLOCK_STORAGE_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-block-storage-interrupt-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "Block storage interrupt OK"
            TIMEOUT 5
        )
        add_test(
            NAME riscv32-fat32-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fat32-demo.elf
                --disk ${RISCV32_FAT32_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-fat32-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "FAT32 directory, LFN, path and range read OK"
            TIMEOUT 5
        )
        add_test(
            NAME riscv32-fat32-pio-demo
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fat32-pio-demo.elf
                --disk ${RISCV32_FAT32_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-fat32-pio-demo PROPERTIES
            PASS_REGULAR_EXPRESSION "FAT32 directory, LFN, path and range read OK"
            TIMEOUT 5
        )
    endif()

    if(TARGET riscv32-cpp-runtime-test)
        add_dependencies(riscv32-tests riscv32-cpp-runtime-test)
        add_test(
            NAME riscv32-cpp-runtime-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/cpp-runtime-test.elf
                --mhz unlimited
                --max-instructions 1000000
                --stats
        )
        set_tests_properties(riscv32-cpp-runtime-test PROPERTIES
            PASS_REGULAR_EXPRESSION "RV32I C\\+\\+ runtime OK"
            TIMEOUT 5
        )
    endif()

    if(TARGET riscv32-fheroes2-agg-file-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-agg-file-test)
        add_test(
            NAME riscv32-fheroes2-agg-file-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-agg-file-test.elf
                --disk ${RISCV32_FAT32_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 20000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-agg-file-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 AGG FAT32 read OK"
            TIMEOUT 15
        )
    endif()

    if(TARGET riscv32-fheroes2-resource-init-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-resource-init-test)
        add_test(
            NAME riscv32-fheroes2-resource-init-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-resource-init-test.elf
                --disk ${RISCV32_FAT32_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 30000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-resource-init-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 Settings and AGG initialization OK"
            TIMEOUT 20
        )
    endif()

    if(TARGET riscv32-fheroes2)
        add_dependencies(riscv32-tests riscv32-fheroes2)
        add_test(
            NAME riscv32-fheroes2-original-main-menu
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz unlimited
                --max-instructions 100000000
                --stats
                --framebuffer-dump ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-original-main-menu.ppm
        )
        set_tests_properties(riscv32-fheroes2-original-main-menu PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 RV32 original main menu ready"
            TIMEOUT 30
        )
        if("${CMAKE_CURRENT_BINARY_DIR}/guest/music/TRACK42.PCM" IN_LIST music_tracks)
            set_tests_properties(riscv32-fheroes2-original-main-menu PROPERTIES
                PASS_REGULAR_EXPRESSION "fheroes2 RV32 original main menu ready.*Music samples queued +[1-9][0-9]*")
        endif()
        add_test(
            NAME riscv32-fheroes2-battle-only-replay
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 50 --turbo --max-instructions 1600000000 --stats
                --input-replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-battle-only.replay
        )
        set_tests_properties(riscv32-fheroes2-battle-only-replay PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 RV32 Battle Only completed.*Menu flow closed.*Sound samples queued +[1-9][0-9]*"
            TIMEOUT 160
        )
        add_test(
            NAME riscv32-fheroes2-menu-extras-replay
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 50 --turbo --max-instructions 1900000000
                --input-replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-menu-extras.replay
        )
        set_tests_properties(riscv32-fheroes2-menu-extras-replay PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 RV32 Credits closed.*fheroes2 RV32 High Scores closed.*Menu flow closed"
            TIMEOUT 160
        )
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/CAMPG01.H2C")
            add_test(
                NAME riscv32-fheroes2-campaign-replay
                COMMAND riscv32-emulator ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                    --disk ${RISCV32_FHEROES2_DATA_IMAGE} --mhz 50 --turbo --max-instructions 1400000000
                    --input-replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-campaign.replay
            )
            set_tests_properties(riscv32-fheroes2-campaign-replay PROPERTIES
                PASS_REGULAR_EXPRESSION "RV32 campaign map CAMPG01[.]H2C.*Menu flow closed" TIMEOUT 160)
        endif()
        if(RISCV32_HEROES2X_AGG AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/CAMP1_01.HXC")
            add_test(
                NAME riscv32-fheroes2-campaign-selectors
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_campaign_selectors.py"
                    $<TARGET_FILE:riscv32-emulator> "${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf"
                    "${RISCV32_FHEROES2_DATA_IMAGE}"
            )
            set_tests_properties(riscv32-fheroes2-campaign-selectors PROPERTIES TIMEOUT 150)
            add_test(
                NAME riscv32-fheroes2-expansion-campaign-replay
                COMMAND riscv32-emulator ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                    --disk ${RISCV32_FHEROES2_DATA_IMAGE} --mhz 50 --turbo --max-instructions 1500000000
                    --input-replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-expansion-campaign.replay
            )
            set_tests_properties(riscv32-fheroes2-expansion-campaign-replay PROPERTIES
                PASS_REGULAR_EXPRESSION "RV32 campaign map CAMP1_01[.]HXC.*Menu flow closed" TIMEOUT 160)
        endif()
        if(RISCV32_HEROES2_MENU_MAPS)
            add_test(
                NAME riscv32-fheroes2-hotseat-replay
                COMMAND riscv32-emulator ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                    --disk ${RISCV32_FHEROES2_DATA_IMAGE} --mhz 50 --turbo --max-instructions 2400000000
                    --input-replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-hotseat.replay
            )
            set_tests_properties(riscv32-fheroes2-hotseat-replay PROPERTIES
                PASS_REGULAR_EXPRESSION "RV32 Hot Seat player [A-Za-z]+, day 1.*RV32 Hot Seat player [A-Za-z]+, day 1.*Menu flow closed" TIMEOUT 200)
        endif()
        set(FHEROES2_REPLAY_MAP "${CMAKE_CURRENT_SOURCE_DIR}/../fheroes2/maps/PANDAMON.MP2")
        if(EXISTS "${FHEROES2_REPLAY_MAP}")
            add_test(
                NAME riscv32-fheroes2-save-replay
                COMMAND ${CMAKE_COMMAND}
                    -DIMAGE_BUILDER=$<TARGET_FILE:riscv32-fat32-image-builder>
                    -DEMULATOR=$<TARGET_FILE:riscv32-emulator>
                    -DGUEST=${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2.elf
                    -DWORK_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/guest
                    -DHEROES2_AGG=${RISCV32_HEROES2_AGG}
                    -DMAP=${FHEROES2_REPLAY_MAP}
                    -DBASE_IMAGE=${RISCV32_FHEROES2_DATA_IMAGE}
                    -DSAVE_REPLAY=${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-save.replay
                    -DLOAD_REPLAY=${CMAKE_CURRENT_SOURCE_DIR}/tests/fheroes2-reload.replay
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_fheroes2_save_replay.cmake
            )
            set_tests_properties(riscv32-fheroes2-save-replay PROPERTIES TIMEOUT 300)
        endif()
    endif()

    if(TARGET riscv32-fheroes2-world-load-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-world-load-test)
        add_test(
            NAME riscv32-fheroes2-world-load-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-world-load-test.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 50
                --turbo
                --max-instructions 5000000000
                --stats
                --framebuffer-dump ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-rendered-siege.ppm
        )
        set_tests_properties(riscv32-fheroes2-world-load-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 original neutral battle OK.*fheroes2 turn rollover OK.*fheroes2 rendered field battle OK.*fheroes2 rendered siege battle OK.*fheroes2 RV32 save and reload OK.*fheroes2 weekly growth and monthly rollover OK"
            FAIL_REGULAR_EXPRESSION "fheroes2 RV32 bootstrap failed|Instruction limit reached|Emulator fault"
            TIMEOUT 300
        )
    endif()

    if(TARGET riscv32-fat32-write-demo)
        add_dependencies(riscv32-tests riscv32-fat32-write-demo)
        add_test(
            NAME riscv32-fat32-write-demo
            COMMAND ${CMAKE_COMMAND}
                -DEMULATOR=$<TARGET_FILE:riscv32-emulator>
                -DELF=${CMAKE_CURRENT_BINARY_DIR}/guest/fat32-write-demo.elf
                -DSOURCE_IMAGE=${RISCV32_FAT32_TEST_IMAGE}
                -DWORK_IMAGE=${CMAKE_CURRENT_BINARY_DIR}/guest/fat32-write-ctest.img
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_fat32_write_test.cmake
        )
        set_tests_properties(riscv32-fat32-write-demo PROPERTIES TIMEOUT 30)
    endif()

    if(TARGET riscv32-fheroes2-menu-assets-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-menu-assets-test)
        add_test(
            NAME riscv32-fheroes2-menu-assets-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-menu-assets-test.elf
                --disk ${RISCV32_FAT32_TEST_IMAGE}
                --mhz unlimited
                --max-instructions 30000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-menu-assets-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 menu AGG resources OK"
            TIMEOUT 20
        )

        if(TARGET riscv32-fheroes2-data-image)
            add_test(
                NAME riscv32-fheroes2-real-menu-assets-test
                COMMAND riscv32-emulator
                    ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-menu-assets-test.elf
                    --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                    --mhz unlimited
                    --max-instructions 100000000
                    --stats
            )
            set_tests_properties(riscv32-fheroes2-real-menu-assets-test PROPERTIES
                PASS_REGULAR_EXPRESSION "fheroes2 menu AGG resources OK"
                TIMEOUT 30
            )
        endif()
    endif()

    if(TARGET riscv32-fheroes2-menu-render-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-menu-render-test)
        add_test(
            NAME riscv32-fheroes2-menu-render-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-menu-render-test.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 10
                --turbo
                --max-frames 41
                --max-instructions 200000000
                --stats
                --framebuffer-dump ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-menu.ppm
        )
        set_tests_properties(riscv32-fheroes2-menu-render-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 animated main menu ready"
            TIMEOUT 60
        )
    endif()

    if(TARGET riscv32-fheroes2-new-game-screen-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-new-game-screen-test)
        add_test(
            NAME riscv32-fheroes2-new-game-screen-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-new-game-screen-test.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 10
                --turbo
                --max-frames 4
                --max-instructions 500000000
                --stats
                --framebuffer-dump ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-new-game-menu.ppm
        )
        set_tests_properties(riscv32-fheroes2-new-game-screen-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 new game menu ready"
            TIMEOUT 120
        )
    endif()

    if(TARGET riscv32-fheroes2-scenario-screen-test)
        add_dependencies(riscv32-tests riscv32-fheroes2-scenario-screen-test)
        add_test(
            NAME riscv32-fheroes2-scenario-screen-test
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-scenario-screen-test.elf
                --disk ${RISCV32_FHEROES2_DATA_IMAGE}
                --mhz 10
                --turbo
                --max-frames 6
                --max-instructions 900000000
                --stats
                --framebuffer-dump ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-scenario-setup.ppm
        )
        set_tests_properties(riscv32-fheroes2-scenario-screen-test PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 scenario setup ready"
            TIMEOUT 180
        )
    endif()

    if(TARGET riscv32-fheroes2-image-benchmark)
        add_dependencies(riscv32-tests
            riscv32-fheroes2-image-benchmark
            riscv32-fheroes2-image-benchmark-blitter
            riscv32-fheroes2-image-benchmark-blitter-fill-copy
            riscv32-fheroes2-image-benchmark-transform-blitter)
        add_test(
            NAME riscv32-fheroes2-image-benchmark
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-image-benchmark.elf
                --mhz unlimited
                --max-instructions 200000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-image-benchmark PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 image benchmark CPU OK"
            TIMEOUT 30
        )
        add_test(
            NAME riscv32-fheroes2-image-benchmark-blitter
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-image-benchmark-blitter.elf
                --mhz unlimited
                --max-instructions 200000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-image-benchmark-blitter PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 image benchmark blitter OK"
            TIMEOUT 30
        )
        add_test(
            NAME riscv32-fheroes2-image-benchmark-blitter-fill-copy
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-image-benchmark-blitter-fill-copy.elf
                --mhz unlimited
                --max-instructions 200000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-image-benchmark-blitter-fill-copy PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 image benchmark blitter fill and copy OK"
            TIMEOUT 30
        )
        add_test(
            NAME riscv32-fheroes2-image-benchmark-transform-blitter
            COMMAND riscv32-emulator
                ${CMAKE_CURRENT_BINARY_DIR}/guest/fheroes2-image-benchmark-transform-blitter.elf
                --mhz unlimited
                --max-instructions 200000000
                --stats
        )
        set_tests_properties(riscv32-fheroes2-image-benchmark-transform-blitter PROPERTIES
            PASS_REGULAR_EXPRESSION "fheroes2 image benchmark transform blitter OK"
            TIMEOUT 30
        )
    endif()
endif()

find_program(CLANG_FORMAT_EXECUTABLE NAMES clang-format)
if(CLANG_FORMAT_EXECUTABLE)
    set(RISCV32_FORMAT_FILES
        include/riscv32/elf_loader.h
        include/riscv32/function_profiler.h
        include/riscv32/display_window.h
        include/riscv32/machine.h
        src/display_window.cpp
        src/elf_loader.cpp
        src/function_profiler.cpp
        src/machine.cpp
        src/main.cpp
        tests/test_main.cpp
        guest/main.c
        guest/framebuffer_demo.c
        guest/blitter_demo.c
        guest/input_demo.c
        guest/runtime_test.c
        guest/cpp_runtime_test.cpp
        guest/cpp_runtime.cpp
        guest/heap.cpp
        guest/fheroes2_image_benchmark.cpp
        guest/fheroes2_agg_file_test.cpp
        guest/fheroes2_dir_rv32.cpp
        guest/fheroes2_system_rv32.cpp
        guest/fheroes2_resource_init_test.cpp
        guest/fheroes2_logging_stubs.cpp
        guest/newlib_stubs.cpp
        guest/timer_interrupt_demo.c
        guest/block_storage_demo.c
        guest/block_storage_interrupt_demo.c
        ../firmware/block_storage.h
        ../firmware/block_storage.c
        ../firmware/fat32.h
        ../firmware/fat32.c
        guest/fat32_demo.c
        guest/endian.h
        ../firmware/filesystem.h
        ../firmware/filesystem.c
        tools/create_fat32_test_image.cpp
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
