/*
 * File:        q9klock.S
 * Description: Test module "q9klock" (user state): q9lock built for the
 *              kernel lock (Q$Acqlk/Q$Rellk) that q9sysmod offers as
 *              service 0xE0 operations 5 and 6.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#define Q9_KERNEL_LOCK
#include "q9lock.S"
