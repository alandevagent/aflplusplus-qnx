/*
 * Harness for QNX's open-source epoll service (github.com/qnx-ports/epoll, Apache-2.0).
 *
 * The service is a resource manager that runs as a thread inside the client process: the
 * first epoll_create() starts it on a private channel, and epoll_ctl() and epoll_wait()
 * are _IO_MSG messages to it. This harness links the service's own unmodified sources
 * (epoll.c, epoll-mgr.c) with rmsan (resmgr/rmsan.h) and drives it the way a program
 * would, plus raw _IO_MSG messages of any length that libc's calls never send.
 *
 * Input: a sequence of operations. The low 4 bits of the first byte pick the operation;
 * the bytes it needs follow. Missing bytes read as 0.
 *   0 create    [flags]                     epoll_create1(), up to 2 at a time
 *   1 ctl       [ep][op][fd][events:4]      epoll_ctl() with an event
 *   2 ctl-null  [ep][op][fd]                epoll_ctl() with no event
 *   3 wait      [ep][max][timeout]          epoll_wait(), max 0..32, timeout 0/1/5/20 ms
 *   4 write     [pipe]                      one byte into a pipe
 *   5 read      [pipe]                      read what is there
 *   6 close     [fd]                        close one of the fds below
 *   7 raw       [ep][len][subtype][body:n]  an _IO_MSG of len bytes (header + body)
 *   8 poll      [ep][events]                poll() on the epoll fd (its notify handler)
 *   9 dup       [ep]                        dup() the epoll fd (closed at the end)
 *  10 close-ep  [ep]                        close an epoll fd
 * fd is one of: two pipes' read and write ends, -1, or a number that is not open. Epoll
 * fds are not put in another epoll's interest list, a case the service's source documents
 * as unsupported.
 *
 * Every call that can block gives up after 10 ms (TimerTimeout), so a parked wait ends with
 * an unblock request, which runs the service's unblock handler.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include "sys/epoll.h"

#define TIMEOUT_NS (10 * 1000000ULL)
#define MAX_EVENTS 32
#define NEPOLL 2
#define NDUPS 4

static const uint8_t *in;
static size_t left;

static uint8_t byte(void) {
    if (left == 0) return 0;
    left--;
    return *in++;
}

static uint32_t word(void) {
    uint32_t v = byte();
    v |= (uint32_t)byte() << 8;
    v |= (uint32_t)byte() << 16;
    return v | (uint32_t)byte() << 24;
}

static void bounded(void) {
    uint64_t ns = TIMEOUT_NS;
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &ns, NULL);
}

static int closefd(int fd) {
    if (fd < 0) return 0;
    bounded();
    return close(fd);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    int ep[NEPOLL] = {-1, -1}, dups[NDUPS] = {-1, -1, -1, -1}, ndups = 0;
    int pipes[2][2] = {{-1, -1}, {-1, -1}};
    struct epoll_event events[MAX_EVENTS];

    in = data;
    left = size;
    for (int i = 0; i < 2; i++) {
        if (pipe(pipes[i]) == 0) {
            fcntl(pipes[i][0], F_SETFL, O_NONBLOCK);
            fcntl(pipes[i][1], F_SETFL, O_NONBLOCK);
        }
    }
    /* the fds an operation can name; 1000 is not open */
    int *fds[] = {&pipes[0][0], &pipes[0][1], &pipes[1][0], &pipes[1][1]};
    int none = -1, unopened = 1000;

    while (left > 0) {
        uint8_t op = byte() & 0x0f;
        if (op == 0) {
            int flags = (byte() & 1) ? EPOLL_CLOEXEC : 0;
            for (int i = 0; i < NEPOLL; i++) {
                if (ep[i] < 0) {
                    ep[i] = epoll_create1(flags);
                    break;
                }
            }
            continue;
        }
        int *e = &ep[byte() % NEPOLL];
        switch (op) {
        case 1:
        case 2: {
            int ctl = byte(), which = byte() % 6;
            int fd = which < 4 ? *fds[which] : which == 4 ? none : unopened;
            struct epoll_event ev = {.events = op == 1 ? word() : 0};
            ev.data.u64 = (uint64_t)which << 32 | (uint32_t)fd;
            epoll_ctl(*e, ctl % 4 ? ctl % 4 : ctl, fd, op == 1 ? &ev : NULL);
            break;
        }
        case 3: {
            int max = byte() % (MAX_EVENTS + 1);
            static const int timeouts[] = {0, 1, 5, 20};
            int timeout = timeouts[byte() % 4];
            bounded();
            epoll_wait(*e, events, max, timeout);
            break;
        }
        case 4: {
            int *p = pipes[byte() % 2];
            if (p[1] >= 0) (void)!write(p[1], "x", 1);
            break;
        }
        case 5: {
            char buf[16];
            int *p = pipes[byte() % 2];
            if (p[0] >= 0) (void)!read(p[0], buf, sizeof buf);
            break;
        }
        case 6: {
            /* reuses the byte that picked e, as the index of a pipe end */
            int *fd = fds[(e - ep) * 2 + (byte() & 1)];
            closefd(*fd);
            *fd = -1;
            break;
        }
        case 7: {
            union {
                struct _io_msg hdr;
                uint8_t bytes[64];
            } msg;
            size_t len = byte(), subtype = byte(), n = sizeof msg.hdr;
            memset(&msg, 0, sizeof msg);
            msg.hdr.type = _IO_MSG;
            msg.hdr.combine_len = (uint16_t)len;
            msg.hdr.mgrid = _IOMGR_PRIVATE_BASE;
            msg.hdr.subtype = (uint16_t)(subtype % 4 ? subtype % 4 : subtype);
            while (n < sizeof msg && n < len && left > 0) msg.bytes[n++] = byte();
            if (len > sizeof msg) len = sizeof msg;
            bounded();
            MsgSend(*e, &msg, len, events, sizeof events);
            break;
        }
        case 8: {
            struct pollfd p = {.fd = *e, .events = (short)byte()};
            bounded();
            poll(&p, 1, 0);
            break;
        }
        case 9:
            if (*e >= 0 && ndups < NDUPS) dups[ndups++] = dup(*e);
            break;
        case 10:
            closefd(*e);
            *e = -1;
            break;
        }
    }

    for (int i = 0; i < ndups; i++) closefd(dups[i]);
    for (int i = 0; i < NEPOLL; i++) closefd(ep[i]);
    for (int i = 0; i < 2; i++) {
        closefd(pipes[i][0]);
        closefd(pipes[i][1]);
    }
    return 0;
}
