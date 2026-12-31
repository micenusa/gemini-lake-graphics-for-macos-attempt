# GLKGraphicsPatch (Gemini Lake Graphics for macOS — Attempt)

Experimental **Lilu** kernel extension (`GLKGraphicsPatch.kext`) attempting to bring display output and Metal acceleration to **Intel Gemini Lake** integrated graphics (**Intel UHD Graphics 605**, Gen 9.5 LP, PCI `0x8086:0x3184`) on a **Dell Wyse 5070** (**Intel Pentium Silver J5005**) running **macOS Monterey 12.7.6 (21H1320)**.

---

## Current Status & Limitations

### What Works
- **DisplayPort 4K (`3840x2160` HiDPI, 1536 MB VRAM) with 0 artifacts** when `-glkaccel` is **not** passed (`AppleIntelKBLGraphicsFramebuffer` patched in memory).
- **Experimental Metal Bring-Up (`-glkaccel`):**
  - `Metal Family: Supported, Metal GPUFamily macOS 2` active.
  - All **3 subslices** of UHD 605 (18 EUs) powered on via `RPCS = 0x80000B00`.
  - **PPAT snoop** (`0x40E0`/`0x40E4`) and **non-LLC MOCS** (`0xC800`) applied.
  - Linux `i915` Gen9 LP GT workarounds (`WaClearHIZ_WM_CHICKEN3` `0x5588` and `HDC_FORCE_NON_COHERENT` `0x7300`) **eliminated all `.gpuRestart` GPU hangs**.
  - **BMI2 trap emulation** (`_user_trap`) emulates `222,000+` missing BMI2 instructions (`shlx`, `shrx`, `bzhi`, `mulx`, `rorx`, `sarx`) in `WindowServer` and `SecurityAgent` without crashes.

### Known Limitations on macOS 12.7.6 (Why `-glkaccel` Still Has Shader Artifacts)
- **User-space `IGC` (`eProductFamily 19 -> 23`, `IGFX_GEMINILAKE`) cannot be patched easily on Monterey 12.7.6:**
  1. **Lilu `UserPatcher` is hard-disabled on macOS Big Sur and newer** (`deps/Lilu/Lilu/Sources/kern_start.cpp`: `getKernelVersion() >= KernelVersion::BigSur`).
  2. **APFS Signed System Volume (SSV) & Split `dyld_shared_cache`:** `AppleIntelKBLGraphicsMTLDriver` is inside `/System/Library/dyld/dyld_shared_cache_x86_64` (not a standalone file on disk), and our custom kernel hooks (`_cs_validate_range`, `_vnode_pagein` where `upl == NULL`, and `_ubc_upl_commit_range` across 69,382 commits) showed `libMTLIGCCompilerPlugin.dylib` was not paged in for `WindowServer`/`Dock` on `12.7.6`.
  3. **Changed `IGC` `PLATFORM` layout in `12.7.6`:** Searching `dyld_shared_cache_x86_64` and `libigc.dylib` for the Mojave `{19, 5, 12, 12}` `PLATFORM` struct yielded `0` matches.
- As a result, Metal shaders in `WindowServer`/`Dock`/`SecurityAgent` still compile for **Kaby Lake (`19`)** instead of **Gemini Lake (`23`)**, causing geometric/triangle visual artifacts on the physical display when `-glkaccel` is enabled.
- **Recommendation for full Metal acceleration:** Target **macOS Mojave 10.14**, where SSV does not exist and `Lilu UserPatcher` is natively active (as demonstrated by [`3CatSpam/macOS-Mojave-Gemini-Lake-Kext`](https://github.com/3CatSpam/macOS-Mojave-Gemini-Lake-Kext)).

---

## OpenCore `config.plist` Flags & References

### Complete `boot-args` Strings Used
- **Stable 4K DisplayPort mode (no artifacts):**
  ```text
  -v debug=0x100 keepsyms=1 npci=0x3000 PCIRootUID=0 -pmap_pcid_disable lilucpu=9 -nopsr -glkdbg
  ```
- **Experimental Metal mode (with `GLKGraphicsPatch` acceleration):**
  ```text
  -v debug=0x100 keepsyms=1 npci=0x3000 PCIRootUID=0 -pmap_pcid_disable lilucpu=9 -nopsr -glkdbg -glkaccel
  ```

### 1. Kernel, Lilu & Debug `boot-args` (`NVRAM -> Add -> 7C436110-AB2A-4BBB-A880-FE41995C9F82`)

| Flag / Property | Purpose | Reference / Source |
| :--- | :--- | :--- |
| `-v debug=0x100 keepsyms=1` | Verbose boot, keep kernel panic symbols, disable auto-reboot on panic | [Dortania OpenCore Install Guide](https://dortania.github.io/OpenCore-Install-Guide/) |
| `npci=0x3000 PCIRootUID=0` | PCI resource allocation & root bridge UID for Gemini Lake ACPI | Standard OpenCore / Chameleon PCI flags |
| `-pmap_pcid_disable -nopsr` | XNU stability flags for Gemini Lake / Goldmont Plus | Community Goldmont Plus / Wyse 5070 bring-up |
| `lilucpu=9` | Spoof CPU generation to Kaby Lake (9) for Lilu/WhateverGreen | [Acidanthera Lilu](https://github.com/acidanthera/Lilu) |
| `-liludbgall` | Enable verbose debug logging across Lilu and all plugins (requires DEBUG `Lilu.kext`) | [Acidanthera Lilu](https://github.com/acidanthera/Lilu) |
| `-igfxvesa` | Force VESA/UEFI framebuffer during initial macOS installation | [Acidanthera WhateverGreen](https://github.com/acidanthera/WhateverGreen) |
| `-nodisplaysleepDC6` | Prevent deep display DC6 sleep states on unsupported Intel Gen9 LP | [WhateverGreen](https://github.com/acidanthera/WhateverGreen) / [`3CatSpam/GLKFBPatch`](https://github.com/3CatSpam/macOS-Mojave-Gemini-Lake-Kext) |
| `csr-active-config = 67000000` (`ZwAAAA==`) | Disable SIP (kext signing, filesystem, debugging) + add `csr-active-config` to `NVRAM -> Delete` | [Dortania OpenCore Post-Install](https://dortania.github.io/OpenCore-Post-Install/) |

### 2. `DeviceProperties -> Add -> PciRoot(0x0)/Pci(0x2,0x0)` (IGPU)

| Property | Value | Purpose | Reference / Source |
| :--- | :--- | :--- | :--- |
| `AAPL,ig-platform-id` | `00001B59` (`0x591B0000`) | Maps `FB0` to Port A (`port 0`), matching Dell Wyse 5070's GOP boot pipe | [Acidanthera WhateverGreen Intel FAQ](https://github.com/acidanthera/WhateverGreen/blob/master/Manual/FAQ.IntelHD.en.md) |
| `device-id` | `C0870000` (`0x87C0`) | Spoofs GLK `0x3184` to Kaby Lake `0x87C0` to load `AppleIntelKBLGraphics*` | [`3CatSpam/macOS-Mojave-Gemini-Lake-Kext`](https://github.com/3CatSpam/macOS-Mojave-Gemini-Lake-Kext) |
| `framebuffer-patch-enable` | `01000000` | Enables WhateverGreen framebuffer memory patching | [Acidanthera WhateverGreen](https://github.com/acidanthera/WhateverGreen) |
| `framebuffer-stolenmem` | `00003001` (19 MB) | Patches stolen memory size for 32 MB BIOS DVMT Pre-Allocated | [WhateverGreen Intel FAQ](https://github.com/acidanthera/WhateverGreen/blob/master/Manual/FAQ.IntelHD.en.md) |
| `framebuffer-fbmem` | `00009000` (9 MB) | Patches framebuffer memory size | [WhateverGreen Intel FAQ](https://github.com/acidanthera/WhateverGreen/blob/master/Manual/FAQ.IntelHD.en.md) |

### 3. `GLKGraphicsPatch.kext` & Experimental Apple Flags

| Flag | Purpose | Reference / Source |
| :--- | :--- | :--- |
| `-glkaccel` | Enables `AppleIntelKBLGraphics` attachment (with RPCS, PPAT, MOCS, GT WA, BMI2). Without it, `IntelAccelerator::probe` is blocked for clean 4K framebuffer mode. | `src/kern_start.cpp` (adapted from `-glkfbaccel` in `3CatSpam/GLKFBPatch`) |
| `-glkoff` / `-glkdbg` / `-glkbeta` | Standard Lilu plugin disable/debug/beta flags | [Acidanthera Lilu](https://github.com/acidanthera/Lilu) |
| `-glkfbnobmi2` / `-glkfbnoavxalert` | Disable BMI2 `#UD` trap emulation or AVX missing alerts | [`3CatSpam/GLKFBPatch`](https://github.com/3CatSpam/macOS-Mojave-Gemini-Lake-Kext) |
| `-yTileDisable`, `-disablegfxfirmware`, `disableRC`, `DisableHigherWMLevels` | Built-in `AppleIntelKBLGraphicsFramebuffer` flags tested/discovered via `strings` on `12.7.6` kext | `AppleIntelKBLGraphicsFramebuffer` (`18.0.8`) |

---

## Implemented Patches & Hardware References

1. **Display Engine (`src/DisplayEngine.cpp`):**
   - `hwInitializeCState` → no-op (skips KBL CSR/DMC setup; inspired by `3CatSpam/GLKFBPatch`).
   - `paramsClockCompare` & `paramsFbCompare` → preserves GOP clocks/CDCLK (`12.7.6` byte pattern verified at `0x4fff2`).
   - `initDisplayEngine` & `uninitDisplayEngine` → preserves GOP CDCLK/DPLL/DBUF (`0x45008`), applies only `0x46430`, `0x42080`, `0x42084`.
   - `hwSetPowerWellState` → writes `PWR_WELL_CTL2` (`0x45404`) with AUX A (`0x20000`) without touching `PWR_WELL_CTL1` (`0x45400`).
   - `enableVDDForAux` → returns `kIOReturnSuccess` immediately (fixes HPD timeout on DisplayPort A caused by GLK's non-PCH HPD layout).
   - `UpdateFBC` & `WriteFBCControl` → disables Framebuffer Compression (`FBC`).
2. **Render Accelerator (`src/Accelerator.cpp`):**
   - `IGAccelStatistics::writePerformanceStats` → disabled to prevent `#DE` divide-by-zero panic.
   - `RPCS` (`0x80000B00`) → enables all **3 subslices** of UHD Graphics 605 (`18 EUs`, vs 2 subslices on UHD 600).
   - `initCache` (`0x40E0`/`0x40E4`) → sets CPU cache `snoop` bit (bit 6) on WB PPAT entries (Linux `i915` `chv_setup_private_ppat`).
   - `initMOCSTableEntries` (`0xC800`) → clears `LE_TC` LLC/eDRAM bits (Linux `i915` `broxton_mocs_table` / `LE_TC_0_PAGETABLE`).
   - `startGraphicsEngine` → applies Linux `i915` Gen9 LP workarounds `WaClearHIZ_WM_CHICKEN3` (`0x5588 = 0x02000200`) and `HDC_FORCE_NON_COHERENT` (`0x7300 = 0x00100010`).
3. **CPU Emulation (`src/bmi2hook.cpp`, `src/bmi2emu.hpp`):**
   - Hooks `_user_trap` (`#UD`) to emulate `BMI2` instructions missing on Pentium Silver J5005 (adapted from `3CatSpam/GLKFBPatch`).

---

## Building

Requires macOS CommandLineTools (`clang++`), `MacKernelSDK`, and `Lilu` headers in `deps/`:

```bash
git clone --depth 1 https://github.com/acidanthera/MacKernelSDK.git deps/MacKernelSDK
git clone --depth 1 https://github.com/acidanthera/Lilu.git deps/Lilu
make
```
