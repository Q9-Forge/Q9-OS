/*
 * File:        q9ilock.S
 * Description: Test module "q9ilock" (user state): q9lock built for
 *              q9sysmod's I/O-manager-like test lock, whose service then
 *              calls the kernel (Q$Sleep, Q$Send) with INT 0xFF from
 *              system state (service 0xE0 operations 8 and 9), the way
 *              RBF and disk drivers do. The sleep must leave the CPU in
 *              the middle of q9sysmod's service.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#define Q9_INT_LOCK
#include "q9lock.S"
