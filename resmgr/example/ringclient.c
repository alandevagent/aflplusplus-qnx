/*
 * A client for ringdev, for trying it by hand and for resmgr/test.sh.
 *
 *   ringclient [path] normal   what an ordinary program does: write, read, every devctl,
 *                              a peek, fstat
 *   ringclient [path] short    one devctl whose header says 4 bytes of data follow, with
 *                              none sent (ringdev's bug 4)
 * Prints each call with its result; exits 0 if the device could be opened.
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/stat.h>

#include "ringdev.h"

/* libc calls return -1 and set errno; devctl() returns the error itself */
#define SAY(what, call)                                                                 \
    do {                                                                                \
        errno = 0;                                                                      \
        long rc_ = (long)(call);                                                        \
        printf("%-22s %ld%s%s\n", what, rc_, rc_ < 0 ? " " : "", rc_ < 0 ? strerror(errno) : ""); \
    } while (0)
#define SAY_DEVCTL(what, call)                                              \
    do {                                                                    \
        int rc_ = (call);                                                   \
        printf("%-22s %s\n", what, rc_ == EOK ? "ok" : strerror(rc_));      \
    } while (0)

int main(int argc, char **argv) {
    const char *path = argc > 2 ? argv[1] : "/dev/ring";
    const char *mode = argc > 1 ? argv[argc - 1] : "normal";
    int fd = open(path, O_RDWR);
    if (fd < 0) {
        perror(path);
        return 1;
    }
    char buf[64];
    if (strcmp(mode, "short") == 0) {
        struct _io_devctl header = {
            .type = _IO_DEVCTL, .combine_len = sizeof header, .dcmd = DCMD_RING_RESIZE, .nbytes = 4};
        struct _io_devctl_reply reply;
        SAY("short resize", MsgSend(fd, &header, sizeof header, &reply, sizeof reply));
    } else {
        struct ring_stats st = {0};
        char tag[16] = "demo";
        uint32_t capacity = 128;
        struct ring_peek peek = {{.type = _IO_MSG, .combine_len = sizeof peek.hdr, .mgrid = RING_MGRID,
                                  .subtype = RING_MSG_PEEK}, 1, 3};
        SAY("write 5 bytes", write(fd, "hello", 5));
        SAY("peek 3 at 1", MsgSend(fd, &peek, sizeof peek, buf, sizeof buf));
        SAY("read", read(fd, buf, sizeof buf));
        SAY_DEVCTL("stats", devctl(fd, DCMD_RING_STATS, &st, sizeof st, NULL));
        printf("%-22s capacity %u, length %u, writes %u\n", "", st.capacity, st.length, st.writes);
        SAY_DEVCTL("tag", devctl(fd, DCMD_RING_TAG, tag, sizeof tag, NULL));
        SAY_DEVCTL("resize to 128", devctl(fd, DCMD_RING_RESIZE, &capacity, sizeof capacity, NULL));
        SAY_DEVCTL("wait", devctl(fd, DCMD_RING_WAIT, NULL, 0, NULL));
        SAY_DEVCTL("clear", devctl(fd, DCMD_RING_CLEAR, NULL, 0, NULL));
        struct stat sb;
        SAY("fstat", fstat(fd, &sb));
    }
    SAY("close", close(fd));
    return 0;
}
