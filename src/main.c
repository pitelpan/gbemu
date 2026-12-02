#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cartridge.h"
#include "cpu.h"
#include "mmu.h"

#define GB_WIDTH           160
#define GB_HEIGHT          144
#define SCALE              4
#define M_CYCLES_PER_FRAME 17556

typedef struct {
    char   buf[256];
    size_t len;
    bool   done;
    bool   passed;
} SerialMonitor;

static void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [--headless] [--max-cycles <N>] <rom.gb>\n", prog);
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

static int run_headless(CPU *cpu, SerialMonitor *mon, uint64_t max_cycles) {
    bool mem_running = false;
    bool serial_active = false;

    while (!mon->done && (max_cycles == 0u || cpu->m_cycles < max_cycles)) {
        size_t prev_len = mon->len;
        int cycles = cpu_step(cpu);
        if (cycles < 0) {
            return 1;
        }
        if (mon->len != prev_len) {
            serial_active = true;
        }
        if (!mon->done && !serial_active) {
            check_blargg_mem_output(cpu->mmu, &mem_running, mon);
        }
    }

    if (mon->done) {
        putchar('\n');
        return mon->passed ? 0 : 1;
    }

    fprintf(stderr, "\nReached max_cycles (%llu) without Passed/Failed in Serial output.\n",
            (unsigned long long)max_cycles);
    return 1;
}

static int run_sdl(CPU *cpu, SerialMonitor *mon, uint64_t max_cycles) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init unavailable (%s), falling back to headless mode.\n",
                SDL_GetError());
        return run_headless(cpu, mon, max_cycles);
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
        return run_headless(cpu, mon, max_cycles);
    }

    SDL_Renderer *renderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer error: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    bool running = true;
    int exit_code = 0;
    SDL_Event event;
    int frame_cycles = 0;

    while (running) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                running = false;
            }
        }

        while (frame_cycles < M_CYCLES_PER_FRAME) {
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
        frame_cycles -= M_CYCLES_PER_FRAME;

        SDL_SetRenderDrawColor(renderer, 155, 188, 15, 255);
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return exit_code;
}

int main(int argc, char *argv[]) {
    bool headless = false;
    uint64_t max_cycles = 0u;
    const char *rom_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], NULL, 10);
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
    CPU cpu;
    SerialMonitor mon;
    memset(&mon, 0, sizeof(mon));

    mmu_init(&mmu, &cart);
    mmu_set_serial_callback(&mmu, on_serial_byte, &mon);
    cpu_init(&cpu, &mmu);

    if (!headless && !has_display_env()) {
        headless = true;
    }

    int status = headless ? run_headless(&cpu, &mon, max_cycles)
                          : run_sdl(&cpu, &mon, max_cycles);

    cartridge_unload(&cart);
    return status;
}
