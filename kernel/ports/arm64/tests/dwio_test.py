#!/usr/bin/env python3
"""Real transport logic with a fake virtqueue device, ASan and UBSan."""
import os,subprocess
from pathlib import Path
root=Path(__file__).resolve().parents[1]
driver=root.parents[2]/'driver/remote/dwio'
out=root/'build/dwio-test';out.mkdir(parents=True,exist_ok=True)
source=out/'check.c'
source.write_text(r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "dwio.h"
#include "queue.h"
_Static_assert(sizeof(struct state)<=Q9A_DWIO_STATE_SIZE,"state capacity");
static unsigned int notifications[2],completions;
static unsigned char captured[8192];static unsigned int captured_size;
static uint64_t clock_value;
static int stall,bad_id,bad_count;
static uint64_t now(void) { return ++clock_value; }
static void barrier(void) { }
static int wait_for(struct state *s,uint64_t deadline) { return s->broken || now()>=deadline?-1:0; }
static int failed(struct state *s) { s->broken=1;return -1; }
static void offer(struct state *s,struct queue *q,unsigned int queue,unsigned int id) {
    (void)s;
    q->available[q->avail_index%QSIZE]=(uint16_t)id;q->avail_index++;
    notifications[queue]++;
    if(!queue || stall) return;
    unsigned int next=id,visited=0;
    for(;;) {
        assert(next<QSIZE && ++visited<=QSIZE);
        struct descriptor *d=&q->descriptors[next];
        assert(!(d->flags&~1U) && captured_size+d->length<=sizeof(captured));
        memcpy(captured+captured_size,(void *)(uintptr_t)d->address,d->length);
        captured_size+=d->length;
        if(!(d->flags&1)) break;
        next=d->next;
    }
    q->used[q->used_index%QSIZE]=(struct used_entry){bad_id?7:id,0};
    q->used_index+=(uint16_t)(bad_count?2:1);completions++;
}
#include "transfer.h"
static struct state device;
static unsigned char header[513],payload[4097],received[4096];
static void reset(void) {
    memset(&device,0,sizeof(device));memset(notifications,0,sizeof(notifications));
    captured_size=completions=0;clock_value=0;stall=bad_id=bad_count=0;
}
int main(void) {
    for(unsigned int i=0;i<sizeof(header);i++) header[i]=(unsigned char)(i*17+3);
    for(unsigned int i=0;i<sizeof(payload);i++) payload[i]=(unsigned char)(i*37+11);
    reset();
    /* Same 517 bytes: separate writes use two notifications; writev uses one. */
    assert(!transmit(&device,header,5,0,0,100));
    assert(!transmit(&device,payload,512,0,0,100));
    assert(notifications[1]==2 && completions==2 && captured_size==517);
    unsigned char baseline[517];memcpy(baseline,captured,sizeof(baseline));
    reset();assert(!transmit(&device,header,5,payload,512,100));
    assert(notifications[1]==1 && completions==1 && captured_size==517 && !memcmp(baseline,captured,517));
    const unsigned int sizes[]={1,511,512,513,4095,4096};
    for(unsigned int i=0;i<sizeof(sizes)/sizeof(*sizes);i++) {
        reset();assert(!transmit(&device,header,5,payload,sizes[i],100));
        assert(notifications[1]==1 && completions==1 && captured_size==sizes[i]+5);
        assert(!memcmp(captured,header,5) && !memcmp(captured+5,payload,sizes[i]));
        assert(device.tx.descriptors[0].address==(uintptr_t)device.tx_header);
        assert(device.tx.descriptors[1].address==(uintptr_t)device.tx_data);
    }
    reset();
    for(unsigned int i=0;i<70000;i++) {
        captured_size=0;
        assert(!transmit(&device,header,5,payload,1,100));
        assert(device.tx.seen==device.tx.used_index && device.tx.avail_index==device.tx.seen);
    }
    assert(notifications[1]==70000);
    reset();assert(!transmit(&device,payload,4096,0,0,100));
    assert(!device.tx.descriptors[0].flags && captured_size==4096);
    captured_size=0;assert(!transmit(&device,0,0,payload,7,100));assert(captured_size==7);
    unsigned int previous=notifications[1];assert(!transmit(&device,0,0,0,0,100));assert(notifications[1]==previous);
    reset();assert(transmit(&device,payload,4097,0,0,100)==-1 && !notifications[1]);
    reset();assert(transmit(&device,header,513,payload,1,100)==-1 && !notifications[1]);
    reset();bad_id=1;assert(transmit(&device,header,5,payload,1,100)==-1 && device.broken);
    reset();bad_count=1;assert(transmit(&device,header,5,payload,1,100)==-1 && device.broken);
    reset();stall=1;
    unsigned char saved_header[5],saved_payload[513];memcpy(saved_header,header,5);memcpy(saved_payload,payload,513);
    assert(transmit(&device,header,5,payload,513,3)==-1 && device.broken);
    memset(header,0,5);memset(payload,0,513);
    assert(!memcmp(device.tx_header,saved_header,5) && !memcmp(device.tx_data,saved_payload,513));
    assert(transmit(&device,header,5,payload,1,100)==-1 && notifications[1]==1);
    reset();
    for(unsigned int i=0;i<QSIZE;i++) {
        device.rx.used[i]=(struct used_entry){i,BUFSIZE};
        for(unsigned int j=0;j<BUFSIZE;j++) device.rx_buffers[i][j]=(unsigned char)((i*BUFSIZE+j)%251);
    }
    device.rx.used_index=QSIZE;
    assert(!receive(&device,received,1,100));assert(!receive(&device,received+1,513,100));
    assert(!receive(&device,received+514,4096-514,100));
    for(unsigned int i=0;i<4096;i++) assert(received[i]==i%251);
    assert(notifications[0]==7 && device.rx.seen==8);
    assert(receive(&device,received,1,3)==-1 && device.broken && notifications[0]==8);
    reset();device.rx.used_index=1;device.rx.used[0]=(struct used_entry){0,513};
    assert(receive(&device,received,1,100)==-1 && device.broken);
    reset();device.rx.used_index=1;device.rx.used[0]=(struct used_entry){8,1};
    assert(receive(&device,received,1,100)==-1 && device.broken);
    reset();device.rx.used_index=9;device.rx.used[0]=(struct used_entry){0,1};
    assert(receive(&device,received,1,100)==-1 && device.broken);
    reset();device.rx.used_index=1;device.rx.used[0]=(struct used_entry){0,0};
    assert(receive(&device,received,1,100)==-1 && device.broken);
    reset();device.rx.seen=65535;device.rx.used_index=0;device.rx.used[7]=(struct used_entry){3,1};
    device.rx_buffers[3][0]=123;
    assert(!receive(&device,received,1,100) && received[0]==123 && !device.rx.seen);
    return 0;
}
''')
subprocess.run([os.environ.get('Q9A_HOST_CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
 '-fsanitize=address,undefined','-g','-I'+str(root),'-I'+str(root.parents[1]/'native'),'-I'+str(root.parents[1]/'core'),'-I'+str(driver),str(source),'-o',str(out/'check')],check=True)
subprocess.run([str(out/'check')],check=True)
print('PASS DWIO: 2 -> 1 TX notifications/completions, 4096-byte payloads, 70,000 submissions, RX boundaries, timeouts and owned buffers; ASan/UBSan')
