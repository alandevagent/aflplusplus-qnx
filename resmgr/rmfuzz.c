/*
 * rmfuzz: fuzz a QNX resource manager with AFL++, in one process. See rmfuzz.h.
 *
 * Input format: a sequence of operations. Each starts with one byte:
 *   bits 0-2  operation (below)
 *   bits 4-5  which of 4 file descriptors it uses
 *   bit 6     open: read-only instead of read-write; lseek: SEEK_CUR instead of SEEK_SET
 * Lengths and numbers that follow are little-endian; data is taken from the input
 * and zero-filled when the input ends early.
 *   0 open                   1 close
 *   2 write  len:u16 data    3 read   len:u16
 *   4 devctl index:u8 len:u16 data   (command from rmfuzz_target.dcmds)
 *   5 devctl dcmd:u32 len:u16 data   (any command number)
 *   6 lseek  offset:i16      7 devctl index:u8, no data
 * With bit 3 set, the operation is one that libc's calls never produce (format 2; inputs
 * made for format 1 mean what they did):
 *    8 write   claim:u16 xtype:u8 len:u16 data    an _IO_WRITE whose header says claim bytes
 *                                                 follow, with len bytes sent
 *                                                 (bit 7: _IO_WRITE64; bit 6 too: nbytes_hi = 1)
 *    9 devctl  index:u8 claim:u16 len:u16 data    the same for _IO_DEVCTL
 *   10 devctl  dcmd:u32 claim:u16 len:u16 data
 *   11 message mgrid:u16 subtype:u16 len:u16 data an _IO_MSG
 *   12 flags                                      sets O_NONBLOCK (bit 6: clears it)
 *   13 notify  action:u8 conditions:u8            ionotify()
 *   14 pulse   index:u8 value:u32                 a pulse with one of the codes the driver
 *                                                 attached with pulse_attach()
 *   15 pwrite  offset:u16 len:u16 data            (bit 6: pread offset:u16 len:u16)
 * File descriptor 0 is opened read-write before the first operation.
 * Set RMFUZZ_DEBUG=1 to print each call and its result on stderr.
 *
 * Every call gives up after 10 ms (TimerTimeout). A driver that parks its clients, as a
 * blocking read does, can be fuzzed that way, and its unblock handler runs. A driver that
 * does not answer the unblock request shows up as a hang.
 *
 * Built with ASan, every message is handled under rmsan (rmsan.h): a handler that reads
 * more of its message than the client sent is reported. Operations 8 to 10 are how the
 * fuzzer gets there.
 *
 * Replay from outside: with RMFUZZ_REPLAY=<path> the same program is only a client. It
 * sends an input's operations to a resource manager that was started in the normal way and
 * is registered at <path>, as whatever user runs it. That answers who can reach a finding:
 * in the fuzzing process the client is root, so every permission check passes. Pulses
 * (operation 14) are sent with MsgSendPulse() on the client's open file, with the codes in
 * RMFUZZ_PULSE_CODES (comma-separated, in the order the driver attached them; without it
 * they are left out). On our target this worked for root and failed with EPERM for an
 * ordinary user. RMFUZZ_LIST_PULSES=1 in a fuzzing run prints the codes the driver attached.
 * It ends with status 77 if <path> cannot be opened.
 *
 * Link with the flags in rmsan.ldflags and -Wl,--wrap=pulse_attach.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>

#include "rmfuzz.h"
#include "rmsan.h"

#define NFDS 4
#define MAX_LEN 0xffff
#define MAX_PULSES 32
#define CALL_TIMEOUT_NS (10 * 1000000ULL)
#define REPLAY_TIMEOUT_NS (100 * 1000000ULL) /* the driver is another process then */
#define REPLAY_NO_OPEN 77

static char path[256];
static uint8_t buf[MAX_LEN + 1], reply[4096];
static int debug;
static int external; /* RMFUZZ_REPLAY: the driver is another process */
static int skipped_pulses, refused_pulses;
static int pulse_fd = -1; /* replay: a connection for pulses when the input opened none */

static int pulses[MAX_PULSES]; /* the pulse codes the driver attached */
static size_t npulses;
static int side = -1; /* a connection to the driver's channel, for sending it pulses */
static int sync_code; /* our own pulse: its handler says that all earlier ones are handled */
static sem_t synced;

/* The next call that waits for the driver gives up after CALL_TIMEOUT_NS. */
static void arm_timeout(void) {
    uint64_t ns = external ? REPLAY_TIMEOUT_NS : CALL_TIMEOUT_NS;
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &ns, NULL);
}

/* Runs call; with RMFUZZ_DEBUG, prints what it did and its result. */
#define TRACE(call, ...)                                                    \
    do {                                                                    \
        errno = 0;                                                          \
        arm_timeout();                                                      \
        long rc_ = (long)(call);                                            \
        if (debug) {                                                        \
            fprintf(stderr, "rmfuzz: " __VA_ARGS__);                        \
            fprintf(stderr, " = %ld (%s)\n", rc_, rc_ < 0 ? strerror(errno) : "ok"); \
        }                                                                   \
    } while (0)
#define STEP(what) \
    if (debug) fprintf(stderr, "rmfuzz: %s\n", what)

static dispatch_context_t *ctp;
static pthread_t server;
static pthread_attr_t server_attr;

/* The dispatch thread. It runs only while an input is being processed and is
 * cancelled in dispatch_block() between inputs, so the process is
 * single-threaded when AFL++'s persistent loop stops it with SIGSTOP. (With a
 * second thread alive at that point, persistent mode did not work in our setup:
 * a new process was forked for every input.) */
static void *serve(void *arg) {
    (void)arg;
    for (;;) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (got == NULL) {
            if (errno == EINTR) continue;
            perror("rmfuzz: dispatch_block");
            abort();
        }
        ctp = got;
        int old;
        pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old);
        rmsan_enter(&ctp->resmgr_context);
        dispatch_handler(ctp);
        rmsan_leave();
        pthread_setcancelstate(old, NULL);
    }
    return NULL;
}

static void serve_start(void) {
    if (pthread_create(&server, &server_attr, serve, NULL) != 0) {
        perror("rmfuzz: starting the dispatch thread");
        abort();
    }
}

static void serve_stop(void) {
    pthread_cancel(server);
    pthread_join(server, NULL);
}

/* The driver's pulse_attach() calls come here (-Wl,--wrap=pulse_attach), so the fuzzer
 * knows which pulse codes it handles. */
typedef int pulse_func(message_context_t *ctp, int code, unsigned flags, void *handle);
int __real_pulse_attach(dispatch_t *dpp, int flags, int code, pulse_func *func, void *handle);
int __wrap_pulse_attach(dispatch_t *dpp, int flags, int code, pulse_func *func, void *handle) {
    int got = __real_pulse_attach(dpp, flags, code, func, handle);
    if (got != -1 && npulses < MAX_PULSES) pulses[npulses++] = got;
    return got;
}

static int on_sync(message_context_t *c, int code, unsigned flags, void *handle) {
    (void)c, (void)code, (void)flags, (void)handle;
    sem_post(&synced);
    return 0;
}

/* Waits until the dispatch thread has handled the pulses sent so far: ours is queued
 * behind them. Without this a pulse could be handled during a later input. */
static void drain(void) {
    if (side == -1 || MsgSendPulse(side, -1, sync_code, 0) == -1) return;
    while (sem_wait(&synced) == -1 && errno == EINTR) continue;
}

/* Sends a message built here instead of by libc: a header, then len bytes of buf. */
static long send_raw(int fd, const void *header, size_t header_len, size_t len) {
    iov_t out[2], in[1];
    SETIOV(&out[0], (void *)header, header_len);
    SETIOV(&out[1], buf, len);
    SETIOV(&in[0], reply, sizeof reply);
    return MsgSendv(fd, out, 2, in, 1);
}

static int set_nonblock(int fd, int on) {
    int flags = fcntl(fd, F_GETFL);
    if (flags == -1) return -1;
    arm_timeout();
    return fcntl(fd, F_SETFL, on ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}

/* Runs in the process AFL++ forks for fuzzing, not in the fork server: the
 * path registration belongs to that process. */
static void start(void) {
    debug = getenv("RMFUZZ_DEBUG") != NULL;
    const char *replay = getenv("RMFUZZ_REPLAY");
    if (replay != NULL && replay[0] != '\0') {
        external = 1;
        snprintf(path, sizeof path, "%s", replay);
        const char *codes = getenv("RMFUZZ_PULSE_CODES");
        for (char *end; codes != NULL && *codes != '\0' && npulses < MAX_PULSES; codes = end + (*end == ',')) {
            long code = strtol(codes, &end, 10);
            if (end == codes) break;
            pulses[npulses++] = (int)code;
        }
        return;
    }
    STEP("dispatch_create");
    dispatch_t *dpp = dispatch_create();
    if (dpp == NULL) {
        perror("rmfuzz: dispatch_create");
        abort();
    }
    snprintf(path, sizeof path, "/dev/rmfuzz.%d", (int)getpid());
    STEP("attach");
    if (rmfuzz_target.attach(dpp, path, _RESMGR_FLAG_SELF) == -1) {
        perror("rmfuzz: attach (are you root?)");
        abort();
    }
    /* Before dispatch_context_alloc(), which sizes the context for what is attached. */
    sem_init(&synced, 0, 0);
    sync_code = __real_pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_sync, NULL);
    if (sync_code != -1) side = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (debug)
        fprintf(stderr, "rmfuzz: the driver attached %zu pulse code(s); ours is %d, sent on connection %d\n",
                npulses, sync_code, side);
    if (getenv("RMFUZZ_LIST_PULSES") != NULL) {
        fprintf(stderr, "rmfuzz: pulse codes:");
        for (size_t i = 0; i < npulses; i++) fprintf(stderr, "%s%d", i ? "," : " ", pulses[i]);
        fprintf(stderr, "\n");
    }
    STEP("dispatch_context_alloc");
    ctp = dispatch_context_alloc(dpp);
    if (ctp == NULL) {
        perror("rmfuzz: dispatch_context_alloc");
        abort();
    }
    /* A bigger stack than QNX's default: ASan's frames are larger, and it reports
     * errors on the same stack. */
    pthread_attr_init(&server_attr);
    pthread_attr_setstacksize(&server_attr, 1 << 20);
}

struct reader {
    const uint8_t *p, *end;
};

static unsigned take(struct reader *r, int bytes) {
    unsigned v = 0;
    for (int i = 0; i < bytes; i++) v |= (unsigned)(r->p < r->end ? *r->p++ : 0) << (8 * i);
    return v;
}

/* len bytes of data into buf, zero-filled past the end of the input */
static size_t take_data(struct reader *r, size_t len) {
    size_t have = (size_t)(r->end - r->p);
    if (have > len) have = len;
    memcpy(buf, r->p, have);
    memset(buf + have, 0, len - have);
    r->p += have;
    return len;
}

static int pick_dcmd(unsigned index) {
    if (rmfuzz_target.ndcmds == 0) return (int)index;
    return rmfuzz_target.dcmds[index % rmfuzz_target.ndcmds];
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static int started;
    if (!started) {
        start();
        started = 1;
    }
    if (!external) {
        if (rmfuzz_target.reset) rmfuzz_target.reset();
        serve_start();
    }

    int fds[NFDS];
    for (int i = 0; i < NFDS; i++) fds[i] = -1;
    fds[0] = open(path, O_RDWR);
    if (debug) fprintf(stderr, "rmfuzz: open %s = %d (%s)\n", path, fds[0], fds[0] < 0 ? strerror(errno) : "ok");
    static int opened;
    if (fds[0] >= 0) opened = 1;
    if (external && fds[0] < 0) {
        fprintf(stderr, "rmfuzz: replay: cannot open %s: %s\n", path, strerror(errno));
        _exit(REPLAY_NO_OPEN);
    }
    if (!opened) {
        /* Every input would test nothing; stop at the first one instead. */
        fprintf(stderr, "rmfuzz: cannot open %s: %s (does attach pass flags to resmgr_attach?)\n",
                path, strerror(errno));
        abort();
    }

    struct reader r = {data, data + size};
    while (r.p < r.end) {
        unsigned op = *r.p++;
        int *fd = &fds[(op >> 4) & 3];
        size_t len, claim;
        int dcmd;
        switch (op & 15) {
        case 0:
            if (*fd < 0) TRACE(*fd = open(path, (op & 0x40) ? O_RDONLY : O_RDWR), "open");
            break;
        case 1:
            if (*fd >= 0) close(*fd);
            *fd = -1;
            break;
        case 2:
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0) TRACE(write(*fd, buf, len), "write %zu", len);
            break;
        case 3:
            len = take(&r, 2);
            if (*fd >= 0) TRACE(read(*fd, buf, len), "read %zu", len);
            break;
        case 4:
            dcmd = pick_dcmd(take(&r, 1));
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0) TRACE(devctl(*fd, dcmd, buf, len, NULL), "devctl %#x %zu bytes", (unsigned)dcmd, len);
            break;
        case 5:
            dcmd = (int)take(&r, 4);
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0) TRACE(devctl(*fd, dcmd, buf, len, NULL), "devctl %#x %zu bytes", (unsigned)dcmd, len);
            break;
        case 6:
            if (*fd >= 0) TRACE(lseek(*fd, (int16_t)take(&r, 2), (op & 0x40) ? SEEK_CUR : SEEK_SET), "lseek");
            break;
        case 7:
            dcmd = pick_dcmd(take(&r, 1));
            if (*fd >= 0) TRACE(devctl(*fd, dcmd, NULL, 0, NULL), "devctl %#x", (unsigned)dcmd);
            break;
        case 8: {
            struct _io_write64 h = {.type = (op & 0x80) ? _IO_WRITE64 : _IO_WRITE, .combine_len = sizeof h};
            h.nbytes = take(&r, 2);
            h.xtype = take(&r, 1);
            h.nbytes_hi = (op & 0xc0) == 0xc0;
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0)
                TRACE(send_raw(*fd, &h, sizeof h, len), "raw write: header says %u, sent %zu, xtype %u%s",
                      h.nbytes, len, h.xtype, (op & 0x80) ? ", 64-bit" : "");
            break;
        }
        case 9:
        case 10: {
            struct _io_devctl h = {.type = _IO_DEVCTL, .combine_len = sizeof h};
            h.dcmd = (op & 15) == 9 ? pick_dcmd(take(&r, 1)) : (int)take(&r, 4);
            h.nbytes = claim = take(&r, 2);
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0)
                TRACE(send_raw(*fd, &h, sizeof h, len), "raw devctl %#x: header says %zu, sent %zu",
                      (unsigned)h.dcmd, claim, len);
            break;
        }
        case 11: {
            struct _io_msg h = {.type = _IO_MSG, .combine_len = sizeof h};
            h.mgrid = (uint16_t)take(&r, 2);
            h.subtype = (uint16_t)take(&r, 2);
            len = take_data(&r, take(&r, 2));
            if (*fd >= 0)
                TRACE(send_raw(*fd, &h, sizeof h, len), "_IO_MSG mgrid %#x subtype %u, %zu bytes", h.mgrid,
                      h.subtype, len);
            break;
        }
        case 12:
            if (*fd >= 0) TRACE(set_nonblock(*fd, !(op & 0x40)), "O_NONBLOCK %s", (op & 0x40) ? "off" : "on");
            break;
        case 13: {
            int action = (int)take(&r, 1) & _NOTIFY_ACTION_MASK;
            int conditions = (int)(take(&r, 1) << 28);
            struct sigevent none;
            SIGEV_NONE_INIT(&none);
            if (*fd >= 0) TRACE(ionotify(*fd, action, conditions, &none), "ionotify %d %#x", action, (unsigned)conditions);
            break;
        }
        case 14: {
            unsigned index = take(&r, 1);
            long value = (long)take(&r, 4);
            if (external) {
                /* From outside: on the client's own connection, as whatever user runs it. */
                int via = *fd;
                if (via < 0 && npulses > 0) {
                    if (pulse_fd < 0) pulse_fd = open(path, O_RDONLY);
                    via = pulse_fd;
                }
                if (npulses == 0 || via < 0) {
                    skipped_pulses++;
                } else if (MsgSendPulse(via, -1, pulses[index % npulses], (int)value) == -1) {
                    if (errno == EPERM) refused_pulses++;
                    else skipped_pulses++;
                } else {
                    usleep(20000); /* nothing tells us when the driver has handled it */
                }
            } else if (npulses > 0 && side != -1) {
                TRACE(MsgSendPulse(side, -1, pulses[index % npulses], value), "pulse %d value %ld",
                      pulses[index % npulses], value);
                drain();
            }
            break;
        }
        case 15: {
            off_t offset = (off_t)take(&r, 2);
            if (op & 0x40) {
                len = take(&r, 2);
                if (*fd >= 0) TRACE(pread(*fd, buf, len, offset), "pread %zu at %ld", len, (long)offset);
            } else {
                len = take_data(&r, take(&r, 2));
                if (*fd >= 0) TRACE(pwrite(*fd, buf, len, offset), "pwrite %zu at %ld", len, (long)offset);
            }
            break;
        }
        }
    }
    for (int i = 0; i < NFDS; i++)
        if (fds[i] >= 0) close(fds[i]);
    if (external) {
        if (pulse_fd >= 0) close(pulse_fd);
        fprintf(stderr, "rmfuzz: replay: sent to %s as uid %d, %d pulse(s) left out, %d refused\n", path,
                (int)geteuid(), skipped_pulses, refused_pulses);
        return 0;
    }
    drain();
    serve_stop();
    return 0;
}
