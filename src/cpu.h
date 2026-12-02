#ifndef CPU_H
#define CPU_H

#include <stdint.h>
#include <stdbool.h>
#include "mmu.h"

#define FLAG_Z 0x80u
#define FLAG_N 0x40u
#define FLAG_H 0x20u
#define FLAG_C 0x10u

typedef struct {
    uint8_t a, f;
    uint8_t b, c;
    uint8_t d, e;
    uint8_t h, l;
    uint16_t sp;
    uint16_t pc;

    bool ime;            /* Interrupt Master Enable */
    bool ime_scheduled;  /* Για την 1-instruction καθυστέρηση της EI */
    bool halted;
    bool halt_bug;

    /* Εσωτερική κατάσταση Timers (16-bit system counter για DIV/TIMA) */
    uint16_t div_counter;
    bool     tima_overflow;
    bool     tima_reloaded;
    uint16_t ppu_ly_cycles;

    uint64_t m_cycles;
    MMU *mmu;
} CPU;

void cpu_init(CPU *cpu, MMU *mmu);
void cpu_tick_m_cycle(CPU *cpu);
int  cpu_step(CPU *cpu);
void cpu_dump_state(const CPU *cpu);

/* Portable 16-bit register pair getters/setters */
static inline uint16_t cpu_get_af(const CPU *c) { return (uint16_t)((c->a << 8) | (c->f & 0xF0u)); }
static inline uint16_t cpu_get_bc(const CPU *c) { return (uint16_t)((c->b << 8) | c->c); }
static inline uint16_t cpu_get_de(const CPU *c) { return (uint16_t)((c->d << 8) | c->e); }
static inline uint16_t cpu_get_hl(const CPU *c) { return (uint16_t)((c->h << 8) | c->l); }

static inline void cpu_set_af(CPU *c, uint16_t v) { c->a = (uint8_t)(v >> 8); c->f = (uint8_t)(v & 0xF0u); }
static inline void cpu_set_bc(CPU *c, uint16_t v) { c->b = (uint8_t)(v >> 8); c->c = (uint8_t)(v & 0xFFu); }
static inline void cpu_set_de(CPU *c, uint16_t v) { c->d = (uint8_t)(v >> 8); c->e = (uint8_t)(v & 0xFFu); }
static inline void cpu_set_hl(CPU *c, uint16_t v) { c->h = (uint8_t)(v >> 8); c->l = (uint8_t)(v & 0xFFu); }

static inline bool cpu_get_flag(const CPU *c, uint8_t mask) { return (c->f & mask) != 0; }
static inline void cpu_set_flag(CPU *c, uint8_t mask, bool cond) {
    if (cond) c->f |= mask;
    else      c->f &= (uint8_t)~mask;
    c->f &= 0xF0u;
}

#endif
