#ifndef GUI_H
#define GUI_H

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include "ppu.h"

typedef enum {
    GUI_SCREEN_NONE = 0,
    GUI_SCREEN_MAIN_MENU,
    GUI_SCREEN_FILE_BROWSER
} GuiScreen;

typedef enum {
    GUI_BROWSE_ROM = 0,
    GUI_BROWSE_BOOTROM
} GuiBrowseTarget;

typedef enum {
    GUI_ACTION_NONE = 0,
    GUI_ACTION_RESUME,
    GUI_ACTION_RESET,
    GUI_ACTION_SAVE_STATE,
    GUI_ACTION_LOAD_STATE,
    GUI_ACTION_LOAD_ROM_FILE,
    GUI_ACTION_LOAD_BOOTROM_FILE,
    GUI_ACTION_QUIT
} GuiAction;

#define GUI_MAX_FILES 512

typedef struct {
    char name[256];
    bool is_dir;
} GuiFileEntry;

typedef struct {
    GuiScreen       screen;
    GuiBrowseTarget browse_target;
    int             menu_cursor;

    /* Επιλογές */
    int              speed_multiplier; /* 1, 2, 4 */
    PpuPalettePreset palette;
    bool             muted;
    int              volume_percent;   /* 0..100 */
    int              state_slot;       /* 1..3 */

    /* File Browser state */
    char         current_dir[1024];
    char         selected_path[1024];
    GuiFileEntry entries[GUI_MAX_FILES];
    int          entry_count;
    int          browser_cursor;
    int          browser_scroll;

    /* OSD Toast notification */
    char     toast_text[96];
    uint32_t toast_expire_ticks;
} GuiState;

void      gui_init(GuiState *gui, PpuPalettePreset initial_palette);
void      gui_open_menu(GuiState *gui);
void      gui_open_browser(GuiState *gui, GuiBrowseTarget target);
void      gui_close(GuiState *gui);
bool      gui_is_active(const GuiState *gui);
void      gui_show_toast(GuiState *gui, const char *fmt, ...);

GuiAction gui_handle_key(GuiState *gui, SDL_Keycode key);
void      gui_render(const GuiState *gui, SDL_Renderer *renderer,
                     int logical_w, int logical_h, const char *rom_title);

#endif