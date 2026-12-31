#include <mach/mach_types.h>

extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
kern_return_t GLKGraphicsPatch_kern_start(kmod_info_t *, void *);
kern_return_t GLKGraphicsPatch_kern_stop(kmod_info_t *, void *);

KMOD_EXPLICIT_DECL(as.glk.GLKGraphicsPatch, "0.1.0", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = GLKGraphicsPatch_kern_start;
__private_extern__ kmod_stop_func_t *_antimain = GLKGraphicsPatch_kern_stop;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
