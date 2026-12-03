#include "apu.h"
#include <string.h>

#define DMG_CPU_HZ 4194304.0

static const uint8_t DUTY_TABLE[4][8] = {
    {0, 0, 0, 0, 0, 0, 0, 1}, /* 12.5% */
    {1, 0, 0, 0, 0, 0, 0, 1}, /* 25%   */
    {1, 0, 0, 0, 0, 1, 1, 1}, /* 50%   */
    {0, 1, 1, 1, 1, 1, 1, 0}  /* 75%   */
};

static const uint8_t READ_MASKS[0x30] = {
    /* 0xFF10 - 0xFF1F */
    0x80, 0x3F, 0x00, 0xFF, 0xBF,
    0xFF, 0x3F, 0x00, 0xFF, 0xBF,
    0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
    0xFF,
    /* 0xFF20 - 0xFF2F */
    0xFF, 0x00, 0x00, 0xBF,
    0x00, 0x00, 0x70,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    /* 0xFF30 - 0xFF3F (Wave RAM) */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

uint32_t apu_ring_available(const APU *apu) {
    uint32_t w = atomic_load_explicit(&apu->ring_write, memory_order_acquire);
    uint32_t r = atomic_load_explicit(&apu->ring_read, memory_order_acquire);
    return (w - r) & (APU_RING_SIZE - 1u);
}

void apu_ring_clear(APU *apu) {
    atomic_store_explicit(&apu->ring_read, 0u, memory_order_release);
    atomic_store_explicit(&apu->ring_write, 0u, memory_order_release);
    apu->last_left  = 0.0f;
    apu->last_right = 0.0f;
    apu->sum_left   = 0.0;
    apu->sum_right  = 0.0;
    apu->sum_count  = 0u;
}

static void apu_ring_push(APU *apu, float left, float right) {
    uint32_t w = atomic_load_explicit(&apu->ring_write, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&apu->ring_read, memory_order_acquire);
    uint32_t avail = (w - r) & (APU_RING_SIZE - 1u);

    /* Αν γεμίσει εντελώς (π.χ. σε fast-forward), πετάμε το παλαιότερο stereo pair */
    if (avail + 2u >= APU_RING_SIZE) {
        return;
    }

    apu->ring_buf[w] = left;
    w = (w + 1u) & (APU_RING_SIZE - 1u);
    apu->ring_buf[w] = right;
    w = (w + 1u) & (APU_RING_SIZE - 1u);

    atomic_store_explicit(&apu->ring_write, w, memory_order_release);
}

void apu_ring_pop(APU *apu, float *dst, size_t float_count) {
    uint32_t r = atomic_load_explicit(&apu->ring_read, memory_order_relaxed);
    uint32_t w = atomic_load_explicit(&apu->ring_write, memory_order_acquire);
    uint32_t avail = (w - r) & (APU_RING_SIZE - 1u);

    for (size_t i = 0; i < float_count; i += 2u) {
        if (avail >= 2u) {
            float l = apu->ring_buf[r];
            r = (r + 1u) & (APU_RING_SIZE - 1u);
            float r_samp = apu->ring_buf[r];
            r = (r + 1u) & (APU_RING_SIZE - 1u);
            avail -= 2u;

            apu->last_left  = l;
            apu->last_right = r_samp;
            dst[i]      = apu->muted ? 0.0f : l;
            dst[i + 1u] = apu->muted ? 0.0f : r_samp;
        } else {
            /* Ομαλό decay προς 0 σε στιγμιαίο underrun για αποφυγή κλικ/βόμβου */
            apu->last_left  *= 0.98f;
            apu->last_right *= 0.98f;
            dst[i]      = apu->muted ? 0.0f : apu->last_left;
            dst[i + 1u] = apu->muted ? 0.0f : apu->last_right;
        }
    }

    atomic_store_explicit(&apu->ring_read, r, memory_order_release);
}

void apu_init(APU *apu) {
    memset(apu, 0, sizeof(APU));
    atomic_init(&apu->ring_read, 0u);
    atomic_init(&apu->ring_write, 0u);

    apu->power        = true;
    apu->dynamic_rate = (double)APU_SAMPLE_RATE;

    /* Post-Boot ROM τιμές ήχου */
    apu->regs[0x00] = 0x80; /* NR10 */
    apu->regs[0x01] = 0xBF; /* NR11 */
    apu->regs[0x02] = 0xF3; /* NR12 */
    apu->regs[0x03] = 0xFF; /* NR13 */
    apu->regs[0x04] = 0xBF; /* NR14 */
    apu->regs[0x06] = 0x3F; /* NR21 */
    apu->regs[0x07] = 0x00; /* NR22 */
    apu->regs[0x08] = 0xFF; /* NR23 */
    apu->regs[0x09] = 0xBF; /* NR24 */
    apu->regs[0x0A] = 0x7F; /* NR30 */
    apu->regs[0x0B] = 0xFF; /* NR31 */
    apu->regs[0x0C] = 0x9F; /* NR32 */
    apu->regs[0x0D] = 0xFF; /* NR33 */
    apu->regs[0x0E] = 0xBF; /* NR34 */
    apu->regs[0x10] = 0xFF; /* NR41 */
    apu->regs[0x11] = 0x00; /* NR42 */
    apu->regs[0x12] = 0x00; /* NR43 */
    apu->regs[0x13] = 0xBF; /* NR44 */
    apu->regs[0x14] = 0x77; /* NR50 */
    apu->regs[0x15] = 0xF3; /* NR51 */
    apu->regs[0x16] = 0xF1; /* NR52 */
}

static uint16_t ch1_calc_sweep_freq(APU *apu) {
    uint8_t nr10 = apu->regs[0x00];
    uint8_t shift = nr10 & 0x07u;
    int32_t delta = (int32_t)(apu->ch1_sweep_shadow >> shift);
    int32_t new_freq;

    if (nr10 & 0x08u) {
        /* Sweep down (μείωση): δεν προκαλεί overflow */
        new_freq = (int32_t)apu->ch1_sweep_shadow - delta;
        if (new_freq < 0) {
            new_freq = 0;
        }
    } else {
        /* Sweep up (αύξηση): απενεργοποιεί το CH1 αν ξεπεράσει το 2047 */
        new_freq = (int32_t)apu->ch1_sweep_shadow + delta;
        if (new_freq > 2047) {
            apu->ch1_enabled = false;
        }
    }
    return (uint16_t)new_freq;
}

static uint16_t ch4_period_tcycles(uint8_t nr43) {
    static const uint16_t divisors[8] = {8, 16, 32, 48, 64, 80, 96, 112};
    uint8_t s = (uint8_t)((nr43 >> 4) & 0x0Fu);
    uint8_t r = (uint8_t)(nr43 & 0x07u);
    return (uint16_t)(divisors[r] << s);
}

static void apu_clock_length(APU *apu) {
    if ((apu->regs[0x04] & 0x40u) && apu->ch1_length > 0u) {
        if (--apu->ch1_length == 0u) apu->ch1_enabled = false;
    }
    if ((apu->regs[0x09] & 0x40u) && apu->ch2_length > 0u) {
        if (--apu->ch2_length == 0u) apu->ch2_enabled = false;
    }
    if ((apu->regs[0x0E] & 0x40u) && apu->ch3_length > 0u) {
        if (--apu->ch3_length == 0u) apu->ch3_enabled = false;
    }
    if ((apu->regs[0x13] & 0x40u) && apu->ch4_length > 0u) {
        if (--apu->ch4_length == 0u) apu->ch4_enabled = false;
    }
}

static void apu_clock_sweep(APU *apu) {
    if (apu->ch1_sweep_timer > 0u) {
        apu->ch1_sweep_timer--;
    }
    if (apu->ch1_sweep_timer == 0u) {
        uint8_t period = (uint8_t)((apu->regs[0x00] >> 4) & 0x07u);
        apu->ch1_sweep_timer = period ? period : 8u;

        if (apu->ch1_sweep_enabled && period > 0u) {
            uint16_t new_freq = ch1_calc_sweep_freq(apu);
            if (apu->ch1_enabled && new_freq <= 2047u && (apu->regs[0x00] & 0x07u) > 0u) {
                apu->ch1_sweep_shadow = new_freq;
                apu->ch1_freq = new_freq;
                apu->regs[0x03] = (uint8_t)(new_freq & 0xFFu);
                apu->regs[0x04] = (uint8_t)((apu->regs[0x04] & 0xF8u) | ((new_freq >> 8) & 0x07u));
                (void)ch1_calc_sweep_freq(apu);
            }
        }
    }
}

static void apu_clock_envelope(APU *apu) {
    uint8_t period1 = apu->regs[0x02] & 0x07u;
    if (period1 != 0u) {
        if (apu->ch1_env_timer > 0u) apu->ch1_env_timer--;
        if (apu->ch1_env_timer == 0u) {
            apu->ch1_env_timer = period1;
            if ((apu->regs[0x02] & 0x08u) && apu->ch1_vol < 15u) apu->ch1_vol++;
            else if (!(apu->regs[0x02] & 0x08u) && apu->ch1_vol > 0u) apu->ch1_vol--;
        }
    }

    uint8_t period2 = apu->regs[0x07] & 0x07u;
    if (period2 != 0u) {
        if (apu->ch2_env_timer > 0u) apu->ch2_env_timer--;
        if (apu->ch2_env_timer == 0u) {
            apu->ch2_env_timer = period2;
            if ((apu->regs[0x07] & 0x08u) && apu->ch2_vol < 15u) apu->ch2_vol++;
            else if (!(apu->regs[0x07] & 0x08u) && apu->ch2_vol > 0u) apu->ch2_vol--;
        }
    }

    uint8_t period4 = apu->regs[0x11] & 0x07u;
    if (period4 != 0u) {
        if (apu->ch4_env_timer > 0u) apu->ch4_env_timer--;
        if (apu->ch4_env_timer == 0u) {
            apu->ch4_env_timer = period4;
            if ((apu->regs[0x11] & 0x08u) && apu->ch4_vol < 15u) apu->ch4_vol++;
            else if (!(apu->regs[0x11] & 0x08u) && apu->ch4_vol > 0u) apu->ch4_vol--;
        }
    }
}

static void apu_step_tcycle(APU *apu) {
    /* Frame Sequencer clock (κάθε 8192 T-cycles = 512 Hz) */
    apu->fs_counter++;
    if (apu->fs_counter >= 8192u) {
        apu->fs_counter = 0u;
        switch (apu->fs_step) {
            case 0: apu_clock_length(apu); break;
            case 2: apu_clock_length(apu); apu_clock_sweep(apu); break;
            case 4: apu_clock_length(apu); break;
            case 6: apu_clock_length(apu); apu_clock_sweep(apu); break;
            case 7: apu_clock_envelope(apu); break;
            default: break;
        }
        apu->fs_step = (uint8_t)((apu->fs_step + 1u) & 0x07u);
    }

    /* Channel 1 timer */
    if (apu->ch1_timer > 0u) apu->ch1_timer--;
    if (apu->ch1_timer == 0u) {
        apu->ch1_timer = (uint16_t)((2048u - (apu->ch1_freq & 0x07FFu)) * 4u);
        apu->ch1_duty_pos = (uint8_t)((apu->ch1_duty_pos + 1u) & 0x07u);
    }

    /* Channel 2 timer */
    if (apu->ch2_timer > 0u) apu->ch2_timer--;
    if (apu->ch2_timer == 0u) {
        apu->ch2_timer = (uint16_t)((2048u - (apu->ch2_freq & 0x07FFu)) * 4u);
        apu->ch2_duty_pos = (uint8_t)((apu->ch2_duty_pos + 1u) & 0x07u);
    }

    /* Channel 3 timer */
    if (apu->ch3_timer > 0u) apu->ch3_timer--;
    if (apu->ch3_timer == 0u) {
        apu->ch3_timer = (uint16_t)((2048u - (apu->ch3_freq & 0x07FFu)) * 2u);
        apu->ch3_pos = (uint8_t)((apu->ch3_pos + 1u) & 0x1Fu);
    }

    /* Channel 4 timer */
    if (apu->ch4_timer > 0u) apu->ch4_timer--;
    if (apu->ch4_timer == 0u) {
        apu->ch4_timer = ch4_period_tcycles(apu->regs[0x12]);
        uint16_t xor_bit = (uint16_t)((apu->ch4_lfsr & 1u) ^ ((apu->ch4_lfsr >> 1) & 1u));
        apu->ch4_lfsr = (uint16_t)((apu->ch4_lfsr >> 1) | (xor_bit << 14));
        if (apu->regs[0x12] & 0x08u) {
            apu->ch4_lfsr = (uint16_t)((apu->ch4_lfsr & ~(1u << 6)) | (xor_bit << 6));
        }
    }

    /* Υπολογισμός στιγμιαίου δείγματος σε κάθε T-cycle (4.194304 MHz) για antialiasing */
    float s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, s4 = 0.0f;

    if (apu->power) {
        if (apu->ch1_enabled && apu->ch1_dac) {
            uint8_t duty = (uint8_t)((apu->regs[0x01] >> 6) & 0x03u);
            uint8_t out = DUTY_TABLE[duty][apu->ch1_duty_pos] ? apu->ch1_vol : 0u;
            s1 = (out / 7.5f) - 1.0f;
        }
        if (apu->ch2_enabled && apu->ch2_dac) {
            uint8_t duty = (uint8_t)((apu->regs[0x06] >> 6) & 0x03u);
            uint8_t out = DUTY_TABLE[duty][apu->ch2_duty_pos] ? apu->ch2_vol : 0u;
            s2 = (out / 7.5f) - 1.0f;
        }
        if (apu->ch3_enabled && apu->ch3_dac) {
            uint8_t byte = apu->regs[0x20 + (apu->ch3_pos >> 1)];
            uint8_t nibble = (apu->ch3_pos & 1u) ? (byte & 0x0Fu) : (uint8_t)(byte >> 4);
            uint8_t shift_code = (uint8_t)((apu->regs[0x0C] >> 5) & 0x03u);
            uint8_t shifted = (shift_code == 0u) ? 0u : (uint8_t)(nibble >> (shift_code - 1u));
            s3 = (shifted / 7.5f) - 1.0f;
        }
        if (apu->ch4_enabled && apu->ch4_dac) {
            uint8_t out = (!(apu->ch4_lfsr & 1u)) ? apu->ch4_vol : 0u;
            s4 = (out / 7.5f) - 1.0f;
        }
    }

    uint8_t nr51 = apu->regs[0x15];
    float left = 0.0f, right = 0.0f;
    if (nr51 & 0x10u) left  += s1;
    if (nr51 & 0x20u) left  += s2;
    if (nr51 & 0x40u) left  += s3;
    if (nr51 & 0x80u) left  += s4;
    if (nr51 & 0x01u) right += s1;
    if (nr51 & 0x02u) right += s2;
    if (nr51 & 0x04u) right += s3;
    if (nr51 & 0x08u) right += s4;

    uint8_t nr50 = apu->regs[0x14];
    float left_vol  = (float)(((nr50 >> 4) & 0x07u) + 1u) / 8.0f;
    float right_vol = (float)((nr50 & 0x07u) + 1u) / 8.0f;

    left  = (left  / 4.0f) * left_vol;
    right = (right / 4.0f) * right_vol;

    /* Αυθεντικό DMG RC High-Pass Filter στα 4.194304 MHz */
    float out_l = left  - apu->cap_left;
    apu->cap_left  = left  - out_l * 0.999958f;
    float out_r = right - apu->cap_right;
    apu->cap_right = right - out_r * 0.999958f;

    /* Συσσώρευση για Box-Filter Downsampling */
    apu->sum_left  += (double)out_l;
    apu->sum_right += (double)out_r;
    apu->sum_count++;

    /* Εξαγωγή sample με Dynamic Rate Control */
    double rate = (apu->dynamic_rate > 0.0) ? apu->dynamic_rate : (double)APU_SAMPLE_RATE;
    apu->sample_accum += rate;
    if (apu->sample_accum >= DMG_CPU_HZ) {
        apu->sample_accum -= DMG_CPU_HZ;

        float avg_l = (apu->sum_count > 0u) ? (float)(apu->sum_left  / (double)apu->sum_count) : 0.0f;
        float avg_r = (apu->sum_count > 0u) ? (float)(apu->sum_right / (double)apu->sum_count) : 0.0f;

        apu->sum_left  = 0.0;
        apu->sum_right = 0.0;
        apu->sum_count = 0u;

        apu_ring_push(apu, avg_l * 0.40f, avg_r * 0.40f);
    }
}

void apu_tick(APU *apu) {
    apu_step_tcycle(apu);
    apu_step_tcycle(apu);
    apu_step_tcycle(apu);
    apu_step_tcycle(apu);
}

uint8_t apu_read(const APU *apu, uint16_t addr) {
    if (addr < 0xFF10u || addr > 0xFF3Fu) {
        return 0xFFu;
    }
    uint8_t idx = (uint8_t)(addr - 0xFF10u);
    if (addr == 0xFF26u) { /* NR52 */
        uint8_t status = apu->power ? 0x80u : 0x00u;
        if (apu->ch1_enabled) status |= 0x01u;
        if (apu->ch2_enabled) status |= 0x02u;
        if (apu->ch3_enabled) status |= 0x04u;
        if (apu->ch4_enabled) status |= 0x08u;
        return (uint8_t)(status | 0x70u);
    }
    return (uint8_t)(apu->regs[idx] | READ_MASKS[idx]);
}

void apu_write(APU *apu, uint16_t addr, uint8_t val) {
    if (addr < 0xFF10u || addr > 0xFF3Fu) {
        return;
    }
    uint8_t idx = (uint8_t)(addr - 0xFF10u);

    if (addr == 0xFF26u) {
        bool new_power = (val & 0x80u) != 0u;
        if (!new_power && apu->power) {
            memset(apu->regs, 0, 0x20u);
            apu->ch1_enabled = apu->ch2_enabled = apu->ch3_enabled = apu->ch4_enabled = false;
        } else if (new_power && !apu->power) {
            apu->fs_step = 0u;
        }
        apu->power = new_power;
        return;
    }

    if (!apu->power && addr < 0xFF30u) {
        return;
    }

    apu->regs[idx] = val;

    switch (addr) {
        case 0xFF11u:
            apu->ch1_length = (uint8_t)(64u - (val & 0x3Fu));
            break;
        case 0xFF12u:
            apu->ch1_dac = (val & 0xF8u) != 0u;
            if (!apu->ch1_dac) apu->ch1_enabled = false;
            break;
        case 0xFF13u:
            apu->ch1_freq = (uint16_t)((apu->ch1_freq & 0x0700u) | val);
            break;
        case 0xFF14u:
            apu->ch1_freq = (uint16_t)((apu->ch1_freq & 0x00FFu) | (((uint16_t)(val & 0x07u)) << 8));
            if (val & 0x80u) {
                if (apu->ch1_length == 0u) apu->ch1_length = 64u;
                apu->ch1_timer = (uint16_t)((2048u - apu->ch1_freq) * 4u);
                apu->ch1_vol = (uint8_t)((apu->regs[0x02] >> 4) & 0x0Fu);
                apu->ch1_env_timer = apu->regs[0x02] & 0x07u;
                apu->ch1_sweep_shadow = apu->ch1_freq;
                uint8_t sp = (uint8_t)((apu->regs[0x00] >> 4) & 0x07u);
                uint8_t ss = (uint8_t)(apu->regs[0x00] & 0x07u);
                apu->ch1_sweep_timer = sp ? sp : 8u;
                apu->ch1_sweep_enabled = (sp > 0u || ss > 0u);
                apu->ch1_enabled = apu->ch1_dac;
                if (ss > 0u) (void)ch1_calc_sweep_freq(apu);
            }
            break;

        case 0xFF16u:
            apu->ch2_length = (uint8_t)(64u - (val & 0x3Fu));
            break;
        case 0xFF17u:
            apu->ch2_dac = (val & 0xF8u) != 0u;
            if (!apu->ch2_dac) apu->ch2_enabled = false;
            break;
        case 0xFF18u:
            apu->ch2_freq = (uint16_t)((apu->ch2_freq & 0x0700u) | val);
            break;
        case 0xFF19u:
            apu->ch2_freq = (uint16_t)((apu->ch2_freq & 0x00FFu) | (((uint16_t)(val & 0x07u)) << 8));
            if (val & 0x80u) {
                if (apu->ch2_length == 0u) apu->ch2_length = 64u;
                apu->ch2_timer = (uint16_t)((2048u - apu->ch2_freq) * 4u);
                apu->ch2_vol = (uint8_t)((apu->regs[0x07] >> 4) & 0x0Fu);
                apu->ch2_env_timer = apu->regs[0x07] & 0x07u;
                apu->ch2_enabled = apu->ch2_dac;
            }
            break;

        case 0xFF1Au:
            apu->ch3_dac = (val & 0x80u) != 0u;
            if (!apu->ch3_dac) apu->ch3_enabled = false;
            break;
        case 0xFF1Bu:
            apu->ch3_length = (uint16_t)(256u - val);
            break;
        case 0xFF1Du:
            apu->ch3_freq = (uint16_t)((apu->ch3_freq & 0x0700u) | val);
            break;
        case 0xFF1Eu:
            apu->ch3_freq = (uint16_t)((apu->ch3_freq & 0x00FFu) | (((uint16_t)(val & 0x07u)) << 8));
            if (val & 0x80u) {
                if (apu->ch3_length == 0u) apu->ch3_length = 256u;
                apu->ch3_timer = (uint16_t)((2048u - apu->ch3_freq) * 2u);
                apu->ch3_pos = 0u;
                apu->ch3_enabled = apu->ch3_dac;
            }
            break;

        case 0xFF20u:
            apu->ch4_length = (uint8_t)(64u - (val & 0x3Fu));
            break;
        case 0xFF21u:
            apu->ch4_dac = (val & 0xF8u) != 0u;
            if (!apu->ch4_dac) apu->ch4_enabled = false;
            break;
        case 0xFF23u:
            if (val & 0x80u) {
                if (apu->ch4_length == 0u) apu->ch4_length = 64u;
                apu->ch4_timer = ch4_period_tcycles(apu->regs[0x12]);
                apu->ch4_lfsr = 0x7FFFu;
                apu->ch4_vol = (uint8_t)((apu->regs[0x11] >> 4) & 0x0Fu);
                apu->ch4_env_timer = apu->regs[0x11] & 0x07u;
                apu->ch4_enabled = apu->ch4_dac;
            }
            break;

        default:
            break;
    }
}