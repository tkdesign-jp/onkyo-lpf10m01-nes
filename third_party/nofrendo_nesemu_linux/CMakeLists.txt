# === NES Emulator Project (CMake) ===
cmake_minimum_required(VERSION 3.10)
project(nesemu C)

# === 构建输出路径 ===
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/obj)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/obj)

# === 编译选项 ===
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wno-unused-function -Wno-unused-variable -DNO_MEM_DEBUG -g")

# === 自动收集源文件 ===
file(GLOB_RECURSE CORE_SRCS
    core/*.c
)
list(FILTER CORE_SRCS EXCLUDE REGEX "core/memguard\\.c")

file(GLOB_RECURSE PLATFORM_SRCS platform/*.c)
set(MAIN_SRCS main.c)

add_executable(nesemu
    ${CORE_SRCS}
    ${PLATFORM_SRCS}
    ${MAIN_SRCS}
)

# === 链接库 ===
target_link_libraries(nesemu pthread m dl)

# === 包含路径 ===
target_include_directories(nesemu PRIVATE
    ${CMAKE_SOURCE_DIR}/core
    ${CMAKE_SOURCE_DIR}/core/cpu
    ${CMAKE_SOURCE_DIR}/core/libsnss
    ${CMAKE_SOURCE_DIR}/core/mappers
    ${CMAKE_SOURCE_DIR}/core/nes
    ${CMAKE_SOURCE_DIR}/core/sndhrdw
    ${CMAKE_SOURCE_DIR}/platform
)

# === 打印编译信息（可选）===
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Target Binary: ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/nesemu")
