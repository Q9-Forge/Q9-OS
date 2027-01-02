/* Internal Q9 services. Callers decode user arguments and supply kernel-owned
 * objects. Return positive OS-9 errors. No trap frames or parameter blocks. */
#ifndef Q9K_SERVICES_H
#define Q9K_SERVICES_H
#include "q9k_arena.h"
#include "q9k_moddir.h"

typedef struct {
    void *address;
    size_t size;
} Q9_MemoryBlock;

typedef struct {
    Q9X_Arena *arena;
    Q9_MemoryBlock *blocks; /* NULL for untracked system allocations */
    unsigned capacity;
    int (*reclaim)(void);
} Q9_Memory;

uint32_t q9_request_memory(Q9_Memory memory, size_t bytes, int largest,
                           int clear, Q9_MemoryBlock *grant);
uint32_t q9_return_memory(Q9_Memory memory, void *address, size_t bytes,
                          Q9_MemoryBlock *released);
void q9_release_memory(Q9_Memory memory);

uint32_t q9_set_priority(uint32_t caller, int privileged, uint32_t owner,
                         uint64_t requested, uint16_t *priority, uint16_t *age);
uint32_t q9_signal_mask(uint32_t *level, uint32_t mode, uint32_t limit,
                        int saturate);

typedef struct {
    uint16_t head, count;
} Q9_SignalQueue;

enum q9_signal_reservation { Q9_SIGNAL_RESERVE_ALWAYS, Q9_SIGNAL_RESERVE_IF_NEEDED };

uint32_t q9_signal_at(const Q9_SignalQueue *queue, const uint32_t *signals,
                       unsigned capacity, unsigned index);
uint32_t q9_signal_first_system(const Q9_SignalQueue *queue,
                                 const uint32_t *signals, unsigned capacity);
uint32_t q9_signal_push(Q9_SignalQueue *queue, uint32_t *signals, unsigned capacity,
                         unsigned limit, uint32_t code, enum q9_signal_reservation reservation);
uint32_t q9_signal_pop(Q9_SignalQueue *queue, const uint32_t *signals, unsigned capacity);

/* ABI adapters reserve a descriptor, prepare its image, and inherit paths.
 * A failed stage must leave enough state for discard to release its ownership. */
typedef struct {
    int (*reserve)(void *);
    int (*prepare)(void *);
    int (*inherit)(void *);
    int (*publish)(void *);
    void (*discard)(void *);
} Q9_ProcessStart;

int q9_process_start(const Q9_ProcessStart *ops, void *context);

typedef struct {
    uint32_t id, parent;
    int zombie;
} Q9_Child;

typedef struct {
    unsigned capacity;
    void *context;
    void *(*child_at)(void *, unsigned, Q9_Child *);
    void (*orphan)(void *, void *);
    void (*collect)(void *, void *);
} Q9_ProcessFamily;

void q9_process_orphan_children(const Q9_ProcessFamily *family, uint32_t parent);
uint32_t q9_process_image_size(uint32_t statics, uint32_t stack, uint32_t extra,
                               uint32_t parameters, uint32_t overhead, uint32_t *bytes);

typedef struct {
    Q9X_ModDirEntry *entry;
    const uint8_t *header;
    uintptr_t execution;
    uint16_t type_language, attributes_revision;
} Q9_Link;

uint32_t q9_link(Q9X_ModDir *directory, const char *name, uint16_t type,
                 uint16_t language, uint32_t (*authorize)(const Q9X_ModDirEntry *),
                 Q9_Link *result);
#endif
