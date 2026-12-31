//
//  kern_start.cpp
//  GLKGraphicsPatch
//
//  Lilu plugin for Intel Gemini Lake (UHD 600 / 605) on macOS 12.7.6+
//

#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <sys/sysctl.h>
#include "DisplayEngine.hpp"
#include "Accelerator.hpp"
#include "bmi2hook.hpp"
#include "UserIgcPatch.hpp"

static const char *kblFbPath[] = {
    "/System/Library/Extensions/AppleIntelKBLGraphicsFramebuffer.kext/Contents/MacOS/AppleIntelKBLGraphicsFramebuffer"
};
static const char *kblAccPath[] = {
    "/System/Library/Extensions/AppleIntelKBLGraphics.kext/Contents/MacOS/AppleIntelKBLGraphics"
};

static KernelPatcher::KextInfo glkTargetKexts[] = {
    { "com.apple.driver.AppleIntelKBLGraphicsFramebuffer", kblFbPath, arrsize(kblFbPath), {true}, {}, KernelPatcher::KextInfo::Unloaded },
    { "com.apple.driver.AppleIntelKBLGraphics",            kblAccPath, arrsize(kblAccPath), {true}, {}, KernelPatcher::KextInfo::Unloaded },
};

static KernelPatcher::KextInfo &kblFbKext  = glkTargetKexts[0];
static KernelPatcher::KextInfo &kblAccKext = glkTargetKexts[1];

static bool allowAccel = false;

static void onKextLoad(void *, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
    if (index == kblAccKext.loadIndex) {
        SYSLOG("glk", "AppleIntelKBLGraphics loaded (size=0x%zx, allowAccel=%d)", size, allowAccel);
        glkPatchAccelerator(patcher, kblAccKext, index, address, size, allowAccel);
        return;
    }

    if (index == kblFbKext.loadIndex) {
        SYSLOG("glk", "AppleIntelKBLGraphicsFramebuffer loaded (size=0x%zx)", size);
        glkPatchFramebuffer(patcher, kblFbKext, index, address, size);
    }
}

static int sysctlGlkStatus(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    int hookOk = 0, calls = 0, pHits = 0, mHits = 0;
    glkUserIgcStats(hookOk, calls, pHits, mHits);
    char out[256];
    int n = snprintf(out, sizeof(out), "allowAccel=%d csHook=%d csCalls=%d igcPlugHits=%d igcMtlHits=%d",
                     allowAccel ? 1 : 0, hookOk, calls, pHits, mHits);
    size_t len = (n > 0 && static_cast<size_t>(n) < sizeof(out)) ? static_cast<size_t>(n) : sizeof(out) - 1;
    return SYSCTL_OUT(req, out, len + 1);
}

SYSCTL_PROC(_debug, OID_AUTO, glk_status, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED,
            nullptr, 0, sysctlGlkStatus, "A", "GLKGraphicsPatch status");

static void pluginStart() {
    allowAccel = checkKernelArgument("-glkaccel");
    SYSLOG("glk", "GLKGraphicsPatch starting (allowAccel=%d)", allowAccel);
    if (allowAccel) {
        lilu.onPatcherLoadForce([](void *, KernelPatcher &patcher) {
            sysctl_register_oid(&sysctl__debug_glk_status);
            bmi2HookInstall(patcher);
            glkUserIgcInstall(patcher);
        });
    }
    lilu.onKextLoadForce(glkTargetKexts, arrsize(glkTargetKexts), onKextLoad);
}

static const char *bootargOff[]   = { "-glkoff" };
static const char *bootargDebug[] = { "-glkdbg" };
static const char *bootargBeta[]  = { "-glkbeta" };

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowInstallerRecovery | LiluAPI::AllowSafeMode,
    bootargOff, arrsize(bootargOff),
    bootargDebug, arrsize(bootargDebug),
    bootargBeta, arrsize(bootargBeta),
    KernelVersion::Mojave,
    KernelVersion::Sonoma,
    []() {
        pluginStart();
    }
};
