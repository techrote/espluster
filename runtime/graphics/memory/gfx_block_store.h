#ifndef ESPL_GFX_BLOCK_STORE_H
#define ESPL_GFX_BLOCK_STORE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GFX_STORE_BLOCK=960, GFX_STORE_CACHE_LINES=2 };
typedef struct {
    void *context;
    uint32_t capacity, generation;
    bool readonly;
    /* Synchronous bounded callbacks: true means complete transfer, false means
     * unknown/failed transfer. No DMA may outlive a successful callback. */
    bool (*read)(void *, uint32_t, uint8_t *, uint32_t);
    bool (*write)(void *, uint32_t, const uint8_t *, uint32_t);
} gfx_block_store;
typedef struct {
    uint32_t address, size, generation;
    bool valid;
    uint8_t data[GFX_STORE_BLOCK];
} gfx_cache_line;
typedef struct {
    gfx_block_store *store;
    gfx_cache_line lines[GFX_STORE_CACHE_LINES];
    uint32_t next;
    uint64_t hits, misses, backend_bytes, prefetches, faults;
    bool quarantined;
} gfx_read_cache;
bool gfx_store_read(gfx_block_store *store, uint32_t generation, uint32_t offset,
    uint8_t *out, uint32_t bytes);
bool gfx_store_write(gfx_block_store *store, uint32_t generation, uint32_t offset,
    const uint8_t *data, uint32_t bytes);
/* Any false read result leaves the entire caller destination unpublished; a
 * partial prefix may have been copied before a later backend failure. */
bool gfx_cache_init(gfx_read_cache *cache, gfx_block_store *store);
void gfx_cache_invalidate(gfx_read_cache *cache);
/* Transparent bounded blocks over explicit backend address space, not shared
 * coherent memory. Owner must invalidate cache BEFORE backend writes/rebinds.
 * next-block prefetch never runs implicitly inside read; its cost is observable. */
bool gfx_cache_read(gfx_read_cache *cache, uint32_t generation, uint32_t offset,
    uint8_t *out, uint32_t bytes);
bool gfx_cache_prefetch(gfx_read_cache *cache, uint32_t generation, uint32_t offset);
typedef struct {
    gfx_read_cache *cache;
    uint32_t generation, cancellation_generation, start, size, consumed, crc_state;
    bool valid, complete;
} gfx_block_stream;
bool gfx_stream_open(gfx_block_stream *stream, gfx_read_cache *cache, uint32_t generation,
    uint32_t cancellation_generation, uint32_t offset, uint32_t bytes);
bool gfx_stream_next(gfx_block_stream *stream, uint32_t cancellation_generation,
    uint8_t *out, uint32_t capacity, uint32_t *written);
bool gfx_stream_verified(const gfx_block_stream *stream, uint32_t expected_crc);
void gfx_stream_cancel(gfx_block_stream *stream);
#ifdef __cplusplus
}
#endif
#endif
