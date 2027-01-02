/* IOMan attachment lifecycle with ABI-specific descriptor and manager calls. */
#ifndef Q9_IO_ATTACHMENT_H
#define Q9_IO_ATTACHMENT_H

enum q9_attachment_type {
    Q9_ATTACH_MANAGER = 13,
    Q9_ATTACH_DRIVER = 14
};

typedef int (*q9_attachment_link)(void *, const char *, unsigned, void *);

static inline int q9_attachment_link_pair(q9_attachment_link link, void *context,
                                          const char *manager, void *manager_ref,
                                          const char *driver, void *driver_ref)
{
    int error = link(context, manager, Q9_ATTACH_MANAGER, manager_ref);
    if (!error && driver)
        error = link(context, driver, Q9_ATTACH_DRIVER, driver_ref);
    return error;
}

struct q9_attachment_ops {
    int (*prepare)(void *);
    int (*start)(void *);
    void (*publish)(void *);
    void (*discard)(void *);
};

/* Publish only after START succeeds. The adapter owns all partial resources
 * until publish and must release them on either failure path. */
/* Inline the dispatch so relocatable modules can use constant callback tables. */
static inline __attribute__((always_inline)) int q9_attachment_start(const struct q9_attachment_ops *ops, void *context)
{
    int error = ops->prepare(context);
    if (!error) error = ops->start(context);
    if (error) ops->discard(context);
    else ops->publish(context);
    return error;
}

#endif
