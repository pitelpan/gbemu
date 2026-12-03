#ifndef BOOTROM_DMG_H
#define BOOTROM_DMG_H

#include <stdint.h>

/* Clean-room Open-Source DMG Boot ROM (256 bytes LR35902 machine code) */
static const uint8_t DMG_BUILTIN_BOOTROM[256] = {
    /* 0x00: Init Stack & Clear VRAM (0x8000..0x9FFF) */
    0x31, 0xFE, 0xFF,             /* 00: LD SP, 0xFFFE */
    0xAF,                         /* 03: XOR A */
    0x21, 0xFF, 0x9F,             /* 04: LD HL, 0x9FFF */
    0x32,                         /* 07: LD (HL-), A */
    0xCB, 0x7C,                   /* 08: BIT 7, H */
    0x20, 0xFB,                   /* 0A: JR NZ, -5 (to 0x07) */

    /* 0x0C: Init Audio (NR52=0x80, NR51=0xF3, NR50=0x77) */
    0x21, 0x26, 0xFF,             /* 0C: LD HL, 0xFF26 */
    0x3E, 0x80,                   /* 0F: LD A, 0x80 */
    0x32,                         /* 11: LD (HL-), A */
    0x3E, 0xF3,                   /* 12: LD A, 0xF3 */
    0x32,                         /* 14: LD (HL-), A */
    0x3E, 0x77,                   /* 15: LD A, 0x77 */
    0x77,                         /* 17: LD (HL), A */

    /* 0x18: Set BGP=0xFC & Decode Logo (0x0104..0x0133 -> 0x8010) */
    0x3E, 0xFC,                   /* 18: LD A, 0xFC */
    0xE0, 0x47,                   /* 1A: LDH (0x47), A */
    0x11, 0x04, 0x01,             /* 1C: LD DE, 0x0104 */
    0x21, 0x10, 0x80,             /* 1F: LD HL, 0x8010 */
    0x1A,                         /* 22: LD A, (DE) */
    0xCD, 0x96, 0x00,             /* 23: CALL 0x0096 (High nibble) */
    0xCD, 0x97, 0x00,             /* 26: CALL 0x0097 (Low nibble) */
    0x13,                         /* 29: INC DE */
    0x7B,                         /* 2A: LD A, E */
    0xFE, 0x34,                   /* 2B: CP 0x34 */
    0x20, 0xF3,                   /* 2D: JR NZ, -13 (to 0x22) */

    /* 0x2F: Copy (R) Symbol (0x00AA..0x00B1 -> 0x8190) */
    0x11, 0xAA, 0x00,             /* 2F: LD DE, 0x00AA */
    0x06, 0x08,                   /* 32: LD B, 0x08 */
    0x1A,                         /* 34: LD A, (DE) */
    0x13,                         /* 35: INC DE */
    0x22,                         /* 36: LD (HL+), A */
    0x23,                         /* 37: INC HL */
    0x05,                         /* 38: DEC B */
    0x20, 0xF9,                   /* 39: JR NZ, -7 (to 0x34) */

    /* 0x3B: Setup Tilemap (0x9910, 0x992F..0x9924, 0x990F..0x9904) */
    0x3E, 0x19,                   /* 3B: LD A, 0x19 */
    0xEA, 0x10, 0x99,             /* 3D: LD (0x9910), A */
    0x21, 0x2F, 0x99,             /* 40: LD HL, 0x992F */
    0x0E, 0x0C,                   /* 43: LD C, 0x0C */
    0x3D,                         /* 45: DEC A */
    0x28, 0x08,                   /* 46: JR Z, +8 (to 0x50) */
    0x32,                         /* 48: LD (HL-), A */
    0x0D,                         /* 49: DEC C */
    0x20, 0xFA,                   /* 4A: JR NZ, -6 (to 0x45) */
    0x2E, 0x0F,                   /* 4C: LD L, 0x0F */
    0x18, 0xF3,                   /* 4E: JR -13 (to 0x43) */

    /* 0x50: Scroll Logo Down (SCY = 0x64 -> 0x00) & Turn LCD ON */
    0x3E, 0x64,                   /* 50: LD A, 0x64 */
    0xE0, 0x42,                   /* 52: LDH (0x42), A (SCY) */
    0x3E, 0x91,                   /* 54: LD A, 0x91 */
    0xE0, 0x40,                   /* 56: LDH (0x40), A (LCDC) */

    /* 0x58: Frame Delay Loop (2 VBlanks per pixel scroll) */
    0x1E, 0x02,                   /* 58: LD E, 0x02 */
    0xF0, 0x44,                   /* 5A: LDH A, (0x44) (LY) */
    0xFE, 0x90,                   /* 5C: CP 144 */
    0x20, 0xFA,                   /* 5E: JR NZ, -6 (to 0x5A) */
    0xF0, 0x44,                   /* 60: LDH A, (0x44) (Wait out of line 144) */
    0xFE, 0x90,                   /* 62: CP 144 */
    0x28, 0xFA,                   /* 64: JR Z, -6 (to 0x60) */
    0x1D,                         /* 66: DEC E */
    0x20, 0xF1,                   /* 67: JR NZ, -15 (to 0x5A) */

    /* 0x69: Check SCY for Ding Sound (SCY == 0x62 or SCY == 0x60) */
    0xF0, 0x42,                   /* 69: LDH A, (0x42) (SCY) */
    0xFE, 0x62,                   /* 6B: CP 0x62 */
    0x28, 0x06,                   /* 6D: JR Z, +6 (to 0x75: note 1) */
    0xFE, 0x60,                   /* 6F: CP 0x60 */
    0x20, 0x09,                   /* 71: JR NZ, +9 (to 0x7C: skip sound) */
    0x3E, 0xC1,                   /* 73: LD A, 0xC1 (note 2: A6) */
    0x18, 0x02,                   /* 75: JR +2 (to 0x79) */
    0x3E, 0x83,                   /* 77: LD A, 0x83 (note 1: A5) */
    0xCD, 0xB2, 0x00,             /* 79: CALL 0x00B2 (Trigger Ch1) */

    /* 0x7C: Decrement SCY until 0 */
    0xF0, 0x42,                   /* 7C: LDH A, (0x42) */
    0xA7,                         /* 7E: AND A */
    0x28, 0x3F,                   /* 7F: JR Z, +63 (to 0xC0: done!) */
    0x3D,                         /* 81: DEC A */
    0xE0, 0x42,                   /* 82: LDH (0x42), A */
    0x18, 0xD2,                   /* 84: JR -46 (to 0x58) */

    /* 0x86..0x95: Padding (16 bytes) */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

    /* 0x96: Nibble Doubler Subroutine */
    0x4F,                         /* 96: LD C, A */
    0x06, 0x04,                   /* 97: LD B, 4 */
    0xC5,                         /* 99: PUSH BC */
    0xCB, 0x11,                   /* 9A: RL C */
    0x17,                         /* 9C: RLA */
    0xCB, 0x11,                   /* 9D: RL C */
    0x17,                         /* 9F: RLA */
    0x05,                         /* A0: DEC B */
    0x20, 0xF8,                   /* A1: JR NZ, -8 (to 0x9A) */
    0xC1,                         /* A3: POP BC */
    0x22,                         /* A4: LD (HL+), A */
    0x23,                         /* A5: INC HL */
    0x22,                         /* A6: LD (HL+), A */
    0x23,                         /* A7: INC HL */
    0xC9,                         /* A8: RET */
    0x00,                         /* A9: Pad */

    /* 0xAA: (R) Symbol 8x8 Bitmap (8 bytes: 0xAA..0xB1) */
    0x3C, 0x42, 0xB9, 0xA5, 0xB9, 0xA5, 0x42, 0x3C,

    /* 0xB2: Trigger Ch1 Ding Subroutine (14 bytes: 0xB2..0xBF) */
    0xE0, 0x13,                   /* B2: LDH (0x13), A (NR13) */
    0x3E, 0xF3,                   /* B4: LD A, 0xF3 */
    0xE0, 0x12,                   /* B6: LDH (0x12), A (NR12) */
    0x3E, 0x80,                   /* B8: LD A, 0x80 */
    0xE0, 0x11,                   /* BA: LDH (0x11), A (NR11) */
    0x3E, 0x87,                   /* BC: LD A, 0x87 */
    0xE0, 0x14,                   /* BE: LDH (0x14), A (NR14 trigger) */
    0xC9,                         /* C0: RET */

    /* 0xC1: Pause (~30 frames) then Verify Header Checksum (0x0134..0x014D) */
    0x06, 0x1E,                   /* C1: LD B, 30 */
    0xF0, 0x44,                   /* C3: LDH A, (0x44) */
    0xFE, 0x90,                   /* C5: CP 144 */
    0x20, 0xFA,                   /* C7: JR NZ, -6 (to 0xC3) */
    0xF0, 0x44,                   /* C9: LDH A, (0x44) */
    0xFE, 0x90,                   /* CB: CP 144 */
    0x28, 0xFA,                   /* CD: JR Z, -6 (to 0xC9) */
    0x05,                         /* CF: DEC B */
    0x20, 0xF1,                   /* D0: JR NZ, -15 (to 0xC3) */

    0x21, 0x34, 0x01,             /* D2: LD HL, 0x0134 */
    0x0E, 0x19,                   /* D5: LD C, 0x19 */
    0xAF,                         /* D7: XOR A */
    0x96,                         /* D8: SUB (HL) */
    0x23,                         /* D9: INC HL */
    0x3D,                         /* DA: DEC A */
    0x0D,                         /* DB: DEC C */
    0x20, 0xFA,                   /* DC: JR NZ, -6 (to 0xD8) */
    0x96,                         /* DE: SUB (HL) (0x014D) */
    0x20, 0xFE,                   /* DF: JR NZ, -2 (Lock up on bad checksum) */

    /* 0xE1: Set Post-Boot Registers & Unmap Boot ROM */
    0x01, 0x13, 0x00,             /* E1: LD BC, 0x0013 */
    0x11, 0xD8, 0x00,             /* E4: LD DE, 0x00D8 */
    0x21, 0x4D, 0x01,             /* E7: LD HL, 0x014D */
    0x3E, 0x01,                   /* EA: LD A, 0x01 */
    0xE0, 0x50,                   /* EC: LDH (0x50), A -> Unmap & jump to 0x0100 */

    /* 0xEE..0xFF: Padding (18 bytes) */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00
};

#endif