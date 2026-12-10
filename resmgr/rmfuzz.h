/*
 * rmfuzz: fuzz a QNX resource manager with AFL++, in one process.
 *
 * The fuzzing process registers the resource manager's path, serves it from a
 * dispatch thread, and turns each fuzz input into a sequence of open, read,
 * write, lseek, devctl and close calls on that path. Every call is a real QNX
 * message through the kernel, handled by the resource manager's own handlers,
 * so AFL++ sees their coverage and ASan checks their memory accesses.
 *
 * To fuzz your resource manager, define one rmfuzz_target (see
 * example/fuzz_ringdev.c) and link rmfuzz.c as the harness.
 */
#ifndef RMFUZZ_H
#define RMFUZZ_H

#include <stddef.h>
#include <sys/dispatch.h>

struct rmfuzz_target {
    /* Register the resource manager at path on dpp, as main() would, adding
     * flags to resmgr_attach()'s flags. (flags holds _RESMGR_FLAG_SELF: QNX does
     * not resolve a process's own paths for it without that flag.)
     * Returns the resmgr_attach() id, or -1 with errno set. */
    int (*attach)(dispatch_t *dpp, const char *path, unsigned flags);
    /* Optional: put the device back in its initial state. Called before each
     * input while no file descriptor is open, so inputs do not depend on each
     * other. */
    void (*reset)(void);
    /* Optional: devctl commands the resource manager understands. The fuzzer
     * picks from these as well as trying raw command numbers. */
    const int *dcmds;
    size_t ndcmds;
};

extern const struct rmfuzz_target rmfuzz_target;

#endif
