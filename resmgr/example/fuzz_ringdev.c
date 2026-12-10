/* Tells rmfuzz how to start ringdev and which devctl commands it knows. */
#include "rmfuzz.h"
#include "ringdev.h"

static const int dcmds[] = {DCMD_RING_RESIZE, DCMD_RING_STATS, DCMD_RING_TAG, DCMD_RING_CLEAR, DCMD_RING_WAIT};

const struct rmfuzz_target rmfuzz_target = {
    .attach = ringdev_attach,
    .reset = ringdev_reset,
    .dcmds = dcmds,
    .ndcmds = sizeof dcmds / sizeof dcmds[0],
};
