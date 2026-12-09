/* The smallest useful fuzz target: it crashes only for inputs that start
   with "QNX!". Random inputs almost never hit that; AFL++'s coverage
   feedback finds it byte by byte. */
#include <unistd.h>

int main(void) {

  char buf[64];
  ssize_t n = read(0, buf, sizeof buf);
  if (n < 4) return 0;
  if (buf[0] == 'Q')
    if (buf[1] == 'N')
      if (buf[2] == 'X')
        if (buf[3] == '!') {

          volatile char *p = 0;
          *p = 1; /* seeded bug */

        }

  return 0;

}
