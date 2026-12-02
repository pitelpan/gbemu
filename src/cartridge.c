#include "cartridge.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t decode_ram_size(const Cartridge *cart) {
    if (cart->mbc.type == MBC_2) {
        return 512u; /* Ενσωματωμένη 512x4-bit RAM στο MBC2 */
    }
    switch (cart->ram_size_code) {
        case 0x00: return 0u;
        case 0x01: return 2u * 1024u;
        case 0x02: return 8u * 1024u;
        case 0x03: return 32u * 1024u;
        case 0x04: return 128u * 1024u;
        case 0x05: return 64u * 1024u;
        default:   return 0u;
    }
}

static void build_save_path(char *dst, size_t dst_size, const char *rom_path) {
    snprintf(dst, dst_size, "%s", rom_path);
    char *dot = strrchr(dst, '.');
    char *slash = strrchr(dst, '/');
    if (dot && (!slash || dot > slash)) {
        snprintf(dot, dst_size - (size_t)(dot - dst), ".sav");
    } else {
        size_t len = strlen(dst);
        if (len + 4u < dst_size) {
            memcpy(dst + len, ".sav", 5u);
        }
    }
}

static void cartridge_load_ram(Cartridge *cart) {
    if (!cart->mbc.has_battery || cart->save_path[0] == '\0') {
        return;
    }
    FILE *fp = fopen(cart->save_path, "rb");
    if (!fp) {
        return;
    }
    if (cart->ram && cart->ram_size > 0u) {
        size_t n = fread(cart->ram, 1u, cart->ram_size, fp);
        if (n > 0u) {
            printf("Loaded battery save: %s (%zu bytes)\n", cart->save_path, n);
        }
    }
    if (cart->mbc.has_rtc) {
        uint8_t rtc_data[5];
        int64_t saved_ts = 0;
        if (fread(rtc_data, 1u, 5u, fp) == 5u && fread(&saved_ts, sizeof(saved_ts), 1u, fp) == 1u) {
            memcpy(cart->mbc.rtc_regs, rtc_data, 5u);
            cart->mbc.rtc_base_time = (time_t)saved_ts;
        }
    }
    fclose(fp);
}

bool cartridge_save_ram(const Cartridge *cart) {
    if (!cart || !cart->mbc.has_battery || cart->save_path[0] == '\0') {
        return false;
    }
    if ((!cart->ram || cart->ram_size == 0u) && !cart->mbc.has_rtc) {
        return false;
    }

    FILE *fp = fopen(cart->save_path, "wb");
    if (!fp) {
        fprintf(stderr, "Warning: Failed to write save file: %s\n", cart->save_path);
        return false;
    }

    if (cart->ram && cart->ram_size > 0u) {
        fwrite(cart->ram, 1u, cart->ram_size, fp);
    }
    if (cart->mbc.has_rtc) {
        int64_t ts = (int64_t)cart->mbc.rtc_base_time;
        fwrite(cart->mbc.rtc_regs, 1u, 5u, fp);
        fwrite(&ts, sizeof(ts), 1u, fp);
    }

    fclose(fp);
    printf("Saved battery RAM: %s\n", cart->save_path);
    return true;
}

bool cartridge_load_buffer(Cartridge *cart, const uint8_t *data, size_t size) {
    if (!cart || !data || size < 0x0150u) {
        return false;
    }

    memset(cart, 0, sizeof(Cartridge));
    cart->rom = (uint8_t *)malloc(size);
    if (!cart->rom) {
        return false;
    }
    memcpy(cart->rom, data, size);
    cart->rom_size = size;

    memcpy(cart->title, &cart->rom[0x0134], 16u);
    cart->title[16]       = '\0';
    cart->cgb_flag        = cart->rom[0x0143];
    cart->cart_type       = cart->rom[0x0147];
    cart->rom_size_code   = cart->rom[0x0148];
    cart->ram_size_code   = cart->rom[0x0149];
    cart->header_checksum = cart->rom[0x014D];

    mbc_init(&cart->mbc, cart->cart_type);

    cart->ram_size = decode_ram_size(cart);
    if (cart->ram_size > 0u) {
        cart->ram = (uint8_t *)calloc(cart->ram_size, 1u);
        if (!cart->ram) {
            free(cart->rom);
            cart->rom = NULL;
            return false;
        }
    }

    return true;
}

bool cartridge_load(Cartridge *cart, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    rewind(fp);

    if (fsize < 0x0150) {
        fclose(fp);
        return false;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)fsize);
    if (!buf) {
        fclose(fp);
        return false;
    }

    size_t read_n = fread(buf, 1u, (size_t)fsize, fp);
    fclose(fp);

    if (read_n != (size_t)fsize) {
        free(buf);
        return false;
    }

    bool ok = cartridge_load_buffer(cart, buf, (size_t)fsize);
    free(buf);

    if (ok) {
        build_save_path(cart->save_path, sizeof(cart->save_path), path);
        cartridge_load_ram(cart);
    }
    return ok;
}

void cartridge_unload(Cartridge *cart) {
    if (!cart) {
        return;
    }
    if (cart->rom) {
        free(cart->rom);
        cart->rom = NULL;
    }
    if (cart->ram) {
        free(cart->ram);
        cart->ram = NULL;
    }
    cart->rom_size = 0u;
    cart->ram_size = 0u;
}

uint8_t cartridge_read(const Cartridge *cart, uint16_t addr) {
    if (!cart) {
        return 0xFFu;
    }
    return mbc_read(&cart->mbc, cart->rom, cart->rom_size, cart->ram, cart->ram_size, addr);
}

void cartridge_write(Cartridge *cart, uint16_t addr, uint8_t val) {
    if (!cart) {
        return;
    }
    mbc_write(&cart->mbc, cart->ram, cart->ram_size, addr, val);
}