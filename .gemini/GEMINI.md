# Project Context: Cycle-Accurate Game Boy (DMG / CGB) Emulator

## 1. Project Overview & Tech Stack
- **Goal:** Build a cross-platform, cycle-accurate Game Boy (DMG) emulator from scratch in C11, architected for future Game Boy Color (CGB) and Game Boy Advance (GBA) extensions.
- **Language:** Strict C11 (`-Wall -Wextra -Wpedantic`), zero compiler-specific extensions (`__attribute__`, `#pragma pack`), portable across GCC/Clang (Arch Linux, FreeBSD) and MSVC (Windows).
- **Graphics/Audio/Input:** SDL2.
- **Build System:** CMake (`CMakeLists.txt`).
- **Repository:** `pitelpan/gbemu` (`main` branch).

## 2. Architectural Rules & Standards
1. **Complete Code Only (No Placeholders):**
   - Never write `// TODO`, `...`, or partial snippets when providing source files. Always provide complete, compilable `.h` and `.c` files.
2. **M-Cycle Synchronization (Cycle Accuracy):**
   - Do not execute whole instructions atomically before updating peripherals. Every memory read/write and internal CPU delay cycle must advance the system clock by **1 M-cycle (4 T-cycles)** so Timers, Interrupts, DMA, and PPU stay tightly synchronized mid-instruction.
3. **CGB-Ready Memory Layout:**
   - Structure VRAM (`uint8_t vram[2][0x2000]`) and WRAM (`uint8_t wram[8][0x1000]`) as multi-dimensional banked arrays from day one so CGB support requires no structural refactoring.
4. **Strict Typedefs & Endianness Safety:**
   - Use fixed-width integer types from `<stdint.h>` (`uint8_t`, `uint16_t`, `uint32_t`, `int8_t`, `int16_t`).
   - Never rely on bitfield memory layout or host endianness for register pairs (`AF`, `BC`, `DE`, `HL`) or hardware structures. Use explicit masking/shifting or portable helper functions.
5. **Hardware Accuracy (Pan Docs):**
   - Respect documented Sharp LR35902 hardware quirks: `HALT` bug, `EI` delayed enable by 1 instruction, `F` register lower nibble always zeroed (`& 0xF0`), OAM DMA blocking, and STAT interrupt blocking.

## 3. Current Codebase Structure
- `CMakeLists.txt` — CMake build configuration linking SDL2.
- `src/main.c` — Entry point, CLI ROM argument handling, SDL2 window/renderer loop.
- `src/cartridge.h` / `src/cartridge.c` — ROM binary loader and header parser (`0x0100`–`0x014F`).

## 4. Development Roadmap
- **Phase 1:** Memory Map (`mmu.h`/`mmu.c` with Serial port `0xFF01`/`0xFF02` console output for Blargg tests) + Sharp LR35902 CPU core (`cpu.h`/`cpu.c`, all 256 base + 256 `0xCB` opcodes) + Timers & Interrupts -> Pass Blargg `cpu_instrs.gb` & `instr_timing.gb`.
- **Phase 2:** PPU (Background, Window, Sprites, 160x144 RGBA framebuffer), Joypad (`0xFF00`), and MBC1/MBC2/MBC3/MBC5 + `.sav` battery persistence.
- **Phase 3:** Pixel FIFO PPU accuracy (`dmg-acid2`), APU 4-channel audio synthesis, and Mooneye Test Suite verification.
- **Phase 4:** CGB extensions (`cgb-acid2`), save states, and debug tooling.

## 5. Response & Workflow Conventions
- Be direct, objective, and concise. Skip unnecessary boilerplate or filler text.
- Whenever modifying or adding `.c` files, explicitly note any required updates to `CMakeLists.txt`.
- Provide concrete verification steps (compile command, expected console output, or target test ROM) for every milestone.
