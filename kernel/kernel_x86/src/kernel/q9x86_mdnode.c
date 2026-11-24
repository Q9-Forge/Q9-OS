/*
 * File:        q9x86_mdnode.c
 * Description: Module directory nodes in the Q9 layout. Node i
 *              belongs to slot i of the kernel's module directory; the
 *              directory nodes (root first) follow the module nodes. When
 *              the set of modules or directories changes, all nodes and
 *              trees are rebuilt (balanced from sorted order); a link
 *              count change only updates that node. Also the services
 *              that work on module directories.
 * Owner:       afoe
 * Version:     0.1.0
 * Date:        2026-11-15
 *
 * Edition history:
 *   Ed.  Date        Who   Description
 *   1    2026-11-15  fbl   Initial version.
 *   2    2026-11-17  fbl   Module sub-directories: directory nodes with
 *                          their module and sub-directory trees, the
 *                          process's current and alternate directory,
 *                          Q$Mkmdir, Q$Chmdir, Q$Delmdir, Q$Cmdperm,
 *                          Q$Altmdir; Q$Getmdp gives real paths, Q$Gmoddr
 *                          copies the current directory.
 */

#include "q9x86_mdnode.h"
#include "q9x86_config.h"
#include "q9x86_errno.h"
#include "q9x86_moddir.h"
#include "q9x86_osproc.h"
#include "q9x86_string.h"
#include "q9x86_svcnum.h"
#include "q9x86_sysglob.h"

#define KERNEL_SERVICE_TAG 0x51395356U  /* same tag as in q9x86_svc.c */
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

/* Node number i (module slot, or capacity + directory number). */
static uint8_t *node_of(uint32_t index)
{
    return nodes + index * Q9X_MD_NODE_SIZE;
}

/* See q9x86_mdnode.h. */
uint8_t *Q9X_MdNodeDir(uint16_t number)
{
    return node_of(Q9X_g.moddir.capacity + number);
}

/* See q9x86_mdnode.h. */
uint8_t *Q9X_MdNodeOf(const Q9X_ModDirEntry *entry)
{
    if (nodes == NULL || entry == NULL || entry < Q9X_g.moddir.entries ||
        entry >= Q9X_g.moddir.entries + Q9X_g.moddir.capacity)
        return NULL;
    return node_of((uint32_t)(entry - Q9X_g.moddir.entries));
}

/* See q9x86_mdnode.h. */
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

/* Fold an ASCII letter to lower case (module names ignore case). */
static char fold_case(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

/* Compare two names without regard to case: <0, 0 or >0. */
static int name_compare(const char *left, const char *right)
{
    while (*left != '\0' && fold_case(*left) == fold_case(*right)) {
        ++left;
        ++right;
    }
    return (int)(unsigned char)fold_case(*left) -
           (int)(unsigned char)fold_case(*right);
}

/*
 * before
 * Order of two nodes in a tree: by name (then by module address) or by
 * module address only.
 *
 * Parameters:
 *   a, b    - node numbers
 *   by_name - non-zero: name order
 * Returns:
 *   Non-zero when node a comes before node b.
 */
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

/* Insertion sort of order[first..first+n). */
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

/*
 * build_tree
 * Link the sorted nodes order[first..first+n) into a balanced tree.
 *
 * Parameters:
 *   first, n - range in order[]
 *   parent   - value of the parent field of the subtree root
 *   links    - which node fields to use
 *   height   - receives the height of the subtree
 * Returns:
 *   Root node of the subtree, NULL when n is 0.
 */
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

/* Fill the node of a used slot from its module header. */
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

/* Fill the node of a directory; its link count (processes) stays. */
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

/*
 * collect
 * Put the modules and then the sub-directories of one directory into
 * order[], each part sorted by name.
 *
 * Parameters:
 *   number - directory number
 *   mods   - receives the number of modules (order[0..mods))
 *   dirs   - receives the number of sub-directories (after the modules)
 * Returns:
 *   Nothing.
 */
static void collect(uint16_t number, uint32_t *mods, uint32_t *dirs)
{
    const Q9X_ModDir *md = &Q9X_g.moddir;
    uint32_t n = 0U;
    uint32_t m = 0U;
    uint32_t i;

    for (i = 0U; i < md->capacity; ++i) {
        if (md->entries[i].module != NULL && md->entries[i].dir == number)
            order[n++] = (uint16_t)i;
    }
    sort_order(0U, n, 1);
    for (i = 1U; i < Q9X_MODDIR_DIRS; ++i) {
        if (md->dirs[i].used && md->dirs[i].parent == number)
            order[n + m++] = (uint16_t)(md->capacity + i);
    }
    sort_order(n, m, 1);
    *mods = n;
    *dirs = m;
}

/*
 * rebuild
 * Refill every node, relink the module and sub-directory trees of each
 * directory and the address tree of all modules (globals +0x78).
 *
 * Parameters:
 *   None.
 * Returns:
 *   Nothing.
 */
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

/* Directory hook: rebuild after a change of the set, else one count. */
static void directory_changed(Q9X_ModDir *dir, Q9X_ModDirEntry *entry)
{
    if (entry == NULL) {
        rebuild();
        return;
    }
    Q9X_PbPut16(node_of((uint32_t)(entry - dir->entries)), Q9X_MD_LINKS,
                entry->link_count);
}

/* See q9x86_mdnode.h. */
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

/* See q9x86_mdnode.h. */
uint8_t *Q9X_MdNodeRoot(void)
{
    return root;
}

/* See q9x86_mdnode.h. */
void Q9X_MdNodeUseDir(uint8_t *node, int delta)
{
    if (node != NULL)
        Q9X_PbPut16(node, Q9X_MD_LINKS,
                    (uint16_t)(Q9X_PbGet16(node, Q9X_MD_LINKS) + delta));
}

/* See q9x86_mdnode.h. */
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

/* os_data of the calling process (NULL at boot). */
static uint8_t *caller_data(void)
{
    return Q9X_g.sched.current != NULL ? Q9X_g.sched.current->os_data : NULL;
}

/*
 * dir_path
 * Write the path of a directory ("/", "/a/b") into a buffer.
 *
 * Parameters:
 *   number - directory number
 *   buffer - receives the NUL-terminated path
 * Returns:
 *   Nothing.
 */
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

/*
 * svc_getmdp
 * Q$Getmdp: write the paths of the caller's current (execution) and
 * alternate (data) module directory into the two buffers.
 *
 * Parameters:
 *   block   - parameter block (Q9X_GETMDP_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_BPADDR.
 */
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

/*
 * svc_gmoddr
 * Q$Gmoddr: copy the nodes of the caller's current directory (first its
 * sub-directories, then its modules, each in name order) into the
 * buffer, as many whole nodes as fit into the byte count; the count is
 * replaced by the bytes copied.
 *
 * Parameters:
 *   block   - parameter block (Q9X_GMODDR_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK or Q9_ERR_BPADDR.
 */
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
    collect(Q9X_g.moddir.search[0], &mods, &dirs);
    for (i = 0U; i < mods + dirs && room - copied >= Q9X_MD_NODE_SIZE; ++i) {
        /* sub-directories (behind the modules in order[]) come first */
        uint32_t k = i < dirs ? mods + i : i - dirs;

        memcpy(buffer + copied, node_of(order[k]), Q9X_MD_NODE_SIZE);
        copied += Q9X_MD_NODE_SIZE;
    }
    Q9X_PbPut32(block, Q9X_GMODDR_COUNT, copied);
    return Q9_ERR_OK;
}

/* Non-zero when the caller may change directory number (owner or
 * superuser). */
static int may_change(uint16_t number)
{
    const uint8_t *data = caller_data();
    uint32_t user = data != NULL ? Q9X_PbGet32(data, Q9X_PDA_USER) : 0U;

    return user == 0U || user == Q9X_g.moddir.dirs[number].owner;
}

/*
 * svc_mkmdir
 * Q$Mkmdir: create a module directory; the path is relative to the
 * current directory unless it starts with '/'.
 *
 * Parameters:
 *   block   - parameter block (Q9X_MDIR_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM, Q9_ERR_MNF, Q9_ERR_KWNMOD or
 *   Q9_ERR_DIRFUL.
 */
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

/*
 * change_dir
 * Q$Chmdir / Q$Altmdir: make a directory the caller's current or
 * alternate directory (field of the process data), counting its use.
 *
 * Parameters:
 *   block - parameter block (Q9X_MDIR_*)
 *   field - Q9X_PDA_EXEC_DIR or Q9X_PDA_DATA_DIR
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM or Q9_ERR_MNF.
 */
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

/* Q$Chmdir: change the current module directory. */
static uint32_t svc_chmdir(uint8_t *block, void *context)
{
    (void)context;
    return change_dir(block, Q9X_PDA_EXEC_DIR);
}

/* Q$Altmdir: change the alternate module directory. */
static uint32_t svc_altmdir(uint8_t *block, void *context)
{
    (void)context;
    return change_dir(block, Q9X_PDA_DATA_DIR);
}

/*
 * svc_delmdir
 * Q$Delmdir: delete a module directory. It must be empty (QErr$DNE) and
 * no process may use it as current or alternate directory (QErr$ModBsy).
 *
 * Parameters:
 *   block   - parameter block (Q9X_MDIR_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM, Q9_ERR_MNF, Q9_ERR_PARAM (root),
 *   Q9_ERR_PERMIT, Q9_ERR_MODBSY or Q9_ERR_DNE.
 */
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

/*
 * svc_cmdperm
 * Q$Cmdperm: change the access permissions of a module directory.
 *
 * Parameters:
 *   block   - parameter block (Q9X_MDIR_*)
 *   context - unused
 * Returns:
 *   Q9_ERR_OK, Q9_ERR_BPADDR, Q9_ERR_BNAM, Q9_ERR_MNF or Q9_ERR_PERMIT.
 */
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

/* Install one service for user-state and system-state callers. */
static void install(uint32_t code, Q9X_SvcHandler handler)
{
    (void)Q9X_SvcSet(&Q9X_g.svc, Q9X_SVC_USER | Q9X_SVC_SYSTEM, code,
                     (uint32_t)handler, 0U, KERNEL_SERVICE_TAG,
                     Q9X_SVC_EDITION, Q9X_SVC_EDITION);
}

/* See q9x86_mdnode.h. */
void Q9X_MdNodeInstall(void)
{
    install(Q9_SVC_GETMDP, svc_getmdp);
    install(Q9_SVC_GMODDR, svc_gmoddr);
    install(Q9_SVC_MKMDIR, svc_mkmdir);
    install(Q9_SVC_CHMDIR, svc_chmdir);
    install(Q9_SVC_DELMDIR, svc_delmdir);
    install(Q9_SVC_CMDPERM, svc_cmdperm);
    install(Q9_SVC_ALTMDIR, svc_altmdir);
}
