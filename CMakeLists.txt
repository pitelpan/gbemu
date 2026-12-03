cmake_minimum_required(VERSION 3.16)
project(gbemu C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(SDL2 REQUIRED)

add_executable(gbemu
    src/main.c
    src/cartridge.c
    src/mbc.c
    src/mmu.c
    src/cpu.c
    src/ppu.c
    src/apu.c
    src/joypad.c
    src/gui.c
    src/savestate.c
)

target_include_directories(gbemu PRIVATE ${SDL2_INCLUDE_DIRS})
target_link_libraries(gbemu PRIVATE ${SDL2_LIBRARIES})