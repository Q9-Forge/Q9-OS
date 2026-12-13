//-------------------------------------------------------------------------------------------------
// File:         q9k_mdnode.h
//
// Description:  Module directory in the Q9 layout: one 0x60-byte node per module, a root directory
//               node, the tree of modules ordered by name and the balanced tree ordered by
//               address. The kernel's own directory (q9k_moddir) stays the master; these nodes
//               follow every change. Q$Getmdp and Q$Gmoddr hand them to utilities such as mdir.
// Owner:        cla / afoe
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
//---------+-----+--------------------------------------------------------------------------+------

#ifndef Q9X86_MDNODE_H
#define Q9X86_MDNODE_H

#include <stdint.h>
#include "../core/q9k_moddir.h"

/* Node layout of the Q9 interface (the kernel fills the fields below). */
#define Q9X_MD_NAME        0x00U   /* u32 name (module: name in the header) */
#define Q9X_MD_OWNER       0x04U   /* u32 group.user */
#define Q9X_MD_ACCESS      0x08U   /* u16 access permissions */
#define Q9X_MD_LINKS       0x0AU   /* u16 link count */
#define Q9X_MD_MODULE      0x0CU   /* u32 module header */
#define Q9X_MD_GROUP       0x10U   /* u32 module group (memory block) */
#define Q9X_MD_GROUP_SIZE  0x14U   /* u32 size of the group memory, 0 = boot */
#define Q9X_MD_CHECK       0x18U   /* u16 header check word */
#define Q9X_MD_USERS       0x1AU   /* u16 processes using the module */
#define Q9X_MD_SIZE        0x20U   /* u32 module size / directory size */
#define Q9X_MD_STATUS      0x24U   /* u32 status flags (Q9X_MDS_*) */
#define Q9X_MD_PARDIR      0x30U   /* u32 directory the node belongs to */
#define Q9X_MD_PARENT      0x34U   /* u32 parent in the name tree */
#define Q9X_MD_DIRS        0x38U   /* u32 directory: tree of sub-directories */
#define Q9X_MD_MODS        0x3CU   /* u32 directory: tree of modules */
#define Q9X_MD_LEFT        0x40U   /* u32 name tree: left */
#define Q9X_MD_RIGHT       0x44U   /* u32 name tree: right */
#define Q9X_MD_NEXT        0x48U   /* u32 next node of the same group */
#define Q9X_MD_ADDR_LO     0x4CU   /* u32 address tree: lower */
#define Q9X_MD_ADDR_HI     0x50U   /* u32 address tree: higher */
#define Q9X_MD_ADDR_UP     0x54U   /* u32 address tree: parent */
#define Q9X_MD_ADDR_BAL    0x58U   /* i32 address tree: height(hi) - height(lo) */
#define Q9X_MD_NODE_SIZE   0x60U

#define Q9X_MDS_DIRECTORY  0x00000001U  /* node is a directory */
#define Q9X_MD_ROOT_ACCESS 0x0777U      /* access of the root directory */

/* Allocate the nodes, publish the root and follow the directory. */
uint32_t Q9X_MdNodeInit(void);

/* Root directory node. */
uint8_t *Q9X_MdNodeRoot(void);

/* Node of module directory number (0 = root). */
uint8_t *Q9X_MdNodeDir(uint16_t number);

/* Node of a module in the directory (NULL when there is none). */
uint8_t *Q9X_MdNodeOf(const Q9X_ModDirEntry *entry);

/* Directory number of a directory node (0 for anything else). */
uint16_t Q9X_MdNodeDirNumber(const uint8_t *node);

/* Count one process more (+1) or less (-1) using a directory node. */
void Q9X_MdNodeUseDir(uint8_t *node, int delta);

/* Make the current and alternate directory of a process (its process
 * data, NULL = root) the search and insert directories. */
void Q9X_MdNodeSelect(const uint8_t *os_data);

/* Install Q$Getmdp, Q$Gmoddr and the module directory services. */
void Q9X_MdNodeInstall(void);

#endif /* Q9X86_MDNODE_H */
