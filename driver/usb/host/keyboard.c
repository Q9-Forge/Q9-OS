/* USB HID boot-keyboard translation into an SCF byte stream (US layout). */
#include "usb.h"
static void emit(struct q9_usb_bus *s,unsigned char c)
{
 unsigned int next=(s->head+1)%Q9_USB_QUEUE;
 if(next==s->tail) { s->dropped++;return; }
 s->queue[s->head]=c;s->head=next;
}
static int contains(const uint8_t *r,unsigned int key)
{ for(unsigned int i=2;i<8;i++) if(r[i]==key) return 1;return 0; }
static void key(struct q9_usb_bus *s,struct q9_usb_keyboard *k,unsigned int code)
{
 unsigned int shift=(k->modifiers&0x22)!=0,ctrl=(k->modifiers&0x11)!=0;
 unsigned char c=0;
 if(code>=4 && code<=29) {
  c=(unsigned char)('a'+code-4);
  if(ctrl) c=(unsigned char)(code-3);
  else if(shift^((k->locks&2)!=0)) c=(unsigned char)(c-'a'+'A');
 } else if(code>=30 && code<=39) {
  static const char normal[]="1234567890",upper[]="!@#$%^&*()";
  c=(unsigned char)(shift?upper[code-30]:normal[code-30]);
 } else {
  switch(code) {
  case 40:case 88:c='\r';break;
  case 41:c=27;break;case 42:c=8;break;case 43:c='\t';break;
  case 44:if(ctrl) { emit(s,0);return; }c=' ';break;
  case 45:c=shift?'_':'-';break;case 46:c=shift?'+':'=';break;
  case 47:c=ctrl?27:shift?'{':'[';break;case 48:c=ctrl?29:shift?'}':']';break;
  case 49:c=ctrl?28:shift?'|':'\\';break;case 51:c=shift?':':';';break;
  case 52:c=shift?'"':'\'';break;case 53:c=shift?'~':'`';break;
  case 54:c=shift?'<':',';break;case 55:c=shift?'>':'.';break;
  case 56:c=shift?'?':'/';break;case 76:c=127;break;
  case 79:case 80:case 81:case 82:
   emit(s,27);emit(s,'[');emit(s,code==79?'C':code==80?'D':code==81?'B':'A');return;
  default:return;
  }
 }
 if(k->modifiers&0x44) emit(s,27);
 emit(s,c);
}
void q9_usb_keyboard_report(struct q9_usb_bus *s,struct q9_usb_keyboard *k,const uint8_t r[8],unsigned int count,uint32_t now)
{
 if(count!=8) { s->errors++;return; }
 for(unsigned int i=2;i<8;i++) if(r[i] && r[i]<4) return; /* rollover/error: retain previous state */
 k->modifiers=r[0];
 for(unsigned int i=2;i<8;i++) if(r[i] && !contains(k->previous,r[i])) {
  int duplicate=0;for(unsigned int j=2;j<i;j++) if(r[j]==r[i]) duplicate=1;
  if(duplicate) continue;
  if(r[i]==57) k->locks^=2;
  else if(r[i]==83) k->locks^=1;
  else { key(s,k,r[i]);k->repeat_key=r[i];k->repeat_at=now+500; }
 }
 if(k->repeat_key && !contains(r,k->repeat_key)) k->repeat_key=0;
 for(unsigned int i=0;i<8;i++) k->previous[i]=r[i];
}
void q9_usb_keyboard_repeat(struct q9_usb_bus *s,struct q9_usb_keyboard *k,uint32_t now)
{
 if(k->repeat_key && (int32_t)(now-k->repeat_at)>=0) {
  key(s,k,k->repeat_key);k->repeat_at=now+33;
 }
}
