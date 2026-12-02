#ifndef MMU_H
#define MMU_H

#include <stdint.h>
#include <stdbool.h>
#include "cartridge.h"

typedef struct PPU PPU;
typedef struct Joypad Joypad;
typedef struct APU APU;

typedef void (*MmuTickCallback)(void *ctx);
typedef void (*MmuIoWriteCallback)(void *ctx, uint16_t addr, uint8_t val);
typedef void (*MmuSerialCallback)(void *ctx, uint8_t ch);

typedef struct MMU {
    Cartridge *cart;
    PPU       *ppu;
    Joypad    *joypad;
    APU       *apu;

    uint8_t boot_rom[0x100];   /* 256-byte DMG Boot ROM (0x0000 - 0x00FF) */
    bool    boot_rom_loaded;
    bool    boot_rom_active;

    uint8_t vram[2][0x2000];   /* 0x8000 - 0x9FFF (2 banks για GBC) */
    uint8_t eram[0x2000];      /* 0xA000 - 0xBFFF (8KB βασική External RAM) */
    uint8_t wram[8][0x1000];   /* 0xC000 - 0xDFFF (8 banks για GBC) */
    uint8_t oam[0xA0];         /* 0xFE00 - 0xFE9F (Sprite Attribute Table) */
    uint8_t io[0x80];          /* 0xFF00 - 0xFF7F (I/O Registers) */
    uint8_t hram[0x7F];        /* 0xFF80 - 0xFFFE (High RAM) */
    uint8_t ie;                /* 0xFFFF          (Interrupt Enable) */

    uint8_t vram_bank;         /* Επιλεγμένο VRAM bank (0 στο DMG) */
    uint8_t wram_bank;         /* Επιλεγμένο WRAM bank (1 στο DMG) */

    /* OAM DMA (0xFF46) */
    bool    dma_active;
    uint8_t dma_source_high;
    uint8_t dma_byte_index;
    uint8_t dma_start_delay;

    MmuTickCallback    on_tick;     /* Καλείται σε κάθε M-cycle access */
    void              *tick_ctx;
    MmuIoWriteCallback on_io_write; /* Καλείται σε εγγραφές I/O (Timers κ.λπ.) */
    void              *io_ctx;
    MmuSerialCallback  on_serial;   /* Καλείται σε μεταφορά Serial (0xFF01/0xFF02) */
    void              *serial_ctx;
} MMU;

void mmu_init(MMU *mmu, Cartridge *cart);
bool mmu_load_boot_rom(MMU *mmu, const char *path);
void mmu_attach_ppu(MMU *mmu, PPU *ppu);
void mmu_attach_joypad(MMU *mmu, Joypad *joypad);
void mmu_attach_apu(MMU *mmu, APU *apu);
void mmu_set_tick_callback(MMU *mmu, MmuTickCallback cb, void *ctx);
void mmu_set_io_write_callback(MMU *mmu, MmuIoWriteCallback cb, void *ctx);
void mmu_set_serial_callback(MMU *mmu, MmuSerialCallback cb, void *ctx);
void mmu_tick_dma(MMU *mmu);

/* Ωμές προσβάσεις (χωρίς M-cycle tick — για debugging/DMA/PPU) */
uint8_t mmu_peek8(const MMU *mmu, uint16_t addr);
void    mmu_poke8(MMU *mmu, uint16_t addr, uint8_t val);

/* Προσβάσεις CPU (προχωρούν το σύστημα κατά 1 M-cycle ανά byte) */
uint8_t  mmu_read8(MMU *mmu, uint16_t addr);
void     mmu_write8(MMU *mmu, uint16_t addr, uint8_t val);
uint16_t mmu_read16(MMU *mmu, uint16_t addr);
void     mmu_write16(MMU *mmu, uint16_t addr, uint16_t val);

#endif