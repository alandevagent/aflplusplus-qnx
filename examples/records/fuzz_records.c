/* Fuzz harness for records_parse(): AFL++ calls this once per input. */
#include "records.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct record r;
    records_parse(data, size, &r);
    records_free(&r);
    return 0;
}
