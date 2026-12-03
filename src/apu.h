#ifndef APU_H
#define APU_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define APU_SAMPLE_RATE 44100u
#define APU_RING_SIZE   32768u /* 16384 stereo frames (~371 ms χωρητικότητα) */

typedef struct APU {
    /* Registers NR10-NR52 & Wave RAM (0xFF10-0xFF3F) */
    uint8_t regs[0x30];
    bool    power;

    /* Frame Sequencer (512 Hz -> κάθε 8192 T-cycles) */
    uint16_t fs_counter;
    uint8_t  fs_step;

    /* Channel 1: Pulse + Sweep */
    bool     ch1_enabled;
    bool     ch1_dac;
    uint8_t  ch1_length;
    uint16_t ch1_freq;
    uint16_t ch1_timer;
    uint8_t  ch1_duty_pos;
    uint8_t  ch1_vol;
    uint8_t  ch1_env_timer;
    uint16_t ch1_sweep_shadow;
    uint8_t  ch1_sweep_timer;
    bool     ch1_sweep_enabled;

    /* Channel 2: Pulse */
    bool     ch2_enabled;
    bool     ch2_dac;
    uint8_t  ch2_length;
    uint16_t ch2_freq;
    uint16_t ch2_timer;
    uint8_t  ch2_duty_pos;
    uint8_t  ch2_vol;
    uint8_t  ch2_env_timer;

    /* Channel 3: Wave */
    bool     ch3_enabled;
    bool     ch3_dac;
    uint16_t ch3_length;
    uint16_t ch3_freq;
    uint16_t ch3_timer;
    uint8_t  ch3_pos;

    /* Channel 4: Noise (LFSR) */
    bool     ch4_enabled;
    bool     ch4_dac;
    uint8_t  ch4_length;
    uint16_t ch4_timer;
    uint16_t ch4_lfsr;
    uint8_t  ch4_vol;
    uint8_t  ch4_env_timer;

    /* Oversampling (Box-filter), Downsampling & High-pass filter */
    double   sample_accum;
    double   dynamic_rate;
    double   sum_left;
    double   sum_right;
    uint32_t sum_count;
    float    cap_left;
    float    cap_right;

    /* Lock-Free Stereo Ring Buffer (interleaved L, R float samples) */
    float       ring_buf[APU_RING_SIZE];
    atomic_uint ring_read;
    atomic_uint ring_write;
    float       last_left;
    float       last_right;
    bool        muted;
} APU;

void     apu_init(APU *apu);
void     apu_tick(APU *apu); /* Προχωράει 1 M-cycle (4 T-cycles) */
uint8_t  apu_read(const APU *apu, uint16_t addr);
void     apu_write(APU *apu, uint16_t addr, uint8_t val);

uint32_t apu_ring_available(const APU *apu);
void     apu_ring_clear(APU *apu);
void     apu_ring_pop(APU *apu, float *dst, size_t float_count);

#endif