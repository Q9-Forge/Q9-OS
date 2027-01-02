/* CPU boundary for Q9's shared 64-bit execution runtime. */
#ifndef Q9K64_ARCH_H
#define Q9K64_ARCH_H
#include <stddef.h>
#include <stdint.h>

struct q9k64_fault_state { uint64_t cause, address, pc; };
int q9k64_cpu_initialize(void);
int q9k64_user_mode(uint64_t saved_status);
int q9k64_is_syscall(uint64_t cause);
uint32_t q9k64_fault_code(uint64_t cause);
const char *q9k64_fault_reason(uint32_t code);
uint64_t q9k64_initial_user_status(void);
uint64_t q9k64_counter(void);
uint64_t q9k64_counter_frequency(const void *firmware_tree);
void q9k64_publish_code(const void *address, size_t size);
void q9k64_set_exception_vector(uintptr_t address);
void q9k64_fault_read(struct q9k64_fault_state *state);
void q9k64_idle(void);
#ifdef Q9A_TEST
void q9k64_test_finish(unsigned int result) __attribute__((noreturn));
#endif
void q9k64_halt(void) __attribute__((noreturn));
#endif
