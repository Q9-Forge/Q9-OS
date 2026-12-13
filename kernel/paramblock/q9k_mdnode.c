//-------------------------------------------------------------------------------------------------
// File:         q9k_mdnode.c
//
// Description:  Module directory nodes in the Q9 layout. Node i belongs to slot i of the kernel's
//               module directory; the directory nodes (root first) follow the module nodes. When
//               the set of modules or directories changes, all nodes and trees are rebuilt
//               (balanced from sorted order); a link count change only updates that node. Also the
//               services that work on module directories.
// Owner:        cla / afoe
// Version:      0.11
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
// 26-11-25| 0.11| Comments: error names instead of numbers, named offsets, wording         | cla
//---------+-----+--------------------------------------------------------------------------+------

#include "q9k_mdnode.h"
#include "../core/q9k_config.h"
#include "q9errno.h"
#include "../core/q9k_moddir.h"
#include "q9k_osproc.h"
#include "../core/q9k_string.h"
#include "../core/q9k_svcnum.h"
#include "q9k_sysglob.h"

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9k_svc.c */
#define ORDER_SIZE (Q9X_CFG_NMODULES + Q9X_MODDIR_DIRS)

/* Link fields of one tree in the node. */
typedef struct {
    uint32_t left;
    uint32_t right;
    uint32_t up;
    uint32_t balance;           /* 0 = no balance field */
} TreeLinks;

static const TreeLinks name_links = {
    Q9X_MD_LEFT, Q9X_MD_RIGHT, Q9X_MD_PARENT, 0U
};
static const TreeLinks addr_links = {
    Q9X_MD_ADDR_LO, Q9X_MD_ADDR_HI, Q9X_MD_ADDR_UP, Q9X_MD_ADDR_BAL
};

static uint8_t *nodes;                  /* module nodes, then directories */
static uint8_t *root;                   /* root directory node */
static uint16_t order[ORDER_SIZE];      /* node numbers to sort */

//-------------------------------------------------------------------------------------------------
// Function:     node_of
// Description:  Node number i (module slot, or capacity + directory number).
// Parameter:    uint32_t index                   node number
// Return:       uint8_t *                        node
//-------------------------------------------------------------------------------------------------
static uint8_t *node_of(uint32_t index)
{
    return nodes + index * Q9X_MD_NODE_SIZE;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeDir
// Description:  Node of module directory number (0 = root).
// Parameter:    uint16_t number                  directory number
// Return:       uint8_t *                        directory node
//-------------------------------------------------------------------------------------------------
uint8_t *Q9X_MdNodeDir(uint16_t number)
{
    return node_of(Q9X_g.moddir.capacity + number);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeOf
// Description:  Node of a module in the directory (NULL when there is none).
// Parameter:    const Q9X_ModDirEntry *entry     module directory entry
// Return:       uint8_t *                        node or NULL
//-------------------------------------------------------------------------------------------------
uint8_t *Q9X_MdNodeOf(const Q9X_ModDirEntry *entry)
{
    if (nodes == NULL || entry == NULL || entry < Q9X_g.moddir.entries ||
        entry >= Q9X_g.moddir.entries + Q9X_g.moddir.capacity)
        return NULL;
    return node_of((uint32_t)(entry - Q9X_g.moddir.entries));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeDirNumber
// Description:  Directory number of a directory node (0 for anything else).
// Parameter:    const uint8_t *node              directory node
// Return:       uint16_t                         directory number
//-------------------------------------------------------------------------------------------------
uint16_t Q9X_MdNodeDirNumber(const uint8_t *node)
{
    uint32_t offset;

    if (node == NULL || node < root)
        return 0U;
    offset = (uint32_t)(node - root);
    if (offset % Q9X_MD_NODE_SIZE != 0U ||
        offset / Q9X_MD_NODE_SIZE >= Q9X_MODDIR_DIRS)
        return 0U;
    return (uint16_t)(offset / Q9X_MD_NODE_SIZE);
}

//-------------------------------------------------------------------------------------------------
// Function:     fold_case
// Description:  Fold an ASCII letter to lower case (module names ignore case).
// Parameter:    char c                           character
// Return:       char                             lower-case character
//-------------------------------------------------------------------------------------------------
static char fold_case(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

//-------------------------------------------------------------------------------------------------
// Function:     name_compare
// Description:  Compare two names without regard to case: <0, 0 or >0.
// Parameter:    const char *left                 first name
//               const char *right                second name
// Return:       int                              <0, 0 or >0
//-------------------------------------------------------------------------------------------------
static int name_compare(const char *left, const char *right)
{
    while (*left != '\0' && fold_case(*left) == fold_case(*right)) {
        ++left;
        ++right;
    }
    return (int)(unsigned char)fold_case(*left) -
           (int)(unsigned char)fold_case(*right);
}

//-------------------------------------------------------------------------------------------------
// Function:     before
// Description:  Order of two nodes in a tree: by name (then by module address) or by module
//               address only.
// Parameter:    uint16_t a                       first node number
//               uint16_t b                       second node number
//               int by_name                      non-zero: name order
// Return:       int                              Non-zero when node a comes before node b.
//-------------------------------------------------------------------------------------------------
static int before(uint16_t a, uint16_t b, int by_name)
{
    const uint8_t *na = node_of(a);
    const uint8_t *nb = node_of(b);

    if (by_name) {
        int c = name_compare((const char *)Q9X_PbGet32(na, Q9X_MD_NAME),
                             (const char *)Q9X_PbGet32(nb, Q9X_MD_NAME));

        if (c != 0)
            return c < 0;
    }
    return Q9X_PbGet32(na, Q9X_MD_MODULE) < Q9X_PbGet32(nb, Q9X_MD_MODULE);
}

//-------------------------------------------------------------------------------------------------
// Function:     sort_order
// Description:  Insertion sort of order[first..first+n).
// Parameter:    uint32_t first                   first index
//               uint32_t n                       number of entries
//               int by_name                      non-zero: by name, else by address
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void sort_order(uint32_t first, uint32_t n, int by_name)
{
    uint32_t i;

    for (i = first + 1U; i < first + n; ++i) {
        uint16_t index = order[i];
        uint32_t k = i;

        while (k > first && before(index, order[k - 1U], by_name)) {
            order[k] = order[k - 1U];
            --k;
        }
        order[k] = index;
    }
}

//-------------------------------------------------------------------------------------------------
// Function:     build_tree
// Description:  Link the sorted nodes order[first..first+n) into a balanced tree.
// Parameter:    uint32_t first                   first index in order[]
//               uint32_t n                       number of nodes in the range
//               const uint8_t *parent            value of the parent field of the subtree root
//               const TreeLinks *links           which node fields to use
//               uint32_t *height                 receives the height of the subtree
// Return:       uint8_t *                        Root node of the subtree, NULL when n is 0.
//-------------------------------------------------------------------------------------------------
static uint8_t *build_tree(uint32_t first, uint32_t n, const uint8_t *parent,
                           const TreeLinks *links, uint32_t *height)
{
    uint32_t mid = n / 2U;
    uint32_t left_height;
    uint32_t right_height;
    uint8_t *node;
    uint8_t *left;
    uint8_t *right;

    if (n == 0U) {
        *height = 0U;
        return NULL;
    }
    node = node_of(order[first + mid]);
    left = build_tree(first, mid, node, links, &left_height);
    right = build_tree(first + mid + 1U, n - mid - 1U, node, links,
                       &right_height);
    Q9X_PbPut32(node, links->left, (uint32_t)left);
    Q9X_PbPut32(node, links->right, (uint32_t)right);
    Q9X_PbPut32(node, links->up, (uint32_t)parent);
    if (links->balance != 0U)
        Q9X_PbPut32(node, links->balance, right_height - left_height);
    *height = 1U + (left_height > right_height ? left_height : right_height);
    return node;
}

//-------------------------------------------------------------------------------------------------
// Function:     fill_node
// Description:  Fill the node of a used slot from its module header.
// Parameter:    uint32_t slot                    slot number
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void fill_node(uint32_t slot)
{
    const Q9X_ModDirEntry *entry = &Q9X_g.moddir.entries[slot];
    uint8_t *node = node_of(slot);

    memset(node, 0, Q9X_MD_NODE_SIZE);
    Q9X_PbPut32(node, Q9X_MD_NAME, (uint32_t)Q9X_ModDirName(entry));
    Q9X_PbPut32(node, Q9X_MD_OWNER, Q9X_PbGet32(entry->module, Q9X_MH_OWNER));
    Q9X_PbPut16(node, Q9X_MD_ACCESS, Q9X_PbGet16(entry->module, Q9X_MH_ACCESS));
    Q9X_PbPut16(node, Q9X_MD_LINKS, entry->link_count);
    Q9X_PbPut32(node, Q9X_MD_MODULE, (uint32_t)entry->module);
    Q9X_PbPut32(node, Q9X_MD_GROUP, (uint32_t)entry->module);
    Q9X_PbPut16(node, Q9X_MD_CHECK, Q9X_PbGet16(entry->module, Q9X_MH_PARITY));
    Q9X_PbPut32(node, Q9X_MD_SIZE, entry->info.size);
    Q9X_PbPut32(node, Q9X_MD_PARDIR, (uint32_t)Q9X_MdNodeDir(entry->dir));
}

//-------------------------------------------------------------------------------------------------
// Function:     fill_dir
// Description:  Fill the node of a directory; its link count (processes) stays.
// Parameter:    uint16_t number                  directory number
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void fill_dir(uint16_t number)
{
    const Q9X_ModSubDir *sub = &Q9X_g.moddir.dirs[number];
    uint8_t *node = Q9X_MdNodeDir(number);
    uint16_t links = Q9X_PbGet16(node, Q9X_MD_LINKS);

    memset(node, 0, Q9X_MD_NODE_SIZE);
    if (!sub->used)
        return;
    Q9X_PbPut32(node, Q9X_MD_NAME, (uint32_t)sub->name);
    Q9X_PbPut32(node, Q9X_MD_OWNER, sub->owner);
    Q9X_PbPut16(node, Q9X_MD_ACCESS, sub->perm);
    Q9X_PbPut16(node, Q9X_MD_LINKS, links);
    Q9X_PbPut32(node, Q9X_MD_STATUS, Q9X_MDS_DIRECTORY);
    /* The root is its own directory and parent. */
    Q9X_PbPut32(node, Q9X_MD_PARDIR, (uint32_t)Q9X_MdNodeDir(sub->parent));
    if (number == 0U)
        Q9X_PbPut32(node, Q9X_MD_PARENT, (uint32_t)node);
}

//-------------------------------------------------------------------------------------------------
// Function:     collect_slots
// Description:  Put the modules and then the sub-directories of one directory into order[],
//               preserving directory slot order.
// Parameter:    uint16_t number                  directory number
//               uint32_t *mods                   receives the number of modules (order[0..mods))
//               uint32_t *dirs                   receives the number of sub-directories (after the
//                                                modules)
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void collect_slots(uint16_t number, uint32_t *mods, uint32_t *dirs)
{
    const Q9X_ModDir *md = &Q9X_g.moddir;
    uint32_t n = 0U;
    uint32_t m = 0U;
    uint32_t i;

    for (i = 0U; i < md->capacity; ++i) {
        if (md->entries[i].module != NULL && md->entries[i].dir == number)
            order[n++] = (uint16_t)i;
    }
    for (i = 1U; i < Q9X_MODDIR_DIRS; ++i) {
        if (md->dirs[i].used && md->dirs[i].parent == number)
            order[n + m++] = (uint16_t)(md->capacity + i);
    }
    *mods = n;
    *dirs = m;
}

static void collect(uint16_t number, uint32_t *mods, uint32_t *dirs)
{
    collect_slots(number, mods, dirs);
    sort_order(0U, *mods, 1);
    sort_order(*mods, *dirs, 1);
}

//-------------------------------------------------------------------------------------------------
// Function:     rebuild
// Description:  Refill every node, relink the module and sub-directory trees of each directory and
//               the address tree of all modules (globals field Q9X_OG_MODULE_TREE).
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void rebuild(void)
{
    uint32_t n = 0U;
    uint32_t mods;
    uint32_t dirs;
    uint32_t height;
    uint32_t i;

    for (i = 0U; i < Q9X_g.moddir.capacity; ++i) {
        if (Q9X_g.moddir.entries[i].module == NULL)
            memset(node_of(i), 0, Q9X_MD_NODE_SIZE);
        else
            fill_node(i);
    }
    for (i = 0U; i < Q9X_MODDIR_DIRS; ++i)
        fill_dir((uint16_t)i);
    for (i = 0U; i < Q9X_MODDIR_DIRS; ++i) {
        uint8_t *dir = Q9X_MdNodeDir((uint16_t)i);

        if (!Q9X_g.moddir.dirs[i].used)
            continue;
        collect((uint16_t)i, &mods, &dirs);
        Q9X_PbPut32(dir, Q9X_MD_MODS,
                    (uint32_t)build_tree(0U, mods, dir, &name_links, &height));
        Q9X_PbPut32(dir, Q9X_MD_DIRS,
                    (uint32_t)build_tree(mods, dirs, dir, &name_links, &height));
        Q9X_PbPut32(dir, Q9X_MD_SIZE, (mods + dirs) * Q9X_MD_NODE_SIZE);
    }
    for (i = 0U; i < Q9X_g.moddir.capacity; ++i) {
        if (Q9X_g.moddir.entries[i].module != NULL)
            order[n++] = (uint16_t)i;
    }
    sort_order(0U, n, 0);
    Q9X_OsGlobalsPut32(Q9X_OG_MODULE_TREE,
                       (uint32_t)build_tree(0U, n, NULL, &addr_links, &height));
}

//-------------------------------------------------------------------------------------------------
// Function:     directory_changed
// Description:  Directory hook: rebuild after a change of the set, else one count.
// Parameter:    Q9X_ModDir *dir                  module directory
//               Q9X_ModDirEntry *entry           module directory entry
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void directory_changed(Q9X_ModDir *dir, Q9X_ModDirEntry *entry)
{
    if (entry == NULL) {
        rebuild();
        return;
    }
    Q9X_PbPut16(node_of((uint32_t)(entry - dir->entries)), Q9X_MD_LINKS,
                entry->link_count);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeInit
// Description:  Allocate the nodes, publish the root and follow the directory.
// Parameter:    void                             no parameter
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_MEMFUL
//-------------------------------------------------------------------------------------------------
uint32_t Q9X_MdNodeInit(void)
{
    uint32_t capacity = Q9X_g.moddir.capacity;
    uint32_t size = (capacity + Q9X_MODDIR_DIRS) * Q9X_MD_NODE_SIZE;

    if (capacity > Q9X_CFG_NMODULES)
        return Q9_ERR_PARAM;
    nodes = Q9X_KAlloc(size);
    if (nodes == NULL)
        return Q9_ERR_MEMFUL;
    memset(nodes, 0, size);
    root = Q9X_MdNodeDir(0U);
    Q9X_OsGlobalsPut32(Q9X_OG_MODULE_DIR, (uint32_t)root);
    rebuild();
    Q9X_g.moddir.changed = directory_changed;
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeRoot
// Description:  Root directory node.
// Parameter:    void                             no parameter
// Return:       uint8_t *                        root node
//-------------------------------------------------------------------------------------------------
uint8_t *Q9X_MdNodeRoot(void)
{
    return root;
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeUseDir
// Description:  Count one process more (+1) or less (-1) using a directory node.
// Parameter:    uint8_t *node                    directory node
//               int delta                        +1 or -1
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_MdNodeUseDir(uint8_t *node, int delta)
{
    if (node != NULL)
        Q9X_PbPut16(node, Q9X_MD_LINKS,
                    (uint16_t)(Q9X_PbGet16(node, Q9X_MD_LINKS) + delta));
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeSelect
// Description:  Make the current and alternate directory of a process (its process data, NULL =
//               root) the search and insert directories.
// Parameter:    const uint8_t *os_data           process data record
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_MdNodeSelect(const uint8_t *os_data)
{
    uint16_t current = 0U;
    uint16_t alternate = 0U;

    if (os_data != NULL && root != NULL) {
        current = Q9X_MdNodeDirNumber(
            (const uint8_t *)Q9X_PbGet32(os_data, Q9X_PDA_EXEC_DIR));
        alternate = Q9X_MdNodeDirNumber(
            (const uint8_t *)Q9X_PbGet32(os_data, Q9X_PDA_DATA_DIR));
    }
    Q9X_g.moddir.search[0] = current;
    Q9X_g.moddir.search[1] = alternate;
    Q9X_g.moddir.insert_dir = current;
}

//-------------------------------------------------------------------------------------------------
// Function:     caller_data
// Description:  os_data of the calling process (NULL at boot).
// Parameter:    void                             no parameter
// Return:       uint8_t *                        process data record or NULL
//-------------------------------------------------------------------------------------------------
static uint8_t *caller_data(void)
{
    return Q9X_g.sched.current != NULL ? Q9X_g.sched.current->os_data : NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:     dir_path
// Description:  Write the path of a directory ("/", "/a/b") into a buffer.
// Parameter:    uint16_t number                  directory number
//               char *buffer                     receives the NUL-terminated path
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void dir_path(uint16_t number, char *buffer)
{
    uint16_t chain[Q9X_MODDIR_DIRS];
    uint32_t depth = 0U;
    uint32_t length = 0U;

    while (number != 0U && depth < Q9X_MODDIR_DIRS) {
        chain[depth++] = number;
        number = Q9X_g.moddir.dirs[number].parent;
    }
    buffer[length++] = '/';
    while (depth != 0U) {
        const char *name = Q9X_g.moddir.dirs[chain[--depth]].name;

        while (*name != '\0')
            buffer[length++] = *name++;
        if (depth != 0U)
            buffer[length++] = '/';
    }
    buffer[length] = '\0';
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_getmdp
// Description:  Q$Getmdp: write the paths of the caller's current (execution) and alternate (data)
//               module directory into the two buffers.
// Parameter:    uint8_t *block                   parameter block (Q9X_GETMDP_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BPADDR.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_getmdp(uint8_t *block, void *context)
{
    char *exec_path = (char *)Q9X_PbGet32(block, Q9X_GETMDP_EXEC);
    char *data_path = (char *)Q9X_PbGet32(block, Q9X_GETMDP_DATA);

    (void)context;
    if (exec_path == NULL || data_path == NULL)
        return Q9_ERR_BPADDR;
    dir_path(Q9X_g.moddir.search[0], exec_path);
    dir_path(Q9X_g.moddir.search[1], data_path);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_gmoddr
// Description:  Q$Gmoddr: copy the nodes of the caller's current directory (first its
//               sub-directories, then its modules; edition 1 name order, edition 2 slot order), as many
//               whole nodes as fit into the byte count; the count is replaced by the bytes copied.
//               Edition 3 adds an in/out node cursor; zero starts a traversal.
// Parameter:    uint8_t *block                   parameter block (Q9X_GMODDR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK or Q9_ERR_BPADDR.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_gmoddr(uint8_t *block, void *context)
{
    uint8_t *buffer = (uint8_t *)Q9X_PbGet32(block, Q9X_GMODDR_BUFFER);
    uint32_t room = Q9X_PbGet32(block, Q9X_GMODDR_COUNT);
    uint32_t copied = 0U;
    uint32_t mods;
    uint32_t dirs;
    uint32_t i;

    (void)context;
    if (room != 0U && buffer == NULL)
        return Q9_ERR_BPADDR;
    /* Edition 1 retains its name-ordered ABI. Edition 2 exposes directory
     * slot order for tools that must preserve load/insertion order. */
    if (Q9X_PbGet16(block, Q9X_PB_EDITION) >= 2U)
        collect_slots(Q9X_g.moddir.search[0], &mods, &dirs);
    else
        collect(Q9X_g.moddir.search[0], &mods, &dirs);
    uint32_t cursor = Q9X_PbGet16(block, Q9X_PB_EDITION) >= 3U
        ? Q9X_PbGet32(block, Q9X_GMODDR_CURSOR) : 0U;
    for (i = cursor; i < mods + dirs && room - copied >= Q9X_MD_NODE_SIZE; ++i) {
        /* sub-directories (behind the modules in order[]) come first */
        uint32_t k = i < dirs ? mods + i : i - dirs;

        memcpy(buffer + copied, node_of(order[k]), Q9X_MD_NODE_SIZE);
        copied += Q9X_MD_NODE_SIZE;
    }
    if (Q9X_PbGet16(block, Q9X_PB_EDITION) >= 3U)
        Q9X_PbPut32(block, Q9X_GMODDR_CURSOR, i);
    Q9X_PbPut32(block, Q9X_GMODDR_COUNT, copied);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     may_change
// Description:  Non-zero when the caller may change directory number (owner or superuser).
// Parameter:    uint16_t number                  directory number
// Return:       int                              non-zero when allowed
//-------------------------------------------------------------------------------------------------
static int may_change(uint16_t number)
{
    const uint8_t *data = caller_data();
    uint32_t user = data != NULL ? Q9X_PbGet32(data, Q9X_PDA_USER) : 0U;

    return user == 0U || user == Q9X_g.moddir.dirs[number].owner;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_mkmdir
// Description:  Q$Mkmdir: create a module directory; the path is relative to the current directory
//               unless it starts with '/'.
// Parameter:    uint8_t *block                   parameter block (Q9X_MDIR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM,
//                                                Q9_ERR_MNF, Q9_ERR_KWNMOD or Q9_ERR_DIRFUL.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_mkmdir(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_MDIR_NAME);
    const uint8_t *data = caller_data();

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    return Q9X_ModDirMakeDir(&Q9X_g.moddir, path,
                             Q9X_PbGet16(block, Q9X_MDIR_PERM),
                             data != NULL ? Q9X_PbGet32(data, Q9X_PDA_USER)
                                          : 0U,
                             NULL);
}

//-------------------------------------------------------------------------------------------------
// Function:     change_dir
// Description:  Q$Chmdir / Q$Altmdir: make a directory the caller's current or alternate directory
//               (field of the process data), counting its use.
// Parameter:    uint8_t *block                   parameter block (Q9X_MDIR_*)
//               uint32_t field                   Q9X_PDA_EXEC_DIR or Q9X_PDA_DATA_DIR
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM or
//                                                Q9_ERR_MNF.
//-------------------------------------------------------------------------------------------------
static uint32_t change_dir(uint8_t *block, uint32_t field)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_MDIR_NAME);
    uint8_t *data = caller_data();
    uint16_t number;
    uint32_t error;

    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = Q9X_ModDirLookupDir(&Q9X_g.moddir, path, &number);
    if (error != Q9_ERR_OK || data == NULL)
        return error;
    Q9X_MdNodeUseDir((uint8_t *)Q9X_PbGet32(data, field), -1);
    Q9X_PbPut32(data, field, (uint32_t)Q9X_MdNodeDir(number));
    Q9X_MdNodeUseDir(Q9X_MdNodeDir(number), 1);
    Q9X_MdNodeSelect(data);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_chmdir
// Description:  Q$Chmdir: change the current module directory.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_chmdir(uint8_t *block, void *context)
{
    (void)context;
    return change_dir(block, Q9X_PDA_EXEC_DIR);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_altmdir
// Description:  Q$Altmdir: change the alternate module directory.
// Parameter:    uint8_t *block                   parameter block of the call
//               void *context                    register frame of the caller
// Return:       uint32_t                         Q9_ERR_OK or an error code
//-------------------------------------------------------------------------------------------------
static uint32_t svc_altmdir(uint8_t *block, void *context)
{
    (void)context;
    return change_dir(block, Q9X_PDA_DATA_DIR);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_delmdir
// Description:  Q$Delmdir: delete a module directory. It must be empty (QErr$DNE) and no process
//               may use it as current or alternate directory (QErr$ModBsy).
// Parameter:    uint8_t *block                   parameter block (Q9X_MDIR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM,
//                                                Q9_ERR_MNF, Q9_ERR_PARAM (root), Q9_ERR_PERMIT,
//                                                Q9_ERR_MODBSY or Q9_ERR_DNE.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_delmdir(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_MDIR_NAME);
    uint16_t number;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = Q9X_ModDirLookupDir(&Q9X_g.moddir, path, &number);
    if (error != Q9_ERR_OK)
        return error;
    if (number == 0U)
        return Q9_ERR_PARAM;
    if (!may_change(number))
        return Q9_ERR_PERMIT;
    if (Q9X_PbGet16(Q9X_MdNodeDir(number), Q9X_MD_LINKS) != 0U)
        return Q9_ERR_MODBSY;
    return Q9X_ModDirDeleteDir(&Q9X_g.moddir, number);
}

//-------------------------------------------------------------------------------------------------
// Function:     svc_cmdperm
// Description:  Q$Cmdperm: change the access permissions of a module directory.
// Parameter:    uint8_t *block                   parameter block (Q9X_MDIR_*)
//               void *context                    unused
// Return:       uint32_t                         Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM, Q9_ERR_MNF
//                                                or Q9_ERR_PERMIT.
//-------------------------------------------------------------------------------------------------
static uint32_t svc_cmdperm(uint8_t *block, void *context)
{
    const char *path = (const char *)Q9X_PbGet32(block, Q9X_MDIR_NAME);
    uint16_t perm = Q9X_PbGet16(block, Q9X_MDIR_PERM);
    uint16_t number;
    uint32_t error;

    (void)context;
    if (path == NULL)
        return Q9_ERR_BPADDR;
    error = Q9X_ModDirLookupDir(&Q9X_g.moddir, path, &number);
    if (error != Q9_ERR_OK)
        return error;
    if (!may_change(number))
        return Q9_ERR_PERMIT;
    Q9X_g.moddir.dirs[number].perm = perm;
    Q9X_PbPut16(Q9X_MdNodeDir(number), Q9X_MD_ACCESS, perm);
    return Q9_ERR_OK;
}

//-------------------------------------------------------------------------------------------------
// Function:     install
// Description:  Install one service for user-state and system-state callers.
// Parameter:    uint32_t code                    service code
//               Q9X_SvcHandler handler           handler routine
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, code,
                     (uint32_t)handler, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}

//-------------------------------------------------------------------------------------------------
// Function:     Q9X_MdNodeInstall
// Description:  Install Q$Getmdp, Q$Gmoddr and the module directory services.
// Parameter:    void                             no parameter
// Return:       void                             Nothing.
//-------------------------------------------------------------------------------------------------
void Q9X_MdNodeInstall(void)
{
    install(Q9_SVC_GETMDP, svc_getmdp);
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM,
                    Q9_SVC_GMODDR, (uint32_t)svc_gmoddr, 0U,
                    KERNEL_SERVICE_TAG, 1U, 3U);
    install(Q9_SVC_MKMDIR, svc_mkmdir);
    install(Q9_SVC_CHMDIR, svc_chmdir);
    install(Q9_SVC_DELMDIR, svc_delmdir);
    install(Q9_SVC_CMDPERM, svc_cmdperm);
    install(Q9_SVC_ALTMDIR, svc_altmdir);
}
