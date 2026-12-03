#ifndef PPU_H
#define PPU_H

#include <stdbool.h>
#include <stdint.h>

typedef struct MMU MMU;

#define PPU_SCREEN_WIDTH  160u
#define PPU_SCREEN_HEIGHT 144u

typedef enum {
    PPU_MODE_HBLANK   = 0,
    PPU_MODE_VBLANK   = 1,
    PPU_MODE_OAM_SCAN = 2,
    PPU_MODE_DRAWING  = 3
} PpuMode;

typedef enum {
    PPU_PALETTE_DMG_GREEN = 0,
    PPU_PALETTE_POCKET    = 1,
    PPU_PALETTE_BW        = 2,
    PPU_PALETTE_COUNT
} PpuPalettePreset;

typedef struct {
    uint8_t y;
    uint8_t x;
    uint8_t tile;
    uint8_t attr;
    uint8_t oam_idx;
} PpuSprite;

typedef struct PPU {
    MMU *mmu;

    /* PPU I/O Registers (0xFF40 - 0xFF4B, εκτός 0xFF46 DMA) */
    uint8_t lcdc; /* 0xFF40 */
    uint8_t stat; /* 0xFF41 */
    uint8_t scy;  /* 0xFF42 */
    uint8_t scx;  /* 0xFF43 */
    uint8_t ly;   /* 0xFF44 */
    uint8_t lyc;  /* 0xFF45 */
    uint8_t bgp;  /* 0xFF47 */
    uint8_t obp0; /* 0xFF48 */
    uint8_t obp1; /* 0xFF49 */
    uint8_t wy;   /* 0xFF4A */
    uint8_t wx;   /* 0xFF4B */

    /* Εσωτερική κατάσταση PPU */
    PpuMode          mode;
    uint16_t         dot_counter;
    uint16_t         mode3_end_dot;
    bool             stat_irq_line;
    uint8_t          window_line;
    bool             wy_triggered;
    bool             frame_ready;
    PpuPalettePreset palette_preset;

    PpuSprite scanline_sprites[10];
    uint8_t   scanline_sprite_count;

    /* 160x144 ARGB8888 framebuffer */
    uint32_t framebuffer[PPU_SCREEN_WIDTH * PPU_SCREEN_HEIGHT];
} PPU;

void    ppu_init(PPU *ppu, MMU *mmu);
void    ppu_tick(PPU *ppu);
void    ppu_set_palette(PPU *ppu, PpuPalettePreset preset);

uint8_t ppu_read(const PPU *ppu, uint16_t addr);
void    ppu_write(PPU *ppu, uint16_t addr, uint8_t val);

bool    ppu_oam_blocked(const PPU *ppu);
bool    ppu_vram_blocked(const PPU *ppu);

#endif