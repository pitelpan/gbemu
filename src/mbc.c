#include "mbc.h"
#include <stdio.h>
#include <string.h>

void mbc_init(MBC *mbc, uint8_t cart_type) {
    memset(mbc, 0, sizeof(MBC));
    mbc->type          = MBC_NONE;
    mbc->rom_bank      = 1u;
    mbc->ram_bank      = 0u;
    mbc->banking_mode  = 0u;
    mbc->rtc_base_time = time(NULL);

    switch (cart_type) {
        case 0x00: /* ROM ONLY */
        case 0x08: /* ROM+RAM */
            mbc->type = MBC_NONE;
            break;
        case 0x09: /* ROM+RAM+BATTERY */
            mbc->type        = MBC_NONE;
            mbc->has_battery = true;
            break;

        case 0x01: /* MBC1 */
        case 0x02: /* MBC1+RAM */
            mbc->type = MBC_1;
            break;
        case 0x03: /* MBC1+RAM+BATTERY */
            mbc->type        = MBC_1;
            mbc->has_battery = true;
            break;

        case 0x05: /* MBC2 */
            mbc->type = MBC_2;
            break;
        case 0x06: /* MBC2+BATTERY */
            mbc->type        = MBC_2;
            mbc->has_battery = true;
            break;

        case 0x0F: /* MBC3+TIMER+BATTERY */
        case 0x10: /* MBC3+TIMER+RAM+BATTERY */
            mbc->type        = MBC_3;
            mbc->has_battery = true;
            mbc->has_rtc     = true;
            break;
        case 0x11: /* MBC3 */
        case 0x12: /* MBC3+RAM */
            mbc->type = MBC_3;
            break;
        case 0x13: /* MBC3+RAM+BATTERY */
            mbc->type        = MBC_3;
            mbc->has_battery = true;
            break;

        case 0x19: /* MBC5 */
        case 0x1A: /* MBC5+RAM */
        case 0x1C: /* MBC5+RUMBLE */
        case 0x1D: /* MBC5+RUMBLE+RAM */
            mbc->type = MBC_5;
            break;
        case 0x1B: /* MBC5+RAM+BATTERY */
        case 0x1E: /* MBC5+RUMBLE+RAM+BATTERY */
            mbc->type        = MBC_5;
            mbc->has_battery = true;
            break;

        default:
            fprintf(stderr, "Warning: Unsupported cartridge type 0x%02X, defaulting to MBC1\n", cart_type);
            mbc->type = MBC_1;
            break;
    }
}

static void rtc_update_regs(MBC *mbc) {
    if (!mbc->has_rtc || (mbc->rtc_regs[4] & 0x40u)) {
        return; /* Bit 6 = Halt flag */
    }
    time_t now = time(NULL);
    if (now <= mbc->rtc_base_time) {
        return;
    }
    uint64_t elapsed = (uint64_t)(now - mbc->rtc_base_time);
    mbc->rtc_base_time = now;

    uint64_t total_sec = (uint64_t)mbc->rtc_regs[0] + elapsed;
    mbc->rtc_regs[0] = (uint8_t)(total_sec % 60u);

    uint64_t total_min = (uint64_t)mbc->rtc_regs[1] + (total_sec / 60u);
    mbc->rtc_regs[1] = (uint8_t)(total_min % 60u);

    uint64_t total_hr = (uint64_t)mbc->rtc_regs[2] + (total_min / 60u);
    mbc->rtc_regs[2] = (uint8_t)(total_hr % 24u);

    uint32_t days = (uint32_t)mbc->rtc_regs[3] | (((uint32_t)(mbc->rtc_regs[4] & 0x01u)) << 8);
    days += (uint32_t)(total_hr / 24u);
    if (days > 511u) {
        mbc->rtc_regs[4] |= 0x80u; /* Day counter carry flag */
        days &= 0x1FFu;
    }
    mbc->rtc_regs[3] = (uint8_t)(days & 0xFFu);
    mbc->rtc_regs[4] = (uint8_t)((mbc->rtc_regs[4] & 0xFEu) | ((days >> 8) & 0x01u));
}

uint8_t mbc_read(const MBC *mbc, const uint8_t *rom, size_t rom_size,
                 const uint8_t *ram, size_t ram_size, uint16_t addr) {
    if (!rom || rom_size == 0u) {
        return 0xFFu;
    }

    size_t total_banks = rom_size / 0x4000u;
    if (total_banks == 0u) {
        total_banks = 1u;
    }

    /* 0x0000 - 0x3FFF: Bank 0 (ή upper bank στο MBC1 Mode 1) */
    if (addr < 0x4000u) {
        size_t bank0 = 0u;
        if (mbc->type == MBC_1 && mbc->banking_mode == 1u) {
            bank0 = ((size_t)(mbc->ram_bank & 0x03u) << 5) % total_banks;
        }
        size_t offset = bank0 * 0x4000u + addr;
        return (offset < rom_size) ? rom[offset] : 0xFFu;
    }

    /* 0x4000 - 0x7FFF: Switchable ROM Bank */
    if (addr < 0x8000u) {
        size_t bank = 1u;
        switch (mbc->type) {
            case MBC_NONE:
                bank = 1u;
                break;
            case MBC_1: {
                uint8_t low = (uint8_t)(mbc->rom_bank & 0x1Fu);
                if (low == 0u) low = 1u;
                bank = (((size_t)(mbc->ram_bank & 0x03u) << 5) | low) % total_banks;
                break;
            }
            case MBC_2: {
                uint8_t b = (uint8_t)(mbc->rom_bank & 0x0Fu);
                if (b == 0u) b = 1u;
                bank = b % total_banks;
                break;
            }
            case MBC_3: {
                uint8_t b = (uint8_t)(mbc->rom_bank & 0x7Fu);
                if (b == 0u) b = 1u;
                bank = b % total_banks;
                break;
            }
            case MBC_5:
                bank = (size_t)(mbc->rom_bank & 0x01FFu) % total_banks;
                break;
        }
        size_t offset = bank * 0x4000u + (addr - 0x4000u);
        return (offset < rom_size) ? rom[offset] : 0xFFu;
    }

    /* 0xA000 - 0xBFFF: External Cartridge RAM / MBC3 RTC */
    if (addr >= 0xA000u && addr < 0xC000u) {
        if (!mbc->ram_enabled && mbc->type != MBC_NONE) {
            return 0xFFu;
        }

        if (mbc->type == MBC_2) {
            if (!ram) return 0xFFu;
            uint16_t idx = (uint16_t)((addr - 0xA000u) & 0x01FFu);
            return (uint8_t)(0xF0u | (ram[idx] & 0x0Fu));
        }

        if (mbc->type == MBC_3 && mbc->ram_bank >= 0x08u && mbc->ram_bank <= 0x0Cu) {
            return mbc->rtc_latched[mbc->ram_bank - 0x08u];
        }

        if (!ram || ram_size == 0u) {
            return 0xFFu;
        }

        size_t rbank = 0u;
        if (mbc->type == MBC_1) {
            rbank = (mbc->banking_mode == 1u) ? (mbc->ram_bank & 0x03u) : 0u;
        } else if (mbc->type == MBC_3) {
            rbank = mbc->ram_bank & 0x03u;
        } else if (mbc->type == MBC_5) {
            rbank = mbc->ram_bank & 0x0Fu;
        }

        size_t offset = rbank * 0x2000u + (addr - 0xA000u);
        if (offset >= ram_size) {
            offset %= ram_size;
        }
        return ram[offset];
    }

    return 0xFFu;
}

void mbc_write(MBC *mbc, uint8_t *ram, size_t ram_size, uint16_t addr, uint8_t val) {
    /* 0x0000 - 0x7FFF: MBC Control Registers */
    if (addr < 0x8000u) {
        switch (mbc->type) {
            case MBC_NONE:
                break;

            case MBC_1:
                if (addr < 0x2000u) {
                    mbc->ram_enabled = ((val & 0x0Fu) == 0x0Au);
                } else if (addr < 0x4000u) {
                    mbc->rom_bank = (uint16_t)(val & 0x1Fu);
                } else if (addr < 0x6000u) {
                    mbc->ram_bank = (uint8_t)(val & 0x03u);
                } else {
                    mbc->banking_mode = (uint8_t)(val & 0x01u);
                }
                break;

            case MBC_2:
                if (addr < 0x4000u) {
                    if ((addr & 0x0100u) == 0u) {
                        mbc->ram_enabled = ((val & 0x0Fu) == 0x0Au);
                    } else {
                        mbc->rom_bank = (uint16_t)(val & 0x0Fu);
                    }
                }
                break;

            case MBC_3:
                if (addr < 0x2000u) {
                    mbc->ram_enabled = ((val & 0x0Fu) == 0x0Au);
                } else if (addr < 0x4000u) {
                    mbc->rom_bank = (uint16_t)(val & 0x7Fu);
                } else if (addr < 0x6000u) {
                    mbc->ram_bank = val;
                } else {
                    /* Latch Clock Data (0x00 -> 0x01) */
                    if (mbc->rtc_latch_prev == 0x00u && val == 0x01u) {
                        rtc_update_regs(mbc);
                        memcpy(mbc->rtc_latched, mbc->rtc_regs, 5u);
                    }
                    mbc->rtc_latch_prev = val;
                }
                break;

            case MBC_5:
                if (addr < 0x2000u) {
                    mbc->ram_enabled = ((val & 0x0Fu) == 0x0Au);
                } else if (addr < 0x3000u) {
                    mbc->rom_bank = (uint16_t)((mbc->rom_bank & 0x0100u) | val);
                } else if (addr < 0x4000u) {
                    mbc->rom_bank = (uint16_t)((mbc->rom_bank & 0x00FFu) | (((uint16_t)(val & 0x01u)) << 8));
                } else if (addr < 0x6000u) {
                    mbc->ram_bank = (uint8_t)(val & 0x0Fu);
                }
                break;
        }
        return;
    }

    /* 0xA000 - 0xBFFF: External RAM / MBC3 RTC Write */
    if (addr >= 0xA000u && addr < 0xC000u) {
        if (!mbc->ram_enabled && mbc->type != MBC_NONE) {
            return;
        }

        if (mbc->type == MBC_2) {
            if (!ram) return;
            uint16_t idx = (uint16_t)((addr - 0xA000u) & 0x01FFu);
            ram[idx] = (uint8_t)(val & 0x0Fu);
            return;
        }

        if (mbc->type == MBC_3 && mbc->ram_bank >= 0x08u && mbc->ram_bank <= 0x0Cu) {
            rtc_update_regs(mbc);
            mbc->rtc_regs[mbc->ram_bank - 0x08u] = val;
            mbc->rtc_base_time = time(NULL);
            return;
        }

        if (!ram || ram_size == 0u) {
            return;
        }

        size_t rbank = 0u;
        if (mbc->type == MBC_1) {
            rbank = (mbc->banking_mode == 1u) ? (mbc->ram_bank & 0x03u) : 0u;
        } else if (mbc->type == MBC_3) {
            rbank = mbc->ram_bank & 0x03u;
        } else if (mbc->type == MBC_5) {
            rbank = mbc->ram_bank & 0x0Fu;
        }

        size_t offset = rbank * 0x2000u + (addr - 0xA000u);
        if (offset >= ram_size) {
            offset %= ram_size;
        }
        ram[offset] = val;
    }
}