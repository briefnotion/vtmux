cmake_minimum_required(VERSION 3.16)
project(vtmux LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vtscreen/vtscreen.h")
    message(FATAL_ERROR "vtscreen is a git submodule and is missing; run:\n    git submodule update --init")
endif()

find_package(Threads REQUIRED)

# Strict: every warning is an error (as in vtweather). -DVTMUX_STRICT=OFF lets a build finish with warnings.
option(VTMUX_STRICT "Treat every compiler warning as an error" ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra)
    if(VTMUX_STRICT)
        add_compile_options(-Werror)
    endif()
endif()
if(MSVC)
    add_compile_options(/utf-8 /W3 /EHsc)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
    if(VTMUX_STRICT)
        add_compile_options(/WX)
    endif()
endif()

# The pseudo-terminal: forkpty (in libutil) on Unix; on Windows a pseudo console (ConPTY), which needs nothing more.
if(WIN32)
    set(VTMUX_PTY_LIBS "")
else()
    set(VTMUX_PTY_LIBS util)
endif()

set(VTMUX_SOURCES src/vtparser.cpp src/emulator.cpp src/width.cpp src/keys.cpp src/render.cpp src/transition.cpp
    src/session.cpp src/app.cpp)

add_executable(vtmux src/main.cpp ${VTMUX_SOURCES})
target_include_directories(vtmux PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/src")
# vtpen (a second submodule) lets vtmux ask the real terminal what it can do (Sixel, the size of a cell). Without it vtmux works as before.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vtpen/include/vtpen_probe_posix.h")
    target_include_directories(vtmux PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vtpen/include")
else()
    message(STATUS "vtpen is missing: vtmux will not ask the terminal what it can do (git submodule update --init)")
endif()
target_link_libraries(vtmux PRIVATE Threads::Threads ${VTMUX_PTY_LIBS})

# vtview: look at pictures in a terminal that can show Sixel, with zoom and pan. It is built and installed with vtmux (build/m, build/install).
# It needs the vtpen submodule (the terminal probe) and a Unix terminal, so it is left out on Windows and when vtpen is missing.
# "vtmux_all" is what build/m builds: vtmux, and vtview when it can be.
add_custom_target(vtmux_all DEPENDS vtmux)
if(NOT WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vtpen/include/vtpen_probe_posix.h")
    add_executable(vtview tools/vtview.cpp)
    target_include_directories(vtview PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/vtpen/include")
    target_include_directories(vtview SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tools")   # stb_image.h (not ours: its warnings are not our errors)
    add_dependencies(vtmux_all vtview)
endif()

# Tests: every tests/*_tests.cpp names the sources it needs on a line "// sources: ../src/a.cpp ../src/b.cpp".
# (tests/run_tests.sh builds the same files with the sanitizers.)
option(VTMUX_TESTS "Build the test programs" ON)
if(VTMUX_TESTS)
    enable_testing()
    file(GLOB VTMUX_TEST_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*_tests.cpp")
    # The session tests drive real programs: Unix ones (sh, stty ...) in session_tests, Windows ones (cmd) in session_win_tests.
    if(WIN32)
        list(FILTER VTMUX_TEST_FILES EXCLUDE REGEX "/session_tests\\.cpp$")
    else()
        list(FILTER VTMUX_TEST_FILES EXCLUDE REGEX "/session_win_tests\\.cpp$")
    endif()
    foreach(test_file ${VTMUX_TEST_FILES})
        get_filename_component(test_name ${test_file} NAME_WE)
        file(STRINGS ${test_file} sources_line REGEX "^// sources:" LIMIT_COUNT 1)
        set(test_sources ${test_file})
        if(sources_line)
            string(REGEX REPLACE "^// sources:[ ]*" "" sources_text "${sources_line}")
            separate_arguments(sources_list UNIX_COMMAND "${sources_text}")
            foreach(s ${sources_list})
                get_filename_component(abs "${CMAKE_CURRENT_SOURCE_DIR}/tests/${s}" ABSOLUTE)
                list(APPEND test_sources ${abs})
            endforeach()
        endif()
        add_executable(${test_name} ${test_sources})
        target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/tests")
        target_link_libraries(${test_name} PRIVATE Threads::Threads ${VTMUX_PTY_LIBS})
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()
endif()
