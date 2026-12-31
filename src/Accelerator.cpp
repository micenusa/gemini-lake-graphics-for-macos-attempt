//
//  Accelerator.cpp
//  GLKGraphicsPatch
//
//  Gemini Lake (Gen 9.5 LP) accelerator patches for AppleIntelKBLGraphics (macOS 12.7.6)
//

#include "Accelerator.hpp"
#include <IOKit/IOService.h>
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>

using InitCacheFn   = uint64_t (*)(void *mm);
using InitMOCSFn    = void (*)(void *mm);
using StartGfxEngFn = uint64_t (*)(void *acc);

static InitCacheFn   orgInitCache    = nullptr;
static InitMOCSFn    orgInitMOCS     = nullptr;
static StartGfxEngFn orgStartGfxEng  = nullptr;

static IOService *accProbeBlock(IOService *, IOService *, SInt32 *) {
    SYSLOG("glk", "IntelAccelerator::probe blocked (pass -glkaccel to enable)");
    return nullptr;
}

static void glkDisablePerfStats(void *, OSDictionary *, bool) {
    static bool logged = false;
    if (!logged) {
        SYSLOG("glk", "IGAccelStatistics::writePerformanceStats disabled (GLK #DE guard)");
        logged = true;
    }
}

// Gemini Lake has no LLC shared between CPU and GPU. Set bit 6 (CPU cache snoop)
// on all WB (type == 3) entries in GEN8_PRIVATE_PAT_LO/HI (0x40E0/0x40E4).
static uint64_t glkInitCache(void *mm) {
    uint64_t r = orgInitCache ? orgInitCache(mm) : 0;
    if (!mm) return r;
    void *acc = *reinterpret_cast<void **>(static_cast<uint8_t *>(mm) + 0x10);
    auto mmio = acc ? *reinterpret_cast<volatile uint8_t **>(static_cast<uint8_t *>(acc) + 0x11f8) : nullptr;
    if (!mmio) {
        SYSLOG("glk", "initCache: missing acc/mmio");
        return r;
    }
    auto lo = reinterpret_cast<volatile uint32_t *>(mmio + 0x40E0);
    auto hi = reinterpret_cast<volatile uint32_t *>(mmio + 0x40E4);
    uint32_t blo = *lo, bhi = *hi;
    uint8_t e[8];
    for (int i = 0; i < 4; i++) {
        e[i]     = static_cast<uint8_t>(blo >> (8 * i));
        e[4 + i] = static_cast<uint8_t>(bhi >> (8 * i));
    }
    for (auto &b : e) {
        b = static_cast<uint8_t>((b & 0x3f) | (((b & 3) == 3) ? 0x40 : 0));
    }
    uint32_t nlo = 0, nhi = 0;
    for (int i = 0; i < 4; i++) {
        nlo |= static_cast<uint32_t>(e[i]) << (8 * i);
        nhi |= static_cast<uint32_t>(e[4 + i]) << (8 * i);
    }
    *lo = nlo;
    *hi = nhi;
    SYSLOG("glk", "initCache PPAT snoop: %08x/%08x -> %08x/%08x", blo, bhi, nlo, nhi);
    return r;
}

// Gemini Lake (Gen9 LP) has no LLC/eDRAM; clear LE_TC (bits 3:2) in all 62 MOCS entries
// across all 8 engines (0xC800 + engine * 0x100) so they target PageTable (LE_TC_0_PAGETABLE).
static void glkInitMOCS(void *mm) {
    if (orgInitMOCS) orgInitMOCS(mm);
    if (!mm) return;
    void *acc = *reinterpret_cast<void **>(static_cast<uint8_t *>(mm) + 0x10);
    auto mmio = acc ? *reinterpret_cast<volatile uint8_t **>(static_cast<uint8_t *>(acc) + 0x11f8) : nullptr;
    if (!mmio) return;
    for (int eng = 0; eng < 8; eng++) {
        auto base = reinterpret_cast<volatile uint32_t *>(mmio + 0xC800 + eng * 0x100);
        for (int i = 0; i < 62; i++) {
            uint32_t v = base[i];
            if (v & 0x0CU) base[i] = v & ~0x0CU;
        }
    }
    SYSLOG("glk", "initMOCSTableEntries: cleared LLC target cache bits for GLK");
}

// Apply i915 Gen9 LP / Gemini Lake GT workarounds after startGraphicsEngine:
// - GEN9_WM_CHICKEN3 (0x5588): WaClearHIZ_WM_CHICKEN3 (bit 9 masked = 0x02000200)
// - HDC_CHICKEN0     (0x7300): HDC_FORCE_NON_COHERENT (bit 4 masked = 0x00100010)
static uint64_t glkStartGraphicsEngine(void *acc) {
    uint64_t r = orgStartGfxEng ? orgStartGfxEng(acc) : 0;
    if (!acc) return r;
    auto mmio = *reinterpret_cast<volatile uint8_t **>(static_cast<uint8_t *>(acc) + 0x11f8);
    if (mmio) {
        *reinterpret_cast<volatile uint32_t *>(mmio + 0x5588) = 0x02000200U;
        *reinterpret_cast<volatile uint32_t *>(mmio + 0x7300) = 0x00100010U;
        SYSLOG("glk", "startGraphicsEngine: applied GLK WaClearHIZ + HDC_FORCE_NON_COHERENT");
    }
    return r;
}

// UHD 605 (J5005) has 3 subslices (18 EUs): SS_CNT_ENABLE (0x800) | 3 subslices (0x300) = 0xB00 -> 0x80000B00
static const uint8_t rpcsBaseFind[] = { 0x0f, 0xb6, 0xc9, 0x01, 0xd1, 0x81, 0xc1, 0x00, 0x00, 0x00, 0x80 };
static const uint8_t rpcsBaseRepl[] = { 0x0f, 0xb6, 0xc9, 0x01, 0xd1, 0x81, 0xc1, 0x00, 0x0b, 0x00, 0x80 };

void glkPatchAccelerator(KernelPatcher &patcher, KernelPatcher::KextInfo &kextInfo,
                         size_t index, mach_vm_address_t address, size_t size,
                         bool allowAccel) {
    if (!allowAccel) {
        KernelPatcher::RouteRequest req("__ZN16IntelAccelerator5probeEP9IOServicePi", accProbeBlock);
        if (!patcher.routeMultipleLong(index, &req, 1, address, size)) {
            SYSLOG("glk", "Failed to block IntelAccelerator::probe (err=%d)", static_cast<int>(patcher.getError()));
        }
        patcher.clearError();
        return;
    }

    KernelPatcher::RouteRequest routes[] = {
        KernelPatcher::RouteRequest("__ZN17IGAccelStatistics21writePerformanceStatsEP12OSDictionaryb", glkDisablePerfStats),
        KernelPatcher::RouteRequest("__ZN15IGMemoryManager9initCacheEv", glkInitCache, orgInitCache),
        KernelPatcher::RouteRequest("__ZN15IGMemoryManager20initMOCSTableEntriesEv", glkInitMOCS, orgInitMOCS),
        KernelPatcher::RouteRequest("__ZN16IntelAccelerator19startGraphicsEngineEv", glkStartGraphicsEngine, orgStartGfxEng),
    };
    if (patcher.routeMultipleLong(index, routes, arrsize(routes), address, size)) {
        SYSLOG("glk", "Accelerator routes applied (stats + PPAT snoop)");
    } else {
        SYSLOG("glk", "Failed to route Accelerator functions (err=%d)", static_cast<int>(patcher.getError()));
    }
    patcher.clearError();

    KernelPatcher::LookupPatch rpcsPatch { &kextInfo, rpcsBaseFind, rpcsBaseRepl, sizeof(rpcsBaseFind), 1 };
    patcher.applyLookupPatch(&rpcsPatch);
    if (patcher.getError() == KernelPatcher::Error::NoError) {
        SYSLOG("glk", "RPCS 2-subslice patch applied (0x80000A00)");
    } else {
        SYSLOG("glk", "RPCS 2-subslice patch failed (err=%d)", static_cast<int>(patcher.getError()));
    }
    patcher.clearError();
}
