/* CPU-neutral run queues and deadline ordering for both Q9 runtimes. */
#ifndef Q9A_SCHEDULER_H
#define Q9A_SCHEDULER_H
#include <stdint.h>
/* Saturate the increment without demoting a task already above the cap. */
static inline uint16_t q9_sched_increment(uint16_t age, uint16_t maximum)
{
    uint16_t limit = maximum ? maximum : UINT16_MAX;
    return age < limit ? (uint16_t)(age + 1) : age;
}

static inline int q9a_sched_eligible(uint16_t priority, uint16_t age, uint16_t minimum)
{ return priority>=minimum && age>=minimum; }
static inline uint16_t q9a_sched_age(uint16_t priority, uint16_t age, uint16_t minimum, uint16_t maximum)
{
    if (!q9a_sched_eligible(priority,age,minimum)) return age;
    if (maximum && priority>maximum) return priority;
    if (maximum && age > maximum) return maximum;
    return q9_sched_increment(age, maximum);
}

struct q9_sched_link {
    struct q9_sched_link *next, *prev;
};

/* First member of each kernel-owned process record. */
struct q9_sched_node {
    struct q9_sched_link link;
    uint16_t priority, age;
    uint64_t deadline;
};

enum q9_sched_aging { Q9_SCHED_AGE_ALL, Q9_SCHED_AGE_ELIGIBLE };

static inline void q9_sched_init(struct q9_sched_link *link)
{
    link->next = link->prev = link;
}

static inline struct q9_sched_link *q9_sched_first(const struct q9_sched_link *queue)
{
    return queue->next != queue ? queue->next : 0;
}

static inline struct q9_sched_link *q9_sched_next(const struct q9_sched_link *queue,
                                                  const struct q9_sched_link *node)
{
    return node->next != queue ? node->next : 0;
}

static inline void q9_sched_remove(struct q9_sched_link *node)
{
    if (!node->next || node->next == node) return;
    node->prev->next = node->next;
    node->next->prev = node->prev;
    q9_sched_init(node);
}

static inline void q9_sched_insert_before(struct q9_sched_link *before,
                                           struct q9_sched_link *node)
{
    node->prev = before->prev;
    node->next = before;
    before->prev->next = node;
    before->prev = node;
}

static inline void q9_sched_append(struct q9_sched_link *queue,
                                    struct q9_sched_node *node)
{
    if (!queue->next) q9_sched_init(queue);
    q9_sched_insert_before(queue, &node->link);
}

/* Keep arrival order on equal age or deadline and fast-path ordered appends. */
static inline void q9_sched_insert(struct q9_sched_link *queue,
                                   struct q9_sched_node *node, int timed)
{
    if (!queue->next) q9_sched_init(queue);
    uint64_t key = timed ? node->deadline : UINT16_MAX - node->age;
    struct q9_sched_link *pos = queue;
    if (queue->prev != queue) {
        const struct q9_sched_node *tail = (const void *)queue->prev;
        uint64_t tail_key = timed ? tail->deadline : UINT16_MAX - tail->age;
        if (tail_key > key) {
            for (pos = queue->next; pos != queue; pos = pos->next) {
                const struct q9_sched_node *other = (const void *)pos;
                uint64_t other_key = timed ? other->deadline : UINT16_MAX - other->age;
                if (other_key > key) break;
            }
        }
    }
    q9_sched_insert_before(pos, &node->link);
}

static inline void q9_sched_reorder(struct q9_sched_link *queue)
{
    for (struct q9_sched_link *link = q9_sched_first(queue); link;) {
        struct q9_sched_link *next = q9_sched_next(queue, link);
        struct q9_sched_node *node = (void *)link;
        const struct q9_sched_node *prev = link->prev == queue ? 0 : (const void *)link->prev;
        if (prev && prev->age < node->age) {
            q9_sched_remove(link);
            q9_sched_insert(queue, node, 0);
        }
        link = next;
    }
}

static inline void q9_sched_ready(struct q9_sched_link *queue,
                                  struct q9_sched_node *node, uint16_t minimum,
                                  uint16_t maximum, enum q9_sched_aging aging)
{
    q9_sched_remove(&node->link);
    for (struct q9_sched_link *link = q9_sched_first(queue); link;
         link = q9_sched_next(queue, link)) {
        struct q9_sched_node *other = (void *)link;
        other->age = aging == Q9_SCHED_AGE_ALL ? q9_sched_increment(other->age, maximum)
            : q9a_sched_age(other->priority, other->age, minimum, maximum);
    }
    if (aging == Q9_SCHED_AGE_ELIGIBLE && (minimum || maximum)) q9_sched_reorder(queue);
    node->age = node->priority;
    q9_sched_insert(queue, node, 0);
}

static inline struct q9_sched_link *q9_sched_pick(const struct q9_sched_link *queue,
        int (*eligible)(const void *, const void *), const void *context, int above)
{
    for (struct q9_sched_link *link = q9_sched_first(queue); link;
         link = q9_sched_next(queue, link)) {
        const struct q9_sched_node *node = (const void *)link;
        if ((int)node->priority > above && eligible(node, context)) return link;
    }
    return 0;
}

static inline struct q9_sched_link *q9_sched_due(const struct q9_sched_link *queue,
                                                uint64_t now)
{
    struct q9_sched_link *first = q9_sched_first(queue);
    const struct q9_sched_node *node = (const void *)first;
    return node && node->deadline != UINT64_MAX && now >= node->deadline ? first : 0;
}
/* Charge a slice without narrowing an elapsed count larger than the slice. */
static inline uint32_t q9_sched_charge(uint32_t remaining, uint64_t elapsed)
{
    return elapsed < remaining ? remaining - (uint32_t)elapsed : 0;
}
#endif
