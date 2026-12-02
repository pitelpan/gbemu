#include "joypad.h"
#include "mmu.h"
#include <string.h>

static uint8_t joypad_effective_low(const Joypad *jp) {
    uint8_t low = 0x0Fu;
    if ((jp->select & 0x10u) == 0u) {
        low &= jp->dpad_state;
    }
    if ((jp->select & 0x20u) == 0u) {
        low &= jp->btn_state;
    }
    return low;
}

static void joypad_check_irq(Joypad *jp, uint8_t prev_low, uint8_t new_low) {
    /* Joypad interrupt (IF bit 4) σε πτώση 1 -> 0 σε επιλεγμένο κουμπί */
    if ((prev_low & (uint8_t)~new_low & 0x0Fu) != 0u && jp->mmu != NULL) {
        jp->mmu->io[0x0F] = (uint8_t)(0xE0u | (jp->mmu->io[0x0F] & 0x1Fu) | 0x10u);
    }
}

void joypad_init(Joypad *jp, MMU *mmu) {
    memset(jp, 0, sizeof(Joypad));
    jp->select     = 0x30u;
    jp->dpad_state = 0x0Fu;
    jp->btn_state  = 0x0Fu;
    jp->mmu        = mmu;
}

void joypad_set_button(Joypad *jp, JoypadButton btn, bool pressed) {
    uint8_t prev_low = joypad_effective_low(jp);

    if (btn <= JOYPAD_DOWN) {
        uint8_t mask = (uint8_t)(1u << (uint8_t)btn);
        if (pressed) {
            jp->dpad_state &= (uint8_t)~mask;
        } else {
            jp->dpad_state |= mask;
        }
    } else {
        uint8_t mask = (uint8_t)(1u << ((uint8_t)btn - 4u));
        if (pressed) {
            jp->btn_state &= (uint8_t)~mask;
        } else {
            jp->btn_state |= mask;
        }
    }

    uint8_t new_low = joypad_effective_low(jp);
    joypad_check_irq(jp, prev_low, new_low);
}

uint8_t joypad_read(const Joypad *jp) {
    return (uint8_t)(0xC0u | (jp->select & 0x30u) | joypad_effective_low(jp));
}

void joypad_write(Joypad *jp, uint8_t val) {
    uint8_t prev_low = joypad_effective_low(jp);
    jp->select = val & 0x30u;
    uint8_t new_low = joypad_effective_low(jp);
    joypad_check_irq(jp, prev_low, new_low);
}
