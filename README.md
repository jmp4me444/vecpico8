# VECPICO8

A port of the `fake-08` PICO-8 emulator (`z8lua`) for the **Vectrex UVMC2** cartridge (RP2350).

## Features (Current Milestone)
- Boots cleanly on UVMC2 (RP2350) at 50 Hz with built-in **Demo Breakout** PICO-8 cartridge.
- Real-time 128×128 PICO-8 framebuffer-to-Vectrex vector edge renderer (`uvmc2_host.cpp`) with 3 cycleable edge filter modes.
- Custom RP2350/ARM fixes for `z8lua` (`fix32.h` `int`/`unsigned int` casts), 12 KB dedicated Lua stack, and ~100 KB SRAM optimization so `fake-08` fits cleanly in internal SRAM (~147 KB free heap).
- Includes prebuilt working `vecpico8.um2` cartridge binary.

## Controls
- **Menu:**
  - `Button 4`: Launch Demo Breakout
  - `Buttons 1 + 2 + 3 + 4`: Return to UVMC2 menu
- **In-Game:**
  - `Joystick`: Move (PICO-8 D-pad)
  - `Button 3`: PICO-8 `O`
  - `Button 4`: PICO-8 `X`
  - `Button 1`: PICO-8 Pause
  - `Button 2`: Cycle vector edge filter (Black / Dark / Per-Color)
  - `Buttons 1 + 2`: Return to VECPICO8 menu
  - `Buttons 1 + 2 + 3 + 4`: Return to UVMC2 menu

## Building
Requires the UVMC2 starter kit (`uvmc2-starter-kit`) and ARM GCC / Ninja / CMake / Rust toolchain in the parent workspace:
```powershell
powershell -ExecutionPolicy Bypass -File .\build_vecpico8.ps1
```
Output binary: `vecpico8.um2` (copy to the root of your UVMC2 SD card).
