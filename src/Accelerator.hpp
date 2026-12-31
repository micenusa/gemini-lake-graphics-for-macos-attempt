#pragma once

#include <Headers/kern_patcher.hpp>

void glkPatchAccelerator(KernelPatcher &patcher, KernelPatcher::KextInfo &kextInfo,
                         size_t index, mach_vm_address_t address, size_t size,
                         bool allowAccel);
