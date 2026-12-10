/* rmsan: a message-bounds check for QNX resource managers. See rmsan.h. */
#include "rmsan.h"

#include <sys/neutrino.h>

#ifdef __SANITIZE_ADDRESS__

#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sanitizer/asan_interface.h>
#include <sanitizer/common_interface_defs.h>

/* The part of this thread's receive buffer that the client did not send. */
static __thread struct {
    char *msg, *beg, *end;
} tail;
static __thread int allowed;      /* the report being printed is one we allow */
static __thread int found;        /* the report being printed is ours */
static __thread int allowed_last; /* the last report was one we allowed */
static int keep_going, debug;
/* Where ASan's reports go while a handler runs (-1: left alone): a private temporary file,
 * emptied after each report. If ASan dies in the middle of a report (its own CHECK failed),
 * after_report() is never called, and on_death() prints what the file holds. */
static int null_fd = -1;
static int handling;     /* threads inside a handler */
static const char *log_file; /* RMSAN_LOG: reports go to this file, not to stderr */
static unsigned long reads;

/* Reports must not end the program by themselves: writes into the buffer are allowed, and
 * not every one of them is caught before ASan reports it (see "Writes" below).
 * after_report() ends the program instead. afl-fuzz sets halt_on_error=1 unless it is given
 * ASAN_OPTIONS, and the environment wins over this function: run it with
 * ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=0:halt_on_error=0 */
/* (suppress_equal_pcs=0: otherwise ASan passes over a second error at the same place in
 * silence, the write is not seen here, and what it wrote stays marked as not received.) */
const char *__asan_default_options(void) { return "halt_on_error=0:suppress_equal_pcs=0"; }

/* With RMSAN_LOG the file is opened for each piece of text: resource managers often run as
 * daemons that have closed stderr and every other descriptor they did not open. */
static void say(const char *text) {
    int fd = STDERR_FILENO;
    if (log_file != NULL) {
        fd = open(log_file, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (fd < 0) return;
    }
    if (write(fd, text, strlen(text)) < 0) { /* nowhere to say so */ }
    if (log_file != NULL) close(fd);
}

static void die(void) {
    const char *opts = getenv("ASAN_OPTIONS");
    const char *code = opts ? strstr(opts, "exitcode=") : NULL;
    if (opts && strstr(opts, "abort_on_error=1")) abort();
    _exit(code ? atoi(code + 9) : 1);
}

/* Is pc in the program itself (where the resource manager's code is), not in a library? */
static int in_program(const void *pc) {
    Dl_info a, b;
    return dladdr(pc, &a) && dladdr((void *)&rmsan_enter, &b) && a.dli_fbase == b.dli_fbase;
}

/* Was the access made by the program, directly or through a function ASan intercepts
 * (memcpy, strlen, ...)? For those the report's frame is the interceptor's, and the word
 * above its frame pointer is its return address. */
static int by_program(void) {
    if (in_program(__asan_get_report_pc())) return 1;
    void **frame = __asan_get_report_bp();
    return frame != NULL && in_program(frame[1]);
}

/* Called by ASan when it has found an error, before it prints the report. */
void __asan_on_error(void) {
    char *addr = __asan_get_report_address();
    size_t asked = __asan_get_report_access_size();
    char *last = addr + (asked ? asked : 1); /* one past the access */
    allowed_last = 0;
    /* Ours if the access overlaps the bytes not received. It may start inside the message:
     * a 4-byte read at offset 8 of a 10-byte message is reported at offset 8. */
    if (tail.beg == NULL || last <= tail.beg || addr >= tail.end) { /* not ours */
        if (debug) {
            char line[160];
            snprintf(line, sizeof line, "rmsan: not ours: addr %p tail msg %p beg %p end %p\n", (void *)addr,
                     (void *)tail.msg, (void *)tail.beg, (void *)tail.end);
            say(line);
        }
        return;
    }
    char *from = addr > tail.beg ? addr : tail.beg, *to = last < tail.end ? last : tail.end;
    size_t size = (size_t)(to - from); /* the part of the access in the poisoned tail */

    if (__asan_get_report_access_type() == 1 || !by_program()) {
        /* A write (a reply being built), or a library reading its own way: allow it. */
        __asan_unpoison_memory_region(from, size);
        allowed = 1;
        return;
    }

    found = 1;
    __atomic_add_fetch(&reads, 1, __ATOMIC_RELAXED);
    char line[200];
    snprintf(line, sizeof line,
             "rmsan: read of %zu byte(s) at offset %zu of a message of which the client sent "
             "only %zu byte(s)\n",
             asked, (size_t)(addr - tail.msg), (size_t)(tail.beg - tail.msg));
    say(line);
    if (keep_going) __asan_unpoison_memory_region(from, size);
}

/* Called by ASan after it has written a report. A report cannot be cancelled, so while
 * handlers run ASan writes to /dev/null and the reports that count are printed here. */
static void empty_held(void) {
    if (null_fd >= 0 && ftruncate(null_fd, 0) == 0) lseek(null_fd, 0, SEEK_SET);
}

static void after_report(const char *report) {
    empty_held();
    if (allowed) {
        allowed = 0;
        allowed_last = 1;
        return;
    }
    if (log_file != NULL || (null_fd >= 0 && __atomic_load_n(&handling, __ATOMIC_RELAXED) > 0))
        say(report);
    if (found && keep_going) {
        found = 0;
        return;
    }
    die(); /* our read, or any other error ASan found */
}

/* If ASan ends the program right after a report we allowed, it was not allowed to carry on,
 * and the report that explains the exit went to nowhere. */
static void on_death(void) {
    char text[4096];
    ssize_t n;
    if (null_fd >= 0 && lseek(null_fd, 0, SEEK_SET) == 0)
        while ((n = read(null_fd, text, sizeof text - 1)) > 0) {
            text[n] = '\0';
            say(text);
        }
    if (allowed_last)
        say("rmsan: the program ended on a write into its receive buffer, which is not an error. "
            "Compile the resource manager with -fsanitize-recover=address and run it with "
            "halt_on_error=0 in ASAN_OPTIONS\n");
}

__attribute__((constructor)) static void rmsan_init(void) {
    keep_going = getenv("RMSAN_KEEP_GOING") != NULL;
    debug = getenv("RMSAN_DEBUG") != NULL;
    /* With ASAN_OPTIONS=log_path=... the reports go to that file, allowed ones included. */
    const char *log = __sanitizer_get_report_path();
    if (log == NULL || *log == '\0') {
        char held[] = "/tmp/rmsan.XXXXXX";
        null_fd = mkstemp(held);
        if (null_fd >= 0) unlink(held);
        else null_fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
        /* A high number: if the program closes descriptors it does not know, this one is
         * not handed out again for a file of its own. */
        int high = fcntl(null_fd, F_DUPFD, 200);
        if (high >= 0) {
            close(null_fd);
            null_fd = high;
            fcntl(null_fd, F_SETFD, FD_CLOEXEC);
        }
        log_file = getenv("RMSAN_LOG");
        if (log_file != NULL && *log_file == '\0') log_file = NULL;
        /* With a log file, every report is printed by after_report(). */
        if (log_file != NULL && null_fd >= 0) __sanitizer_set_report_fd((void *)(intptr_t)null_fd);
    }
    __asan_set_error_report_callback(after_report);
    __sanitizer_set_death_callback(on_death);
}

void rmsan_enter(resmgr_context_t *ctp) {
    char *msg = (char *)ctp->msg;
    size_t max = ctp->msg_max_size, got;
    if (ctp->rcvid == 0)
        got = sizeof(struct _pulse); /* a pulse: info is not filled in */
    else
        got = ctp->info.msglen > 0 ? (size_t)ctp->info.msglen : 0;
    if (debug) {
        char line[160];
        snprintf(line, sizeof line, "rmsan: rcvid %lld type %#x msglen %lld size %zu offset %zu max %zu msg %p\n",
                 (long long)ctp->rcvid, ctp->msg ? ctp->msg->type : 0u, (long long)ctp->info.msglen,
                 ctp->size, ctp->offset, max, (void *)ctp->msg);
        say(line);
    }
    if (msg == NULL || got >= max) return;
    tail.msg = msg;
    tail.beg = msg + got;
    tail.end = msg + max;
    allowed_last = 0;
    if (null_fd >= 0 && __atomic_fetch_add(&handling, 1, __ATOMIC_RELAXED) == 0 && log_file == NULL)
        __sanitizer_set_report_fd((void *)(intptr_t)null_fd);
    __asan_poison_memory_region(tail.beg, max - got);
}

void rmsan_leave(void) {
    if (debug) say(tail.beg ? "rmsan: leave\n" : "rmsan: leave (nothing poisoned)\n");
    if (tail.beg == NULL) return;
    __asan_unpoison_memory_region(tail.beg, (size_t)(tail.end - tail.beg));
    if (null_fd >= 0 && __atomic_sub_fetch(&handling, 1, __ATOMIC_RELAXED) == 0 && log_file == NULL)
        __sanitizer_set_report_fd((void *)(intptr_t)STDERR_FILENO);
    tail.msg = tail.beg = tail.end = NULL;
    allowed_last = 0;
}

unsigned long rmsan_reads(void) { return __atomic_load_n(&reads, __ATOMIC_RELAXED); }

/* Writes. A handler may write anywhere in its receive buffer, and what it wrote it may read.
 * The usual ways of writing are caught here, before ASan sees them: a store the compiler
 * checks (it calls __asan_report_store*, which the linker flags send here first), and
 * memcpy(), memmove() and memset(). Any other write (sprintf() into the buffer, say) is
 * reported by ASan and allowed in __asan_on_error(). */
static int written(const void *at, size_t n) {
    const char *p = at;
    if (tail.beg == NULL || n == 0 || p < tail.msg || p + n > tail.end || p + n <= tail.beg) return 0;
    const char *from = p > tail.beg ? p : tail.beg;
    __asan_unpoison_memory_region(from, (size_t)(p + n - from));
    return 1;
}

#define STORE1(name, n)                                                              \
    void __real___asan_report_##name(uintptr_t addr);                                \
    void __wrap___asan_report_##name(uintptr_t addr) {                               \
        if (!written((void *)addr, n)) __real___asan_report_##name(addr);            \
    }
STORE1(store1_noabort, 1)
STORE1(store2_noabort, 2)
STORE1(store4_noabort, 4)
STORE1(store8_noabort, 8)
STORE1(store16_noabort, 16)
void __real___asan_report_store_n_noabort(uintptr_t addr, uintptr_t size);
void __wrap___asan_report_store_n_noabort(uintptr_t addr, uintptr_t size) {
    if (!written((void *)addr, size)) __real___asan_report_store_n_noabort(addr, size);
}

/* What a handler fetches from the client into its receive buffer is received data. */
static void fetched(const void *into, ssize_t n) {
    const char *p = into;
    if (n <= 0 || tail.beg == NULL || p + n <= tail.beg || p >= tail.end) return;
    const char *from = p > tail.beg ? p : tail.beg;
    const char *to = p + n < tail.end ? p + n : tail.end;
    __asan_unpoison_memory_region(from, (size_t)(to - from));
}

static void fetchedv(const struct iovec *iov, size_t parts, ssize_t n) {
    for (size_t i = 0; i < parts && n > 0; i++) {
        ssize_t part = (ssize_t)iov[i].iov_len < n ? (ssize_t)iov[i].iov_len : n;
        fetched(iov[i].iov_base, part);
        n -= part;
    }
}

/* resmgr_msg_again() makes the library read a parked client's message into this thread's
 * buffer again and run its handler: from here on the buffer holds that message, so the
 * bytes that count as sent are that client's. Found by running a real driver that parks
 * its blocked readers this way; before, its own tests raised a false report. */
static void refilled(resmgr_context_t *ctp, rcvid_t rcvid) {
    if (tail.beg == NULL || (char *)ctp->msg != tail.msg) return;
    struct _msg_info info;
    size_t max = (size_t)(tail.end - tail.msg), got = max; /* not known: check nothing */
    int known = MsgInfo(rcvid, &info) != -1;
    if (known && info.srcmsglen >= 0 && (size_t)info.srcmsglen < max) got = (size_t)info.srcmsglen;
    if (debug) {
        char line[120];
        snprintf(line, sizeof line, "rmsan: msg_again rcvid %lld known %d srcmsglen %lld msglen %lld\n",
                 (long long)rcvid, known, known ? (long long)info.srcmsglen : -1LL,
                 known ? (long long)info.msglen : -1LL);
        say(line);
    }
    __asan_unpoison_memory_region(tail.beg, (size_t)(tail.end - tail.beg));
    tail.beg = tail.msg + got;
    __asan_poison_memory_region(tail.beg, (size_t)(tail.end - tail.beg));
}

#else /* no AddressSanitizer: nothing to check with */

void rmsan_enter(resmgr_context_t *ctp) { (void)ctp; }
void rmsan_leave(void) {}
unsigned long rmsan_reads(void) { return 0; }
#define fetched(into, n) ((void)0)
#define fetchedv(iov, parts, n) ((void)0)
#define written(at, n) ((void)0)
#define refilled(ctp, rcvid) ((void)0)

#endif

/* Linked with -Wl,--wrap=... (rmsan.ldflags), the resource manager's calls land here. */
#include <sys/types.h>
#define WRAP(ret, name, params, args, after)        \
    ret __real_##name params;                       \
    ret __wrap_##name params {                      \
        ret n = __real_##name args;                 \
        after;                                      \
        return n;                                   \
    }

WRAP(ssize_t, MsgRead, (rcvid_t rcvid, void *msg, size_t bytes, size_t offset),
     (rcvid, msg, bytes, offset), fetched(msg, n))
WRAP(ssize_t, MsgRead_r, (rcvid_t rcvid, void *msg, size_t bytes, size_t offset),
     (rcvid, msg, bytes, offset), fetched(msg, n))
WRAP(ssize_t, MsgReadv, (rcvid_t rcvid, const struct iovec *iov, size_t parts, size_t offset),
     (rcvid, iov, parts, offset), fetchedv(iov, parts, n))
WRAP(ssize_t, MsgReadv_r, (rcvid_t rcvid, const struct iovec *iov, size_t parts, size_t offset),
     (rcvid, iov, parts, offset), fetchedv(iov, parts, n))
WRAP(ssize_t, resmgr_msgread, (resmgr_context_t *ctp, void *msg, size_t size, size_t offset),
     (ctp, msg, size, offset), fetched(msg, n))
WRAP(ssize_t, resmgr_msgreadv, (resmgr_context_t *ctp, struct iovec *iov, int parts, size_t offset),
     (ctp, iov, parts, offset), fetchedv(iov, (size_t)parts, n))
WRAP(ssize_t, resmgr_msgget, (resmgr_context_t *ctp, void *msg, size_t size, size_t offset),
     (ctp, msg, size, offset), fetched(msg, n))
WRAP(ssize_t, resmgr_msggetv, (resmgr_context_t *ctp, iov_t *iov, size_t parts, size_t offset),
     (ctp, iov, parts, offset), fetchedv((const struct iovec *)iov, parts, n))

#include <string.h>
void *__real_memcpy(void *to, const void *from, size_t n);
void *__wrap_memcpy(void *to, const void *from, size_t n) {
    written(to, n);
    return __real_memcpy(to, from, n);
}
void *__real_memmove(void *to, const void *from, size_t n);
void *__wrap_memmove(void *to, const void *from, size_t n) {
    written(to, n);
    return __real_memmove(to, from, n);
}
void *__real_memset(void *to, int byte, size_t n);
void *__wrap_memset(void *to, int byte, size_t n) {
    written(to, n);
    return __real_memset(to, byte, n);
}

int __real_resmgr_msg_again(resmgr_context_t *ctp, rcvid_t rcvid);
int __wrap_resmgr_msg_again(resmgr_context_t *ctp, rcvid_t rcvid) {
    refilled(ctp, rcvid);
    return __real_resmgr_msg_again(ctp, rcvid);
}
