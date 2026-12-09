/* Fuzz the wire decoders of Eclipse zenoh-pico (as ported by qnx-ports).
 *
 * zenoh-pico decodes every batch a peer or router sends. The first input byte picks the entry
 * point, the rest is the message bytes:
 *   0: a scouting message (multicast discovery: HELLO/SCOUT, from anyone on the network)
 *   1: a transport message; a FRAME's payload is then decoded network message by network
 *      message, the way transport/unicast/rx.c does it
 *   2: a stream of network messages (the content of frames and reassembled fragments) */
#include <stdint.h>
#include <stdlib.h>

#include "zenoh-pico/protocol/codec/network.h"
#include "zenoh-pico/protocol/codec/transport.h"
#include "zenoh-pico/protocol/definitions/network.h"
#include "zenoh-pico/protocol/definitions/transport.h"
#include "zenoh-pico/protocol/iobuf.h"

static void decode_network_messages(_z_zbuf_t *zbf) {
  _z_arc_slice_t arcs = _z_arc_slice_empty();
  while (_z_zbuf_len(zbf) > 0) {
    _z_network_message_t msg = {0};
    if (_z_network_message_decode(&msg, zbf, &arcs, _Z_KEYEXPR_MAPPING_LOCAL) != _Z_RES_OK) break;
    _z_n_msg_clear(&msg);
  }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1) return 0;
  uint8_t mode = data[0] % 3;
  data++;
  size--;

  _z_wbuf_t wbf = _z_wbuf_make(size ? size : 1, false);
  _z_wbuf_write_bytes(&wbf, data, 0, size);
  _z_zbuf_t zbf = _z_wbuf_to_zbuf(&wbf);

  if (mode == 0) {
    _z_scouting_message_t msg = {0};
    if (_z_scouting_message_decode(&msg, &zbf) == _Z_RES_OK) _z_s_msg_clear(&msg);
  } else if (mode == 1) {
    _z_transport_message_t msg = {0};
    if (_z_transport_message_decode(&msg, &zbf) == _Z_RES_OK) {
      if (_Z_MID(msg._header) == _Z_MID_T_FRAME && msg._body._frame._payload != NULL)
        decode_network_messages(msg._body._frame._payload);
      _z_t_msg_clear(&msg);
    }
  } else {
    decode_network_messages(&zbf);
  }

  _z_zbuf_clear(&zbf);
  _z_wbuf_clear(&wbf);
  return 0;
}
