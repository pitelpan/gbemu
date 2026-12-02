#include "cpu.h"
#include "ppu.h"
#include "apu.h"
#include <stdio.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Timers (DIV 0xFF04, TIMA 0xFF05, TMA 0xFF06, TAC 0xFF07) & MMU Bridges
 * ------------------------------------------------------------------------- */

static bool timer_selected_bit(uint16_t div_counter, uint8_t tac) {
    if ((tac & 0x04u) == 0u) {
        return false;
    }

    switch (tac & 0x03u) {
        case 0u: return (div_counter & (1u << 9)) != 0u; /* 4096 Hz   (1024 T) */
        case 1u: return (div_counter & (1u << 3)) != 0u; /* 262144 Hz (16 T)   */
        case 2u: return (div_counter & (1u << 5)) != 0u; /* 65536 Hz  (64 T)   */
        default: return (div_counter & (1u << 7)) != 0u; /* 16384 Hz  (256 T)  */
    }
}

static void timer_increment_tima(CPU *cpu) {
    if (cpu->mmu->io[0x05] == 0xFFu) {
        cpu->mmu->io[0x05] = 0x00u;
        cpu->tima_overflow = true;
    } else {
        cpu->mmu->io[0x05]++;
    }
}

static void timer_reset_div(CPU *cpu) {
    bool prev_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);
    cpu->div_counter = 0u;
    cpu->mmu->io[0x04] = 0x00u;
    bool next_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);

    if (prev_bit && !next_bit) {
        timer_increment_tima(cpu);
    }
}

static void cpu_io_write_bridge(void *ctx, uint16_t addr, uint8_t val) {
    CPU *cpu = (CPU *)ctx;

    switch (addr) {
        case 0xFF04u: /* DIV */
            timer_reset_div(cpu);
            break;

        case 0xFF05u: /* TIMA */
            if (!cpu->tima_reloaded) {
                cpu->mmu->io[0x05] = val;
                cpu->tima_overflow = false;
            }
            break;

        case 0xFF06u: /* TMA */
            cpu->mmu->io[0x06] = val;
            if (cpu->tima_reloaded) {
                cpu->mmu->io[0x05] = val;
            }
            break;

        case 0xFF07u: { /* TAC */
            bool prev_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);
            cpu->mmu->io[0x07] = (uint8_t)(0xF8u | (val & 0x07u));
            bool next_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);

            if (prev_bit && !next_bit) {
                timer_increment_tima(cpu);
            }
            break;
        }

        default:
            break;
    }
}

static void mmu_tick_bridge(void *ctx) {
    cpu_tick_m_cycle((CPU *)ctx);
}

void cpu_init(CPU *cpu, MMU *mmu) {
    memset(cpu, 0, sizeof(CPU));
    cpu->mmu = mmu;

    if (mmu->boot_rom_active) {
        cpu_set_af(cpu, 0x0000u);
        cpu_set_bc(cpu, 0x0000u);
        cpu_set_de(cpu, 0x0000u);
        cpu_set_hl(cpu, 0x0000u);
        cpu->sp = 0x0000u;
        cpu->pc = 0x0000u;
        cpu->div_counter = 0x0000u;
    } else {
        /* Post-Boot ROM κατάσταση καταχωρητών για DMG (Pan Docs) */
        cpu_set_af(cpu, 0x01B0u);
        cpu_set_bc(cpu, 0x0013u);
        cpu_set_de(cpu, 0x00D8u);
        cpu_set_hl(cpu, 0x014Du);
        cpu->sp = 0xFFFEu;
        cpu->pc = 0x0100u;
        cpu->div_counter = 0xABCCu;
    }

    mmu->io[0x04] = (uint8_t)(cpu->div_counter >> 8);

    mmu_set_tick_callback(mmu, mmu_tick_bridge, cpu);
    mmu_set_io_write_callback(mmu, cpu_io_write_bridge, cpu);
}

void cpu_tick_m_cycle(CPU *cpu) {
    cpu->m_cycles++;
    cpu->tima_reloaded = false;

    /* Η υπερχείλιση TIMA επαναφορτώνει το TMA και θέτει IF bit 2 με καθυστέρηση 1 M-cycle */
    if (cpu->tima_overflow) {
        cpu->tima_overflow = false;
        cpu->tima_reloaded = true;
        cpu->mmu->io[0x05] = cpu->mmu->io[0x06];
        cpu->mmu->io[0x0F] = (uint8_t)(0xE0u | (cpu->mmu->io[0x0F] & 0x1Fu) | 0x04u);
    }

    for (int t = 0; t < 4; t++) {
        bool prev_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);
        cpu->div_counter++;
        bool next_bit = timer_selected_bit(cpu->div_counter, cpu->mmu->io[0x07]);

        if (prev_bit && !next_bit) {
            timer_increment_tima(cpu);
        }
    }

    cpu->mmu->io[0x04] = (uint8_t)(cpu->div_counter >> 8);
    mmu_tick_dma(cpu->mmu);

    if (cpu->mmu->apu != NULL) {
        apu_tick(cpu->mmu->apu);
    }

    if (cpu->mmu->ppu != NULL) {
        ppu_tick(cpu->mmu->ppu);
    } else if ((cpu->mmu->io[0x40] & 0x80u) != 0u) {
        /* Προσωρινή ανανέωση LY όταν δεν έχει συνδεθεί PPU */
        cpu->ppu_ly_cycles++;
        if (cpu->ppu_ly_cycles >= 114u) {
            cpu->ppu_ly_cycles = 0u;
            cpu->mmu->io[0x44] = (uint8_t)((cpu->mmu->io[0x44] + 1u) % 154u);
            if (cpu->mmu->io[0x44] == 144u) {
                cpu->mmu->io[0x0F] = (uint8_t)(0xE0u | (cpu->mmu->io[0x0F] & 0x1Fu) | 0x01u);
            }
        }
    } else {
        cpu->ppu_ly_cycles = 0u;
        cpu->mmu->io[0x44] = 0u;
    }
}

/* -------------------------------------------------------------------------
 * Memory / Stack / Register Helpers
 * ------------------------------------------------------------------------- */

static uint8_t fetch8(CPU *cpu) {
    uint8_t val = mmu_read8(cpu->mmu, cpu->pc);
    if (cpu->halt_bug) {
        cpu->halt_bug = false;
    } else {
        cpu->pc++;
    }
    return val;
}

static uint16_t fetch16(CPU *cpu) {
    uint8_t lo = fetch8(cpu);
    uint8_t hi = fetch8(cpu);
    return (uint16_t)(((uint16_t)hi << 8) | lo);
}

static void push16(CPU *cpu, uint16_t val) {
    mmu_write8(cpu->mmu, --cpu->sp, (uint8_t)(val >> 8));
    mmu_write8(cpu->mmu, --cpu->sp, (uint8_t)(val & 0xFFu));
}

static uint16_t pop16(CPU *cpu) {
    uint8_t lo = mmu_read8(cpu->mmu, cpu->sp++);
    uint8_t hi = mmu_read8(cpu->mmu, cpu->sp++);
    return (uint16_t)(((uint16_t)hi << 8) | lo);
}

static uint8_t read_reg8(CPU *cpu, uint8_t idx) {
    switch (idx & 0x07u) {
        case 0u: return cpu->b;
        case 1u: return cpu->c;
        case 2u: return cpu->d;
        case 3u: return cpu->e;
        case 4u: return cpu->h;
        case 5u: return cpu->l;
        case 6u: return mmu_read8(cpu->mmu, cpu_get_hl(cpu));
        default: return cpu->a;
    }
}

static void write_reg8(CPU *cpu, uint8_t idx, uint8_t val) {
    switch (idx & 0x07u) {
        case 0u: cpu->b = val; break;
        case 1u: cpu->c = val; break;
        case 2u: cpu->d = val; break;
        case 3u: cpu->e = val; break;
        case 4u: cpu->h = val; break;
        case 5u: cpu->l = val; break;
        case 6u: mmu_write8(cpu->mmu, cpu_get_hl(cpu), val); break;
        default: cpu->a = val; break;
    }
}

static bool check_cc(const CPU *cpu, uint8_t cc) {
    switch (cc & 0x03u) {
        case 0u: return !cpu_get_flag(cpu, FLAG_Z); /* NZ */
        case 1u: return  cpu_get_flag(cpu, FLAG_Z); /* Z  */
        case 2u: return !cpu_get_flag(cpu, FLAG_C); /* NC */
        default: return  cpu_get_flag(cpu, FLAG_C); /* C  */
    }
}

/* -------------------------------------------------------------------------
 * ALU & Bitwise Helpers
 * ------------------------------------------------------------------------- */

static void alu_add(CPU *cpu, uint8_t val) {
    uint16_t res = (uint16_t)cpu->a + (uint16_t)val;
    cpu_set_flag(cpu, FLAG_Z, (uint8_t)res == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, ((cpu->a & 0x0Fu) + (val & 0x0Fu)) > 0x0Fu);
    cpu_set_flag(cpu, FLAG_C, res > 0xFFu);
    cpu->a = (uint8_t)res;
}

static void alu_adc(CPU *cpu, uint8_t val) {
    uint8_t carry = cpu_get_flag(cpu, FLAG_C) ? 1u : 0u;
    uint16_t res = (uint16_t)cpu->a + (uint16_t)val + (uint16_t)carry;
    cpu_set_flag(cpu, FLAG_Z, (uint8_t)res == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, ((cpu->a & 0x0Fu) + (val & 0x0Fu) + carry) > 0x0Fu);
    cpu_set_flag(cpu, FLAG_C, res > 0xFFu);
    cpu->a = (uint8_t)res;
}

static void alu_sub(CPU *cpu, uint8_t val) {
    int res = (int)cpu->a - (int)val;
    cpu_set_flag(cpu, FLAG_Z, (uint8_t)res == 0u);
    cpu_set_flag(cpu, FLAG_N, true);
    cpu_set_flag(cpu, FLAG_H, ((int)(cpu->a & 0x0Fu) - (int)(val & 0x0Fu)) < 0);
    cpu_set_flag(cpu, FLAG_C, res < 0);
    cpu->a = (uint8_t)res;
}

static void alu_sbc(CPU *cpu, uint8_t val) {
    int carry = cpu_get_flag(cpu, FLAG_C) ? 1 : 0;
    int res = (int)cpu->a - (int)val - carry;
    cpu_set_flag(cpu, FLAG_Z, (uint8_t)res == 0u);
    cpu_set_flag(cpu, FLAG_N, true);
    cpu_set_flag(cpu, FLAG_H, ((int)(cpu->a & 0x0Fu) - (int)(val & 0x0Fu) - carry) < 0);
    cpu_set_flag(cpu, FLAG_C, res < 0);
    cpu->a = (uint8_t)res;
}

static void alu_and(CPU *cpu, uint8_t val) {
    cpu->a &= val;
    cpu_set_flag(cpu, FLAG_Z, cpu->a == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, true);
    cpu_set_flag(cpu, FLAG_C, false);
}

static void alu_xor(CPU *cpu, uint8_t val) {
    cpu->a ^= val;
    cpu_set_flag(cpu, FLAG_Z, cpu->a == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, false);
    cpu_set_flag(cpu, FLAG_C, false);
}

static void alu_or(CPU *cpu, uint8_t val) {
    cpu->a |= val;
    cpu_set_flag(cpu, FLAG_Z, cpu->a == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, false);
    cpu_set_flag(cpu, FLAG_C, false);
}

static void alu_cp(CPU *cpu, uint8_t val) {
    int res = (int)cpu->a - (int)val;
    cpu_set_flag(cpu, FLAG_Z, (uint8_t)res == 0u);
    cpu_set_flag(cpu, FLAG_N, true);
    cpu_set_flag(cpu, FLAG_H, ((int)(cpu->a & 0x0Fu) - (int)(val & 0x0Fu)) < 0);
    cpu_set_flag(cpu, FLAG_C, res < 0);
}

static void alu_dispatch(CPU *cpu, uint8_t op, uint8_t val) {
    switch (op & 0x07u) {
        case 0u: alu_add(cpu, val); break;
        case 1u: alu_adc(cpu, val); break;
        case 2u: alu_sub(cpu, val); break;
        case 3u: alu_sbc(cpu, val); break;
        case 4u: alu_and(cpu, val); break;
        case 5u: alu_xor(cpu, val); break;
        case 6u: alu_or(cpu, val);  break;
        default: alu_cp(cpu, val);  break;
    }
}

static uint8_t alu_inc8(CPU *cpu, uint8_t val) {
    uint8_t res = (uint8_t)(val + 1u);
    cpu_set_flag(cpu, FLAG_Z, res == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, (val & 0x0Fu) == 0x0Fu);
    return res;
}

static uint8_t alu_dec8(CPU *cpu, uint8_t val) {
    uint8_t res = (uint8_t)(val - 1u);
    cpu_set_flag(cpu, FLAG_Z, res == 0u);
    cpu_set_flag(cpu, FLAG_N, true);
    cpu_set_flag(cpu, FLAG_H, (val & 0x0Fu) == 0x00u);
    return res;
}

static void alu_add_hl(CPU *cpu, uint16_t val) {
    uint16_t hl = cpu_get_hl(cpu);
    uint32_t res = (uint32_t)hl + (uint32_t)val;
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, ((hl & 0x0FFFu) + (val & 0x0FFFu)) > 0x0FFFu);
    cpu_set_flag(cpu, FLAG_C, res > 0xFFFFu);
    cpu_set_hl(cpu, (uint16_t)res);
}

static uint16_t alu_sp_offset(CPU *cpu, int8_t offset) {
    uint16_t sp = cpu->sp;
    uint8_t u8 = (uint8_t)offset;
    cpu_set_flag(cpu, FLAG_Z, false);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, ((sp & 0x0Fu) + (u8 & 0x0Fu)) > 0x0Fu);
    cpu_set_flag(cpu, FLAG_C, ((sp & 0xFFu) + u8) > 0xFFu);
    return (uint16_t)((int32_t)sp + (int32_t)offset);
}

static void exec_daa(CPU *cpu) {
    uint8_t a = cpu->a;
    uint8_t adjust = 0u;
    bool carry = cpu_get_flag(cpu, FLAG_C);

    if (!cpu_get_flag(cpu, FLAG_N)) {
        if (cpu_get_flag(cpu, FLAG_H) || (a & 0x0Fu) > 0x09u) {
            adjust |= 0x06u;
        }
        if (carry || a > 0x99u) {
            adjust |= 0x60u;
            carry = true;
        }
        a = (uint8_t)(a + adjust);
    } else {
        if (cpu_get_flag(cpu, FLAG_H)) {
            adjust |= 0x06u;
        }
        if (carry) {
            adjust |= 0x60u;
        }
        a = (uint8_t)(a - adjust);
    }

    cpu->a = a;
    cpu_set_flag(cpu, FLAG_Z, cpu->a == 0u);
    cpu_set_flag(cpu, FLAG_H, false);
    cpu_set_flag(cpu, FLAG_C, carry);
}

/* -------------------------------------------------------------------------
 * 0xCB Prefixed Instructions (256 opcodes)
 * ------------------------------------------------------------------------- */

static uint8_t cb_rotate_shift(CPU *cpu, uint8_t sub_op, uint8_t val) {
    uint8_t res = 0u;
    bool carry = false;

    switch (sub_op & 0x07u) {
        case 0u: /* RLC */
            carry = (val & 0x80u) != 0u;
            res = (uint8_t)((val << 1) | (carry ? 1u : 0u));
            break;
        case 1u: /* RRC */
            carry = (val & 0x01u) != 0u;
            res = (uint8_t)((val >> 1) | (carry ? 0x80u : 0u));
            break;
        case 2u: { /* RL */
            uint8_t old_c = cpu_get_flag(cpu, FLAG_C) ? 1u : 0u;
            carry = (val & 0x80u) != 0u;
            res = (uint8_t)((val << 1) | old_c);
            break;
        }
        case 3u: { /* RR */
            uint8_t old_c = cpu_get_flag(cpu, FLAG_C) ? 0x80u : 0u;
            carry = (val & 0x01u) != 0u;
            res = (uint8_t)((val >> 1) | old_c);
            break;
        }
        case 4u: /* SLA */
            carry = (val & 0x80u) != 0u;
            res = (uint8_t)(val << 1);
            break;
        case 5u: /* SRA */
            carry = (val & 0x01u) != 0u;
            res = (uint8_t)((val >> 1) | (val & 0x80u));
            break;
        case 6u: /* SWAP */
            carry = false;
            res = (uint8_t)(((val & 0x0Fu) << 4) | ((val & 0xF0u) >> 4));
            break;
        default: /* SRL */
            carry = (val & 0x01u) != 0u;
            res = (uint8_t)(val >> 1);
            break;
    }

    cpu_set_flag(cpu, FLAG_Z, res == 0u);
    cpu_set_flag(cpu, FLAG_N, false);
    cpu_set_flag(cpu, FLAG_H, false);
    cpu_set_flag(cpu, FLAG_C, carry);
    return res;
}

static void exec_cb(CPU *cpu) {
    uint8_t cb_op = fetch8(cpu);
    uint8_t group = (uint8_t)(cb_op >> 6);
    uint8_t bit   = (uint8_t)((cb_op >> 3) & 0x07u);
    uint8_t reg   = (uint8_t)(cb_op & 0x07u);

    uint8_t val = read_reg8(cpu, reg);

    switch (group) {
        case 0u: /* 0x00 - 0x3F: Rotate / Shift / SWAP */
            write_reg8(cpu, reg, cb_rotate_shift(cpu, bit, val));
            break;
        case 1u: /* 0x40 - 0x7F: BIT b, r (δεν γράφει πίσω στο (HL)) */
            cpu_set_flag(cpu, FLAG_Z, (val & (uint8_t)(1u << bit)) == 0u);
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, true);
            break;
        case 2u: /* 0x80 - 0xBF: RES b, r */
            write_reg8(cpu, reg, (uint8_t)(val & (uint8_t)~(1u << bit)));
            break;
        default: /* 0xC0 - 0xFF: SET b, r */
            write_reg8(cpu, reg, (uint8_t)(val | (uint8_t)(1u << bit)));
            break;
    }
}

/* -------------------------------------------------------------------------
 * Interrupt Dispatch (5 M-cycles)
 * ------------------------------------------------------------------------- */

static uint8_t pending_interrupts(const CPU *cpu) {
    uint8_t ie = mmu_peek8(cpu->mmu, 0xFFFFu);
    uint8_t ifr = mmu_peek8(cpu->mmu, 0xFF0Fu);
    return (uint8_t)(ie & ifr & 0x1Fu);
}

static void service_interrupt(CPU *cpu) {
    cpu->ime = false;
    cpu->ime_scheduled = false;

    /* 2 εσωτερικά M-cycles καθυστέρησης */
    cpu_tick_m_cycle(cpu);
    cpu_tick_m_cycle(cpu);

    /* Push PC high byte (μπορεί να τροποποιήσει το IE αν SP == 0x0000) */
    mmu_write8(cpu->mmu, --cpu->sp, (uint8_t)(cpu->pc >> 8));

    uint8_t pending = pending_interrupts(cpu);
    uint16_t vector = 0x0000u;
    for (uint8_t bit = 0u; bit < 5u; bit++) {
        uint8_t mask = (uint8_t)(1u << bit);
        if ((pending & mask) != 0u) {
            cpu->mmu->io[0x0F] = (uint8_t)(0xE0u | ((cpu->mmu->io[0x0F] & 0x1Fu) & (uint8_t)~mask));
            vector = (uint16_t)(0x0040u + (uint16_t)bit * 8u);
            break;
        }
    }

    /* Push PC low byte & 1 εσωτερικός κύκλος άλματος */
    mmu_write8(cpu->mmu, --cpu->sp, (uint8_t)(cpu->pc & 0xFFu));
    cpu_tick_m_cycle(cpu);

    cpu->pc = vector;
}

/* -------------------------------------------------------------------------
 * CPU Step (Interrupts + Base 256 Opcodes + 256 CB Opcodes)
 * ------------------------------------------------------------------------- */

int cpu_step(CPU *cpu) {
    uint64_t start_cycles = cpu->m_cycles;

    if (cpu->halted) {
        if (pending_interrupts(cpu) != 0u) {
            cpu->halted = false;
        } else {
            cpu_tick_m_cycle(cpu);
            return (int)(cpu->m_cycles - start_cycles);
        }
    }

    if (cpu->ime && pending_interrupts(cpu) != 0u) {
        service_interrupt(cpu);
        return (int)(cpu->m_cycles - start_cycles);
    }

    /* Η EI ενεργοποιεί το IME μετά την εκτέλεση της επόμενης εντολής */
    if (cpu->ime_scheduled) {
        cpu->ime_scheduled = false;
        cpu->ime = true;
    }

    uint8_t opcode = fetch8(cpu);

    if (opcode >= 0x40u && opcode <= 0x7Fu) {
        if (opcode == 0x76u) { /* HALT */
            if (!cpu->ime && pending_interrupts(cpu) != 0u) {
                cpu->halt_bug = true;
            } else {
                cpu->halted = true;
            }
        } else {
            uint8_t dst = (uint8_t)((opcode >> 3) & 0x07u);
            uint8_t src = (uint8_t)(opcode & 0x07u);
            write_reg8(cpu, dst, read_reg8(cpu, src));
        }
        return (int)(cpu->m_cycles - start_cycles);
    }

    if (opcode >= 0x80u && opcode <= 0xBFu) {
        uint8_t op  = (uint8_t)((opcode >> 3) & 0x07u);
        uint8_t src = (uint8_t)(opcode & 0x07u);
        alu_dispatch(cpu, op, read_reg8(cpu, src));
        return (int)(cpu->m_cycles - start_cycles);
    }

    switch (opcode) {
        /* 0x00 - 0x0F */
        case 0x00u: /* NOP */
            break;
        case 0x01u: /* LD BC, d16 */
            cpu_set_bc(cpu, fetch16(cpu));
            break;
        case 0x02u: /* LD (BC), A */
            mmu_write8(cpu->mmu, cpu_get_bc(cpu), cpu->a);
            break;
        case 0x03u: /* INC BC */
            cpu_set_bc(cpu, (uint16_t)(cpu_get_bc(cpu) + 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x04u: /* INC B */
            cpu->b = alu_inc8(cpu, cpu->b);
            break;
        case 0x05u: /* DEC B */
            cpu->b = alu_dec8(cpu, cpu->b);
            break;
        case 0x06u: /* LD B, d8 */
            cpu->b = fetch8(cpu);
            break;
        case 0x07u: { /* RLCA */
            bool carry = (cpu->a & 0x80u) != 0u;
            cpu->a = (uint8_t)((cpu->a << 1) | (carry ? 1u : 0u));
            cpu_set_flag(cpu, FLAG_Z, false);
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, carry);
            break;
        }
        case 0x08u: { /* LD (a16), SP */
            uint16_t addr = fetch16(cpu);
            mmu_write16(cpu->mmu, addr, cpu->sp);
            break;
        }
        case 0x09u: /* ADD HL, BC */
            alu_add_hl(cpu, cpu_get_bc(cpu));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x0Au: /* LD A, (BC) */
            cpu->a = mmu_read8(cpu->mmu, cpu_get_bc(cpu));
            break;
        case 0x0Bu: /* DEC BC */
            cpu_set_bc(cpu, (uint16_t)(cpu_get_bc(cpu) - 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x0Cu: /* INC C */
            cpu->c = alu_inc8(cpu, cpu->c);
            break;
        case 0x0Du: /* DEC C */
            cpu->c = alu_dec8(cpu, cpu->c);
            break;
        case 0x0Eu: /* LD C, d8 */
            cpu->c = fetch8(cpu);
            break;
        case 0x0Fu: { /* RRCA */
            bool carry = (cpu->a & 0x01u) != 0u;
            cpu->a = (uint8_t)((cpu->a >> 1) | (carry ? 0x80u : 0u));
            cpu_set_flag(cpu, FLAG_Z, false);
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, carry);
            break;
        }

        /* 0x10 - 0x1F */
        case 0x10u: /* STOP 0 */
            (void)fetch8(cpu);
            timer_reset_div(cpu);
            break;
        case 0x11u: /* LD DE, d16 */
            cpu_set_de(cpu, fetch16(cpu));
            break;
        case 0x12u: /* LD (DE), A */
            mmu_write8(cpu->mmu, cpu_get_de(cpu), cpu->a);
            break;
        case 0x13u: /* INC DE */
            cpu_set_de(cpu, (uint16_t)(cpu_get_de(cpu) + 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x14u: /* INC D */
            cpu->d = alu_inc8(cpu, cpu->d);
            break;
        case 0x15u: /* DEC D */
            cpu->d = alu_dec8(cpu, cpu->d);
            break;
        case 0x16u: /* LD D, d8 */
            cpu->d = fetch8(cpu);
            break;
        case 0x17u: { /* RLA */
            uint8_t old_c = cpu_get_flag(cpu, FLAG_C) ? 1u : 0u;
            bool carry = (cpu->a & 0x80u) != 0u;
            cpu->a = (uint8_t)((cpu->a << 1) | old_c);
            cpu_set_flag(cpu, FLAG_Z, false);
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, carry);
            break;
        }
        case 0x18u: { /* JR r8 */
            int8_t offset = (int8_t)fetch8(cpu);
            cpu->pc = (uint16_t)((int32_t)cpu->pc + (int32_t)offset);
            cpu_tick_m_cycle(cpu);
            break;
        }
        case 0x19u: /* ADD HL, DE */
            alu_add_hl(cpu, cpu_get_de(cpu));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x1Au: /* LD A, (DE) */
            cpu->a = mmu_read8(cpu->mmu, cpu_get_de(cpu));
            break;
        case 0x1Bu: /* DEC DE */
            cpu_set_de(cpu, (uint16_t)(cpu_get_de(cpu) - 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x1Cu: /* INC E */
            cpu->e = alu_inc8(cpu, cpu->e);
            break;
        case 0x1Du: /* DEC E */
            cpu->e = alu_dec8(cpu, cpu->e);
            break;
        case 0x1Eu: /* LD E, d8 */
            cpu->e = fetch8(cpu);
            break;
        case 0x1Fu: { /* RRA */
            uint8_t old_c = cpu_get_flag(cpu, FLAG_C) ? 0x80u : 0u;
            bool carry = (cpu->a & 0x01u) != 0u;
            cpu->a = (uint8_t)((cpu->a >> 1) | old_c);
            cpu_set_flag(cpu, FLAG_Z, false);
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, carry);
            break;
        }

        /* 0x20 - 0x2F */
        case 0x20u: /* JR NZ, r8 */
        case 0x28u: /* JR Z, r8 */
        case 0x30u: /* JR NC, r8 */
        case 0x38u: { /* JR C, r8 */
            int8_t offset = (int8_t)fetch8(cpu);
            uint8_t cc = (uint8_t)((opcode >> 3) & 0x03u);
            if (check_cc(cpu, cc)) {
                cpu->pc = (uint16_t)((int32_t)cpu->pc + (int32_t)offset);
                cpu_tick_m_cycle(cpu);
            }
            break;
        }
        case 0x21u: /* LD HL, d16 */
            cpu_set_hl(cpu, fetch16(cpu));
            break;
        case 0x22u: { /* LD (HL+), A */
            uint16_t hl = cpu_get_hl(cpu);
            mmu_write8(cpu->mmu, hl, cpu->a);
            cpu_set_hl(cpu, (uint16_t)(hl + 1u));
            break;
        }
        case 0x23u: /* INC HL */
            cpu_set_hl(cpu, (uint16_t)(cpu_get_hl(cpu) + 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x24u: /* INC H */
            cpu->h = alu_inc8(cpu, cpu->h);
            break;
        case 0x25u: /* DEC H */
            cpu->h = alu_dec8(cpu, cpu->h);
            break;
        case 0x26u: /* LD H, d8 */
            cpu->h = fetch8(cpu);
            break;
        case 0x27u: /* DAA */
            exec_daa(cpu);
            break;
        case 0x29u: /* ADD HL, HL */
            alu_add_hl(cpu, cpu_get_hl(cpu));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x2Au: { /* LD A, (HL+) */
            uint16_t hl = cpu_get_hl(cpu);
            cpu->a = mmu_read8(cpu->mmu, hl);
            cpu_set_hl(cpu, (uint16_t)(hl + 1u));
            break;
        }
        case 0x2Bu: /* DEC HL */
            cpu_set_hl(cpu, (uint16_t)(cpu_get_hl(cpu) - 1u));
            cpu_tick_m_cycle(cpu);
            break;
        case 0x2Cu: /* INC L */
            cpu->l = alu_inc8(cpu, cpu->l);
            break;
        case 0x2Du: /* DEC L */
            cpu->l = alu_dec8(cpu, cpu->l);
            break;
        case 0x2Eu: /* LD L, d8 */
            cpu->l = fetch8(cpu);
            break;
        case 0x2Fu: /* CPL */
            cpu->a = (uint8_t)~cpu->a;
            cpu_set_flag(cpu, FLAG_N, true);
            cpu_set_flag(cpu, FLAG_H, true);
            break;

        /* 0x31 - 0x3F */
        case 0x31u: /* LD SP, d16 */
            cpu->sp = fetch16(cpu);
            break;
        case 0x32u: { /* LD (HL-), A */
            uint16_t hl = cpu_get_hl(cpu);
            mmu_write8(cpu->mmu, hl, cpu->a);
            cpu_set_hl(cpu, (uint16_t)(hl - 1u));
            break;
        }
        case 0x33u: /* INC SP */
            cpu->sp++;
            cpu_tick_m_cycle(cpu);
            break;
        case 0x34u: { /* INC (HL) */
            uint16_t hl = cpu_get_hl(cpu);
            uint8_t val = alu_inc8(cpu, mmu_read8(cpu->mmu, hl));
            mmu_write8(cpu->mmu, hl, val);
            break;
        }
        case 0x35u: { /* DEC (HL) */
            uint16_t hl = cpu_get_hl(cpu);
            uint8_t val = alu_dec8(cpu, mmu_read8(cpu->mmu, hl));
            mmu_write8(cpu->mmu, hl, val);
            break;
        }
        case 0x36u: { /* LD (HL), d8 */
            uint8_t val = fetch8(cpu);
            mmu_write8(cpu->mmu, cpu_get_hl(cpu), val);
            break;
        }
        case 0x37u: /* SCF */
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, true);
            break;
        case 0x39u: /* ADD HL, SP */
            alu_add_hl(cpu, cpu->sp);
            cpu_tick_m_cycle(cpu);
            break;
        case 0x3Au: { /* LD A, (HL-) */
            uint16_t hl = cpu_get_hl(cpu);
            cpu->a = mmu_read8(cpu->mmu, hl);
            cpu_set_hl(cpu, (uint16_t)(hl - 1u));
            break;
        }
        case 0x3Bu: /* DEC SP */
            cpu->sp--;
            cpu_tick_m_cycle(cpu);
            break;
        case 0x3Cu: /* INC A */
            cpu->a = alu_inc8(cpu, cpu->a);
            break;
        case 0x3Du: /* DEC A */
            cpu->a = alu_dec8(cpu, cpu->a);
            break;
        case 0x3Eu: /* LD A, d8 */
            cpu->a = fetch8(cpu);
            break;
        case 0x3Fu: /* CCF */
            cpu_set_flag(cpu, FLAG_N, false);
            cpu_set_flag(cpu, FLAG_H, false);
            cpu_set_flag(cpu, FLAG_C, !cpu_get_flag(cpu, FLAG_C));
            break;

        /* 0xC0 - 0xFF */
        case 0xC0u: /* RET NZ */
        case 0xC8u: /* RET Z */
        case 0xD0u: /* RET NC */
        case 0xD8u: { /* RET C */
            uint8_t cc = (uint8_t)((opcode >> 3) & 0x03u);
            cpu_tick_m_cycle(cpu);
            if (check_cc(cpu, cc)) {
                cpu->pc = pop16(cpu);
                cpu_tick_m_cycle(cpu);
            }
            break;
        }
        case 0xC1u: /* POP BC */
            cpu_set_bc(cpu, pop16(cpu));
            break;
        case 0xD1u: /* POP DE */
            cpu_set_de(cpu, pop16(cpu));
            break;
        case 0xE1u: /* POP HL */
            cpu_set_hl(cpu, pop16(cpu));
            break;
        case 0xF1u: /* POP AF */
            cpu_set_af(cpu, pop16(cpu));
            break;

        case 0xC2u: /* JP NZ, a16 */
        case 0xCAu: /* JP Z, a16 */
        case 0xD2u: /* JP NC, a16 */
        case 0xDAu: { /* JP C, a16 */
            uint16_t addr = fetch16(cpu);
            uint8_t cc = (uint8_t)((opcode >> 3) & 0x03u);
            if (check_cc(cpu, cc)) {
                cpu->pc = addr;
                cpu_tick_m_cycle(cpu);
            }
            break;
        }
        case 0xC3u: /* JP a16 */
            cpu->pc = fetch16(cpu);
            cpu_tick_m_cycle(cpu);
            break;

        case 0xC4u: /* CALL NZ, a16 */
        case 0xCCu: /* CALL Z, a16 */
        case 0xD4u: /* CALL NC, a16 */
        case 0xDCu: { /* CALL C, a16 */
            uint16_t addr = fetch16(cpu);
            uint8_t cc = (uint8_t)((opcode >> 3) & 0x03u);
            if (check_cc(cpu, cc)) {
                cpu_tick_m_cycle(cpu);
                push16(cpu, cpu->pc);
                cpu->pc = addr;
            }
            break;
        }

        case 0xC5u: /* PUSH BC */
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu_get_bc(cpu));
            break;
        case 0xD5u: /* PUSH DE */
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu_get_de(cpu));
            break;
        case 0xE5u: /* PUSH HL */
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu_get_hl(cpu));
            break;
        case 0xF5u: /* PUSH AF */
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu_get_af(cpu));
            break;

        case 0xC6u: /* ADD A, d8 */
        case 0xCEu: /* ADC A, d8 */
        case 0xD6u: /* SUB d8 */
        case 0xDEu: /* SBC A, d8 */
        case 0xE6u: /* AND d8 */
        case 0xEEu: /* XOR d8 */
        case 0xF6u: /* OR d8 */
        case 0xFEu: { /* CP d8 */
            uint8_t op = (uint8_t)((opcode >> 3) & 0x07u);
            alu_dispatch(cpu, op, fetch8(cpu));
            break;
        }

        case 0xC7u: /* RST 00H */
        case 0xCFu: /* RST 08H */
        case 0xD7u: /* RST 10H */
        case 0xDFu: /* RST 18H */
        case 0xE7u: /* RST 20H */
        case 0xEFu: /* RST 28H */
        case 0xF7u: /* RST 30H */
        case 0xFFu: { /* RST 38H */
            uint16_t vec = (uint16_t)(opcode & 0x38u);
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu->pc);
            cpu->pc = vec;
            break;
        }

        case 0xC9u: /* RET */
            cpu->pc = pop16(cpu);
            cpu_tick_m_cycle(cpu);
            break;
        case 0xD9u: /* RETI */
            cpu->pc = pop16(cpu);
            cpu_tick_m_cycle(cpu);
            cpu->ime = true;
            cpu->ime_scheduled = false;
            break;

        case 0xCBu: /* PREFIX CB */
            exec_cb(cpu);
            break;

        case 0xCDu: { /* CALL a16 */
            uint16_t addr = fetch16(cpu);
            cpu_tick_m_cycle(cpu);
            push16(cpu, cpu->pc);
            cpu->pc = addr;
            break;
        }

        case 0xE0u: { /* LDH (a8), A */
            uint16_t addr = (uint16_t)(0xFF00u + fetch8(cpu));
            mmu_write8(cpu->mmu, addr, cpu->a);
            break;
        }
        case 0xF0u: { /* LDH A, (a8) */
            uint16_t addr = (uint16_t)(0xFF00u + fetch8(cpu));
            cpu->a = mmu_read8(cpu->mmu, addr);
            break;
        }
        case 0xE2u: /* LD (C), A */
            mmu_write8(cpu->mmu, (uint16_t)(0xFF00u + cpu->c), cpu->a);
            break;
        case 0xF2u: /* LD A, (C) */
            cpu->a = mmu_read8(cpu->mmu, (uint16_t)(0xFF00u + cpu->c));
            break;

        case 0xE8u: { /* ADD SP, r8 */
            int8_t offset = (int8_t)fetch8(cpu);
            cpu->sp = alu_sp_offset(cpu, offset);
            cpu_tick_m_cycle(cpu);
            cpu_tick_m_cycle(cpu);
            break;
        }
        case 0xE9u: /* JP HL */
            cpu->pc = cpu_get_hl(cpu);
            break;
        case 0xEAu: { /* LD (a16), A */
            uint16_t addr = fetch16(cpu);
            mmu_write8(cpu->mmu, addr, cpu->a);
            break;
        }
        case 0xFAu: { /* LD A, (a16) */
            uint16_t addr = fetch16(cpu);
            cpu->a = mmu_read8(cpu->mmu, addr);
            break;
        }

        case 0xF3u: /* DI */
            cpu->ime = false;
            cpu->ime_scheduled = false;
            break;
        case 0xF8u: { /* LD HL, SP+r8 */
            int8_t offset = (int8_t)fetch8(cpu);
            cpu_set_hl(cpu, alu_sp_offset(cpu, offset));
            cpu_tick_m_cycle(cpu);
            break;
        }
        case 0xF9u: /* LD SP, HL */
            cpu->sp = cpu_get_hl(cpu);
            cpu_tick_m_cycle(cpu);
            break;
        case 0xFBu: /* EI */
            cpu->ime_scheduled = true;
            break;

        /* Μη έγκυρα / αχρησιμοποίητα opcodes της Sharp LR35902 */
        case 0xD3u:
        case 0xDBu:
        case 0xDDu:
        case 0xE3u:
        case 0xE4u:
        case 0xEBu:
        case 0xECu:
        case 0xEDu:
        case 0xF4u:
        case 0xFCu:
        case 0xFDu:
            fprintf(stderr, "Illegal opcode: 0x%02X at PC=0x%04X\n",
                    opcode, (uint16_t)(cpu->pc - 1u));
            cpu_dump_state(cpu);
            return -1;
    }

    return (int)(cpu->m_cycles - start_cycles);
}

void cpu_dump_state(const CPU *cpu) {
    printf("A:%02X F:%02X B:%02X C:%02X D:%02X E:%02X H:%02X L:%02X SP:%04X PC:%04X PCMEM:%02X,%02X,%02X,%02X\n",
           cpu->a, cpu->f, cpu->b, cpu->c, cpu->d, cpu->e, cpu->h, cpu->l,
           cpu->sp, cpu->pc,
           mmu_peek8(cpu->mmu, cpu->pc),
           mmu_peek8(cpu->mmu, (uint16_t)(cpu->pc + 1u)),
           mmu_peek8(cpu->mmu, (uint16_t)(cpu->pc + 2u)),
           mmu_peek8(cpu->mmu, (uint16_t)(cpu->pc + 3u)));
}