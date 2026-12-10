/* Fuzz DLT protocol version 2 message parsing and formatting in COVESA dlt-daemon (upstream).
 *
 * The input is a stream of DLT v2 messages as stored in .dlt files: each one may start with
 * a storage header ("DLT\x02" ...) and a serial header. Every message is parsed with
 * dlt_message_read_v2() and then turned into text, header and payload, in each output mode:
 * the code dlt-receive-v2 and dlt-convert-v2 run on bytes that arrive from ECUs. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dlt_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static const int modes[] = {DLT_OUTPUT_HEX, DLT_OUTPUT_ASCII, DLT_OUTPUT_MIXED_FOR_PLAIN,
                              DLT_OUTPUT_MIXED_FOR_HTML, DLT_OUTPUT_ASCII_LIMITED};
  char text[DLT_CONVERT_TEXTBUFSIZE];
  uint8_t *buf = malloc(size ? size : 1);
  if (!buf) return 0;
  memcpy(buf, data, size);

  size_t off = 0;
  for (int n = 0; n < 64 && off < size; n++) {
    size_t prefix = 0; /* storage header, which dlt_message_read_v2() skips itself */
    if (size - off >= STORAGE_HEADER_V2_FIXED_SIZE && memcmp(buf + off, "DLT\x02", 4) == 0)
      prefix = (size_t)STORAGE_HEADER_V2_FIXED_SIZE + buf[off + 13];

    DltMessageV2 msg;
    dlt_message_init_v2(&msg, 0);
    if (dlt_message_read_v2(&msg, buf + off, (unsigned int)(size - off), 0, 0) !=
        DLT_MESSAGE_ERROR_OK) {
      dlt_message_free_v2(&msg, 0);
      break;
    }
    dlt_message_header_v2(&msg, text, sizeof text, 0);
    for (size_t m = 0; m < sizeof modes / sizeof modes[0]; m++)
      dlt_message_payload_v2(&msg, text, sizeof text, modes[m], 0);

    size_t used = prefix + (msg.found_serialheader ? sizeof(dltSerialHeader) : 0) +
                  (size_t)msg.headersizev2 + (size_t)msg.datasize;
    dlt_message_free_v2(&msg, 0);
    if (used == 0 || used > size - off) break;
    off += used;
  }
  free(buf);
  return 0;
}
