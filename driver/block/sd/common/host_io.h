/* Register transport shared by the polling SD controllers. */
#pragma once
static uint32_t rd(struct q9_sd *s,unsigned r) { return s->io.read(s->io.context,r); }
static void wr(struct q9_sd *s,unsigned r,uint32_t v) { s->io.write(s->io.context,r,v); }
static uint32_t now(struct q9_sd *s) { return s->io.millis(s->io.context); }
static int fail(struct q9_sd *s,int error) { s->ready=0;s->error=error;return error; }
static void delay(struct q9_sd *s,uint32_t ms) { uint32_t t=now(s);while((uint32_t)(now(s)-t)<ms) {} }
