#include "cartridge.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t decode_ram_size(uint8_t code) {
    switch (code) {
        case 0x02: return 0x2000u;  /* 8 KB */
        case 0x03: return 0x8000u;  /* 32 KB (4 x 8 KB) */
        case 0x04: return 0x20000u; /* 128 KB (16 x 8 KB) */
        case 0x05: return 0x10000u; /* 64 KB (8 x 8 KB) */
        default:   return 0u;
    }
}

static bool is_mbc1(uint8_t cart_type) {
    return cart_type == 0x01u || cart_type == 0x02u || cart_type == 0x03u;
}

static uint32_t rom_bank_count(const Cartridge *cart) {
    uint32_t count = (uint32_t)(cart->rom_size / 0x4000u);
    return count > 0u ? count : 1u;
}

static void parse_header(Cartridge *cart) {
    if (cart->rom_size < 0x0150u) {
        return;
    }

    memcpy(cart->title, &cart->rom[0x0134], 16u);
    cart->title[16] = '\0';

    cart->cgb_flag        = cart->rom[0x0143];
    cart->cart_type       = cart->rom[0x0147];
    cart->rom_size_code   = cart->rom[0x0148];
    cart->ram_size_code   = cart->rom[0x0149];
    cart->header_checksum = cart->rom[0x014D];
}

static bool init_cartridge_storage(Cartridge *cart, const uint8_t *data, size_t size) {
    memset(cart, 0, sizeof(Cartridge));

    if (!data || size == 0u) {
        return false;
    }

    cart->rom = (uint8_t *)malloc(size);
    if (!cart->rom) {
        return false;
    }

    memcpy(cart->rom, data, size);
    cart->rom_size = size;
    cart->rom_bank_low = 1u;

    parse_header(cart);

    cart->ram_size = decode_ram_size(cart->ram_size_code);
    if (cart->ram_size > 0u) {
        cart->ram = (uint8_t *)calloc(1u, cart->ram_size);
        if (!cart->ram) {
            free(cart->rom);
            cart->rom = NULL;
            cart->rom_size = 0u;
            return false;
        }
    }

    return true;
}

bool cartridge_load(Cartridge *cart, const char *path) {
    if (!cart || !path) {
        return false;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }

    long file_len = ftell(fp);
    if (file_len <= 0) {
        fclose(fp);
        return false;
    }
    rewind(fp);

    size_t size = (size_t)file_len;
    uint8_t *buf = (uint8_t *)malloc(size);
    if (!buf) {
        fclose(fp);
        return false;
    }

    size_t read_bytes = fread(buf, 1u, size, fp);
    fclose(fp);

    if (read_bytes != size) {
        free(buf);
        return false;
    }

    bool ok = init_cartridge_storage(cart, buf, size);
    free(buf);
    return ok;
}

bool cartridge_load_buffer(Cartridge *cart, const uint8_t *data, size_t size) {
    if (!cart) {
        return false;
    }
    return init_cartridge_storage(cart, data, size);
}

void cartridge_unload(Cartridge *cart) {
    if (!cart) {
        return;
    }
    free(cart->rom);
    free(cart->ram);
    memset(cart, 0, sizeof(Cartridge));
}

uint8_t cartridge_read(const Cartridge *cart, uint16_t addr) {
    if (!cart || !cart->rom || cart->rom_size == 0u) {
        return 0xFFu;
    }

    if (addr < 0x4000u) {
        uint32_t bank = 0u;
        if (is_mbc1(cart->cart_type) && cart->banking_mode == 1u) {
            bank = ((uint32_t)cart->ram_or_rom_high << 5) % rom_bank_count(cart);
        }
        size_t offset = (size_t)bank * 0x4000u + (size_t)addr;
        return offset < cart->rom_size ? cart->rom[offset] : 0xFFu;
    }

    if (addr < 0x8000u) {
        uint32_t bank = 1u;
        if (is_mbc1(cart->cart_type)) {
            uint8_t low = cart->rom_bank_low & 0x1Fu;
            if (low == 0u) {
                low = 1u;
            }
            bank = (((uint32_t)cart->ram_or_rom_high << 5) | low) % rom_bank_count(cart);
        }
        size_t offset = (size_t)bank * 0x4000u + (size_t)(addr - 0x4000u);
        return offset < cart->rom_size ? cart->rom[offset] : 0xFFu;
    }

    if (addr >= 0xA000u && addr <= 0xBFFFu) {
        if (!cart->ram || cart->ram_size == 0u) {
            return 0xFFu;
        }
        if (is_mbc1(cart->cart_type) && !cart->ram_enabled) {
            return 0xFFu;
        }
        uint32_t ram_bank = 0u;
        if (is_mbc1(cart->cart_type) && cart->banking_mode == 1u) {
            ram_bank = cart->ram_or_rom_high;
        }
        size_t offset = ((size_t)ram_bank * 0x2000u + (size_t)(addr - 0xA000u)) % cart->ram_size;
        return cart->ram[offset];
    }

    return 0xFFu;
}

void cartridge_write(Cartridge *cart, uint16_t addr, uint8_t val) {
    if (!cart) {
        return;
    }

    if (is_mbc1(cart->cart_type)) {
        if (addr < 0x2000u) {
            cart->ram_enabled = ((val & 0x0Fu) == 0x0Au);
            return;
        }
        if (addr < 0x4000u) {
            uint8_t low = val & 0x1Fu;
            cart->rom_bank_low = (low == 0u) ? 1u : low;
            return;
        }
        if (addr < 0x6000u) {
            cart->ram_or_rom_high = val & 0x03u;
            return;
        }
        if (addr < 0x8000u) {
            cart->banking_mode = val & 0x01u;
            return;
        }
    }

    if (addr >= 0xA000u && addr <= 0xBFFFu) {
        if (!cart->ram || cart->ram_size == 0u) {
            return;
        }
        if (is_mbc1(cart->cart_type) && !cart->ram_enabled) {
            return;
        }
        uint32_t ram_bank = 0u;
        if (is_mbc1(cart->cart_type) && cart->banking_mode == 1u) {
            ram_bank = cart->ram_or_rom_high;
        }
        size_t offset = ((size_t)ram_bank * 0x2000u + (size_t)(addr - 0xA000u)) % cart->ram_size;
        cart->ram[offset] = val;
    }
}
