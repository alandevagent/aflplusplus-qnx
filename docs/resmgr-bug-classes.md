# How QNX resource managers break, and what finds each kind

A resource manager is an ordinary process that receives `open`, `read`, `write`, `devctl`
and other requests as messages and answers them. Everything in a message comes from the
client, so each handler is a parser of untrusted input. This page lists the kinds of
mistakes handlers make, what QNX's own documentation says about each, and which part of
this repository finds it. Most kinds have a planted example in
[`resmgr/example/ringdev.c`](../resmgr/example/ringdev.c) (the last column says which) with its correction under
`RINGDEV_FIXED`, and [`resmgr/test.sh`](../resmgr/test.sh) checks on a QNX target that each
one is reported and that the corrected driver is clean.

QNX's System Security Guide puts it in one line: "msg->i.nbytes is supplied by the client
and cannot be trusted" ([Writing a resource manager][sec-resmgr], QNX SDP 8.0). The same
page names improper length checking and improper permission checking as the two categories
most resource-manager vulnerabilities belong to. This repository is about the first.

## The receive buffer, in three sentences

The library receives each message into a buffer of a fixed size (2088 bytes in `ringdev`,
more if the resource manager asks). The kernel copies the smaller of what the client sent
and what the buffer holds; the rest of the buffer keeps whatever earlier messages left
there. The header in the message says how long the client *claims* the payload is.

## Kinds of mistakes

| # | Mistake | What the handler should do | Found by | In `ringdev` |
|---|---|---|---|---|
| 1 | **Trusting the claimed length.** The handler checks `nbytes` against its own limits, then reads that many bytes from the buffer. A client that sends a header and no payload makes it read leftovers of earlier messages. Nothing crashes. | Reject a message whose header and payload are not inside `ctp->size` bytes; compare a payload length with `ctp->info.srcmsglen` ([security guide][sec-resmgr]). | **rmsan**, with rmfuzz's raw `write`/`devctl`/`_IO_MSG` operations (8 to 11), or with any client that sends a short message. A crash signal and plain ASan do not show it. | bugs 4 and 7 |
| 2 | **Assuming the payload is in the buffer.** A large `write` does not fit; the handler reads past what arrived. | Fetch the payload with `resmgr_msgget()` or `resmgr_msgread()`, which read the rest from the client ([sample `_IO_WRITE` handler][write-sample]). | ASan: the read runs off the end of the buffer. rmfuzz writes up to 65535 bytes. | (ringdev fetches correctly; its bug 3 shows the same report for a devctl) |
| 3 | **Copying a client-sized payload into a fixed-size object.** | Bound the length by the destination before copying. | ASan, with `devctl` operations 4 and 5 | bug 3 |
| 4 | **Arithmetic on client numbers**: an off-by-one capacity check, or `offset + count` that wraps around. | Compare without adding client values together (`count > length - offset`). | ASan | bugs 1 and 7 |
| 5 | **State left inconsistent by a `devctl`.** A later, innocent request then goes wrong. | Keep invariants in the handler that changes them. | ASan, because rmfuzz inputs are sequences of calls on up to four descriptors | bug 2 |
| 6 | **Trusting a pulse.** A pulse's code and value are whatever its sender chose, and timer and interrupt pulses arrive whatever state the device is in. | Treat the pulse value like any other input; check state. | ASan, with rmfuzz's pulse operation (14), which sends pulses with every code the driver attached, so timer and interrupt paths run with no hardware | bug 5 |
| 7 | **Parked clients.** A handler that does not reply at once keeps a record of the client. When the client gives up (a signal, a timeout) the kernel asks the resource manager to unblock it; the handler must reply and drop the record. | Provide an unblock handler that replies to the original request and removes the record ([handling client unblocking][unblock]). | ASan for a stale record; a hang for a missing reply. rmfuzz gives every call a 10 ms timeout, so these paths run. | bug 6 |

## What rmsan is

Kind 1 is the one ordinary tools miss, because the read stays inside a valid buffer.
`rmsan` ([`resmgr/rmsan.h`](../resmgr/rmsan.h)) makes it visible: while a handler runs, the
bytes of the receive buffer that the client did not send are marked as poisoned for
AddressSanitizer. A read of them by the resource manager's own code stops the program with
one line saying how many bytes were sent and which offset was read, followed by ASan's
report of where. Writes are allowed (handlers build replies in the same buffer), and so is
data the handler fetches with `MsgRead()` or `resmgr_msgread()`.

It works in two ways:

- **With no fuzzer and no source change.** Link `rmsan.c` and `rmsan_hook.c` into the
  resource manager and run it as usual with its ordinary clients and tests.
- **Under the fuzzer.** `rmfuzz` checks every message it sends, and its raw operations
  produce the short messages that `write()` and `devctl()` in libc never would.

## Not covered

Said plainly, so nobody relies on this for more than it does:

- **Permission checks**, abilities and security policies. Every rmfuzz operation runs as
  root inside the resource manager's own process, so a missing check is not seen. The other
  direction is covered: each finding is sent again from outside as an ordinary user, and the
  report says whether it is reachable without root
  ([resmgr/README.md](../resmgr/README.md#who-can-reach-a-finding)).
- **Directory and mount managers**: `readdir`, `link`, `rename`, `mknod`, `mount`.
- **Combine messages.** rmfuzz sends single messages. For a combined message rmsan treats
  everything the client sent as received, so one part reading into the next is not reported.
- **A wrong `xtype` handler** that misreads bytes the client did send.
- **Two clients at once**, a client that closes or dies while its request is parked, and
  data races between dispatch threads. rmfuzz runs one dispatch thread; a resource manager
  built on a thread pool is fuzzed with its handlers called from that one thread.
- **Handlers in shared objects** loaded by the resource manager: rmsan's check for "the
  resource manager's own code" is the program itself.

[sec-resmgr]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/write_resource_manager.html
[write-sample]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.resmgr/topic/read_write_Sample_IO_WRITE.html
[unblock]: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.resmgr/topic/signals_HANDLING_UNBLOCKING.html
