/* Linux's getrandom() for upstream zenoh-pico's POSIX layer. QNX 8.0's libc has neither
 * getrandom() nor arc4random_buf(); it has /dev/urandom (the random service). */
#ifndef COMPAT_SYS_RANDOM_H
#define COMPAT_SYS_RANDOM_H
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
static inline ssize_t getrandom(void *buf, size_t len, unsigned int flags) {
  (void)flags;
  int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;
  ssize_t n = read(fd, buf, len);
  close(fd);
  return n;
}
#endif
