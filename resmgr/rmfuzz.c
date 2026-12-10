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
 * File descriptor 0 is opened read-write before the first operation.
 * Set RMFUZZ_DEBUG=1 to print each call and its result on stderr.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/dispatch.h>

#include "rmfuzz.h"

#define NFDS 4
#define MAX_LEN 0xffff

static char path[64];
static uint8_t buf[MAX_LEN + 1];
static int debug;

/* Runs call; with RMFUZZ_DEBUG, prints what it did and its result. */
#define TRACE(call, ...)                                                    \
    do {                                                                    \
        errno = 0;                                                          \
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
 * second thread alive at that point, afl-fuzz on QNX lost track of the stopped
 * child and forked a new one for every input.) */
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
        dispatch_handler(ctp);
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

/* Runs in the process AFL++ forks for fuzzing, not in the fork server: the
 * path registration belongs to that process. */
static void start(void) {
    debug = getenv("RMFUZZ_DEBUG") != NULL;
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
    if (rmfuzz_target.reset) rmfuzz_target.reset();
    serve_start();

    int fds[NFDS];
    for (int i = 0; i < NFDS; i++) fds[i] = -1;
    fds[0] = open(path, O_RDWR);
    if (debug) fprintf(stderr, "rmfuzz: open %s = %d (%s)\n", path, fds[0], fds[0] < 0 ? strerror(errno) : "ok");
    static int opened;
    if (fds[0] >= 0) opened = 1;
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
        size_t len;
        int dcmd;
        switch (op & 7) {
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
        }
    }
    for (int i = 0; i < NFDS; i++)
        if (fds[i] >= 0) close(fds[i]);
    serve_stop();
    return 0;
}
