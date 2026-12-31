# GLKGraphicsPatch 0.1.1 — Hardware Debug Report

- **Machine:** Dell Wyse 5070 (Intel Pentium Silver J5005, Intel UHD Graphics 605, PCI `0x8086:0x3184`, 18 EUs / 3 subslices)
- **OS:** macOS 12.7.6 (`21H1320`, Darwin 21.6.0)
- **SMBIOS:** `MacBookAir7,2`
- **Boot-args:** `-v debug=0x100 keepsyms=1 npci=0x3000 PCIRootUID=0 -pmap_pcid_disable lilucpu=9 -nopsr -glkdbg -glkaccel`

## 1. Loaded Kexts (`kextstat`)
- `as.vit9696.Lilu` (`1.6.9`)
- `as.vit9696.WhateverGreen` (`1.6.8`)
- `as.glk.GLKGraphicsPatch` (`0.1.1`)
- `as.vit9696.VirtualSMC` (`1.3.4`)
- `com.insanelymac.RealtekRTL8111` (`3.0.200`)

## 2. Driver Status (`sysctl debug.glk_status`)
```text
debug.glk_status: version=0.1.1 allowAccel=1 mocs=stock igcHook=off
```

## 3. Display / Metal Info (`system_profiler SPDisplaysDataType`)
```text
Graphics/Displays:

    Intel HD Graphics KBL CRB:

      Chipset Model: Intel HD Graphics KBL CRB
      Type: GPU
      Bus: Built-In
      VRAM (Dynamic, Max): 1536 MB
      Vendor: Intel
      Device ID: 0x87c0
      Revision ID: 0x0003
      Metal Family: Supported, Metal GPUFamily macOS 2
```

## 4. `MetalCheck` Output
Run via SSH (and `launchctl asuser $(id -u micenusa)`) while at loginwindow:
```text
MetalCheck[443:2475] No default Metal device
exit=2
```

## 5. Kernel `dmesg` Excerpt (`GLKGraphicsPatch` / `bmi2`)
```text
[   22.232068]: GLKGraphicsPatch       glk: @ initCache PPAT snoop: 0808080b/3b370708 -> 0808084b/7b774708
[   22.232195]: GLKGraphicsPatch       glk: @ startGraphicsEngine: applied GLK WaClearHIZ + HDC_FORCE_NON_COHERENT
[   23.159356]: GLKGraphicsPatch      bmi2: @ nouveau site shrx @7ffa0f9c2a9c (WindowServer), total 1
[   23.160268]: GLKGraphicsPatch      bmi2: @ nouveau site shlx @7ffa0f9c2bbc (WindowServer), total 2
...
[   24.031754]: GLKGraphicsPatch      bmi2: @ nouveau site bzhi @7ffa0f99b538 (WindowServer), total 64
[   59.963442]: GLKGraphicsPatch       glk: @ IGAccelStatistics::writePerformanceStats disabled (GLK #DE guard)
```

## 6. Observed Behavior & Diagnostics
- **Visual:** 3D/Metal rendering artifacts persist on the login screen (same geometric/polygon distortion as `0.1.0`).
- **Stability:** No `.gpuRestart` on this `0.1.1` boot, though `DiagnosticReports` shows an earlier `WindowServer` watchdog timeout (`WindowServer-2026-12-31-212223.ips`, `unresponsive work processor(s): WindowServer main thread`, 40s).
- **Note from parallel Mojave 10.14.6 (`18G103`) testing on the same J5005:** Even with `IGC (19 -> 23)` patched in `WindowServer` memory, `libMTLIGCCompilerPlugin.dylib` + `GLDriver` patched, `PPAT` snoop, `MOCS`, `WaClearHIZ`, `HDC_FORCE_NON_COHERENT`, `RPCS`, `get_hw_caps` (`EU 18->15, EU/SS 6, VS->56`), and `BMI2` emulation active, the same 3D/Metal artifacts still occur.
