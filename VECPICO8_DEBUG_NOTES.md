# VECPICO8 (UVMC2 / RP2350) Debug & Status Notes

Last updated: 2026-12-11 10:24 AM

## Current Build (`VECPICO8 V11`)
- **Output binary:** `c:\Users\jmp4m\OneDrive\Desktop\VECTREX\vecpico8\vecpico8.um2` (353,156 bytes)
- **Copied to SD card:** `D:\vecpico8.um2` (353,156 bytes, old `D:\vecpico8_log.txt` cleared)
- **Memory layout:**
  - `text`: 383,412 B | `data`: 4,536 B | `bss`: 51,048 B
  - Internal SRAM heap: ~121 KB (`__end__` to `__HeapLimit = 0x20080000`)
  - `s_lua_stack` = 12 KB (`12288` bytes) in internal SRAM

## Root Causes Found & Fixed
1. **The Main Crash (Red-LED HardFault in `z8lua`):**
   - Captured via our new SD logger (`D:\vecpico8_log.txt`):
     `ERROR: Lua panic: bad conversion number->int; must recompile Lua with proper settings`
   - **Cause:** On 32-bit ARM (`arm-none-eabi-gcc`), `int32_t`/`uint32_t` are `long`/`unsigned long`, so `int` and `unsigned int` are distinct types. `vecpico8/fake-08/libs/z8lua/fix32.h` only had cast operators for `int32_t`/`uint32_t`/`long`/`unsigned long`, NOT `int`/`unsigned int`. Casting `fix32(-0x1234)` to `lua_Unsigned` (`unsigned int`) converted through `double`, which clamps negative numbers to `0` on ARM -> failed `luaL_checkversion_` -> Lua panic -> `abort()` -> `bkpt #0` -> HardFault (red LED).
   - **Fix:** Added `std::is_same<T, int>::value || std::is_same<T, unsigned int>::value` to `fix32::operator T()` in `vecpico8/fake-08/libs/z8lua/fix32.h`.
2. **Nested `show_step()` hang:**
   - Removed nested `vpy_frame_begin()` calls inside `launch_selected_cart()` in `vecpico8/src/main.cpp`.
3. **SRAM headroom optimizations:**
   - Removed 32 KB `CartLuaData[32774]` member from `Cart` (`cart.h`/`cart.cpp`), moved to local vector in `loadCartFromPng`.
   - Removed 21 KB temporary `convertedP8Bios` copy and added `lua_gc(..., LUA_GCCOLLECT, 0)` in `vm.cpp`.
   - Set `UVM2_CMD_CAPACITY=3072`, `VPY_SB_MAX=512`, `max_segs=220`, `s_carts[16]`.
4. **Missing `vm_run()` call:**
   - Added `s_vm->vm_run()` in `launch_selected_cart()` after `LoadCart()`.
5. **Live SD Card Logger:**
   - Added `vecpico8_sdlog()` and hooked `Logger_Write()` in `uvmc2_filehelpers.cpp` to flush milestones, heap usage (`mallinfo`), Lua errors, and frame counts directly to `D:\vecpico8_log.txt`.

## Next Step
1. Safely eject `D:` (`Eject_SD_Card_D.bat`) and run **`VECPICO8 V11`** -> `* DEMO BREAKOUT.P8` on the Vectrex.
2. If anything stops, plug the SD card back in and inspect `D:\vecpico8_log.txt`.
3. Once Demo Breakout runs cleanly, enable `.p8.png` decoding (`lodepng`) and recursive folder browsing for `D:\roms\pico8\`.
