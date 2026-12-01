/* One queue head covers a header and payload, with one notification/completion. */
static int transmit(struct state *s, const unsigned char *header, unsigned int size,
                    const unsigned char *data, unsigned int count, uint64_t deadline)
{
    if(s->broken) return -1;
    if(!size) { header=data;size=count;data=0;count=0; }
    if(!size) return 0;
    if(!header || size>(count?sizeof(s->tx_header):sizeof(s->tx_data)) ||
        count>sizeof(s->tx_data) || (count && !data)) return failed(s);
    unsigned char *first=count?s->tx_header:s->tx_data;
    for(unsigned int i=0;i<size;i++) first[i]=header[i];
    for(unsigned int i=0;i<count;i++) s->tx_data[i]=data[i];
    s->tx.descriptors[0]=(struct descriptor){(uintptr_t)first,size,count?1:0,count?1:0};
    if(count) s->tx.descriptors[1]=(struct descriptor){(uintptr_t)s->tx_data,count,0,0};
    offer(s,&s->tx,1,0);
    while(s->tx.used_index==s->tx.seen) { if(wait_for(s,deadline)) return failed(s); }
    barrier();
    if((uint16_t)(s->tx.used_index-s->tx.seen)!=1) return failed(s);
    if(s->tx.used[s->tx.seen%QSIZE].id!=0) return failed(s);
    s->tx.seen++;return 0;
}
static int receive(struct state *s, unsigned char *p, unsigned int count, uint64_t deadline)
{
    if(s->broken) return -1;
    while(count) {
        if(s->rx_offset==s->rx_length) {
            if(s->rx_length) offer(s,&s->rx,0,s->rx_id);
            s->rx_length=s->rx_offset=0;
            while(s->rx.used_index==s->rx.seen) { if(wait_for(s,deadline)) return failed(s); }
            barrier();
            if((uint16_t)(s->rx.used_index-s->rx.seen)>QSIZE) return failed(s);
            s->rx_id=s->rx.used[s->rx.seen%QSIZE].id;
            s->rx_length=s->rx.used[s->rx.seen%QSIZE].length;s->rx.seen++;
            if(s->rx_id>=QSIZE || !s->rx_length || s->rx_length>BUFSIZE) return failed(s);
        }
        unsigned int chunk=s->rx_length-s->rx_offset;
        if(chunk>count) chunk=count;
        const unsigned char *source=s->rx_buffers[s->rx_id]+s->rx_offset;
        for(unsigned int i=0;i<chunk;i++) p[i]=source[i];
        s->rx_offset+=chunk;p+=chunk;count-=chunk;
    }
    return 0;
}
