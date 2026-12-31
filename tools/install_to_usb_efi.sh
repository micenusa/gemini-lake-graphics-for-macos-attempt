#!/bin/bash
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "Run with sudo: sudo $0"
    exit 1
fi

diskutil mount disk4s1 || true
EFI="/Volumes/EFI/EFI/OC"
CFG="$EFI/config.plist"
if [ ! -f "$CFG" ]; then
    echo "ERROR: $CFG not found"
    exit 1
fi

if [ ! -f "$CFG.bak" ]; then
    cp "$CFG" "$CFG.bak"
fi
rm -rf "$EFI/Kexts/GLKGraphicsPatch.kext"
cp -R /Users/micenusa/GLKGraphicsPatch.kext "$EFI/Kexts/GLKGraphicsPatch.kext"

PB="/usr/libexec/PlistBuddy"

# 1. Add GLKGraphicsPatch.kext to Kernel:Add if not already present
if ! grep -q "GLKGraphicsPatch.kext" "$CFG"; then
    idx=0
    while $PB -c "Print :Kernel:Add:$idx" "$CFG" >/dev/null 2>&1; do
        idx=$((idx + 1))
    done
    $PB -c "Add :Kernel:Add:$idx dict" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:Arch string x86_64" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:BundlePath string GLKGraphicsPatch.kext" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:Comment string Gemini Lake Graphics Patch" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:Enabled bool true" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:ExecutablePath string Contents/MacOS/GLKGraphicsPatch" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:MaxKernel string" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:MinKernel string" "$CFG"
    $PB -c "Add :Kernel:Add:$idx:PlistPath string Contents/Info.plist" "$CFG"
    echo "Added GLKGraphicsPatch.kext at Kernel:Add:$idx"
fi

# 2. Set IGPU device-id spoof (c0 87 00 00 -> 0x87C0 KBL)
IGPU_KEY=":DeviceProperties:Add:PciRoot(0x0)/Pci(0x2,0x0)"
$PB -c "Delete $IGPU_KEY:device-id" "$CFG" >/dev/null 2>&1 || true
printf '\xc0\x87\x00\x00' | xxd -r -p >/dev/null 2>&1 || true
$PB -c "Add $IGPU_KEY:device-id data" "$CFG"
# Write base64 via plutil? PlistBuddy doesn't accept raw hex in Add data easily without import, so use plutil -replace:
plutil -replace "DeviceProperties.Add.PciRoot(0x0)/Pci(0x2,0x0).device-id" -data "wIcAAA==" "$CFG"

# 3. Add -glkdbg to boot-args if not present
NVRAM_KEY=":NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args"
CUR_ARGS=$($PB -c "Print $NVRAM_KEY" "$CFG" 2>/dev/null || echo "")
if [[ "$CUR_ARGS" != *"-glkdbg"* ]]; then
    $PB -c "Set $NVRAM_KEY $CUR_ARGS -glkdbg" "$CFG"
fi

plutil -lint "$CFG"
echo "Done! Updated $CFG (backup at $CFG.bak)"
