/* Shared kernel services for parameter-block and register callers. */
#include "q9k_services.h"
#include "q9k_string.h"
#include "q9errno.h"

uint32_t q9_request_memory(Q9_Memory memory, size_t bytes, int largest,
                           int clear, Q9_MemoryBlock *grant)
{
    Q9_MemoryBlock *slot = NULL;
    if (!bytes && !largest) return Q9_ERR_PARAM;
    if (memory.blocks) {
        unsigned i = 0;
        while (i < memory.capacity && memory.blocks[i].address) ++i;
        if (i == memory.capacity) return Q9_ERR_MEMFUL;
        slot = &memory.blocks[i];
    }

    Q9_MemoryBlock block;
    for (;;) {
        block.size = largest ? Q9X_ArenaLargestFree(memory.arena) : bytes;
        uint32_t error = block.size
            ? Q9X_ArenaAlloc(memory.arena, &block.size, &block.address)
            : Q9_ERR_MEMFUL;
        if (!error) break;
        if (error != Q9_ERR_MEMFUL || !memory.reclaim || !memory.reclaim())
            return error;
        memory.reclaim = NULL; /* one retry, even under sustained pressure */
    }
    if (clear) memset(block.address, 0, block.size);
    if (slot) *slot = block;
    *grant = block;
    return Q9_ERR_OK;
}

uint32_t q9_return_memory(Q9_Memory memory, void *address, size_t bytes,
                          Q9_MemoryBlock *released)
{
    if (!bytes) return Q9_ERR_OK;
    size_t size = Q9X_ArenaRound(bytes);
    if (!size || !address) return Q9_ERR_BPADDR;
    Q9_MemoryBlock *slot = NULL;
    if (memory.blocks) {
        for (unsigned i = 0; i < memory.capacity; ++i) {
            if (memory.blocks[i].address == address && memory.blocks[i].size == size) {
                slot = &memory.blocks[i];
                break;
            }
        }
        if (!slot) return Q9_ERR_BPADDR;
    }
    /* Keep ownership intact if the arena rejects the return. */
    uint32_t error = Q9X_ArenaFree(memory.arena, address, size);
    if (error) return error;
    if (released) *released = (Q9_MemoryBlock){address, size};
    if (slot) *slot = (Q9_MemoryBlock){0};
    return Q9_ERR_OK;
}

void q9_release_memory(Q9_Memory memory)
{
    for (unsigned i = 0; i < memory.capacity; ++i) {
        Q9_MemoryBlock *slot = &memory.blocks[i];
        if (slot->address && !Q9X_ArenaFree(memory.arena, slot->address, slot->size))
            *slot = (Q9_MemoryBlock){0};
    }
}

uint32_t q9_set_priority(uint32_t caller, int privileged, uint32_t owner,
                         uint64_t requested, uint16_t *priority, uint16_t *age)
{
    if (!privileged && caller != owner) return Q9_ERR_IPRCID;
    if (requested > UINT16_MAX) return Q9_ERR_PARAM;
    *priority = *age = (uint16_t)requested;
    return Q9_ERR_OK;
}

uint32_t q9_signal_mask(uint32_t *level, uint32_t mode, uint32_t limit,
                        int saturate)
{
    if (!mode) *level = 0;
    else if (mode == UINT32_MAX) {
        if (*level) --*level;
    } else if (mode == 1) {
        if (*level < limit) ++*level;
        else if (!saturate) return Q9_ERR_PARAM;
    } else return Q9_ERR_PARAM;
    return Q9_ERR_OK;
}

/* Both ABIs deliver in arrival order. They differ on whether a pending
 * system signal frees the reserved slot for another user signal. */
static unsigned signal_index(const Q9_SignalQueue *queue, unsigned capacity, unsigned index)
{
    index += queue->head;
    return index < capacity ? index : index - capacity;
}

uint32_t q9_signal_at(const Q9_SignalQueue *queue, const uint32_t *signals,
                       unsigned capacity, unsigned index)
{
    return index < queue->count ? signals[signal_index(queue, capacity, index)] : 0;
}

uint32_t q9_signal_first_system(const Q9_SignalQueue *queue,
                                 const uint32_t *signals, unsigned capacity)
{
    for (unsigned i = 0; i < queue->count; ++i) {
        uint32_t code = q9_signal_at(queue, signals, capacity, i);
        if (code < 32) return code;
    }
    return 0;
}

uint32_t q9_signal_push(Q9_SignalQueue *queue, uint32_t *signals, unsigned capacity,
                         unsigned limit, uint32_t code, enum q9_signal_reservation reservation)
{
    if (limit > capacity) limit = capacity;
    if (queue->count >= limit) return Q9_ERR_USIGP;
    if (code >= 32 && queue->count == limit - 1 &&
        (reservation == Q9_SIGNAL_RESERVE_ALWAYS ||
         !q9_signal_first_system(queue, signals, capacity)))
        return Q9_ERR_USIGP;
    signals[signal_index(queue, capacity, queue->count++)] = code;
    return Q9_ERR_OK;
}

uint32_t q9_signal_pop(Q9_SignalQueue *queue, const uint32_t *signals, unsigned capacity)
{
    if (!queue->count) return 0;
    uint32_t code = signals[queue->head];
    queue->head = (uint16_t)signal_index(queue, capacity, 1);
    --queue->count;
    return code;
}

int q9_process_start(const Q9_ProcessStart *ops, void *context)
{
    int error = ops->reserve(context);
    if (!error) error = ops->prepare(context);
    if (!error) error = ops->inherit(context);
    if (!error) return ops->publish(context);
    ops->discard(context);
    return error;
}

void q9_process_orphan_children(const Q9_ProcessFamily *family, uint32_t parent)
{
    for (unsigned i = 0; i < family->capacity; ++i) {
        Q9_Child child;
        void *process = family->child_at(family->context, i, &child);
        if (!process || child.parent != parent) continue;
        if (child.zombie) family->collect(family->context, process);
        else family->orphan(family->context, process);
    }
}

uint32_t q9_process_image_size(uint32_t statics, uint32_t stack, uint32_t extra,
                               uint32_t parameters, uint32_t overhead, uint32_t *bytes)
{
    uint64_t size = (uint64_t)statics + stack + extra + parameters + overhead;
    if (size > UINT32_MAX) return Q9_ERR_MEMFUL;
    *bytes = (uint32_t)size;
    return Q9_ERR_OK;
}

uint32_t q9_link(Q9X_ModDir *directory, const char *name, uint16_t type,
                 uint16_t language, uint32_t (*authorize)(const Q9X_ModDirEntry *),
                 Q9_Link *result)
{
    Q9X_ModDirEntry *entry;
    uint32_t error = Q9X_ModDirFind(directory, name, type, &entry);
    if (error) return error;
    if (language && language != entry->info.language) return Q9_ERR_MNF;
    if (authorize && (error = authorize(entry)) != 0) return error;
    error = Q9X_ModDirLinkEntry(directory, entry);
    if (error) return error;
    result->entry = entry;
    result->header = entry->module;
    result->execution = (uintptr_t)entry->module + entry->info.exec_offset;
    result->type_language = (uint16_t)((entry->info.type << 8) | entry->info.language);
    result->attributes_revision = (uint16_t)((entry->info.attributes << 8) | entry->info.revision);
    return Q9_ERR_OK;
}
