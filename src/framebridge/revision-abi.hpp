#pragma once
#include <stdint.h>

// Independently declared wire interface for Renderloom revision v1.
// No link dependency or imported implementation. The source owns the
// callback/context and promises tick-latched, opaque SDR, standalone pixels.
extern "C" {
typedef struct renderloom_revision_provider_v1 {
    uint32_t size;
    uint32_t abi;
    void *context;
    int (*read)(void *, uint64_t *, uint64_t *);
} renderloom_revision_provider_v1;
}
