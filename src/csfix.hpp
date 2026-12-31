#pragma once
#include <Headers/kern_patcher.hpp>
// À appeler quand les symboles du noyau sont lisibles (onPatcherLoad).
void csFixInstall(KernelPatcher &patcher);
// Rappel de Lilu (UserPatcher), juste après la réécriture des pages d'un processus listé.
void csFixProcLoaded(vm_map_t map, const char *path);
