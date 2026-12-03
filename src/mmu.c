#include "bootrom_dmg.h"
#include "mmu.h"
#include "ppu.h"
#include "joypad.h"
#include "apu.h"
#include <stdio.h>
#include <string.h>

static bool dma_blocks_addr(const MMU *mmu, uint16_t addr) {
    /* Κατά τη διάρκεια ενεργού OAM DMA, η CPU έχει πρόσβαση μόνο σε HRAM/IO */
    return mmu->dma_active && mmu->dma_start_delay == 0u && addr < 0xFF00u;
}

static bool ppu_blocks_addr(const MMU *mmu, uint16_t addr) {
    if (!mmu->ppu) {
        return false;
    }
    if (addr >= 0x8000u && addr < 0xA000u) {
        return ppu_vram_blocked(mmu->ppu);
    }
    if (addr >= 0xFE00u && addr < 0xFEA0u) {
        return ppu_oam_blocked(mmu->ppu);
    }
    return false;
}

void mmu_init(MMU *mmu, Cartridge *cart) {
    memset(mmu, 0, sizeof(MMU));
    mmu->cart      = cart;
    mmu->vram_bank = 0u;
    mmu->wram_bank = 1u;

    if (cart != NULL) {
        memcpy(mmu->boot_rom, DMG_BUILTIN_BOOTROM, sizeof(DMG_BUILTIN_BOOTROM));
        mmu->boot_rom_active = true;
        mmu->io[0x00] = 0xCFu; /* P1 / JOYP */
        return;
    }

    /* Post-Boot ROM DMG I/O κατάσταση (Pan Docs) */
    mmu->io[0x00] = 0xCFu; /* P1 / JOYP */
    mmu->io[0x01] = 0x00u; /* SB */
    mmu->io[0x02] = 0x7Eu; /* SC */
    mmu->io[0x04] = 0xABu; /* DIV */
    mmu->io[0x05] = 0x00u; /* TIMA */
    mmu->io[0x06] = 0x00u; /* TMA */
    mmu->io[0x07] = 0xF8u; /* TAC */
    mmu->io[0x0F] = 0xE1u; /* IF */
    mmu->io[0x40] = 0x91u; /* LCDC */
    mmu->io[0x41] = 0x85u; /* STAT */
    mmu->io[0x47] = 0xFCu; /* BGP */
    mmu->io[0x48] = 0xFFu; /* OBP0 */
    mmu->io[0x49] = 0xFFu; /* OBP1 */
    mmu->ie       = 0x00u; /* IE */
}

bool mmu_load_boot_rom(MMU *mmu, const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }

    size_t n = fread(mmu->boot_rom, 1u, sizeof(mmu->boot_rom), fp);
    fclose(fp);

    if (n != sizeof(mmu->boot_rom)) {
        return false;
    }

    mmu->boot_rom_loaded = true;
    mmu->boot_rom_active = true;

    /* Μηδενισμός I/O για εκτέλεση από Power-On (0x0000) */
    memset(mmu->io, 0, sizeof(mmu->io));
    mmu->io[0x00] = 0xCFu; /* P1 */
    mmu->io[0x02] = 0x7Eu; /* SC */
    mmu->io[0x07] = 0xF8u; /* TAC */
    mmu->io[0x0F] = 0xE0u; /* IF */
    mmu->io[0x40] = 0x00u; /* LCDC (σβηστή οθόνη στην εκκίνηση) */
    mmu->io[0x41] = 0x80u; /* STAT */
    mmu->ie       = 0x00u;
    return true;
}

void mmu_attach_ppu(MMU *mmu, PPU *ppu) {
    mmu->ppu = ppu;
    if (mmu->boot_rom_active && mmu->ppu != NULL) {
        ppu_write(mmu->ppu, 0xFF40u, 0x00u);
    }
}

void mmu_attach_joypad(MMU *mmu, Joypad *joypad) {
    mmu->joypad = joypad;
}

void mmu_attach_apu(MMU *mmu, APU *apu) {
    mmu->apu = apu;
}

void mmu_set_tick_callback(MMU *mmu, MmuTickCallback cb, void *ctx) {
    mmu->on_tick  = cb;
    mmu->tick_ctx = ctx;
}

void mmu_set_io_write_callback(MMU *mmu, MmuIoWriteCallback cb, void *ctx) {
    mmu->on_io_write = cb;
    mmu->io_ctx      = ctx;
}

void mmu_set_serial_callback(MMU *mmu, MmuSerialCallback cb, void *ctx) {
    mmu->on_serial  = cb;
    mmu->serial_ctx = ctx;
}

void mmu_tick_dma(MMU *mmu) {
    if (!mmu->dma_active) {
        return;
    }

    if (mmu->dma_start_delay > 0u) {
        mmu->dma_start_delay--;
        return;
    }

    uint16_t src = (uint16_t)(((uint16_t)mmu->dma_source_high << 8) | mmu->dma_byte_index);
    mmu->oam[mmu->dma_byte_index] = mmu_peek8(mmu, src);
    mmu->dma_byte_index++;

    if (mmu->dma_byte_index >= 0xA0u) {
        mmu->dma_active = false;
    }
}

uint8_t mmu_peek8(const MMU *mmu, uint16_t addr) {
    if (addr < 0x0100u && mmu->boot_rom_active) {
        return mmu->boot_rom[addr];
    }

    if (addr < 0x8000u) {
        return mmu->cart ? cartridge_read(mmu->cart, addr) : 0xFFu;
    }

    if (addr < 0xA000u) {
        return mmu->vram[mmu->vram_bank & 1u][addr - 0x8000u];
    }

    if (addr < 0xC000u) {
        if (mmu->cart && mmu->cart->ram_size > 0u) {
            return cartridge_read(mmu->cart, addr);
        }
        return mmu->eram[addr - 0xA000u];
    }

    if (addr < 0xD000u) {
        return mmu->wram[0][addr - 0xC000u];
    }

    if (addr < 0xE000u) {
        uint8_t bank = mmu->wram_bank & 0x07u;
        if (bank == 0u) {
            bank = 1u;
        }
        return mmu->wram[bank][addr - 0xD000u];
    }

    if (addr < 0xFE00u) {
        /* Echo RAM (0xE000 - 0xFDFF -> 0xC000 - 0xDDFF) */
        return mmu_peek8(mmu, (uint16_t)(addr - 0x2000u));
    }

    if (addr < 0xFEA0u) {
        return mmu->oam[addr - 0xFE00u];
    }

    if (addr < 0xFF00u) {
        /* Μη χρησιμοποιήσιμη περιοχή OAM */
        return 0xFFu;
    }

    if (addr < 0xFF80u) {
        if (addr == 0xFF00u && mmu->joypad != NULL) {
            return joypad_read(mmu->joypad);
        }
        if (addr >= 0xFF10u && addr <= 0xFF3Fu && mmu->apu != NULL) {
            return apu_read(mmu->apu, addr);
        }
        if (addr >= 0xFF40u && addr <= 0xFF4Bu && addr != 0xFF46u && mmu->ppu != NULL) {
            return ppu_read(mmu->ppu, addr);
        }

        uint8_t reg = (uint8_t)(addr - 0xFF00u);
        switch (reg) {
            case 0x00u: /* P1 / JOYP */
                return (uint8_t)(0xC0u | (mmu->io[0x00] & 0x30u) | 0x0Fu);
            case 0x02u: /* SC */
                return (uint8_t)(0x7Eu | (mmu->io[0x02] & 0x81u));
            case 0x07u: /* TAC */
                return (uint8_t)(0xF8u | (mmu->io[0x07] & 0x07u));
            case 0x0Fu: /* IF */
                return (uint8_t)(0xE0u | (mmu->io[0x0F] & 0x1Fu));
            case 0x50u: /* BOOT ROM Disable */
                return mmu->boot_rom_active ? 0xFEu : 0xFFu;
            default:
                return mmu->io[reg];
        }
    }

    if (addr < 0xFFFFu) {
        return mmu->hram[addr - 0xFF80u];
    }

    return mmu->ie;
}

void mmu_poke8(MMU *mmu, uint16_t addr, uint8_t val) {
    if (addr < 0x8000u) {
        if (mmu->cart) {
            cartridge_write(mmu->cart, addr, val);
        }
        return;
    }

    if (addr < 0xA000u) {
        mmu->vram[mmu->vram_bank & 1u][addr - 0x8000u] = val;
        return;
    }

    if (addr < 0xC000u) {
        if (mmu->cart && mmu->cart->ram_size > 0u) {
            cartridge_write(mmu->cart, addr, val);
        } else {
            mmu->eram[addr - 0xA000u] = val;
        }
        return;
    }

    if (addr < 0xD000u) {
        mmu->wram[0][addr - 0xC000u] = val;
        return;
    }

    if (addr < 0xE000u) {
        uint8_t bank = mmu->wram_bank & 0x07u;
        if (bank == 0u) {
            bank = 1u;
        }
        mmu->wram[bank][addr - 0xD000u] = val;
        return;
    }

    if (addr < 0xFE00u) {
        mmu_poke8(mmu, (uint16_t)(addr - 0x2000u), val);
        return;
    }

    if (addr < 0xFEA0u) {
        mmu->oam[addr - 0xFE00u] = val;
        return;
    }

    if (addr < 0xFF00u) {
        return;
    }

    if (addr < 0xFF80u) {
        if (addr == 0xFF00u && mmu->joypad != NULL) {
            joypad_write(mmu->joypad, val);
            return;
        }
        if (addr >= 0xFF10u && addr <= 0xFF3Fu && mmu->apu != NULL) {
            apu_write(mmu->apu, addr, val);
            return;
        }
        if (addr >= 0xFF40u && addr <= 0xFF4Bu && addr != 0xFF46u && mmu->ppu != NULL) {
            ppu_write(mmu->ppu, addr, val);
            return;
        }

        uint8_t reg = (uint8_t)(addr - 0xFF00u);
        switch (reg) {
            case 0x00u: /* JOYP: μόνο τα bits 4-5 είναι εγγράψιμα */
                mmu->io[0x00] = (uint8_t)((mmu->io[0x00] & 0xCFu) | (val & 0x30u));
                break;
            case 0x02u: /* SC: Serial Control (Blargg console output) */
                if ((val & 0x81u) == 0x81u) {
                    uint8_t ch = mmu->io[0x01];
                    putchar((char)ch);
                    fflush(stdout);
                    if (mmu->on_serial) {
                        mmu->on_serial(mmu->serial_ctx, ch);
                    }
                    mmu->io[0x02] = (uint8_t)(val & 0x7Eu);
                } else {
                    mmu->io[0x02] = (uint8_t)(val & 0x81u);
                }
                break;
            case 0x04u: /* DIV: οποιαδήποτε εγγραφή μηδενίζει τον μετρητή */
                mmu->io[0x04] = 0x00u;
                break;
            case 0x07u: /* TAC */
                mmu->io[0x07] = (uint8_t)(0xF8u | (val & 0x07u));
                break;
            case 0x0Fu: /* IF */
                mmu->io[0x0F] = (uint8_t)(0xE0u | (val & 0x1Fu));
                break;
            case 0x46u: /* OAM DMA Transfer */
                mmu->io[0x46]        = val;
                mmu->dma_active      = true;
                mmu->dma_source_high = val;
                mmu->dma_byte_index  = 0u;
                mmu->dma_start_delay = 1u;
                break;
            case 0x50u: /* BOOT ROM Unmap (μόλις γραφτεί != 0, κλειδώνει μόνιμα εκτός) */
                if ((val & 0x01u) != 0u) {
                    mmu->boot_rom_active = false;
                }
                mmu->io[0x50] = val;
                break;
            default:
                mmu->io[reg] = val;
                break;
        }
        return;
    }

    if (addr < 0xFFFFu) {
        mmu->hram[addr - 0xFF80u] = val;
        return;
    }

    mmu->ie = val;
}

uint8_t mmu_read8(MMU *mmu, uint16_t addr) {
    if (mmu->on_tick) {
        mmu->on_tick(mmu->tick_ctx);
    }
    if (dma_blocks_addr(mmu, addr) || ppu_blocks_addr(mmu, addr)) {
        return 0xFFu;
    }
    return mmu_peek8(mmu, addr);
}

void mmu_write8(MMU *mmu, uint16_t addr, uint8_t val) {
    if (mmu->on_tick) {
        mmu->on_tick(mmu->tick_ctx);
    }
    if (dma_blocks_addr(mmu, addr) || ppu_blocks_addr(mmu, addr)) {
        return;
    }
    if (addr >= 0xFF04u && addr <= 0xFF07u && mmu->on_io_write) {
        mmu->on_io_write(mmu->io_ctx, addr, val);
        return;
    }
    mmu_poke8(mmu, addr, val);
}

uint16_t mmu_read16(MMU *mmu, uint16_t addr) {
    uint8_t lo = mmu_read8(mmu, addr);
    uint8_t hi = mmu_read8(mmu, (uint16_t)(addr + 1u));
    return (uint16_t)(((uint16_t)hi << 8) | lo);
}

void mmu_write16(MMU *mmu, uint16_t addr, uint16_t val) {
    mmu_write8(mmu, addr, (uint8_t)(val & 0xFFu));
    mmu_write8(mmu, (uint16_t)(addr + 1u), (uint8_t)(val >> 8));
}