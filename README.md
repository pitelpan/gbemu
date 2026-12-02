# GB Emulator (DMG) in C

Ένας cycle-accurate εξομοιωτής **Nintendo Game Boy (DMG-01)** γραμμένος σε καθαρή **C11** με **SDL2** για γραφικά, ήχο και είσοδο χειριστηρίου.

---

## Βασικά Χαρακτηριστικά

- **CPU (Sharp LR35902):** Πλήρης υποστήριξη και των 512 εντολών (256 βασικά + 256 `0xCB` prefixed opcodes), ακριβής διαχείριση M-cycles, interrupts (`VBlank`, `LCD STAT`, `Timer`, `Serial`, `Joypad`), `HALT` bug, `EI` delay και hardware timers (`DIV`, `TIMA`, `TMA`, `TAC`).
- **PPU (160×144 DMG):** State machine ανά dot (`OAM Scan`, `Drawing`, `HBlank`, `VBlank`), Background, Window με εσωτερικό line counter, 40 Sprites (8×8 και 8×16, X-priority, X/Y flip, BG-over-OBJ), STAT interrupt blocking και VRAM/OAM bus locking. Επαληθευμένο με `dmg-acid2`.
- **APU (4-Channel Stereo Audio):** Σύνθεση ήχου σε πραγματικό χρόνο μέσω SDL2 (44.1 kHz, `AUDIO_F32SYS`):
  - **Channel 1:** Square Wave με Frequency Sweep & Volume Envelope.
  - **Channel 2:** Square Wave με Volume Envelope.
  - **Channel 3:** Custom Wave (32×4-bit Wave RAM `0xFF30`–`0xFF3F`).
  - **Channel 4:** Pseudo-Random Noise (15-bit / 7-bit LFSR).
  - 512 Hz Frame Sequencer, Stereo Mixer (`NR50`/`NR51`) και DC-blocking High-Pass Filter.
- **Memory Bank Controllers (MBC) & Saves:** Υποστήριξη **ROM-Only**, **MBC1**, **MBC2**, **MBC3** (με Real-Time Clock / RTC) και **MBC5**, καθώς και αυτόματη φόρτωση/αποθήκευση `.sav` αρχείων μπαταρίας.
- **DMG Boot ROM:** Προαιρετική εκκίνηση από το `0x0000` με την αυθεντική 256-byte Boot ROM (`--bootrom`).
- **Headless Test Runner:** Αυτόματη εκτέλεση test suites (Blargg / Mooneye) μέσω Serial output (`0xFF01`/`0xFF02`) ή memory signature (`0xA000`) και εξαγωγή καρέ σε μορφή `.ppm`.

---

## Απαιτήσεις Συστήματος

- **Compiler:** GCC ή Clang με υποστήριξη C11
- **Build System:** CMake ($\ge 3.16$)
- **Βιβλιοθήκες:** `SDL2` (`libsdl2-dev` σε Debian/Ubuntu ή `sdl2` σε Arch/Fedora)

---

## Μεταγλώττιση (Build)

```bash
cmake -B build
cmake --build build
```

Το εκτελέσιμο δημιουργείται στη διαδρομή `./build/gbemu`.

---

## Χρήση & Επιλογές Γραμμής Εντολών

```bash
./build/gbemu [επιλογές] <διαδρομή_rom.gb>
```

| Επιλογή | Περιγραφή |
| :--- | :--- |
| `--bootrom <dmg_boot.bin>` | Φορτώνει την 256-byte DMG Boot ROM και ξεκινά την εκτέλεση από τη διεύθυνση `0x0000`. |
| `--headless` | Εκτελεί τον emulator χωρίς παράθυρο SDL2 (ιδανικό για αυτοματοποιημένα tests). |
| `--max-cycles <N>` | Διακόπτει την εκτέλεση μόλις συμπληρωθούν `N` M-cycles. |
| `--dump-ppm <out.ppm>` | Αποθηκεύει το τελικό framebuffer (`160×144`) σε εικόνα PPM κατά τον τερματισμό. |
| `-h`, `--help` | Εμφανίζει τις διαθέσιμες παραμέτρους. |

### Παραδείγματα Εκτέλεσης

```bash
# Κανονικό παιχνίδι
./build/gbemu roms/zelda.gb

# Εκκίνηση με αυθεντική DMG Boot ROM
./build/gbemu --bootrom bios/dmg_boot.bin roms/tetris.gb

# Εκτέλεση Blargg CPU test σε headless mode
./build/gbemu --headless tests/cpu_instrs.gb

# Εξαγωγή καρέ για οπτική επαλήθευση (π.χ. dmg-acid2)
./build/gbemu --headless --max-cycles 2000000 --dump-ppm acid2.ppm tests/dmg-acid2.gb
```

---

## Πλήκτρα Ελέγχου (Keymap)

| Game Boy | Πληκτρολόγιο |
| :--- | :--- |
| **D-Pad (Πάνω / Κάτω / Αριστερά / Δεξιά)** | `Βελάκια` (`Up` / `Down` / `Left` / `Right`) |
| **Κουμπί A** | `Z` |
| **Κουμπί B** | `X` |
| **Start** | `Enter` |
| **Select** | `Backspace` |
| **Έξοδος & Αποθήκευση `.sav`** | `Esc` |

---

## Αποθήκευση Προόδου (`.sav` & RTC)

Για κασέτες που διαθέτουν μπαταρία (Battery-Backed RAM / RTC):
- Κατά την εκκίνηση, ο emulator αναζητά αυτόματα αρχείο με κατάληξη `.sav` δίπλα στη ROM (π.χ. `zelda.sav`).
- Κατά τον κανονικό τερματισμό (`Esc` ή κλείσιμο παραθύρου), η εξωτερική RAM και η κατάσταση του Real-Time Clock αποθηκεύονται αυτόματα στον δίσκο.

---

## Δομή Έργου

```text
gbemu/
├── CMakeLists.txt       # Ρυθμίσεις build CMake & σύνδεση με SDL2
├── README.md            # Οδηγίες χρήσης & γενική επισκόπηση
├── ARCHITECTURE.md      # Αναλυτική τεχνική τεκμηρίωση υποσυστημάτων
└── src/
    ├── main.c           # Entry point, CLI, SDL2 video/audio loop & frame pacing
    ├── cpu.h / cpu.c    # Sharp LR35902 CPU, opcodes, interrupts & timers
    ├── mmu.h / mmu.c    # Memory map, Boot ROM overlay, OAM DMA & bus locking
    ├── cartridge.h / .c # ROM header parsing & διαχείριση .sav αρχείων
    ├── mbc.h / mbc.c    # Mappers: ROM-Only, MBC1, MBC2, MBC3 (+RTC), MBC5
    ├── ppu.h / ppu.c    # Picture Processing Unit (scanlines, sprites, window)
    ├── apu.h / apu.c    # Audio Processing Unit (4 κανάλια, mixer, HPF)
    └── joypad.h / .c    # Είσοδος πλήκτρων (0xFF00) & Joypad interrupt
```