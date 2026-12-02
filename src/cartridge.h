#ifndef CARTRIDGE_H
#define CARTRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *rom;
    size_t   rom_size;

    uint8_t *ram;
    size_t   ram_size;

    char     title[17];
    uint8_t  cgb_flag;
    uint8_t  cart_type;
    uint8_t  rom_size_code;
    uint8_t  ram_size_code;
    uint8_t  header_checksum;

    /* MBC1 state */
    bool     ram_enabled;
    uint8_t  rom_bank_low;
    uint8_t  ram_or_rom_high;
    uint8_t  banking_mode;
} Cartridge;

bool    cartridge_load(Cartridge *cart, const char *path);
bool    cartridge_load_buffer(Cartridge *cart, const uint8_t *data, size_t size);
void    cartridge_unload(Cartridge *cart);

uint8_t cartridge_read(const Cartridge *cart, uint16_t addr);
void    cartridge_write(Cartridge *cart, uint16_t addr, uint8_t val);

#endif
