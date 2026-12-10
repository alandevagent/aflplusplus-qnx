/* ringdev: a small QNX resource manager that stores what is written to it. */
#ifndef RINGDEV_H
#define RINGDEV_H

#include <stdint.h>
#include <devctl.h>
#include <sys/dispatch.h>
#include <sys/iomgr.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>

struct ring_stats {
    uint32_t capacity;
    uint32_t length;
    uint32_t writes;
};

#define DCMD_RING_RESIZE __DIOT(_DCMD_MISC, 1, uint32_t)          /* new capacity in bytes */
#define DCMD_RING_STATS  __DIOF(_DCMD_MISC, 2, struct ring_stats)
#define DCMD_RING_TAG    __DIOT(_DCMD_MISC, 3, char[16])          /* a label, NUL-padded */
#define DCMD_RING_CLEAR  __DION(_DCMD_MISC, 4)
#define DCMD_RING_WAIT   __DION(_DCMD_MISC, 5)                    /* returns when data is stored */

/* An _IO_MSG that returns count stored bytes from offset without moving the read position.
 * Send it with MsgSend(); the bytes are the reply. */
#define RING_MGRID    _IOMGR_PRIVATE_BASE
#define RING_MSG_PEEK 1
struct ring_peek {
    struct _io_msg hdr; /* type _IO_MSG, mgrid RING_MGRID, subtype RING_MSG_PEEK */
    uint32_t offset, count;
};

/* The pulse ringdev's expiry timer sends itself: drop the oldest `value` bytes. */
#define RING_PULSE_EXPIRE (_PULSE_CODE_MINAVAIL + 1)

/* Registers path; flags are added to resmgr_attach()'s flags. */
int ringdev_attach(dispatch_t *dpp, const char *path, unsigned flags);
void ringdev_reset(void);

#endif
