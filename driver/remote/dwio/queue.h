/* Caller-owned split-ring state; transmit storage outlives timed-out calls. */
#define QSIZE 8
#define BUFSIZE 512
struct descriptor { uint64_t address; uint32_t length; uint16_t flags, next; };
struct used_entry { uint32_t id, length; };
struct queue {
    struct descriptor descriptors[QSIZE] __attribute__((aligned(16)));
    volatile uint16_t avail_flags, avail_index, available[QSIZE], used_event;
    volatile uint16_t used_flags __attribute__((aligned(4))), used_index;
    volatile struct used_entry used[QSIZE];
    volatile uint16_t avail_event;
    uint16_t seen;
};
struct state {
    uintptr_t mmio;
    uint64_t frequency;
    unsigned int ready, broken, rx_offset, rx_length, rx_id;
    struct queue rx, tx;
    unsigned char rx_buffers[QSIZE][BUFSIZE];
    unsigned char tx_header[BUFSIZE], tx_data[4096];
    uintptr_t base;
    uint64_t deadline;
    unsigned int timeout_ms, slots, stride, interrupt_id;
    int (*wait)(void *,uint64_t);
    void *wait_context;
};
