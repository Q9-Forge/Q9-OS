/* Materialize the selector's SCF template as an independent native descriptor.
 * All path/LU options, binding offsets and driver extensions stay intact. */
#ifndef Q9A_DESCRIPTOR_INSTANCE_H
#define Q9A_DESCRIPTOR_INSTANCE_H
#include "descriptor.h"
#include "../core/module_format.h"

static inline size_t descriptor_instance_size(const struct q9a_module_view *source,
                                               const struct q9a_instance_request *request)
{
    unsigned n=1;
    while(n<sizeof request->name && request->name[n]) ++n;
    if(n==1 || n==sizeof request->name || request->name[0]!='/' ||
       source->name>UINT32_MAX-64 || source->name>=source->size) return 0;
    /* n includes the terminating NUL in the module name, without the slash. */
    return (source->name+n+4u+15u)&~15u;
}

static inline int descriptor_instance_build(uint8_t *image,size_t size,
    const struct q9a_module_view *source,const struct q9a_instance_request *request)
{
    struct q9a_descriptor parsed;
    if(!size || size!=descriptor_instance_size(source,request) ||
       !q9a_descriptor_parse(source,&parsed) || !parsed.count) return 0;
    for(unsigned i=0;i<source->name;i++) image[i]=source->image[i];
    for(unsigned i=source->name;i<size;i++) image[i]=0;
    for(unsigned i=1;request->name[i];i++) image[source->name+i-1]=request->name[i];
    uint8_t *common=image+source->entry;
    for(unsigned i=0;i<8;i++) {
        common[i]=(uint8_t)((uint64_t)request->port>>(8*i));
        common[28+i]=0; /* no selector table or count on the instance */
    }
    for(unsigned i=0;i<4;i++) image[4+i]=(uint8_t)(size>>(8*i));
    uint16_t parity=0xffff;
    for(unsigned i=0;i<86;i+=2) parity^=q9a_read16(image+i);
    image[86]=(uint8_t)parity;
    image[87]=(uint8_t)(parity>>8);
    uint32_t crc=q9_crc24_update(image,size-3,Q9_CRC24_START)^0xffffff;
    image[size-3]=(uint8_t)(crc>>16);
    image[size-2]=(uint8_t)(crc>>8);
    image[size-1]=(uint8_t)crc;
    return q9a_module_integrity(image,size);
}
#endif
