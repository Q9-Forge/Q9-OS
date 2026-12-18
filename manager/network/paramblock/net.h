#pragma once
#include "../common/module.h"
struct q9_net_job;
int q9_socket_path(struct q9_net_job *,void *);
int q9_net_attach(struct q9a_driver_instance dev,uint32_t (*millis)(void),uint32_t *lease);
int q9_net_start_worker(struct q9a_driver_instance dev,uint32_t (*millis)(void),
                        q9_net_entry entry,void *data,uint32_t *lease);
