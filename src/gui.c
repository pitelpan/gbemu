#define _POSIX_C_SOURCE 200809L
#include "gui.h"
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Βασική 8x8 ASCII bitmap γραμματοσειρά (χαρακτήρες 32..95, αυτόματο uppercase) */
static const uint8_t FONT8X8[64][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* '!' */
    {0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00}, /* '"' */
    {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, /* '#' */
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, /* '$' */
    {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, /* '%' */
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, /* '&' */
    {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, /* ''' */
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, /* '(' */
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, /* ')' */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* '*' */
    {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, /* '+' */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, /* ',' */
    {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, /* '-' */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, /* '.' */
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, /* '/' */
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, /* '0' */
    {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, /* '1' */
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, /* '2' */
    {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, /* '3' */
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, /* '4' */
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, /* '5' */
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, /* '6' */
    {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, /* '7' */
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, /* '8' */
    {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, /* '9' */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, /* ':' */
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, /* ';' */
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, /* '<' */
    {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, /* '=' */
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, /* '>' */
    {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, /* '?' */
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, /* '@' */
    {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, /* 'A' */
    {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, /* 'B' */
    {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, /* 'C' */
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, /* 'D' */
    {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, /* 'E' */
    {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, /* 'F' */
    {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, /* 'G' */
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, /* 'H' */
    {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* 'I' */
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, /* 'J' */
    {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, /* 'K' */
    {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, /* 'L' */
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, /* 'M' */
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, /* 'N' */
    {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, /* 'O' */
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, /* 'P' */
    {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, /* 'Q' */
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, /* 'R' */
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, /* 'S' */
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, /* 'T' */
    {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, /* 'U' */
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, /* 'V' */
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, /* 'W' */
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, /* 'X' */
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, /* 'Y' */
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, /* 'Z' */
    {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00}, /* '[' */
    {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, /* '\' */
    {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, /* ']' */
    {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, /* '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}  /* '_' */
};

enum {
    MENU_RESUME = 0,
    MENU_LOAD_ROM,
    MENU_LOAD_BOOTROM,
    MENU_SAVE_STATE,
    MENU_LOAD_STATE,
    MENU_STATE_SLOT,
    MENU_PALETTE,
    MENU_SPEED,
    MENU_AUDIO,
    MENU_RESET,
    MENU_QUIT,
    MENU_ITEM_COUNT
};

static bool has_valid_ext(const char *name, GuiBrowseTarget target) {
    const char *dot = strrchr(name, '.');
    if (!dot) {
        return false;
    }
    char ext[16];
    size_t i = 0;
    for (; dot[i] && i < sizeof(ext) - 1; i++) {
        ext[i] = (char)tolower((unsigned char)dot[i]);
    }
    ext[i] = '\0';

    if (target == GUI_BROWSE_BOOTROM) {
        return strcmp(ext, ".bin") == 0 || strcmp(ext, ".rom") == 0 || strcmp(ext, ".gb") == 0;
    }
    return strcmp(ext, ".gb") == 0 || strcmp(ext, ".gbc") == 0;
}

static int cmp_entries(const void *a, const void *b) {
    const GuiFileEntry *ea = (const GuiFileEntry *)a;
    const GuiFileEntry *eb = (const GuiFileEntry *)b;
    if (ea->is_dir != eb->is_dir) {
        return ea->is_dir ? -1 : 1;
    }
    return strcmp(ea->name, eb->name);
}

static void refresh_directory(GuiState *gui) {
    gui->entry_count    = 0;
    gui->browser_cursor = 0;
    gui->browser_scroll = 0;

    DIR *dir = opendir(gui->current_dir);
    if (!dir) {
        return;
    }

    /* Είσοδος επιστροφής στον γονικό φάκελο */
    snprintf(gui->entries[0].name, sizeof(gui->entries[0].name), "..");
    gui->entries[0].is_dir = true;
    gui->entry_count = 1;

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && gui->entry_count < GUI_MAX_FILES) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        char full[1280];
        snprintf(full, sizeof(full), "%s/%s", gui->current_dir, ent->d_name);

        struct stat st;
        if (stat(full, &st) != 0) {
            continue;
        }

        bool is_dir = S_ISDIR(st.st_mode);
        if (!is_dir && !has_valid_ext(ent->d_name, gui->browse_target)) {
            continue;
        }

        GuiFileEntry *dst = &gui->entries[gui->entry_count++];
        snprintf(dst->name, sizeof(dst->name), "%s", ent->d_name);
        dst->is_dir = is_dir;
    }
    closedir(dir);

    if (gui->entry_count > 1) {
        qsort(&gui->entries[1], (size_t)(gui->entry_count - 1),
              sizeof(GuiFileEntry), cmp_entries);
    }
}

void gui_init(GuiState *gui, PpuPalettePreset initial_palette) {
    memset(gui, 0, sizeof(GuiState));
    gui->screen           = GUI_SCREEN_NONE;
    gui->speed_multiplier = 1;
    gui->palette          = initial_palette;
    gui->muted            = false;
    gui->volume_percent   = 100;
    gui->state_slot       = 1;

    if (!getcwd(gui->current_dir, sizeof(gui->current_dir))) {
        snprintf(gui->current_dir, sizeof(gui->current_dir), ".");
    }
}

void gui_open_menu(GuiState *gui) {
    gui->screen = GUI_SCREEN_MAIN_MENU;
}

void gui_open_browser(GuiState *gui, GuiBrowseTarget target) {
    gui->browse_target = target;
    gui->screen        = GUI_SCREEN_FILE_BROWSER;
    refresh_directory(gui);
}

void gui_close(GuiState *gui) {
    gui->screen = GUI_SCREEN_NONE;
}

bool gui_is_active(const GuiState *gui) {
    return gui->screen != GUI_SCREEN_NONE;
}

void gui_show_toast(GuiState *gui, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(gui->toast_text, sizeof(gui->toast_text), fmt, ap);
    va_end(ap);
    gui->toast_expire_ticks = SDL_GetTicks() + 2200u;
}

static void step_parent_dir(char *path) {
    size_t len = strlen(path);
    while (len > 1 && path[len - 1] == '/') {
        path[--len] = '\0';
    }
    char *slash = strrchr(path, '/');
    if (!slash) {
        snprintf(path, 1024, ".");
    } else if (slash == path) {
        path[1] = '\0';
    } else {
        *slash = '\0';
    }
}

GuiAction gui_handle_key(GuiState *gui, SDL_Keycode key) {
    if (gui->screen == GUI_SCREEN_MAIN_MENU) {
        if (key == SDLK_F1 || key == SDLK_ESCAPE) {
            gui_close(gui);
            return GUI_ACTION_RESUME;
        }
        if (key == SDLK_UP) {
            gui->menu_cursor = (gui->menu_cursor + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT;
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_DOWN) {
            gui->menu_cursor = (gui->menu_cursor + 1) % MENU_ITEM_COUNT;
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_LEFT || key == SDLK_RIGHT) {
            int dir = (key == SDLK_RIGHT) ? 1 : -1;
            if (gui->menu_cursor == MENU_STATE_SLOT) {
                gui->state_slot = ((gui->state_slot - 1 + 3 + dir) % 3) + 1;
            } else if (gui->menu_cursor == MENU_PALETTE) {
                gui->palette = (PpuPalettePreset)(((int)gui->palette + PPU_PALETTE_COUNT + dir) % PPU_PALETTE_COUNT);
            } else if (gui->menu_cursor == MENU_SPEED) {
                if (gui->speed_multiplier == 1) gui->speed_multiplier = (dir > 0) ? 2 : 4;
                else if (gui->speed_multiplier == 2) gui->speed_multiplier = (dir > 0) ? 4 : 1;
                else gui->speed_multiplier = (dir > 0) ? 1 : 2;
            } else if (gui->menu_cursor == MENU_AUDIO) {
                gui->muted = !gui->muted;
            }
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_z) {
            switch (gui->menu_cursor) {
                case MENU_RESUME:
                    gui_close(gui);
                    return GUI_ACTION_RESUME;
                case MENU_LOAD_ROM:
                    gui_open_browser(gui, GUI_BROWSE_ROM);
                    return GUI_ACTION_NONE;
                case MENU_LOAD_BOOTROM:
                    gui_open_browser(gui, GUI_BROWSE_BOOTROM);
                    return GUI_ACTION_NONE;
                case MENU_SAVE_STATE:
                    gui_close(gui);
                    return GUI_ACTION_SAVE_STATE;
                case MENU_LOAD_STATE:
                    gui_close(gui);
                    return GUI_ACTION_LOAD_STATE;
                case MENU_STATE_SLOT:
                    gui->state_slot = (gui->state_slot % 3) + 1;
                    return GUI_ACTION_NONE;
                case MENU_PALETTE:
                    gui->palette = (PpuPalettePreset)(((int)gui->palette + 1) % PPU_PALETTE_COUNT);
                    return GUI_ACTION_NONE;
                case MENU_SPEED:
                    gui->speed_multiplier = (gui->speed_multiplier == 1) ? 2 : (gui->speed_multiplier == 2 ? 4 : 1);
                    return GUI_ACTION_NONE;
                case MENU_AUDIO:
                    gui->muted = !gui->muted;
                    return GUI_ACTION_NONE;
                case MENU_RESET:
                    gui_close(gui);
                    return GUI_ACTION_RESET;
                case MENU_QUIT:
                    return GUI_ACTION_QUIT;
                default:
                    break;
            }
        }
        return GUI_ACTION_NONE;
    }

    if (gui->screen == GUI_SCREEN_FILE_BROWSER) {
        if (key == SDLK_ESCAPE || key == SDLK_F1) {
            gui_open_menu(gui);
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_BACKSPACE) {
            step_parent_dir(gui->current_dir);
            refresh_directory(gui);
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_UP && gui->entry_count > 0) {
            gui->browser_cursor = (gui->browser_cursor + gui->entry_count - 1) % gui->entry_count;
            return GUI_ACTION_NONE;
        }
        if (key == SDLK_DOWN && gui->entry_count > 0) {
            gui->browser_cursor = (gui->browser_cursor + 1) % gui->entry_count;
            return GUI_ACTION_NONE;
        }
        if ((key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_z) && gui->entry_count > 0) {
            const GuiFileEntry *sel = &gui->entries[gui->browser_cursor];
            if (sel->is_dir) {
                if (strcmp(sel->name, "..") == 0) {
                    step_parent_dir(gui->current_dir);
                } else {
                    char next[1280];
                    int n = (strcmp(gui->current_dir, "/") == 0)
                        ? snprintf(next, sizeof(next), "/%s", sel->name)
                        : snprintf(next, sizeof(next), "%s/%s", gui->current_dir, sel->name);
                    if (n > 0 && (size_t)n < sizeof(gui->current_dir)) {
                        memcpy(gui->current_dir, next, (size_t)n + 1u);
                    }
                }
                refresh_directory(gui);
                return GUI_ACTION_NONE;
            }

            char full_sel[1280];
            int n = (strcmp(gui->current_dir, "/") == 0)
                ? snprintf(full_sel, sizeof(full_sel), "/%s", sel->name)
                : snprintf(full_sel, sizeof(full_sel), "%s/%s", gui->current_dir, sel->name);
            if (n > 0 && (size_t)n < sizeof(gui->selected_path)) {
                memcpy(gui->selected_path, full_sel, (size_t)n + 1u);
            }
            gui_close(gui);
            return (gui->browse_target == GUI_BROWSE_BOOTROM)
                ? GUI_ACTION_LOAD_BOOTROM_FILE
                : GUI_ACTION_LOAD_ROM_FILE;
        }
    }

    return GUI_ACTION_NONE;
}

static void draw_char(SDL_Renderer *r, int x, int y, char c, int scale) {
    unsigned char uc = (unsigned char)toupper((unsigned char)c);
    if (uc < 32u || uc > 95u) {
        uc = '?';
    }
    const uint8_t *glyph = FONT8X8[uc - 32u];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (1u << col)) {
                SDL_Rect px = { x + col * scale, y + row * scale, scale, scale };
                SDL_RenderFillRect(r, &px);
            }
        }
    }
}

static void draw_text(SDL_Renderer *r, int x, int y, const char *text, int scale, SDL_Color col) {
    SDL_SetRenderDrawColor(r, col.r, col.g, col.b, col.a);
    for (size_t i = 0; text[i] != '\0'; i++) {
        draw_char(r, x + (int)i * (8 * scale + scale), y, text[i], scale);
    }
}

void gui_render(const GuiState *gui, SDL_Renderer *renderer,
                int logical_w, int logical_h, const char *rom_title) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    SDL_Color white  = {245, 248, 240, 255};
    SDL_Color dim    = {160, 175, 160, 255};
    SDL_Color accent = {155, 188, 15,  255};
    SDL_Color dark   = {15,  28,  15,  255};

    /* OSD Toast notification (κάτω μπάρα) */
    if (gui->toast_text[0] != '\0' && SDL_GetTicks() < gui->toast_expire_ticks) {
        SDL_Rect bar = { 4, logical_h - 14, logical_w - 8, 11 };
        SDL_SetRenderDrawColor(renderer, 12, 24, 12, 220);
        SDL_RenderFillRect(renderer, &bar);
        draw_text(renderer, 7, logical_h - 12, gui->toast_text, 1, accent);
    }

    if (gui->screen == GUI_SCREEN_NONE) {
        return;
    }

    /* Σκούρο ημιδιαφανές backdrop */
    SDL_Rect full = { 0, 0, logical_w, logical_h };
    SDL_SetRenderDrawColor(renderer, 10, 18, 10, 225);
    SDL_RenderFillRect(renderer, &full);

    SDL_Rect frame = { 6, 6, logical_w - 12, logical_h - 12 };
    SDL_SetRenderDrawColor(renderer, accent.r, accent.g, accent.b, 255);
    SDL_RenderDrawRect(renderer, &frame);

    if (gui->screen == GUI_SCREEN_MAIN_MENU) {
        draw_text(renderer, 12, 10, "GBEMU MENU (F1)", 1, accent);
        if (rom_title && rom_title[0] != '\0') {
            draw_text(renderer, 12, 20, rom_title, 1, dim);
        }

        const char *pal_names[] = { "DMG GREEN", "POCKET", "B&W" };
        char items[MENU_ITEM_COUNT][32];
        snprintf(items[MENU_RESUME],       sizeof(items[0]), "RESUME");
        snprintf(items[MENU_LOAD_ROM],     sizeof(items[0]), "LOAD ROM...");
        snprintf(items[MENU_LOAD_BOOTROM], sizeof(items[0]), "LOAD BOOT ROM...");
        snprintf(items[MENU_SAVE_STATE],   sizeof(items[0]), "SAVE STATE (F5)");
        snprintf(items[MENU_LOAD_STATE],   sizeof(items[0]), "LOAD STATE (F8)");
        snprintf(items[MENU_STATE_SLOT],   sizeof(items[0]), "STATE SLOT: <%d>", gui->state_slot);
        snprintf(items[MENU_PALETTE],      sizeof(items[0]), "PALETTE: <%s>", pal_names[gui->palette]);
        snprintf(items[MENU_SPEED],        sizeof(items[0]), "SPEED: <%dX>", gui->speed_multiplier);
        snprintf(items[MENU_AUDIO],        sizeof(items[0]), "AUDIO: <%s>", gui->muted ? "MUTED" : "ON");
        snprintf(items[MENU_RESET],        sizeof(items[0]), "RESET SYSTEM");
        snprintf(items[MENU_QUIT],         sizeof(items[0]), "QUIT (ESC)");

        int start_y = 32;
        for (int i = 0; i < MENU_ITEM_COUNT; i++) {
            int y = start_y + i * 9;
            if (i == gui->menu_cursor) {
                SDL_Rect sel = { 10, y - 1, logical_w - 20, 9 };
                SDL_SetRenderDrawColor(renderer, accent.r, accent.g, accent.b, 255);
                SDL_RenderFillRect(renderer, &sel);
                draw_text(renderer, 13, y, items[i], 1, dark);
            } else {
                draw_text(renderer, 13, y, items[i], 1, white);
            }
        }
        return;
    }

    if (gui->screen == GUI_SCREEN_FILE_BROWSER) {
        const char *hdr = (gui->browse_target == GUI_BROWSE_BOOTROM)
            ? "SELECT BOOT ROM"
            : "SELECT ROM (.GB/.GBC)";
        draw_text(renderer, 11, 10, hdr, 1, accent);

        /* Εμφάνιση τρέχοντος φακέλου (τελευταίοι 16 χαρακτήρες) */
        size_t dlen = strlen(gui->current_dir);
        const char *dshow = (dlen > 16) ? (gui->current_dir + dlen - 16) : gui->current_dir;
        draw_text(renderer, 11, 20, dshow, 1, dim);

        int visible_rows = 10;
        int scroll = 0;
        if (gui->browser_cursor >= visible_rows) {
            scroll = gui->browser_cursor - visible_rows + 1;
        }

        for (int row = 0; row < visible_rows && (scroll + row) < gui->entry_count; row++) {
            int idx = scroll + row;
            int y   = 32 + row * 10;
            const GuiFileEntry *ent = &gui->entries[idx];

            char label[32];
            if (ent->is_dir) {
                snprintf(label, sizeof(label), "[%.13s]", ent->name);
            } else {
                snprintf(label, sizeof(label), "%.15s", ent->name);
            }

            if (idx == gui->browser_cursor) {
                SDL_Rect sel = { 10, y - 1, logical_w - 20, 9 };
                SDL_SetRenderDrawColor(renderer, accent.r, accent.g, accent.b, 255);
                SDL_RenderFillRect(renderer, &sel);
                draw_text(renderer, 12, y, label, 1, dark);
            } else {
                draw_text(renderer, 12, y, label, 1, ent->is_dir ? accent : white);
            }
        }
    }
}