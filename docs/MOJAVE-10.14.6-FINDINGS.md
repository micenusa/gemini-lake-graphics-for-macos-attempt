# macOS Mojave 10.14.6 (18G103) — Hardware Debug Findings (Dell Wyse 5070 / J5005)

To test whether the 3D/Metal artifacts on macOS 12.7.6 were caused solely by `Lilu UserPatcher` being disabled on Big Sur+ / SSV, we also tested **macOS Mojave 10.14.6 (`18G103`)** on the exact same Dell Wyse 5070 (Intel Pentium Silver J5005, UHD Graphics 605, `0x8086:0x3184`).

## Key Adaptations for `18G103` + J5005
1. **MMIO Offset in `IntelAccelerator`:** `0x10a8` (differs from `0x10b0` on `10.14.0` `18A391` and `0x11f8` on `12.7.6` `21H1320`).
2. **MOCS (`0xC800`):** On `10.14.6`, `MOCS` is initialized inside `IGMemoryManager::initCache` (not a separate `initMOCSTableEntries` symbol). Clearing `LE_TC` bits `3:2` (`0x0C`) + writing `0x5588 = 0x02000200` and `0x7300 = 0x00100010` under `SafeForceWake` inside `initCache` and `startGraphicsEngine` eliminated all `.gpuRestart` hangs.
3. **`DisplayEngine` Conflict:** `WhateverGreen.kext` + `GLKFBPatch` (`glkDiagRoute` / `IntelAccelerator::start` `routeMultipleLong`) triggered Lilu's `previous plugin had short jump type on a multiroute function` panic. Replacing `patches.hpp` (`18A391` bytes) with symbol-based `DisplayEngine` routes (`routeMultiple`) + `18G103` `paramsFbCompare` CDCLK patch (`0x4ab5d`, `0f 86 -> 90 e9`) resolved the DisplayPort black screen cleanly.
4. **`Lilu UserPatcher` (`IGC 19 -> 23` & `GL 0x13 -> 0x17`):**
   - `igcFind` matched `AppleIntelKBLGraphicsMTLDriver` at `+0xc5e20` and was verified patched in `WindowServer` memory (`0x13 -> 0x17`) via `mach_vm_read_overwrite`.
   - `libMTLIGCCompilerPlugin.dylib` jump table (`18G103` offset `0x1654`) and `AppleIntelKBLGraphicsGLDriver` (`0x144be99`) matched uniquely.
   - `userProcs` was expanded to include `/System/Library/` (`MTLCompilerService`, `SecurityAgent`, `loginwindow`, `Dock`, `Finder`).
5. **`IGAccelDevice::get_hw_caps` (J5005):** Adjusted `EU 18 -> 15` (`15 * 7 = 105 <= 108` real GLK threads), `EU/SS -> 6`, and `VS/HS/DS/GS -> 56`.
6. **`BMI2` Emulation:** `_user_trap` active (`233,423+` instructions emulated, `0` memory faults).

## Result
- **Stability:** Booted cleanly into Mojave 10.14.6 (`18G103`) with `Metal GPUFamily2 v1` (`1536 MB VRAM`), 0 panics, and 0 `.gpuRestart` hangs.
- **Rendering:** The same 3D/Metal polygon/triangle artifacts over the compositor persisted even with `IGC (19 -> 23)` active in `WindowServer` memory, confirming that `AppleIntelKBLGraphics` / `KBLGraphicsMTLDriver` has deeper architectural incompatibilities with Gemini Lake (Gen9.5 LP, non-LLC).
