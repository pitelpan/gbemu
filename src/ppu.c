#include "ppu.h"
#include "mmu.h"
#include <string.h>

/* 3 παλέτες 4 αποχρώσεων σε ARGB8888 (DMG Green, Game Boy Pocket, Crisp B&W) */
static const uint32_t PALETTES[PPU_PALETTE_COUNT][4] = {
    [PPU_PALETTE_DMG_GREEN] = {
        0xFFE0F8D0u, /* 0: Λευκό / ανοιχτό πράσινο */
        0xFF88C070u, /* 1: Ανοιχτό γκρι / πράσινο */
        0xFF346856u, /* 2: Σκούρο γκρι / πράσινο */
        0xFF081820u  /* 3: Μαύρο / σκούρο πράσινο */
    },
    [PPU_PALETTE_POCKET] = {
        0xFFC4CFA1u, /* 0: Ανοιχτό λαδί-γκρι Pocket */
        0xFF8B956Du, /* 1: Μεσαίο ανοιχτό Pocket */
        0xFF4D533Cu, /* 2: Μεσαίο σκούρο Pocket */
        0xFF1F1F1Fu  /* 3: Σκούρο ανθρακί Pocket */
    },
    [PPU_PALETTE_BW] = {
        0xFFFFFFFFu, /* 0: Καθαρό λευκό */
        0xFFAAAAAAu, /* 1: Ανοιχτό γκρι */
        0xFF555555u, /* 2: Σκούρο γκρι */
        0xFF000000u  /* 3: Καθαρό μαύρο */
    }
};

static inline const uint32_t *ppu_active_palette(const PPU *ppu) {
    int idx = (int)ppu->palette_preset;
    if (idx < 0 || idx >= (int)PPU_PALETTE_COUNT) {
        idx = (int)PPU_PALETTE_DMG_GREEN;
    }
    return PALETTES[idx];
}

static bool ppu_lcd_enabled(const PPU *ppu) {
    return (ppu->lcdc & 0x80u) != 0u;
}

static void ppu_update_stat_irq(PPU *ppu) {
    if (!ppu_lcd_enabled(ppu)) {
        ppu->stat_irq_line = false;
        return;
    }

    bool coincidence = (ppu->ly == ppu->lyc);
    if (coincidence) {
        ppu->stat |= 0x04u;
    } else {
        ppu->stat &= (uint8_t)~0x04u;
    }

    /* STAT Interrupt Blocking: ενεργοποιείται μόνο σε rising edge 0 -> 1 */
    bool irq_line =
        (coincidence && (ppu->stat & 0x40u) != 0u) ||
        (ppu->mode == PPU_MODE_HBLANK   && (ppu->stat & 0x08u) != 0u) ||
        (ppu->mode == PPU_MODE_VBLANK   && (ppu->stat & 0x10u) != 0u) ||
        (ppu->mode == PPU_MODE_OAM_SCAN && (ppu->stat & 0x20u) != 0u);

    if (irq_line && !ppu->stat_irq_line && ppu->mmu != NULL) {
        ppu->mmu->io[0x0F] = (uint8_t)(0xE0u | (ppu->mmu->io[0x0F] & 0x1Fu) | 0x02u);
    }

    ppu->stat_irq_line = irq_line;
}

static void ppu_oam_scan(PPU *ppu) {
    uint8_t height = (ppu->lcdc & 0x04u) != 0u ? 16u : 8u;
    ppu->scanline_sprite_count = 0u;

    for (uint8_t i = 0u; i < 40u && ppu->scanline_sprite_count < 10u; i++) {
        uint16_t base = (uint16_t)i * 4u;
        uint8_t sy   = ppu->mmu->oam[base + 0u];
        uint8_t sx   = ppu->mmu->oam[base + 1u];
        uint8_t tile = ppu->mmu->oam[base + 2u];
        uint8_t attr = ppu->mmu->oam[base + 3u];

        int top    = (int)sy - 16;
        int bottom = top + (int)height;
        if ((int)ppu->ly >= top && (int)ppu->ly < bottom) {
            PpuSprite *sp = &ppu->scanline_sprites[ppu->scanline_sprite_count++];
            sp->y       = sy;
            sp->x       = sx;
            sp->tile    = tile;
            sp->attr    = attr;
            sp->oam_idx = i;
        }
    }
}

static uint8_t fetch_tile_pixel(const MMU *mmu, uint16_t tile_addr, uint8_t row, uint8_t col) {
    uint8_t lo = mmu->vram[0][tile_addr + (uint16_t)row * 2u];
    uint8_t hi = mmu->vram[0][tile_addr + (uint16_t)row * 2u + 1u];
    uint8_t bit = (uint8_t)(7u - col);
    return (uint8_t)((((hi >> bit) & 1u) << 1) | ((lo >> bit) & 1u));
}

static void ppu_render_scanline(PPU *ppu) {
    if (ppu->ly >= PPU_SCREEN_HEIGHT || ppu->mmu == NULL) {
        return;
    }

    const uint32_t *pal_colors = ppu_active_palette(ppu);
    bool bg_win_enable  = (ppu->lcdc & 0x01u) != 0u;
    bool obj_enable     = (ppu->lcdc & 0x02u) != 0u;
    bool obj_tall       = (ppu->lcdc & 0x04u) != 0u;
    uint16_t bg_map     = (ppu->lcdc & 0x08u) != 0u ? 0x1C00u : 0x1800u;
    bool unsigned_tiles = (ppu->lcdc & 0x10u) != 0u;
    bool win_enable     = (ppu->lcdc & 0x20u) != 0u;
    uint16_t win_map    = (ppu->lcdc & 0x40u) != 0u ? 0x1C00u : 0x1800u;

    bool win_on_line = win_enable && ppu->wy_triggered && (ppu->wx <= 166u);
    int  win_x_start = (int)ppu->wx - 7;
    uint8_t sprite_height = obj_tall ? 16u : 8u;

    for (uint16_t x = 0u; x < PPU_SCREEN_WIDTH; x++) {
        uint8_t bg_color_idx = 0u;
        uint8_t bg_shade     = 0u;

        if (bg_win_enable) {
            uint16_t map_base;
            uint8_t  tile_col;
            uint8_t  tile_row;
            uint8_t  tile_x;
            uint8_t  tile_y;

            if (win_on_line && (int)x >= win_x_start) {
                uint16_t wx_px = (uint16_t)((int)x - win_x_start);
                uint8_t  wy_px = ppu->window_line;
                map_base = win_map;
                tile_col = (uint8_t)((wx_px >> 3) & 31u);
                tile_row = (uint8_t)((wy_px >> 3) & 31u);
                tile_x   = (uint8_t)(wx_px & 7u);
                tile_y   = (uint8_t)(wy_px & 7u);
            } else {
                uint8_t bx = (uint8_t)(ppu->scx + (uint8_t)x);
                uint8_t by = (uint8_t)(ppu->scy + ppu->ly);
                map_base = bg_map;
                tile_col = (uint8_t)((bx >> 3) & 31u);
                tile_row = (uint8_t)((by >> 3) & 31u);
                tile_x   = (uint8_t)(bx & 7u);
                tile_y   = (uint8_t)(by & 7u);
            }

            uint8_t tile_id = ppu->mmu->vram[0][map_base + (uint16_t)tile_row * 32u + tile_col];
            uint16_t tile_addr = unsigned_tiles
                ? (uint16_t)((uint16_t)tile_id * 16u)
                : (uint16_t)(0x1000 + (int16_t)(int8_t)tile_id * 16);

            bg_color_idx = fetch_tile_pixel(ppu->mmu, tile_addr, tile_y, tile_x);
            bg_shade     = (uint8_t)((ppu->bgp >> (bg_color_idx * 2u)) & 0x03u);
        }

        uint8_t final_shade = bg_shade;

        if (obj_enable) {
            bool    have_sprite = false;
            uint8_t best_x      = 0xFFu;
            uint8_t best_color  = 0u;
            uint8_t best_attr   = 0u;

            for (uint8_t i = 0u; i < ppu->scanline_sprite_count; i++) {
                const PpuSprite *sp = &ppu->scanline_sprites[i];
                int sx = (int)sp->x - 8;
                if ((int)x < sx || (int)x >= sx + 8) {
                    continue;
                }

                uint8_t px = (uint8_t)((int)x - sx);
                if ((sp->attr & 0x20u) != 0u) {
                    px = (uint8_t)(7u - px);
                }

                uint8_t py = (uint8_t)((int)ppu->ly + 16 - (int)sp->y);
                if ((sp->attr & 0x40u) != 0u) {
                    py = (uint8_t)((sprite_height - 1u) - py);
                }

                uint8_t tile = obj_tall ? (uint8_t)(sp->tile & 0xFEu) : sp->tile;
                uint8_t color = fetch_tile_pixel(ppu->mmu, (uint16_t)tile * 16u, py, px);
                if (color == 0u) {
                    continue;
                }

                /* Στο DMG προηγείται το sprite με το μικρότερο X, έπειτα ο μικρότερος δείκτης OAM */
                if (!have_sprite || sp->x < best_x) {
                    have_sprite = true;
                    best_x      = sp->x;
                    best_color  = color;
                    best_attr   = sp->attr;
                }
            }

            if (have_sprite) {
                bool bg_over_obj = (best_attr & 0x80u) != 0u;
                if (!(bg_over_obj && bg_color_idx != 0u)) {
                    uint8_t pal = (best_attr & 0x10u) != 0u ? ppu->obp1 : ppu->obp0;
                    final_shade = (uint8_t)((pal >> (best_color * 2u)) & 0x03u);
                }
            }
        }

        ppu->framebuffer[(uint32_t)ppu->ly * PPU_SCREEN_WIDTH + x] = pal_colors[final_shade];
    }

    if (win_on_line) {
        ppu->window_line++;
    }
}

static void ppu_step_dot(PPU *ppu) {
    if (ppu->ly < PPU_SCREEN_HEIGHT) {
        if (ppu->dot_counter == 0u) {
            ppu->mode = PPU_MODE_OAM_SCAN;
            if (ppu->ly == ppu->wy) {
                ppu->wy_triggered = true;
            }
            ppu_oam_scan(ppu);
            ppu->mode3_end_dot = (uint16_t)(80u + 172u + (ppu->scx & 0x07u) +
                                            (uint16_t)ppu->scanline_sprite_count * 6u);
            ppu_update_stat_irq(ppu);
        } else if (ppu->dot_counter == 80u) {
            ppu->mode = PPU_MODE_DRAWING;
            ppu_update_stat_irq(ppu);
        } else if (ppu->dot_counter == ppu->mode3_end_dot) {
            ppu_render_scanline(ppu);
            ppu->mode = PPU_MODE_HBLANK;
            ppu_update_stat_irq(ppu);
        }
    } else if (ppu->dot_counter == 0u) {
        if (ppu->ly == PPU_SCREEN_HEIGHT) {
            ppu->mode         = PPU_MODE_VBLANK;
            ppu->frame_ready  = true;
            ppu->window_line  = 0u;
            ppu->wy_triggered = false;
            if (ppu->mmu != NULL) {
                ppu->mmu->io[0x0F] = (uint8_t)(0xE0u | (ppu->mmu->io[0x0F] & 0x1Fu) | 0x01u);
            }
        }
        ppu_update_stat_irq(ppu);
    }

    ppu->dot_counter++;
    if (ppu->dot_counter >= 456u) {
        ppu->dot_counter = 0u;
        ppu->ly++;
        if (ppu->ly >= 154u) {
            ppu->ly = 0u;
        }
    }
}

void ppu_init(PPU *ppu, MMU *mmu) {
    memset(ppu, 0, sizeof(PPU));
    ppu->mmu            = mmu;
    ppu->palette_preset = PPU_PALETTE_DMG_GREEN;

    /* Post-Boot ROM DMG PPU registers (Pan Docs) */
    ppu->lcdc = 0x91u;
    ppu->stat = 0x85u;
    ppu->bgp  = 0xFCu;
    ppu->obp0 = 0xFFu;
    ppu->obp1 = 0xFFu;
    ppu->mode = PPU_MODE_VBLANK;

    const uint32_t *pal_colors = ppu_active_palette(ppu);
    for (uint32_t i = 0u; i < PPU_SCREEN_WIDTH * PPU_SCREEN_HEIGHT; i++) {
        ppu->framebuffer[i] = pal_colors[0];
    }
}

void ppu_set_palette(PPU *ppu, PpuPalettePreset preset) {
    if (!ppu) {
        return;
    }
    if ((int)preset < 0 || preset >= PPU_PALETTE_COUNT) {
        preset = PPU_PALETTE_DMG_GREEN;
    }
    ppu->palette_preset = preset;
    if (!ppu_lcd_enabled(ppu)) {
        const uint32_t *pal_colors = ppu_active_palette(ppu);
        for (uint32_t i = 0u; i < PPU_SCREEN_WIDTH * PPU_SCREEN_HEIGHT; i++) {
            ppu->framebuffer[i] = pal_colors[0];
        }
    }
}

void ppu_tick(PPU *ppu) {
    if (!ppu_lcd_enabled(ppu)) {
        return;
    }

    /* 1 M-cycle = 4 T-cycles (dots) */
    for (int d = 0; d < 4; d++) {
        ppu_step_dot(ppu);
    }
}

uint8_t ppu_read(const PPU *ppu, uint16_t addr) {
    switch (addr) {
        case 0xFF40u: return ppu->lcdc;
        case 0xFF41u: {
            uint8_t mode_bits = ppu_lcd_enabled(ppu) ? (uint8_t)(ppu->mode & 0x03u) : 0x00u;
            return (uint8_t)(0x80u | (ppu->stat & 0x7Cu) | mode_bits);
        }
        case 0xFF42u: return ppu->scy;
        case 0xFF43u: return ppu->scx;
        case 0xFF44u: return ppu->ly;
        case 0xFF45u: return ppu->lyc;
        case 0xFF47u: return ppu->bgp;
        case 0xFF48u: return ppu->obp0;
        case 0xFF49u: return ppu->obp1;
        case 0xFF4Au: return ppu->wy;
        case 0xFF4Bu: return ppu->wx;
        default:      return 0xFFu;
    }
}

void ppu_write(PPU *ppu, uint16_t addr, uint8_t val) {
    switch (addr) {
        case 0xFF40u: {
            bool was_enabled = ppu_lcd_enabled(ppu);
            ppu->lcdc = val;
            bool now_enabled = ppu_lcd_enabled(ppu);
            if (was_enabled && !now_enabled) {
                ppu->ly                    = 0u;
                ppu->dot_counter           = 0u;
                ppu->mode                  = PPU_MODE_HBLANK;
                ppu->window_line           = 0u;
                ppu->wy_triggered          = false;
                ppu->stat_irq_line         = false;
                ppu->scanline_sprite_count = 0u;
                const uint32_t *pal_colors = ppu_active_palette(ppu);
                for (uint32_t i = 0u; i < PPU_SCREEN_WIDTH * PPU_SCREEN_HEIGHT; i++) {
                    ppu->framebuffer[i] = pal_colors[0];
                }
            } else if (!was_enabled && now_enabled) {
                ppu->ly           = 0u;
                ppu->dot_counter  = 0u;
                ppu->mode         = PPU_MODE_OAM_SCAN;
                ppu->window_line  = 0u;
                ppu->wy_triggered = false;
                if (ppu->ly == ppu->wy) {
                    ppu->wy_triggered = true;
                }
                ppu_oam_scan(ppu);
                ppu->mode3_end_dot = (uint16_t)(80u + 172u + (ppu->scx & 0x07u) +
                                                (uint16_t)ppu->scanline_sprite_count * 6u);
                ppu_update_stat_irq(ppu);
            }
            break;
        }
        case 0xFF41u:
            ppu->stat = (uint8_t)(0x80u | (val & 0x78u) | (ppu->stat & 0x07u));
            ppu_update_stat_irq(ppu);
            break;
        case 0xFF42u: ppu->scy = val; break;
        case 0xFF43u: ppu->scx = val; break;
        case 0xFF44u: break; /* LY είναι read-only */
        case 0xFF45u:
            ppu->lyc = val;
            ppu_update_stat_irq(ppu);
            break;
        case 0xFF47u: ppu->bgp  = val; break;
        case 0xFF48u: ppu->obp0 = val; break;
        case 0xFF49u: ppu->obp1 = val; break;
        case 0xFF4Au: ppu->wy   = val; break;
        case 0xFF4Bu: ppu->wx   = val; break;
        default: break;
    }
}

bool ppu_oam_blocked(const PPU *ppu) {
    return ppu_lcd_enabled(ppu) &&
           (ppu->mode == PPU_MODE_OAM_SCAN || ppu->mode == PPU_MODE_DRAWING);
}

bool ppu_vram_blocked(const PPU *ppu) {
    return ppu_lcd_enabled(ppu) && (ppu->mode == PPU_MODE_DRAWING);
}