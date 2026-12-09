/* Fuzz DLT message parsing and formatting from COVESA dlt-daemon (as ported by qnx-ports).
 *
 * The input is a stream of DLT messages as stored in .dlt files: each one may start with a
 * 16-byte storage header ("DLT\x01" ...). Every message is parsed with dlt_message_read() and
 * then turned into text the way dlt-viewer and dlt-receive do, header and payload, in each
 * output mode. This is the code a log collector runs on bytes that arrive from ECUs. */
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
    if (size - off >= sizeof(DltStorageHeader) && memcmp(buf + off, "DLT\x01", 4) == 0)
      off += sizeof(DltStorageHeader);

    DltMessage msg;
    dlt_message_init(&msg, 0);
    if (dlt_message_read(&msg, buf + off, (unsigned int)(size - off), 0, 0) !=
        DLT_MESSAGE_ERROR_OK) {
      dlt_message_free(&msg, 0);
      break;
    }
    dlt_message_header(&msg, text, sizeof text, 0);
    for (size_t m = 0; m < sizeof modes / sizeof modes[0]; m++)
      dlt_message_payload(&msg, text, sizeof text, modes[m], 0);

    size_t used = (size_t)msg.headersize + (size_t)msg.datasize;
    dlt_message_free(&msg, 0);
    if (used == 0 || used > size - off) break;
    off += used;
  }
  free(buf);
  return 0;
}
