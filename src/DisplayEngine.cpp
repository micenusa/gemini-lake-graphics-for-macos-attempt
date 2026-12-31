//
//  DisplayEngine.cpp
//  GLKGraphicsPatch
//
//  Gemini Lake (Gen 9.5 LP) display engine patches for AppleIntelKBLGraphicsFramebuffer (macOS 12.7.6)
//

#include "DisplayEngine.hpp"
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>

using ReadReg32Fn  = uint32_t (*)(void *ctrl, unsigned long reg);
using WriteReg32Fn = void (*)(void *ctrl, unsigned long reg, uint32_t val);
using UninitDEFn   = void (*)(void *ctrl);

static ReadReg32Fn  orgReadReg32   = nullptr;
static WriteReg32Fn orgWriteReg32  = nullptr;
static UninitDEFn   orgUninitDE    = nullptr;

// MMIO Register offsets (Intel Gen9/GLK Display Engine)
static constexpr unsigned long kRegDbufCtl      = 0x45008;
static constexpr unsigned long kRegPwrWellCtl2  = 0x45404;
static constexpr unsigned long kRegNdeRstWrnOpt = 0x46430;
static constexpr unsigned long kRegChickenMisc2 = 0x42080;
static constexpr unsigned long kRegChickenMisc3 = 0x42084;

static void glkHwInitializeCState(void *) {
    SYSLOG("glk", "hwInitializeCState skipped (GLK)");
}

static void glkDisableFBC(void *, unsigned int) {
    // Disable Framebuffer Compression (FBC) on GLK to prevent scanout artifacts.
}

static void glkWriteFBCControl(void *ctrl, uint32_t val) {
    // Force FBC disabled (clear bit 31) in DPFC_CTL.
    if (ctrl && orgWriteReg32) {
        orgWriteReg32(ctrl, 0x43208, val & ~0x80000000U);
    }
}

static bool glkParamsClockCompare(void *, void *, void *, void *) {
    return true;
}

static IOReturn glkEnableVDDForAux(void *) {
    return kIOReturnSuccess;
}

static void glkInitDisplayEngine(void *ctrl) {
    if (!ctrl || !orgReadReg32 || !orgWriteReg32) return;
    // Keep GOP-configured CDCLK / DPLL / Power Wells intact; only apply
    // the display reset/chicken bits that KBL initDisplayEngine sets at tail.
    orgWriteReg32(ctrl, kRegNdeRstWrnOpt, orgReadReg32(ctrl, kRegNdeRstWrnOpt) | 0x2000U);
    orgWriteReg32(ctrl, kRegChickenMisc2, orgReadReg32(ctrl, kRegChickenMisc2) | 0x400000U);
    orgWriteReg32(ctrl, kRegChickenMisc3, orgReadReg32(ctrl, kRegChickenMisc3) | 0x4000U);
    SYSLOG("glk", "initDisplayEngine completed (GOP clocks preserved)");
}

static void glkHwSetPowerWellState(void *ctrl, bool wait, uint32_t val) {
    if (!ctrl || !orgReadReg32 || !orgWriteReg32) return;
    // On GLK, write PWR_WELL_CTL2 only (avoid PWR_WELL_CTL1) and ensure AUX A well (0x20000).
    uint32_t target = val | 0x20000U;
    orgWriteReg32(ctrl, kRegPwrWellCtl2, target);
    if (wait) {
        for (int i = 0; i < 20; i++) {
            uint32_t cur = orgReadReg32(ctrl, kRegPwrWellCtl2);
            if ((cur & 0x30000000U) == 0x30000000U || (cur & 0xC0000000U) == 0xC0000000U)
                break;
            IODelay(50);
        }
    }
}

static void glkUninitDisplayEngine(void *ctrl) {
    // Do not tear down GOP DBUF_CTL / CDCLK / LCPLL1 on Gemini Lake.
    if (ctrl && orgReadReg32 && orgWriteReg32) {
        uint32_t dbuf = orgReadReg32(ctrl, kRegDbufCtl);
        if ((dbuf & 0x80000000U) == 0) {
            orgWriteReg32(ctrl, kRegDbufCtl, dbuf | 0x80000000U);
        }
    }
}

// Ignore CDCLK mismatch in AppleIntelFramebufferController::paramsFbCompare (12.7.6)
static const uint8_t fbCdclkFind[] = {
    0xb9, 0xff, 0x07, 0x00, 0x00, 0x89, 0xc2, 0x21, 0xca, 0x44, 0x21, 0xc9, 0x39, 0xca, 0x0f, 0x86
};
static const uint8_t fbCdclkRepl[] = {
    0xb9, 0xff, 0x07, 0x00, 0x00, 0x89, 0xc2, 0x21, 0xca, 0x44, 0x21, 0xc9, 0x39, 0xca, 0x90, 0xe9
};

void glkPatchFramebuffer(KernelPatcher &patcher, KernelPatcher::KextInfo &kextInfo,
                         size_t index, mach_vm_address_t address, size_t size) {
    orgReadReg32  = reinterpret_cast<ReadReg32Fn>(patcher.solveSymbol(index, "__ZN31AppleIntelFramebufferController14ReadRegister32Em", address, size));
    orgWriteReg32 = reinterpret_cast<WriteReg32Fn>(patcher.solveSymbol(index, "__ZN31AppleIntelFramebufferController15WriteRegister32Emj", address, size));
    if (!orgReadReg32 || !orgWriteReg32) {
        SYSLOG("glk", "Failed to solve Read/WriteRegister32 (err=%d)", static_cast<int>(patcher.getError()));
        patcher.clearError();
    }

    KernelPatcher::RouteRequest routes[] = {
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController18hwInitializeCStateEv", glkHwInitializeCState),
        KernelPatcher::RouteRequest("__ZN21AppleIntelFramebuffer9UpdateFBCEj", glkDisableFBC),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController15WriteFBCControlEj", glkWriteFBCControl),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController18paramsClockCompareEP21AppleIntelDisplayPathPNS_10CRTCParamsES3_", glkParamsClockCompare),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController15enableVDDForAuxEv", glkEnableVDDForAux),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController17initDisplayEngineEv", glkInitDisplayEngine),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController19hwSetPowerWellStateEbj", glkHwSetPowerWellState),
        KernelPatcher::RouteRequest("__ZN31AppleIntelFramebufferController19uninitDisplayEngineEv", glkUninitDisplayEngine, orgUninitDE),
    };

    if (patcher.routeMultipleLong(index, routes, arrsize(routes), address, size)) {
        SYSLOG("glk", "Framebuffer routes applied successfully");
    } else {
        SYSLOG("glk", "Framebuffer routes failed (err=%d)", static_cast<int>(patcher.getError()));
    }
    patcher.clearError();

    KernelPatcher::LookupPatch cdclkPatch { &kextInfo, fbCdclkFind, fbCdclkRepl, sizeof(fbCdclkFind), 1 };
    patcher.applyLookupPatch(&cdclkPatch);
    if (patcher.getError() == KernelPatcher::Error::NoError) {
        SYSLOG("glk", "paramsFbCompare CDCLK patch applied");
    } else {
        SYSLOG("glk", "paramsFbCompare CDCLK patch failed (err=%d)", static_cast<int>(patcher.getError()));
    }
    patcher.clearError();
}
