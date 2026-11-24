/*
 * File:        q9x86_info.h
 * Description: Information and cache services used by utilities such as
 *              procs, mfree and irqs (Q$Gprdbt, Q$Gprdsc, Q$Gblkmp,
 *              Q$Modaddr, Q$Suser, Q$Sysid, Q$Cctl).
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 */

#ifndef Q9X86_INFO_H
#define Q9X86_INFO_H

/* Install the information services in both dispatch tables. */
void Q9X_InfoInstall(void);

#endif /* Q9X86_INFO_H */
