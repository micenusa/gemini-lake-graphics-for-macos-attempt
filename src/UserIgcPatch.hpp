#pragma once

#include <Headers/kern_patcher.hpp>

void glkUserIgcInstall(KernelPatcher &patcher);
void glkUserIgcStats(int &hookOk, int &csCalls, int &plugHits, int &mtlHits);
