/* Native bring-up uses MMU/cache off and TinyUSB FIFO mode, not DMA. */
#include <stddef.h>
static inline void data_clean(const void *p, size_t n) { (void)p; (void)n; }
static inline void data_invalidate(const void *p, size_t n) { (void)p; (void)n; }
static inline void data_clean_and_invalidate(const void *p, size_t n) { (void)p; (void)n; }
