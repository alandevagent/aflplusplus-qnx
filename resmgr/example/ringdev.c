/*
 * ringdev: a small QNX resource manager that stores what is written to it and
 * gives it back on read. devctl() commands resize the store, report statistics,
 * set a label and clear it (see ringdev.h).
 *
 * It contains three bugs on purpose, of kinds that are common in real resource
 * managers, so the fuzzer has something to find. Build with -DRINGDEV_FIXED to
 * get the corrected code.
 *   1. write: an off-by-one capacity check lets one byte past the store be written.
 *   2. DCMD_RING_RESIZE: shrinking the store keeps the old length, so a later
 *      read returns bytes from past the end of the store.
 *   3. DCMD_RING_TAG: trusts the client's byte count and copies it into a
 *      16-byte label.
 *
 * Run it standalone as `ringdev [path]` (default /dev/ring). The fuzz harness
 * builds it with -DRINGDEV_NO_MAIN.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>

#include "ringdev.h"

#define DEFAULT_CAPACITY 64
#define MAX_CAPACITY 4096

static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;
static iofunc_attr_t attr;

static struct {
    char *data;
    uint32_t capacity, length, writes;
} ring;
static char tag[16];

void ringdev_reset(void) {
    free(ring.data);
    ring.capacity = DEFAULT_CAPACITY;
    ring.data = malloc(ring.capacity);
    ring.length = ring.writes = 0;
    memset(tag, 0, sizeof tag);
}

static int io_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_write_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    size_t nbytes = _IO_WRITE_GET_NBYTES(msg);
#ifdef RINGDEV_FIXED
    if (nbytes > ring.capacity - ring.length) return ENOSPC;
#else
    if (ring.length + nbytes > ring.capacity + 1) return ENOSPC; /* bug 1 */
#endif
    char *in = malloc(nbytes ? nbytes : 1);
    if (in == NULL) return ENOMEM;
    if (resmgr_msgget(ctp, in, nbytes, sizeof msg->i) != (ssize_t)nbytes) {
        free(in);
        return EFAULT;
    }
    for (size_t i = 0; i < nbytes; i++) ring.data[ring.length++] = in[i];
    free(in);
    ring.writes++;

    _IO_SET_WRITE_NBYTES(ctp, nbytes);
    return EOK;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    size_t want = _IO_READ_GET_NBYTES(msg);
    size_t off = (size_t)ocb->offset, n = 0;
    if (off < ring.length) n = ring.length - off;
    if (n > want) n = want;

    char *out = malloc(n ? n : 1);
    if (out == NULL) return ENOMEM;
    for (size_t i = 0; i < n; i++) out[i] = ring.data[off + i]; /* bug 2 shows here */
    MsgReply(ctp->rcvid, (long)n, out, n);
    free(out);
    ocb->offset += n;
    return _RESMGR_NOREPLY;
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) return status;

    void *data = _DEVCTL_DATA(msg->i);
    size_t nbytes = msg->i.nbytes;
    size_t reply = 0;

    switch (msg->i.dcmd) {
    case DCMD_RING_RESIZE: {
        uint32_t capacity;
        if (nbytes < sizeof capacity) return EINVAL;
        memcpy(&capacity, data, sizeof capacity);
        if (capacity == 0 || capacity > MAX_CAPACITY) return EINVAL;
        char *grown = realloc(ring.data, capacity);
        if (grown == NULL) return ENOMEM;
        ring.data = grown;
        ring.capacity = capacity;
#ifdef RINGDEV_FIXED
        if (ring.length > capacity) ring.length = capacity;
#endif
        break;
    }
    case DCMD_RING_STATS: {
        struct ring_stats st = {ring.capacity, ring.length, ring.writes};
        if (nbytes < sizeof st) return EINVAL;
        memcpy(data, &st, sizeof st);
        reply = sizeof st;
        break;
    }
    case DCMD_RING_TAG:
#ifdef RINGDEV_FIXED
        if (nbytes > sizeof tag || sizeof msg->i + nbytes > ctp->info.msglen) return EINVAL;
#endif
        memset(tag, 0, sizeof tag);
        memcpy(tag, data, nbytes); /* bug 3 */
        break;
    case DCMD_RING_CLEAR:
        ring.length = 0;
        break;
    default:
        return ENOSYS;
    }

    memset(&msg->o, 0, sizeof msg->o);
    msg->o.nbytes = (uint32_t)reply;
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o + reply);
}

int ringdev_attach(dispatch_t *dpp, const char *path, unsigned flags) {
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read = io_read;
    io_funcs.write = io_write;
    io_funcs.devctl = io_devctl;
    iofunc_attr_init(&attr, S_IFCHR | 0666, NULL, NULL);
    ringdev_reset();
    return resmgr_attach(dpp, NULL, path, _FTYPE_ANY, flags, &connect_funcs, &io_funcs, &attr);
}

#ifndef RINGDEV_NO_MAIN
int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/dev/ring";
    dispatch_t *dpp = dispatch_create();
    if (dpp == NULL || ringdev_attach(dpp, path, 0) == -1) {
        perror("ringdev");
        return 1;
    }
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (got == NULL) {
            if (errno == EINTR) continue;
            perror("ringdev: dispatch_block");
            return 1;
        }
        ctp = got;
        dispatch_handler(ctp);
    }
}
#endif
