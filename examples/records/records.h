/* records: a small parser for a binary record format, used by the codelab
   "Fuzz C code on QNX 8.0 with AFL++ and AddressSanitizer".

   A record is "RC", a version byte (1), a field count, then that many fields:
   type:u8 len:u8 data[len]. Field types: 'n' name (text), 'i' id (4 bytes,
   little-endian), 'f' flags (1 byte). */
#ifndef RECORDS_H
#define RECORDS_H

#include <stddef.h>
#include <stdint.h>

struct record {
    char *name; /* NUL-terminated, or NULL; free with records_free() */
    uint32_t id;
    uint8_t flags;
};

/* Parses one record. Returns 0, or -1 if the input is not a valid record. */
int records_parse(const uint8_t *data, size_t size, struct record *out);
void records_free(struct record *r);

#endif
