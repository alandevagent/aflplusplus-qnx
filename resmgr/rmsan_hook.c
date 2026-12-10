/*
 * rmsan for a resource manager as it is, with no change to its source.
 *
 * Link this file and rmsan.c into the resource manager, with the flags in rmsan.ldflags and
 * rmsan-hook.ldflags, and compile it with -fsanitize=address -fsanitize-recover=address.
 * Every message it handles is then checked (see rmsan.h) while it runs as usual, with its
 * ordinary clients and tests.
 *
 * The linker flags send the resource manager's calls to dispatch_handler() and
 * resmgr_handler() here, also when it hands their address to a thread pool.
 */
#include <sys/dispatch.h>

#include "rmsan.h"

int __real_dispatch_handler(dispatch_context_t *ctp);
int __real_resmgr_handler(resmgr_context_t *ctp);

int __wrap_dispatch_handler(dispatch_context_t *ctp) {
    rmsan_enter(&ctp->resmgr_context);
    int result = __real_dispatch_handler(ctp);
    rmsan_leave();
    return result;
}

int __wrap_resmgr_handler(resmgr_context_t *ctp) {
    rmsan_enter(ctp);
    int result = __real_resmgr_handler(ctp);
    rmsan_leave();
    return result;
}
