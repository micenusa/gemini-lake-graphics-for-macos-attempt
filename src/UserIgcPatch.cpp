//
//  UserIgcPatch.cpp
//  GLKGraphicsPatch
//
//  Hook _ubc_upl_commit_range to patch libMTLIGCCompilerPlugin.dylib (eProductFamily 19 -> 23)
//  in physical UPL pages right before APFS SSV pagein commits them to the VM cache.
//

#include "UserIgcPatch.hpp"
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <libkern/OSAtomic.h>
#include <sys/ubc.h>

namespace {

// libMTLIGCCompilerPlugin.dylib (__TEXT,__const at 0x177a0 on 12.7.6):
// {19, 5, 12, 12}, {18, 5, 12, 12}
const uint8_t kPlugFind[32] = {
    0x13, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00,
    0x12, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00
};

constexpr uint64_t kHeadMagic = 0x0000000500000013ULL;

mach_vm_address_t orgCommitRange = 0;

bool hookInstalled = false;
volatile SInt32 commitCalls = 0;
volatile SInt32 plugHits    = 0;
volatile SInt32 mtlHits     = 0;

void patchPageData(void *data, size_t size) {
    if (!data || size < sizeof(kPlugFind)) return;
    auto *bytes = static_cast<uint8_t *>(data);
    size_t limit = size - sizeof(kPlugFind);
    for (size_t off = 0; off <= limit; off += 4) {
        if (*reinterpret_cast<const uint64_t *>(bytes + off) == kHeadMagic &&
            memcmp(bytes + off, kPlugFind, sizeof(kPlugFind)) == 0) {
            bytes[off] = 0x17; // IGFX_GEMINILAKE
            OSIncrementAtomic(&plugHits);
        }
    }
}

int wrapCommitRange(upl_t upl, upl_offset_t offset, upl_size_t size, int flags) {
    using Fn = int (*)(upl_t, upl_offset_t, upl_size_t, int);
    OSIncrementAtomic(&commitCalls);
    // UPL_COMMIT_ABORT_ONLY = 0x20
    if (upl && size >= sizeof(kPlugFind) && size <= 0x100000 && (flags & 0x20) == 0) {
        vm_offset_t kaddr = 0;
        if (ubc_upl_map(upl, &kaddr) == 0 && kaddr) {
            patchPageData(reinterpret_cast<void *>(kaddr + offset), size);
            ubc_upl_unmap(upl);
        }
    }
    return reinterpret_cast<Fn>(orgCommitRange)(upl, offset, size, flags);
}

} // namespace

void glkUserIgcInstall(KernelPatcher &patcher) {
    KernelPatcher::RouteRequest req("_ubc_upl_commit_range", wrapCommitRange, orgCommitRange);
    patcher.clearError();
    if (patcher.routeMultipleLong(KernelPatcher::KernelID, &req, 1)) {
        hookInstalled = true;
        SYSLOG("glk", "UserIgcPatch: _ubc_upl_commit_range hooked");
    } else {
        SYSLOG("glk", "UserIgcPatch: failed to hook _ubc_upl_commit_range (err=%d)", static_cast<int>(patcher.getError()));
    }
    patcher.clearError();
}

void glkUserIgcStats(int &hookOk, int &calls, int &pHits, int &mHits) {
    hookOk = hookInstalled ? 1 : 0;
    calls  = static_cast<int>(commitCalls);
    pHits  = static_cast<int>(plugHits);
    mHits  = static_cast<int>(mtlHits);
}
