#pragma once

#include <Headers/kern_patcher.hpp>

void glkPatchFramebuffer(KernelPatcher &patcher, KernelPatcher::KextInfo &kextInfo,
                         size_t index, mach_vm_address_t address, size_t size);
