/*
 * ringdev: a small QNX resource manager that stores what is written to it and
 * gives it back on read. devctl() commands resize the store, report statistics,
 * set a label, clear it and wait for data; an _IO_MSG peeks at stored bytes; an
 * optional timer drops old bytes (see ringdev.h).
 *
 * It contains seven bugs on purpose, of kinds that are common in real resource
 * managers, so the fuzzer has something to find. Build with -DRINGDEV_FIXED to
 * get the corrected code.
 *   1. write: an off-by-one capacity check lets one byte past the store be written.
 *   2. DCMD_RING_RESIZE: shrinking the store keeps the old length, so a later
 *      read returns bytes from past the end of the store.
 *   3. DCMD_RING_TAG: trusts the client's byte count and copies it into a
 *      16-byte label.
 *   4. DCMD_RING_RESIZE: checks the byte count the client claims, not the bytes
 *      it sent, so a short message makes it use bytes left over from an earlier
 *      message as the new capacity. Nothing crashes; rmsan reports the read.
 *   5. The expiry pulse: drops more bytes than are stored.
 *   6. DCMD_RING_WAIT: a client that gives up waiting (a signal or a timeout) is
 *      answered and its record freed, but the record stays on the list of
 *      waiters, so the next write uses freed memory.
 *   7. The peek message: offset + count is checked after it has wrapped around,
 *      and the message's own length is not checked at all (rmsan reports that).
 *
 * Run it standalone as `ringdev [path [seconds]]` (default /dev/ring; with
 * seconds, the 16 oldest bytes are dropped that often). The fuzz harness builds
 * it with -DRINGDEV_NO_MAIN.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

/* Clients parked in DCMD_RING_WAIT until something is written. */
struct waiter {
    rcvid_t rcvid;
    struct waiter *next;
};
static struct waiter *waiters;

static void wake_waiters(void) {
    static const struct _io_devctl_reply done;
    while (waiters != NULL) {
        struct waiter *w = waiters;
        waiters = w->next;
        MsgReply(w->rcvid, EOK, &done, sizeof done);
        free(w);
    }
}

void ringdev_reset(void) {
    waiters = NULL; /* called while no client has the device open, so nobody is waiting */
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
    if (nbytes > 0) wake_waiters();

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

#ifdef RINGDEV_FIXED
/* Did the client send n bytes of data after the devctl header? msg->i.nbytes is only
 * what the client claims; ctp->size is how much of this message is in the buffer. */
static int sent(resmgr_context_t *ctp, io_devctl_t *msg, size_t n) {
    return sizeof msg->i + n <= ctp->size;
}
#endif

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
#ifdef RINGDEV_FIXED
        if (!sent(ctp, msg, sizeof capacity)) return EINVAL;
#endif
        memcpy(&capacity, data, sizeof capacity); /* bug 4 */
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
        if (nbytes > sizeof tag || !sent(ctp, msg, nbytes)) return EINVAL;
#endif
        memset(tag, 0, sizeof tag);
        memcpy(tag, data, nbytes); /* bug 3 */
        break;
    case DCMD_RING_CLEAR:
        ring.length = 0;
        break;
    case DCMD_RING_WAIT: {
        if (ring.length > 0) break;
        struct waiter *w = malloc(sizeof *w);
        if (w == NULL) return ENOMEM;
        w->rcvid = ctp->rcvid;
        w->next = waiters;
        waiters = w;
        return _RESMGR_NOREPLY; /* answered by the next write, or by io_unblock() */
    }
    default:
        return ENOSYS;
    }

    memset(&msg->o, 0, sizeof msg->o);
    msg->o.nbytes = (uint32_t)reply;
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o + reply);
}

/* The kernel asks for a client to be unblocked: it got a signal or its timeout ran out. */
static int io_unblock(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_unblock_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) return status;
    for (struct waiter **at = &waiters; *at != NULL; at = &(*at)->next) {
        struct waiter *w = *at;
        if (w->rcvid != ctp->rcvid) continue;
#ifdef RINGDEV_FIXED
        *at = w->next;
#endif
        MsgError(w->rcvid, EINTR);
        free(w); /* bug 6 */
        break;
    }
    return _RESMGR_NOREPLY;
}

static int io_msg(resmgr_context_t *ctp, io_msg_t *msg, RESMGR_OCB_T *ocb) {
    (void)ocb;
    struct ring_peek *peek = (struct ring_peek *)msg;
    if (msg->i.mgrid != RING_MGRID || msg->i.subtype != RING_MSG_PEEK) return ENOSYS;
#ifdef RINGDEV_FIXED
    if (sizeof *peek > ctp->size) return EBADMSG;
    if (peek->offset > ring.length || peek->count > ring.length - peek->offset) return EINVAL;
#else
    if (peek->offset + peek->count > ring.length) return EINVAL; /* bug 7 */
#endif
    size_t n = peek->count;
    char *out = malloc(n ? n : 1);
    if (out == NULL) return ENOMEM;
    for (size_t i = 0; i < n; i++) out[i] = ring.data[peek->offset + i];
    MsgReply(ctp->rcvid, (long)n, out, n);
    free(out);
    return _RESMGR_NOREPLY;
}

/* The expiry timer's pulse: drop the oldest bytes; the pulse's value says how many. */
static int on_expire(message_context_t *ctp, int code, unsigned flags, void *handle) {
    (void)code, (void)flags, (void)handle;
    size_t n = (uint32_t)ctp->msg->pulse.value.sival_int;
#ifdef RINGDEV_FIXED
    if (n > ring.length) n = ring.length;
#endif
    memmove(ring.data, ring.data + n, ring.length - n); /* bug 5 */
    ring.length -= (uint32_t)n;
    return 0;
}

int ringdev_attach(dispatch_t *dpp, const char *path, unsigned flags) {
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.read = io_read;
    io_funcs.write = io_write;
    io_funcs.devctl = io_devctl;
    io_funcs.unblock = io_unblock;
    io_funcs.msg = io_msg;
    iofunc_attr_init(&attr, S_IFCHR | 0666, NULL, NULL);
    ringdev_reset();
    int id = resmgr_attach(dpp, NULL, path, _FTYPE_ANY, flags, &connect_funcs, &io_funcs, &attr);
    if (id == -1 || pulse_attach(dpp, 0, RING_PULSE_EXPIRE, on_expire, NULL) == -1) return -1;
    return id;
}

#ifndef RINGDEV_NO_MAIN
int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/dev/ring";
    dispatch_t *dpp = dispatch_create();
    if (dpp == NULL || ringdev_attach(dpp, path, 0) == -1) {
        perror("ringdev");
        return 1;
    }
    if (argc > 2 && atoi(argv[2]) > 0) {
        /* Every so many seconds, a pulse to ourselves that drops the 16 oldest bytes. */
        struct sigevent tick;
        struct itimerspec every = {.it_value.tv_sec = atoi(argv[2]), .it_interval.tv_sec = atoi(argv[2])};
        timer_t timer;
        int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
        SIGEV_PULSE_INIT(&tick, coid, SIGEV_PULSE_PRIO_INHERIT, RING_PULSE_EXPIRE, 16);
        if (coid == -1 || timer_create(CLOCK_MONOTONIC, &tick, &timer) == -1 ||
            timer_settime(timer, 0, &every, NULL) == -1) {
            perror("ringdev: expiry timer");
            return 1;
        }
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
