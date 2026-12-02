#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apu.h"
#include "cartridge.h"
#include "cpu.h"
#include "joypad.h"
#include "mmu.h"
#include "ppu.h"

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

static void print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [--bootrom <dmg_boot.bin>] [--headless] [--max-cycles <N>] [--dump-ppm <out.ppm>] <rom.gb>\n",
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

static int run_headless(CPU *cpu, PPU *ppu, APU *apu, SerialMonitor *mon,
                        uint64_t max_cycles, const char *dump_ppm) {
    bool mem_running = false;
    bool serial_active = false;

    while (!mon->done && (max_cycles == 0u || cpu->m_cycles < max_cycles)) {
        size_t prev_len = mon->len;
        int cycles = cpu_step(cpu);
        if (cycles < 0) {
            return 1;
        }
        if (apu) {
            apu->out_count = 0u;
        }
        if (mon->len != prev_len) {
            serial_active = true;
        }
        if (!mon->done && !serial_active) {
            check_blargg_mem_output(cpu->mmu, &mem_running, mon);
        }
    }

    if (dump_ppm) {
        if (!write_ppm(dump_ppm, ppu->framebuffer)) {
            fprintf(stderr, "Failed to write PPM: %s\n", dump_ppm);
            return 1;
        }
        printf("Saved framebuffer to %s (%llu M-cycles)\n",
               dump_ppm, (unsigned long long)cpu->m_cycles);
        return 0;
    }

    if (mon->done) {
        putchar('\n');
        return mon->passed ? 0 : 1;
    }

    fprintf(stderr, "\nReached max_cycles (%llu) without Passed/Failed in Serial output.\n",
            (unsigned long long)max_cycles);
    return 1;
}

static int run_sdl(CPU *cpu, PPU *ppu, APU *apu, Joypad *jp, SerialMonitor *mon,
                   uint64_t max_cycles, const char *dump_ppm) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init unavailable (%s), falling back to headless mode.\n",
                SDL_GetError());
        return run_headless(cpu, ppu, apu, mon, max_cycles, dump_ppm);
    }

    SDL_Window *window = SDL_CreateWindow(
        "GB Emulator (DMG)",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        GB_WIDTH * SCALE,
        GB_HEIGHT * SCALE,
        SDL_WINDOW_SHOWN
    );

    if (!window) {
        fprintf(stderr, "SDL_CreateWindow unavailable (%s), falling back to headless mode.\n",
                SDL_GetError());
        SDL_Quit();
        return run_headless(cpu, ppu, apu, mon, max_cycles, dump_ppm);
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
    if (!renderer) {
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer error: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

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

    SDL_AudioSpec want;
    memset(&want, 0, sizeof(want));
    want.freq     = (int)APU_SAMPLE_RATE;
    want.format   = AUDIO_F32SYS;
    want.channels = 2;
    want.samples  = 1024;
    SDL_AudioDeviceID audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (audio_dev != 0) {
        SDL_PauseAudioDevice(audio_dev, 0);
    }

    const double freq = (double)SDL_GetPerformanceFrequency();
    const double target_frame_ticks = freq / DMG_FPS;
    uint64_t next_frame_ticks = SDL_GetPerformanceCounter();

    bool running = true;
    int exit_code = 0;
    SDL_Event event;

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            } else if (event.type == SDL_KEYDOWN && event.key.repeat == 0) {
                if (event.key.keysym.sym == SDLK_ESCAPE) {
                    running = false;
                } else {
                    handle_sdl_key(jp, event.key.keysym.sym, true);
                }
            } else if (event.type == SDL_KEYUP) {
                handle_sdl_key(jp, event.key.keysym.sym, false);
            }
        }

        int frame_cycles = 0;
        ppu->frame_ready = false;
        while (frame_cycles < M_CYCLES_PER_FRAME && !ppu->frame_ready) {
            if (max_cycles != 0u && cpu->m_cycles >= max_cycles) {
                running = false;
                break;
            }
            int step_cycles = cpu_step(cpu);
            if (step_cycles < 0) {
                exit_code = 1;
                running = false;
                break;
            }
            frame_cycles += step_cycles;
        }

        if (audio_dev != 0 && apu->out_count > 0u) {
            uint32_t max_queued_bytes = (uint32_t)(APU_SAMPLE_RATE * 2u * sizeof(float) / 10u);
            if (SDL_GetQueuedAudioSize(audio_dev) < max_queued_bytes) {
                SDL_QueueAudio(audio_dev, apu->out_buf, (uint32_t)(apu->out_count * sizeof(float)));
            }
            apu->out_count = 0u;
        }

        SDL_UpdateTexture(texture, NULL, ppu->framebuffer, GB_WIDTH * (int)sizeof(uint32_t));
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, NULL, NULL);
        SDL_RenderPresent(renderer);

        /* Κλείδωμα στα 59.7275 FPS */
        next_frame_ticks += (uint64_t)target_frame_ticks;
        uint64_t now = SDL_GetPerformanceCounter();
        if (next_frame_ticks > now) {
            double remaining_ms = ((double)(next_frame_ticks - now) * 1000.0) / freq;
            if (remaining_ms > 1.5) {
                SDL_Delay((uint32_t)(remaining_ms - 1.0));
            }
            while (SDL_GetPerformanceCounter() < next_frame_ticks) {
                /* spin για ακρίβεια υπο-χιλιοστού */
            }
        } else {
            next_frame_ticks = now;
        }
    }

    if (dump_ppm) {
        (void)write_ppm(dump_ppm, ppu->framebuffer);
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

    if (!rom_path) {
        print_usage(argv[0]);
        return 1;
    }

    Cartridge cart;
    if (!cartridge_load(&cart, rom_path)) {
        fprintf(stderr, "Failed to load ROM: %s\n", rom_path);
        return 1;
    }

    printf("Loaded ROM: %s | Title: \"%s\" | Type: 0x%02X | Size: %zu KB\n",
           rom_path, cart.title, cart.cart_type, cart.rom_size / 1024u);

    MMU mmu;
    PPU ppu;
    APU apu;
    Joypad joypad;
    CPU cpu;
    SerialMonitor mon;
    memset(&mon, 0, sizeof(mon));

    mmu_init(&mmu, &cart);
    if (bootrom_path) {
        if (!mmu_load_boot_rom(&mmu, bootrom_path)) {
            fprintf(stderr, "Failed to load Boot ROM (must be 256 bytes): %s\n", bootrom_path);
            cartridge_unload(&cart);
            return 1;
        }
        printf("Loaded DMG Boot ROM: %s\n", bootrom_path);
    }

    ppu_init(&ppu, &mmu);
    apu_init(&apu);
    if (mmu.boot_rom_active) {
        memset(&apu, 0, sizeof(apu));
        apu.power = true;
    }
    joypad_init(&joypad, &mmu);
    mmu_attach_ppu(&mmu, &ppu);
    mmu_attach_apu(&mmu, &apu);
    mmu_attach_joypad(&mmu, &joypad);
    mmu_set_serial_callback(&mmu, on_serial_byte, &mon);
    cpu_init(&cpu, &mmu);

    if (!headless && !has_display_env()) {
        headless = true;
    }

    int status = headless
        ? run_headless(&cpu, &ppu, &apu, &mon, max_cycles, dump_ppm)
        : run_sdl(&cpu, &ppu, &apu, &joypad, &mon, max_cycles, dump_ppm);

    cartridge_save_ram(&cart);
    cartridge_unload(&cart);
    return status;
}