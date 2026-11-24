/*
 * File:        q9x86_task.h
 * Description: x86 process glue: creating processes from modules or
 *              kernel functions, switching, faults, exit/wait, signals.
 * Owner:       afoe
 * Version:     0.2.0
 * Date:        2026-11-14
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-14  fbl   Initial version.
 *   2    2026-11-14  fbl   Q$Wait, signals with intercept, user state.
 *   3    2026-11-15  fbl   Q9X_TaskFork: module type and extra memory.
 *   4    2026-11-15  fbl   Q9X_TaskFork: parameter area and path count.
 *   5    2026-11-15  fbl   Q9X_TaskUserReturn.
 *   6    2026-11-15  fbl   Q9X_TaskForkModule (Q$Forkm), Q9X_TaskChain,
 *                          Q9X_TaskSignalMask.
 *   7    2026-11-17  fbl   Q9X_TaskWait for one given child.
 *   8    2026-11-17  fbl   Threads (create, exit, control), Q9X_TaskOwner.
 *   9    2026-11-17  fbl   Q9X_TaskChildNotify, Q9X_TaskAllocDesc,
 *                          Q9X_TaskReturnDesc.
 *   10   2026-11-24  fbl   Q9X_TaskActivate, Q9X_TaskSuspend, signal
 *                          queue size and clearing; helpers for the
 *                          debugger interface.
 */

#ifndef Q9X86_TASK_H
#define Q9X86_TASK_H

#include "q9x86_cpu.h"
#include "q9x86_moddir.h"
#include "q9x86_proc.h"

/* Entry function of a kernel-internal process. */
typedef uint32_t (*Q9X_TaskEntry)(void *argument);

/* Create the system process (ID 1) and start the scheduler. */
uint32_t Q9X_TaskInit(void);

/* Create a process from a program module (Q$Fork). */
uint32_t Q9X_TaskFork(const char *name, uint16_t type, uint16_t priority,
                      const uint8_t *params, uint32_t param_size,
                      uint32_t extra_memory, uint16_t path_count,
                      uint16_t parent_id, uint16_t *process_id);

/* Create a process from a module the caller has linked (Q$Forkm); the
 * link passes to the process. */
uint32_t Q9X_TaskForkModule(Q9X_ModDirEntry *entry, uint16_t priority,
                            const uint8_t *params, uint32_t param_size,
                            uint32_t extra_memory, uint16_t path_count,
                            uint16_t parent_id, uint16_t *process_id);

/* Replace the program of the running user-state process (Q$Chain); the
 * frame of its service call is rebuilt to start the new program. */
uint32_t Q9X_TaskChain(Q9X_ModDirEntry *entry, uint16_t priority,
                       const uint8_t *params, uint32_t param_size,
                       uint32_t extra_memory, uint16_t path_count,
                       Q9X_TrapFrame *frame);

/* Create a system-state process that runs a kernel function. */
uint32_t Q9X_TaskCreateKernel(Q9X_TaskEntry entry, void *argument,
                              uint16_t priority, uint32_t stack_size,
                              const char *name, uint16_t *process_id);

/* Save the current context and select the next process. */
Q9X_TrapFrame *Q9X_TaskSwitch(Q9X_TrapFrame *frame);

/* Terminate the running process (Q$Exit). */
void Q9X_TaskExitCurrent(uint32_t status);

/* Main process of a thread (the process itself for anything else). */
Q9X_Process *Q9X_TaskOwner(Q9X_Process *process);

/* Service 25: create a thread of the calling process. */
uint32_t Q9X_TaskThreadCreate(uint8_t *block, uint32_t edition);

/* Service 30: end the calling thread. */
uint32_t Q9X_TaskThreadExit(uint32_t status);

/* Service 93 operations 1/2: set or clear the end signal of a child. */
uint32_t Q9X_TaskChildNotify(uint32_t child_id, uint32_t operation,
                             uint32_t signal, Q9X_TrapFrame *frame);

/* Q$Allprc: allocate a process descriptor that never runs. */
uint32_t Q9X_TaskAllocDesc(uint16_t *process_id, uint8_t **descriptor);

/* Q$Retpd: release a descriptor allocated with Q$Allprc. */
uint32_t Q9X_TaskReturnDesc(uint32_t process_id);

/* Service 42: thread control (1 = detach, 2 = set the exchanged word). */
uint32_t Q9X_TaskThreadControl(uint32_t operation, uint32_t thread_id,
                               uint32_t pointer);

/* Wait for the termination of a child (Q$Wait), or of the given child
 * (child_id != 0, service 93). */
uint32_t Q9X_TaskWait(uint8_t *block, uint32_t child_id);

/* Send a signal to a process (Q$Send). */
uint32_t Q9X_TaskSend(uint16_t process_id, uint32_t signal,
                      Q9X_TrapFrame *frame);

/* Install the signal intercept routine of the running process (Q$Icpt). */
uint32_t Q9X_TaskIntercept(uint32_t handler, uint32_t data);

/* Leave the intercept routine and resume the interrupted code (Q$RTE). */
uint32_t Q9X_TaskReturnFromIntercept(void);

/* Raise, lower or clear the signal mask level (Q$Sigmask). */
uint32_t Q9X_TaskSignalMask(uint32_t mode);

/* Size of the signal queue of a process. */
uint32_t Q9X_TaskSignalSlots(const Q9X_Process *p);

/* Change the size of the caller's signal queue (Q$Sigrs). */
uint32_t Q9X_TaskSignalResize(uint32_t signals);

/* Drop the pending signals of a process (Q$Clrsigs). */
uint32_t Q9X_TaskClearSignals(uint32_t process_id);

/* Activate a process whatever it waits for (Q$Aproc, wake-up signal). */
void Q9X_TaskActivate(Q9X_Process *target);

/* Take a process out of all queues until it is activated (Q$Sspd). */
uint32_t Q9X_TaskSuspend(Q9X_Process *target);

/* Register frame of a process at its own code (user state: top of its
 * kernel stack; system state: its saved frame). */
Q9X_TrapFrame *Q9X_TaskUserFrame(Q9X_Process *p);

/* End another process from outside (as a kill signal does). */
void Q9X_TaskKill(Q9X_Process *target, uint32_t status);

/* Free the zombie of a child of the given parent without Q$Wait. */
void Q9X_TaskCollect(Q9X_Process *child, uint16_t parent_id);

/* Queue a signal for later delivery (Q9_ERR_USIGP when full). */
uint32_t Q9X_TaskQueueSignal(Q9X_Process *target, uint32_t signal);

/* End the wait of a process as a signal does. */
void Q9X_TaskInterrupt(Q9X_Process *target, uint32_t signal);

/* Copy the scheduling state into the Q9 descriptor. */
void Q9X_TaskSync(const Q9X_Process *p);

/* Unhandled exception: kill the running process or panic. */
void Q9X_TaskFault(Q9X_TrapFrame *frame);

/* Release the resources of a terminated process. */
void Q9X_TaskReap(void);

/* Before the current process resumes its own code: carry out a pending
 * kill or deliver a pending signal (may redirect the frame). */
void Q9X_TaskUserReturn(Q9X_TrapFrame *frame);

#endif /* Q9X86_TASK_H */
