/*
 * rmsan: a message-bounds check for QNX resource managers, built on AddressSanitizer.
 *
 * A resource manager's handler gets its message in a receive buffer that is larger than
 * the message. Only the first ctp->info.msglen bytes were sent by the client; the rest
 * holds whatever earlier messages left there. A handler that takes a length from the
 * message header (nbytes) and reads that many bytes straight from the buffer, without
 * comparing it with what was received, reads those leftovers. Nothing crashes, and plain
 * AddressSanitizer is silent, because the read stays inside the buffer.
 *
 * rmsan marks the bytes after the received message as poisoned for ASan while a handler
 * runs. A read of them by the resource manager's own code stops the program with an
 * "rmsan:" line and ASan's report of where it happened. Writes there are allowed (handlers
 * build their replies in the same buffer), and so is what a handler fetches into the
 * buffer with MsgRead() or resmgr_msgread().
 *
 * Use:
 *   - compile the resource manager with  -fsanitize=address -fsanitize-recover=address
 *   - link rmsan.c and pass the linker flags in rmsan.ldflags (they wrap MsgRead() and
 *     friends)
 *   - call rmsan_enter() after dispatch_block() and rmsan_leave() after
 *     dispatch_handler(); rmfuzz does, and rmsan_hook.c does it for a resource manager
 *     whose source you do not want to change.
 *   - under afl-fuzz, set ASAN_OPTIONS yourself with halt_on_error=0 in it (afl-fuzz
 *     otherwise sets halt_on_error=1); run-target.sh does.
 *
 * Without -fsanitize=address everything here compiles to nothing.
 * RMSAN_KEEP_GOING=1 reports every such read and carries on instead of stopping at the
 * first. RMSAN_LOG=<file> appends the reports to that file instead of writing them to
 * stderr, for resource managers that run as daemons and have closed it.
 */
#ifndef RMSAN_H
#define RMSAN_H

#include <sys/dispatch.h>

/* ctp holds a message that is about to be handled on this thread. */
void rmsan_enter(resmgr_context_t *ctp);
/* The handler has returned. */
void rmsan_leave(void);
/* Number of reads reported so far (with RMSAN_KEEP_GOING). */
unsigned long rmsan_reads(void);

#endif
