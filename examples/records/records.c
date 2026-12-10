#include "records.h"

#include <stdlib.h>
#include <string.h>

int records_parse(const uint8_t *data, size_t size, struct record *out) {
    memset(out, 0, sizeof *out);
    if (size < 4 || data[0] != 'R' || data[1] != 'C' || data[2] != 1)
        return -1;
    size_t count = data[3];
    size_t pos = 4;
    for (size_t i = 0; i < count; i++) {
        if (size - pos < 2)
            return -1;
        uint8_t type = data[pos];
        size_t len = data[pos + 1];
        pos += 2;
        if (len > size - pos)
            return -1;
        const uint8_t *field = data + pos;
        pos += len;
        switch (type) {
        case 'n':
            free(out->name);
            out->name = malloc(len);
            if (out->name == NULL)
                return -1;
            memcpy(out->name, field, len);
            out->name[len] = '\0'; /* planted bug: writes one byte past the buffer */
            break;
        case 'i':
            if (len != 4)
                return -1;
            out->id = field[0] | field[1] << 8 | field[2] << 16 | (uint32_t)field[3] << 24;
            break;
        case 'f':
            if (len != 1)
                return -1;
            out->flags = field[0];
            break;
        default:
            return -1;
        }
    }
    return 0;
}

void records_free(struct record *r) {
    free(r->name);
    r->name = NULL;
}
