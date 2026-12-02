#ifndef MBC_H
#define MBC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef enum {
    MBC_NONE = 0,
    MBC_1,
    MBC_2,
    MBC_3,
    MBC_5
} MbcType;

typedef struct {
    MbcType  type;
    bool     has_battery;
    bool     has_rtc;

    bool     ram_enabled;
    uint16_t rom_bank;       /* Ενεργό ROM bank (16-bit για MBC5 έως 512 banks) */
    uint8_t  ram_bank;       /* Ενεργό RAM bank (ή RTC register 0x08..0x0C) */
    uint8_t  banking_mode;   /* MBC1 mode (0 = ROM banking, 1 = RAM/Advanced) */

    /* MBC3 Real-Time Clock (RTC) */
    uint8_t  rtc_regs[5];    /* 0:Sec, 1:Min, 2:Hour, 3:DayLow, 4:DayHigh/Control */
    uint8_t  rtc_latched[5];
    uint8_t  rtc_latch_prev;
    time_t   rtc_base_time;
} MBC;

void    mbc_init(MBC *mbc, uint8_t cart_type);
uint8_t mbc_read(const MBC *mbc, const uint8_t *rom, size_t rom_size,
                 const uint8_t *ram, size_t ram_size, uint16_t addr);
void    mbc_write(MBC *mbc, uint8_t *ram, size_t ram_size, uint16_t addr, uint8_t val);

#endif