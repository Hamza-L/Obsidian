#ifndef O_MEMORY_H
#define O_MEMORY_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef void* MPool;
typedef struct { uint32_t id; uint32_t age; } MHandle;
#define HANDLE_INVALID (MHandle){0,0}
#define HANDLE_IS_NULL(handle) ((handle).id == 0)
#define TO_HANDLE(handle) *(MHandle*)&handle

typedef void (*MPoolIterFunc)(void *slot, void *userData);

MPool memory_pool_create(const uint32_t slot_size, const uint32_t max_count);
void memory_pool_destroy(MPool pool);

MHandle memory_pool_item_acquire(MPool pool);
void memory_pool_item_remove(MPool pool, MHandle handle);
void* memory_pool_item_get(MPool pool, MHandle handle);

bool memory_pool_is_valid(MPool pool);

// no order garantee
void memory_pool_for_each_item(MPool pool, MPoolIterFunc func, void *userData);

// Special case function. Avoid using
// NOTE(Hamza): would rather avoid all of this. feels hacky and risky
bool memory_pool_item_invalidate(MPool pool, MHandle handle);
bool memory_pool_item_recycle(MPool pool, MHandle handle);
void *memory_pool_item_at(MPool pool, uint32_t index);

// void* array_alloc(const size_t item_size);

#endif //O_MEMORY_H
