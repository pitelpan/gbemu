#include "savestate.h"
#include <stdio.h>
#include <string.h>

#define SAVESTATE_MAGIC   "GBEMUST1"
#define SAVESTATE_VERSION 1u

typedef struct {
    char     magic[8];
    uint32_t version;
    uint8_t  header_checksum;
    char     title[17];
    uint32_t ram_size;
} SaveStateHeader;

void savestate_build_path(const Cartridge *cart, int slot, char *out_path, size_t out_size) {
    if (!cart || cart->save_path[0] == '\0') {
        snprintf(out_path, out_size, "quicksave_slot%d.state", slot);
        return;
    }

    char base[1024];
    snprintf(base, sizeof(base), "%s", cart->save_path);
    char *dot = strrchr(base, '.');
    if (dot && strcmp(dot, ".sav") == 0) {
        *dot = '\0';
    }
    snprintf(out_path, out_size, "%s.slot%d.state", base, slot);
}

bool savestate_save(const char *path,
                    const CPU *cpu,
                    const MMU *mmu,
                    const PPU *ppu,
                    const APU *apu,
                    const Joypad *joypad,
                    const Cartridge *cart) {
    if (!path || !cpu || !mmu || !ppu || !apu || !joypad || !cart || !cart->rom) {
        return false;
    }

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        return false;
    }

    SaveStateHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, SAVESTATE_MAGIC, 8);
    hdr.version         = SAVESTATE_VERSION;
    hdr.header_checksum = cart->header_checksum;
    memcpy(hdr.title, cart->title, sizeof(hdr.title));
    hdr.ram_size        = (uint32_t)cart->ram_size;

    bool ok = true;
    ok = ok && (fwrite(&hdr, sizeof(hdr), 1u, fp) == 1u);
    ok = ok && (fwrite(cpu, sizeof(CPU), 1u, fp) == 1u);
    ok = ok && (fwrite(mmu, sizeof(MMU), 1u, fp) == 1u);
    ok = ok && (fwrite(ppu, sizeof(PPU), 1u, fp) == 1u);
    ok = ok && (fwrite(apu, sizeof(APU), 1u, fp) == 1u);
    ok = ok && (fwrite(joypad, sizeof(Joypad), 1u, fp) == 1u);
    ok = ok && (fwrite(&cart->mbc, sizeof(MBC), 1u, fp) == 1u);

    if (cart->ram_size > 0u && cart->ram != NULL) {
        ok = ok && (fwrite(cart->ram, 1u, cart->ram_size, fp) == cart->ram_size);
    }

    fclose(fp);
    return ok;
}

bool savestate_load(const char *path,
                    CPU *cpu,
                    MMU *mmu,
                    PPU *ppu,
                    APU *apu,
                    Joypad *joypad,
                    Cartridge *cart) {
    if (!path || !cpu || !mmu || !ppu || !apu || !joypad || !cart || !cart->rom) {
        return false;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }

    SaveStateHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1u, fp) != 1u ||
        memcmp(hdr.magic, SAVESTATE_MAGIC, 8) != 0 ||
        hdr.version != SAVESTATE_VERSION ||
        hdr.header_checksum != cart->header_checksum ||
        hdr.ram_size != (uint32_t)cart->ram_size) {
        fclose(fp);
        return false;
    }

    CPU    tmp_cpu;
    MMU    tmp_mmu;
    PPU    tmp_ppu;
    APU    tmp_apu;
    Joypad tmp_jp;
    MBC    tmp_mbc;

    bool ok = true;
    ok = ok && (fread(&tmp_cpu, sizeof(CPU), 1u, fp) == 1u);
    ok = ok && (fread(&tmp_mmu, sizeof(MMU), 1u, fp) == 1u);
    ok = ok && (fread(&tmp_ppu, sizeof(PPU), 1u, fp) == 1u);
    ok = ok && (fread(&tmp_apu, sizeof(APU), 1u, fp) == 1u);
    ok = ok && (fread(&tmp_jp, sizeof(Joypad), 1u, fp) == 1u);
    ok = ok && (fread(&tmp_mbc, sizeof(MBC), 1u, fp) == 1u);

    if (ok && cart->ram_size > 0u && cart->ram != NULL) {
        ok = (fread(cart->ram, 1u, cart->ram_size, fp) == cart->ram_size);
    }

    fclose(fp);
    if (!ok) {
        return false;
    }

    /* Διατήρηση ενεργών pointers πριν την αντιγραφή των structs */
    MmuTickCallback    tick_cb   = mmu->on_tick;
    void              *tick_ctx  = mmu->tick_ctx;
    MmuIoWriteCallback io_cb     = mmu->on_io_write;
    void              *io_ctx    = mmu->io_ctx;
    MmuSerialCallback  ser_cb    = mmu->on_serial;
    void              *ser_ctx   = mmu->serial_ctx;
    PpuPalettePreset   pal       = ppu->palette_preset;

    *cpu       = tmp_cpu;
    *mmu       = tmp_mmu;
    *ppu       = tmp_ppu;
    *apu       = tmp_apu;
    *joypad    = tmp_jp;
    cart->mbc  = tmp_mbc;

    /* Επανασύνδεση pointers */
    cpu->mmu            = mmu;
    mmu->cart           = cart;
    mmu->ppu            = ppu;
    mmu->joypad         = joypad;
    mmu->apu            = apu;
    mmu->on_tick        = tick_cb;
    mmu->tick_ctx       = tick_ctx;
    mmu->on_io_write    = io_cb;
    mmu->io_ctx         = io_ctx;
    mmu->on_serial      = ser_cb;
    mmu->serial_ctx     = ser_ctx;
    ppu->mmu            = mmu;
    ppu->palette_preset = pal;
    apu->out_count      = 0u;

    return true;
}