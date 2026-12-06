/* Shared ring-index operation; internal indices are native unsigned integers. */
#ifndef Q9_PIPE_RING_H
#define Q9_PIPE_RING_H
static unsigned int q9_pipe_next(unsigned int position,unsigned int capacity)
{ return position+1==capacity?0:position+1; }
#endif
