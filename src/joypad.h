#ifndef JOYPAD_H
#define JOYPAD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct MMU MMU;

typedef enum {
    JOYPAD_RIGHT  = 0,
    JOYPAD_LEFT   = 1,
    JOYPAD_UP     = 2,
    JOYPAD_DOWN   = 3,
    JOYPAD_A      = 4,
    JOYPAD_B      = 5,
    JOYPAD_SELECT = 6,
    JOYPAD_START  = 7
} JoypadButton;

typedef struct Joypad {
    uint8_t select;     /* Bits 4-5 του 0xFF00 (active low) */
    uint8_t dpad_state; /* Bits 0-3: Right, Left, Up, Down (active low: 1=released) */
    uint8_t btn_state;  /* Bits 0-3: A, B, Select, Start (active low: 1=released) */
    MMU    *mmu;
} Joypad;

void    joypad_init(Joypad *jp, MMU *mmu);
void    joypad_set_button(Joypad *jp, JoypadButton btn, bool pressed);
uint8_t joypad_read(const Joypad *jp);
void    joypad_write(Joypad *jp, uint8_t val);

#endif
