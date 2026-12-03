#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apu.h"
#include "cartridge.h"
#include "cpu.h"
#include "gui.h"
#include "joypad.h"
#include "mmu.h"
#include "ppu.h"
#include "savestate.h"

#define GB_WIDTH           160
#define GB_HEIGHT          144
#define SCALE              4
#define M_CYCLES_PER_FRAME 17556
#define DMG_FPS            59.7275

typedef struct {
    char   buf[256];
    size_t len;
    bool   done;
    bool   passed;
} SerialMonitor;

typedef struct {
    Cartridge     cart;
    bool          cart_loaded;
    char          rom_path[1024];
    char          bootrom_path[1024];

    MMU           mmu;
    PPU           ppu;
    APU           apu;
    Joypad        joypad;
    CPU           cpu;
    SerialMonitor mon;
} EmulatorSystem;

static void sdl_audio_callback(void *userdata, Uint8 *stream, int len) {
    APU *apu = (APU *)userdata;
    float *dst = (float *)stream;
    size_t float_count = (size_t)len / sizeof(float);
    apu_ring_pop(apu, dst, float_count);
}

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [--bootrom <dmg_boot.bin>] [--headless] [--max-cycles <N>] [--dump-ppm <out.ppm>] [<rom.gb>]\n",
            prog);
}

static void on_serial_byte(void *ctx, uint8_t ch) {
    SerialMonitor *mon = (SerialMonitor *)ctx;
    if (ch == 0u || mon->done) {
        return;
    }

    if (mon->len >= sizeof(mon->buf) - 1u) {
        size_t keep = sizeof(mon->buf) / 2u;
        memmove(mon->buf, mon->buf + (mon->len - keep), keep);
        mon->len = keep;
    }

    mon->buf[mon->len++] = (char)ch;
    mon->buf[mon->len]   = '\0';

    if (strstr(mon->buf, "Passed") != NULL) {
        mon->done   = true;
        mon->passed = true;
    } else if (strstr(mon->buf, "Failed") != NULL) {
        mon->done   = true;
        mon->passed = false;
    }
}

static bool has_display_env(void) {
    const char *display = getenv("DISPLAY");
    const char *wayland = getenv("WAYLAND_DISPLAY");
    const char *driver  = getenv("SDL_VIDEODRIVER");
    return (display && display[0] != '\0') ||
           (wayland && wayland[0] != '\0') ||
           (driver  && driver[0]  != '\0');
}

static bool write_ppm(const char *path, const uint32_t *fb) {
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        return false;
    }
    fprintf(fp, "P6\n%d %d\n255\n", GB_WIDTH, GB_HEIGHT);
    for (int i = 0; i < GB_WIDTH * GB_HEIGHT; i++) {
        uint32_t px = fb[i];
        uint8_t rgb[3] = {
            (uint8_t)((px >> 16) & 0xFFu),
            (uint8_t)((px >> 8)  & 0xFFu),
            (uint8_t)(px & 0xFFu)
        };
        fwrite(rgb, 1u, 3u, fp);
    }
    fclose(fp);
    return true;
}

static bool system_boot_or_reset(EmulatorSystem *sys, PpuPalettePreset pal, bool muted) {
    memset(&sys->mon, 0, sizeof(sys->mon));

    mmu_init(&sys->mmu, sys->cart_loaded ? &sys->cart : NULL);
    if (sys->bootrom_path[0] != '\0') {
        if (!mmu_load_boot_rom(&sys->mmu, sys->bootrom_path)) {
            return false;
        }
    }

    ppu_init(&sys->ppu, &sys->mmu);
    ppu_set_palette(&sys->ppu, pal);
    apu_init(&sys->apu);
    if (sys->mmu.boot_rom_active) {
        memset(sys->apu.regs, 0, sizeof(sys->apu.regs));
        sys->apu.power = true;
    }
    sys->apu.muted = muted;
    joypad_init(&sys->joypad, &sys->mmu);
    mmu_attach_ppu(&sys->mmu, &sys->ppu);
    mmu_attach_apu(&sys->mmu, &sys->apu);
    mmu_attach_joypad(&sys->mmu, &sys->joypad);
    mmu_set_serial_callback(&sys->mmu, on_serial_byte, &sys->mon);
    cpu_init(&sys->cpu, &sys->mmu);
    return true;
}

static bool system_load_rom(EmulatorSystem *sys, const char *path, PpuPalettePreset pal, bool muted) {
    Cartridge new_cart;
    if (!cartridge_load(&new_cart, path)) {
        return false;
    }
    if (sys->cart_loaded) {
        cartridge_save_ram(&sys->cart);
        cartridge_unload(&sys->cart);
    }
    sys->cart        = new_cart;
    sys->cart_loaded = true;
    snprintf(sys->rom_path, sizeof(sys->rom_path), "%s", path);
    return system_boot_or_reset(sys, pal, muted);
}

static bool check_blargg_mem_output(const MMU *mmu, bool *mem_running, SerialMonitor *mon) {
    if (mmu_peek8(mmu, 0xA001u) != 0xDEu ||
        mmu_peek8(mmu, 0xA002u) != 0xB0u ||
        mmu_peek8(mmu, 0xA003u) != 0x61u) {
        return false;
    }

    uint8_t status = mmu_peek8(mmu, 0xA000u);
    if (status == 0x80u) {
        *mem_running = true;
        return false;
    }

    if (!*mem_running) {
        return false;
    }

    char text[1024];
    size_t idx = 0u;
    for (uint16_t addr = 0xA004u; addr < 0xA400u && idx < sizeof(text) - 1u; addr++) {
        uint8_t ch = mmu_peek8(mmu, addr);
        if (ch == 0u) {
            break;
        }
        text[idx++] = (char)ch;
    }
    text[idx] = '\0';

    if (strstr(text, "Passed") != NULL) {
        printf("%s", text);
        mon->done   = true;
        mon->passed = true;
        return true;
    }
    if (strstr(text, "Failed") != NULL) {
        printf("%s", text);
        mon->done   = true;
        mon->passed = false;
        return true;
    }

    return false;
}

static void handle_sdl_key(Joypad *jp, SDL_Keycode key, bool pressed) {
    switch (key) {
        case SDLK_RIGHT:     joypad_set_button(jp, JOYPAD_RIGHT, pressed);  break;
        case SDLK_LEFT:      joypad_set_button(jp, JOYPAD_LEFT, pressed);   break;
        case SDLK_UP:        joypad_set_button(jp, JOYPAD_UP, pressed);     break;
        case SDLK_DOWN:      joypad_set_button(jp, JOYPAD_DOWN, pressed);   break;
        case SDLK_z:         joypad_set_button(jp, JOYPAD_A, pressed);      break;
        case SDLK_x:         joypad_set_button(jp, JOYPAD_B, pressed);      break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:  joypad_set_button(jp, JOYPAD_START, pressed);  break;
        case SDLK_BACKSPACE: joypad_set_button(jp, JOYPAD_SELECT, pressed); break;
        default: break;
    }
}

static void handle_gamepad_button(Joypad *jp, uint8_t btn, bool pressed) {
    switch (btn) {
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: joypad_set_button(jp, JOYPAD_RIGHT, pressed);  break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  joypad_set_button(jp, JOYPAD_LEFT, pressed);   break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:    joypad_set_button(jp, JOYPAD_UP, pressed);     break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  joypad_set_button(jp, JOYPAD_DOWN, pressed);   break;
        case SDL_CONTROLLER_BUTTON_A:          joypad_set_button(jp, JOYPAD_A, pressed);      break;
        case SDL_CONTROLLER_BUTTON_B:
        case SDL_CONTROLLER_BUTTON_X:          joypad_set_button(jp, JOYPAD_B, pressed);      break;
        case SDL_CONTROLLER_BUTTON_START:      joypad_set_button(jp, JOYPAD_START, pressed);  break;
        case SDL_CONTROLLER_BUTTON_BACK:       joypad_set_button(jp, JOYPAD_SELECT, pressed); break;
        default: break;
    }
}

static int run_headless(EmulatorSystem *sys, uint64_t max_cycles, const char *dump_ppm) {
    bool mem_running = false;
    bool serial_active = false;

    while (!sys->mon.done && (max_cycles == 0u || sys->cpu.m_cycles < max_cycles)) {
        size_t prev_len = sys->mon.len;
        int cycles = cpu_step(&sys->cpu);
        if (cycles < 0) {
            return 1;
        }
        apu_ring_clear(&sys->apu);
        if (sys->mon.len != prev_len) {
            serial_active = true;
        }
        if (!sys->mon.done && !serial_active) {
            check_blargg_mem_output(sys->cpu.mmu, &mem_running, &sys->mon);
        }
    }

    if (dump_ppm) {
        if (!write_ppm(dump_ppm, sys->ppu.framebuffer)) {
            fprintf(stderr, "Failed to write PPM: %s\n", dump_ppm);
            return 1;
        }
        printf("Saved framebuffer to %s (%llu M-cycles)\n",
               dump_ppm, (unsigned long long)sys->cpu.m_cycles);
        return 0;
    }

    if (sys->mon.done) {
        putchar('\n');
        return sys->mon.passed ? 0 : 1;
    }

    fprintf(stderr, "\nReached max_cycles (%llu) without Passed/Failed in Serial output.\n",
            (unsigned long long)max_cycles);
    return 1;
}

static void trigger_save_state(EmulatorSystem *sys, GuiState *gui) {
    if (!sys->cart_loaded) {
        gui_show_toast(gui, "NO ROM LOADED");
        return;
    }
    char path[1200];
    savestate_build_path(&sys->cart, gui->state_slot, path, sizeof(path));
    if (savestate_save(path, &sys->cpu, &sys->mmu, &sys->ppu, &sys->apu, &sys->joypad, &sys->cart)) {
        gui_show_toast(gui, "SAVED SLOT %d", gui->state_slot);
    } else {
        gui_show_toast(gui, "SAVE FAILED");
    }
}

static void trigger_load_state(EmulatorSystem *sys, GuiState *gui, SDL_AudioDeviceID audio_dev, double *drc_integral) {
    if (!sys->cart_loaded) {
        gui_show_toast(gui, "NO ROM LOADED");
        return;
    }
    char path[1200];
    savestate_build_path(&sys->cart, gui->state_slot, path, sizeof(path));
    if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
    bool ok = savestate_load(path, &sys->cpu, &sys->mmu, &sys->ppu, &sys->apu, &sys->joypad, &sys->cart);
    sys->apu.muted        = gui->muted;
    sys->apu.dynamic_rate = (double)APU_SAMPLE_RATE;
    apu_ring_clear(&sys->apu);
    *drc_integral = 0.0;
    if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);

    if (ok) {
        gui_show_toast(gui, "LOADED SLOT %d", gui->state_slot);
    } else {
        gui_show_toast(gui, "NO STATE IN SLOT %d", gui->state_slot);
    }
}

static void prefill_audio_buffer(EmulatorSystem *sys, int frames) {
    if (!sys->cart_loaded) return;
    for (int f = 0; f < frames; f++) {
        int fc = 0;
        while (fc < M_CYCLES_PER_FRAME) {
            int sc = cpu_step(&sys->cpu);
            if (sc < 0) break;
            fc += sc;
        }
    }
}

static int run_sdl(EmulatorSystem *sys, uint64_t max_cycles, const char *dump_ppm) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init unavailable (%s), falling back to headless mode.\n",
                SDL_GetError());
        return run_headless(sys, max_cycles, dump_ppm);
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "0");

    SDL_Window *window = SDL_CreateWindow(
        "GB Emulator (DMG) - F1: Menu",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        GB_WIDTH * SCALE,
        GB_HEIGHT * SCALE,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );

    if (!window) {
        fprintf(stderr, "SDL_CreateWindow unavailable (%s), falling back to headless mode.\n",
                SDL_GetError());
        SDL_Quit();
        return run_headless(sys, max_cycles, dump_ppm);
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer) {
        renderer = SDL_CreateRenderer(window, -1, 0);
    }
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer error: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_RenderSetLogicalSize(renderer, GB_WIDTH, GB_HEIGHT);

    SDL_Texture *texture = SDL_CreateTexture(
        renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        GB_WIDTH,
        GB_HEIGHT
    );
    if (!texture) {
        fprintf(stderr, "SDL_CreateTexture error: %s\n", SDL_GetError());
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GameController *pad = NULL;
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (SDL_IsGameController(i)) {
            pad = SDL_GameControllerOpen(i);
            break;
        }
    }

    SDL_AudioSpec want, obtained;
    memset(&want, 0, sizeof(want));
    want.freq     = (int)APU_SAMPLE_RATE;
    want.format   = AUDIO_F32SYS;
    want.channels = 2;
    want.samples  = 4096;
    want.callback = sdl_audio_callback;
    want.userdata = &sys->apu;
    SDL_AudioDeviceID audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &obtained, 0);
    if (audio_dev != 0) {
        prefill_audio_buffer(sys, 6);
        SDL_PauseAudioDevice(audio_dev, 0);
    }

    GuiState gui;
    gui_init(&gui, PPU_PALETTE_DMG_GREEN);
    if (!sys->cart_loaded) {
        gui_open_browser(&gui, GUI_BROWSE_ROM);
    } else {
        gui_show_toast(&gui, "F1: MENU  F5: SAVE  F8: LOAD");
    }

    const double freq = (double)SDL_GetPerformanceFrequency();
    const double base_frame_ticks = freq / DMG_FPS;
    uint64_t next_frame_ticks = SDL_GetPerformanceCounter();
    double drc_integral = 0.0;

    bool running = true;
    bool fullscreen = false;
    bool tab_fast_forward = false;
    int exit_code = 0;
    SDL_Event event;

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_CONTROLLERDEVICEADDED && !pad) {
                pad = SDL_GameControllerOpen(event.cdevice.which);
            } else if (event.type == SDL_CONTROLLERDEVICEREMOVED && pad) {
                SDL_GameControllerClose(pad);
                pad = NULL;
            } else if (event.type == SDL_CONTROLLERBUTTONDOWN && !gui_is_active(&gui)) {
                handle_gamepad_button(&sys->joypad, event.cbutton.button, true);
            } else if (event.type == SDL_CONTROLLERBUTTONUP && !gui_is_active(&gui)) {
                handle_gamepad_button(&sys->joypad, event.cbutton.button, false);
            } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0) {
                SDL_Keycode sym = event.key.keysym.sym;
                bool alt = (event.key.keysym.mod & KMOD_ALT) != 0;

                if (alt && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER)) {
                    fullscreen = !fullscreen;
                    SDL_SetWindowFullscreen(window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                    continue;
                }

                if (gui_is_active(&gui)) {
                    GuiAction act = gui_handle_key(&gui, sym);
                    ppu_set_palette(&sys->ppu, gui.palette);
                    sys->apu.muted = gui.muted;
                    if (act == GUI_ACTION_QUIT) {
                        running = false;
                    } else if (act == GUI_ACTION_RESET) {
                        if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
                        system_boot_or_reset(sys, gui.palette, gui.muted);
                        drc_integral = 0.0;
                        prefill_audio_buffer(sys, 6);
                        if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);
                        gui_show_toast(&gui, "SYSTEM RESET");
                    } else if (act == GUI_ACTION_SAVE_STATE) {
                        trigger_save_state(sys, &gui);
                    } else if (act == GUI_ACTION_LOAD_STATE) {
                        trigger_load_state(sys, &gui, audio_dev, &drc_integral);
                    } else if (act == GUI_ACTION_LOAD_ROM_FILE) {
                        if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
                        bool ok = system_load_rom(sys, gui.selected_path, gui.palette, gui.muted);
                        drc_integral = 0.0;
                        if (ok) prefill_audio_buffer(sys, 6);
                        if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);
                        if (ok) {
                            gui_show_toast(&gui, "LOADED: %s", sys->cart.title);
                        } else {
                            gui_show_toast(&gui, "FAILED TO LOAD ROM");
                        }
                    } else if (act == GUI_ACTION_LOAD_BOOTROM_FILE) {
                        snprintf(sys->bootrom_path, sizeof(sys->bootrom_path), "%s", gui.selected_path);
                        if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
                        bool ok = system_boot_or_reset(sys, gui.palette, gui.muted);
                        drc_integral = 0.0;
                        if (ok) prefill_audio_buffer(sys, 6);
                        if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);
                        if (ok) {
                            gui_show_toast(&gui, "BOOT ROM LOADED");
                        } else {
                            sys->bootrom_path[0] = '\0';
                            gui_show_toast(&gui, "INVALID BOOT ROM");
                        }
                    }
                    next_frame_ticks = SDL_GetPerformanceCounter();
                } else {
                    if (sym == SDLK_ESCAPE) {
                        running = false;
                    } else if (sym == SDLK_F1) {
                        gui_open_menu(&gui);
                    } else if (sym == SDLK_F5) {
                        trigger_save_state(sys, &gui);
                    } else if (sym == SDLK_F8) {
                        trigger_load_state(sys, &gui, audio_dev, &drc_integral);
                    } else if (sym == SDLK_TAB) {
                        tab_fast_forward = true;
                    } else if (sym == SDLK_m) {
                        gui.muted = !gui.muted;
                        sys->apu.muted = gui.muted;
                        gui_show_toast(&gui, gui.muted ? "AUDIO MUTED" : "AUDIO ON");
                    } else {
                        handle_sdl_key(&sys->joypad, sym, true);
                    }
                }
            } else if (event.type == SDL_KEYUP) {
                if (event.key.keysym.sym == SDLK_TAB) {
                    tab_fast_forward = false;
                } else if (!gui_is_active(&gui)) {
                    handle_sdl_key(&sys->joypad, event.key.keysym.sym, false);
                }
            }
        }

        int speed = tab_fast_forward ? 4 : gui.speed_multiplier;

        if (sys->cart_loaded && !gui_is_active(&gui)) {
            for (int f = 0; f < speed && running; f++) {
                int frame_cycles = 0;
                sys->ppu.frame_ready = false;
                while (frame_cycles < M_CYCLES_PER_FRAME && !sys->ppu.frame_ready) {
                    if (max_cycles != 0u && sys->cpu.m_cycles >= max_cycles) {
                        running = false;
                        break;
                    }
                    int step_cycles = cpu_step(&sys->cpu);
                    if (step_cycles < 0) {
                        exit_code = 1;
                        running = false;
                        break;
                    }
                    frame_cycles += step_cycles;
                }
            }

            /* PI Controller για Dynamic Rate Control (κλειδώνει στο 50% πληρότητας) */
            uint32_t ring_avail = apu_ring_available(&sys->apu);
            if (speed == 1) {
                const double target = (double)(APU_RING_SIZE / 2u);
                double error = (target - (double)ring_avail) / target;
                if (error > 1.0) error = 1.0;
                if (error < -1.0) error = -1.0;

                drc_integral += error * 0.0005;
                if (drc_integral > 0.004) drc_integral = 0.004;
                if (drc_integral < -0.004) drc_integral = -0.004;

                double adjust = 0.004 * error + drc_integral;
                if (adjust > 0.006) adjust = 0.006;
                if (adjust < -0.006) adjust = -0.006;

                double desired_rate = (double)APU_SAMPLE_RATE * (1.0 + adjust);
                sys->apu.dynamic_rate = sys->apu.dynamic_rate * 0.90 + desired_rate * 0.10;
            } else {
                sys->apu.dynamic_rate = (double)APU_SAMPLE_RATE;
                drc_integral = 0.0;
            }
        }

        SDL_UpdateTexture(texture, NULL, sys->ppu.framebuffer, GB_WIDTH * (int)sizeof(uint32_t));
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, NULL, NULL);
        gui_render(&gui, renderer, GB_WIDTH, GB_HEIGHT,
                   sys->cart_loaded ? sys->cart.title : "NO ROM");
        SDL_RenderPresent(renderer);

        /* Pacing πάνω στο Ring Buffer */
        if (audio_dev != 0 && sys->cart_loaded && !gui_is_active(&gui) && speed == 1) {
            const uint32_t callback_floats = (uint32_t)obtained.samples * 2u;
            const uint32_t max_fill = callback_floats * 2u;
            while (running) {
                uint32_t avail = apu_ring_available(&sys->apu);
                if (avail <= max_fill) {
                    break;
                }
                if (avail > max_fill + 1500u) {
                    SDL_Delay(1);
                } else {
                    SDL_Delay(0);
                }
            }
            next_frame_ticks = SDL_GetPerformanceCounter();
        } else {
            next_frame_ticks += (uint64_t)base_frame_ticks;
            uint64_t now = SDL_GetPerformanceCounter();
            if (next_frame_ticks > now) {
                double remaining_ms = ((double)(next_frame_ticks - now) * 1000.0) / freq;
                if (remaining_ms > 2.5) {
                    SDL_Delay((uint32_t)(remaining_ms - 2.0));
                }
                while (SDL_GetPerformanceCounter() < next_frame_ticks) {
                }
            } else {
                next_frame_ticks = now;
            }
        }
    }

    if (dump_ppm && sys->cart_loaded) {
        (void)write_ppm(dump_ppm, sys->ppu.framebuffer);
    }

    if (pad) {
        SDL_GameControllerClose(pad);
    }
    if (audio_dev != 0) {
        SDL_CloseAudioDevice(audio_dev);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return exit_code;
}

int main(int argc, char *argv[]) {
    bool headless = false;
    uint64_t max_cycles = 0u;
    const char *dump_ppm = NULL;
    const char *bootrom_path = NULL;
    const char *rom_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--bootrom") == 0 && i + 1 < argc) {
            bootrom_path = argv[++i];
        } else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dump-ppm") == 0 && i + 1 < argc) {
            dump_ppm = argv[++i];
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        } else {
            rom_path = argv[i];
        }
    }

    static EmulatorSystem sys;
    memset(&sys, 0, sizeof(sys));

    if (bootrom_path) {
        snprintf(sys.bootrom_path, sizeof(sys.bootrom_path), "%s", bootrom_path);
    }

    if (rom_path) {
        if (!system_load_rom(&sys, rom_path, PPU_PALETTE_DMG_GREEN, false)) {
            fprintf(stderr, "Failed to load ROM: %s\n", rom_path);
            return 1;
        }
        printf("Loaded ROM: %s | Title: \"%s\" | Type: 0x%02X | Size: %zu KB\n",
               rom_path, sys.cart.title, sys.cart.cart_type, sys.cart.rom_size / 1024u);
    } else if (headless) {
        print_usage(argv[0]);
        return 1;
    } else {
        system_boot_or_reset(&sys, PPU_PALETTE_DMG_GREEN, false);
    }

    if (!headless && !has_display_env()) {
        headless = true;
    }

    int status = headless
        ? run_headless(&sys, max_cycles, dump_ppm)
        : run_sdl(&sys, max_cycles, dump_ppm);

    if (sys.cart_loaded) {
        cartridge_save_ram(&sys.cart);
        cartridge_unload(&sys.cart);
    }
    return status;
}