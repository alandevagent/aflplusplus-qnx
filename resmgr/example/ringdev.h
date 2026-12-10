/* ringdev: a small QNX resource manager that stores what is written to it. */
#ifndef RINGDEV_H
#define RINGDEV_H

#include <stdint.h>
#include <devctl.h>
#include <sys/dispatch.h>

struct ring_stats {
    uint32_t capacity;
    uint32_t length;
    uint32_t writes;
};

#define DCMD_RING_RESIZE __DIOT(_DCMD_MISC, 1, uint32_t)          /* new capacity in bytes */
#define DCMD_RING_STATS  __DIOF(_DCMD_MISC, 2, struct ring_stats)
#define DCMD_RING_TAG    __DIOT(_DCMD_MISC, 3, char[16])          /* a label, NUL-padded */
#define DCMD_RING_CLEAR  __DION(_DCMD_MISC, 4)

/* Registers path; flags are added to resmgr_attach()'s flags. */
int ringdev_attach(dispatch_t *dpp, const char *path, unsigned flags);
void ringdev_reset(void);

#endif
