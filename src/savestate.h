#ifndef SAVESTATE_H
#define SAVESTATE_H

#include <stdbool.h>
#include "apu.h"
#include "cartridge.h"
#include "cpu.h"
#include "joypad.h"
#include "mmu.h"
#include "ppu.h"

void savestate_build_path(const Cartridge *cart, int slot, char *out_path, size_t out_size);

bool savestate_save(const char *path,
                    const CPU *cpu,
                    const MMU *mmu,
                    const PPU *ppu,
                    const APU *apu,
                    const Joypad *joypad,
                    const Cartridge *cart);

bool savestate_load(const char *path,
                    CPU *cpu,
                    MMU *mmu,
                    PPU *ppu,
                    APU *apu,
                    Joypad *joypad,
                    Cartridge *cart);

#endif