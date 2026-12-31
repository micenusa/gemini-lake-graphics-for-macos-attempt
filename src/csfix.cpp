// 2.5.1 : applications tuées par « Code Signature Invalid » dans les pilotes KBL (Préférences Système, page MTL 0x8000).
// Une page réécrite par Lilu est une copie privée, non signée. L'écriture la laisse exécutable tant que son entrée dans la
// table des pages existe ; si le noyau la retire (mémoire basse), la prochaine exécution repasse par vm_fault_enter, qui
// refuse une page non signée à un processus CS_ENFORCEMENT (toutes les applications Apple) et le tue.
// Lilu lève bien ce drapeau, mais sur le processus courant (launchd), pas sur la nouvelle application.
// Ici on le lève sur le processus réécrit, reconnu à son espace mémoire. CS_KILL et CS_HARD restent : c'est l'état normal de
// Firefox. -glkfbnocsfix pour l'enlever ; compteurs : sysctl debug.glkfb_cs.
#include <Headers/kern_util.hpp>
#include <kern/thread_call.h>
#include <libkern/OSAtomic.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include "csfix.hpp"

namespace {

typedef int (*IterFn)(proc_t, void *);
int (*procIterate)(unsigned int, IterFn, void *, IterFn, void *) {nullptr};
void (*disableEnforcement)(proc_t) {nullptr};
int (*enforced)(proc_t) {nullptr};
task_t (*procTask)(proc_t) {nullptr};
vm_map_t (*taskMap)(task_t) {nullptr};
constexpr unsigned int IterFlags = 1 | 4;  // PROC_ALLPROCLIST | PROC_NOWAITTRANS
constexpr int Returned = 0;              // PROC_RETURNED

// Espaces mémoire réécrits dont le processus n'est pas encore trouvé. On compare seulement les pointeurs.
struct Pending { vm_map_t map; unsigned tries; bool done; };
constexpr size_t maxPending = 64;
constexpr unsigned maxTries = 20;        // 20 x 100 ms, puis on abandonne
Pending pending[maxPending] {};
IOSimpleLock *lock {nullptr};
thread_call_t scanCall {nullptr};
bool ready {false};
volatile SInt32 patched {0}, lifted {0}, notEnforced {0}, lost {0};

void rearm() {
    uint64_t dl;
    clock_interval_to_deadline(100, NSEC_PER_MSEC, &dl);
    thread_call_enter_delayed(scanCall, dl);
}

int onProc(proc_t p, void *) {
    task_t t = procTask(p);
    vm_map_t map = t ? taskMap(t) : nullptr;
    if (!map) return Returned;
    // posix_spawn réécrit p_csflags juste après le hook de Lilu : on lève la protection ici, puis on garde l'entrée jusqu'à
    // ce qu'un passage suivant la voie toujours levée. Avant cette réécriture, le processus peut avoir les drapeaux de
    // launchd, sans protection : on ne conclut donc qu'au 3e passage.
    bool todo = false;
    IOSimpleLockLock(lock);
    for (auto &e : pending) {
        if (e.map != map) continue;
        todo = enforced(p) != 0;                     // simple lecture, sans verrou
        if (todo && !e.done) { e.done = true; OSIncrementAtomic(&lifted); }
        else if (!todo && e.tries >= 2) { if (!e.done) OSIncrementAtomic(&notEnforced); e.map = nullptr; }
        break;
    }
    IOSimpleLockUnlock(lock);
    if (todo) disableEnforcement(p);                 // prend le mutex du processus : hors du spinlock
    return Returned;
}

void scan(thread_call_param_t, thread_call_param_t) {
    procIterate(IterFlags, onProc, nullptr, nullptr, nullptr);
    bool again = false;
    IOSimpleLockLock(lock);
    for (auto &e : pending) {
        if (!e.map) continue;
        if (++e.tries < maxTries) { again = true; continue; }
        if (!e.done) OSIncrementAtomic(&lost);       // processus déjà terminé
        e.map = nullptr;
    }
    IOSimpleLockUnlock(lock);
    if (again) rearm();
}

int sysctlCs(struct sysctl_oid *, void *, int, struct sysctl_req *req) {
    char out[256];
    int n = snprintf(out, sizeof(out), "%s ; processus reecrits %d : protection levee %d, inutile %d, non trouves %d",
                     ready ? "correctif actif" : "correctif inactif", static_cast<int>(patched), static_cast<int>(lifted),
                     static_cast<int>(notEnforced), static_cast<int>(lost));
    size_t len = n > 0 && static_cast<size_t>(n) < sizeof(out) ? static_cast<size_t>(n) : sizeof(out) - 1;
    return SYSCTL_OUT(req, out, len + 1);
}

template <typename T>
bool solve(KernelPatcher &patcher, const char *name, T &fn) {
    fn = reinterpret_cast<T>(patcher.solveSymbol(KernelPatcher::KernelID, name));
    patcher.clearError();
    if (!fn) SYSLOG("glkfb", "cs : symbole %s absent", name);
    return fn != nullptr;
}

} // namespace

SYSCTL_PROC(_debug, OID_AUTO, glkfb_cs, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED, nullptr, 0, sysctlCs, "A",
            "GLKFBPatch : signature des pages reecrites");

void csFixInstall(KernelPatcher &patcher) {
    sysctl_register_oid(&sysctl__debug_glkfb_cs);
    if (checkKernelArgument("-glkfbnocsfix")) { SYSLOG("glkfb", "cs : desactive (-glkfbnocsfix)"); return; }
    if (!solve(patcher, "_proc_iterate", procIterate) || !solve(patcher, "_csproc_disable_enforcement", disableEnforcement) ||
        !solve(patcher, "_cs_process_enforcement", enforced) || !solve(patcher, "_proc_task", procTask) ||
        !solve(patcher, "_get_task_map", taskMap)) return;
    lock = IOSimpleLockAlloc();
    scanCall = thread_call_allocate(scan, nullptr);
    ready = lock && scanCall;
    SYSLOG("glkfb", "cs : correctif %s", ready ? "actif" : "inactif (memoire)");
}

void csFixProcLoaded(vm_map_t map, const char *path) {
    OSIncrementAtomic(&patched);
    if (!ready || !map) return;
    bool stored = false;
    IOSimpleLockLock(lock);
    for (auto &e : pending) if (!e.map) { e = {map, 0, false}; stored = true; break; }
    IOSimpleLockUnlock(lock);
    if (stored) rearm();
    else { OSIncrementAtomic(&lost); SYSLOG("glkfb", "cs : liste pleine, %s non traite", path); }
}
