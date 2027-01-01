/* HID boot keyboard and mouse report translation. The built-in layout is US;
 * setkey can install another layout for letter, digit and punctuation keys. */
#include "hid.h"
#include "../../include/q9keys.h"
#include "../../include/q9errno.h"
#define Q9_HID_LOCK_CAPS 2U /* q9_hid_keyboard.locks bit toggled by Caps Lock */
#include "../video/winman/window.h"
static void emit(struct q9_hid_input *s,unsigned c)
{
 unsigned int next=(s->head+1)%Q9_HID_KEY_QUEUE;
 if(next==s->tail) { s->dropped++;return; }
 s->queue[s->head]=c;s->head=next;
}
/* Send a layout character as UTF-8, all of its bytes or none. */
static void emit_character(struct q9_hid_input *s,unsigned char c)
{
 unsigned char bytes[3];unsigned n=0;
 if(c==Q9_KEYMAP_EURO) { bytes[n++]=0xe2;bytes[n++]=0x82;bytes[n++]=0xac; }
 else if(c>=Q9_KEYMAP_LATIN) { bytes[n++]=(unsigned char)(0xc0|c>>6);bytes[n++]=(unsigned char)(0x80|(c&63)); }
 else bytes[n++]=c;
 if((s->tail+Q9_HID_KEY_QUEUE-s->head-1)%Q9_HID_KEY_QUEUE<n) { s->dropped++;return; }
 for(unsigned i=0;i<n;i++) emit(s,bytes[i]);
}
static int contains(const uint8_t *r,unsigned int key)
{ for(unsigned int i=2;i<8;i++) if(r[i]==key) return 1;return 0; }
/* Ctrl turns letters and @ to _ into control codes, as on the built-in layout. */
static unsigned char control_code(unsigned char c)
{
 if(c>='a' && c<='z') return (unsigned char)(c-'a'+1);
 if(c>='@' && c<='_') return (unsigned char)(c-'@');
 return c;
}
/* The modifier that selects the AltGr layer of the loaded layout, if any. */
static unsigned altgr_modifier(const struct q9_hid_input *s)
{ return s->keymap_loaded && (s->keymap.flags&Q9_KEYMAP_ALTGR) ? Q9_HID_RIGHT_ALT : 0; }
static void mapped(struct q9_hid_input *s,struct q9_hid_keyboard *k,unsigned int code)
{
 const struct q9_keymap *m=&s->keymap;
 unsigned altgr_key=altgr_modifier(s),altgr=(k->modifiers&altgr_key)!=0;
 unsigned shift=(k->modifiers&(Q9_HID_LEFT_SHIFT|Q9_HID_RIGHT_SHIFT))!=0;
 unsigned ctrl=(k->modifiers&(Q9_HID_LEFT_CTRL|Q9_HID_RIGHT_CTRL))!=0;
 if(((m->caps[code/8]>>(code%8))&1) && (k->locks&Q9_HID_LOCK_CAPS)) shift=!shift;
 unsigned char c=altgr?m->altgr[code]:shift?m->shift[code]:m->plain[code];
 if(!c) return;
 if(ctrl && !altgr) c=control_code(c);
 /* Alt without AltGr meaning sends an escape prefix, as on the built-in layout. */
 if(k->modifiers&(Q9_HID_LEFT_ALT|Q9_HID_RIGHT_ALT)&~altgr_key) emit(s,27);
 emit_character(s,c);
}
static void key(struct q9_hid_input *s,struct q9_hid_keyboard *k,unsigned int code)
{
 if(s->keymap_loaded && q9_keymap_assignable(code)) { mapped(s,k,code);return; }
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
  case 40:c='\r';break;
  case 41:c=27;break;case 42:c=8;break;case 43:c='\t';break;
  case 44:if(ctrl) { emit(s,0);return; }c=' ';break;
  case 45:c=shift?'_':'-';break;case 46:c=shift?'+':'=';break;
  case 47:c=ctrl?27:shift?'{':'[';break;case 48:c=ctrl?29:shift?'}':']';break;
  case 49:case 50:c=ctrl?28:shift?'|':'\\';break;case 51:c=shift?':':';';break;
  case 52:c=shift?'"':'\'';break;case 53:c=shift?'~':'`';break;
  case 54:c=shift?'<':',';break;case 55:c=shift?'>':'.';break;
  case 56:c=shift?'?':'/';break;
  default: {
   unsigned bytes=q9_keyboard_bytes(code,!!(k->locks&1)^shift);
   /* Never leave a partial escape sequence in a full keyboard queue. */
   unsigned need=bytes>>24?4:bytes>>16?3:!!bytes;
   if(need>(s->tail+Q9_HID_KEY_QUEUE-1-s->head)%Q9_HID_KEY_QUEUE) { s->dropped++;return; }
   while(bytes) { emit(s,bytes&255);bytes>>=8; }
   return;
  }
  }
 }
 if(k->modifiers&0x44) emit(s,27);
 emit(s,c);
}
static unsigned shortcut(unsigned keycode,unsigned modifiers)
{
 /* CoCo Clear and Shift-Clear.
  * Keep these distinct from the form-feed byte used to clear the screen. */
 if(keycode==0x9c || keycode==0xd8)
  return (modifiers&~0x22U)?0:(modifiers&0x22?WM_PREVIOUS:WM_NEXT);
 if((modifiers&0x11) && !(modifiers&~0x11U)) {
  if(keycode==79) return WM_NEXT;
  if(keycode==80) return WM_PREVIOUS;
 }
 if(!modifiers && keycode>=58 && keycode<=69) return WM_F1+keycode-58;
 if(!(modifiers&0x44)) return 0;
 if(keycode>=58 && keycode<=61) return WM_FIRST+keycode-58;
 switch(keycode) {
 case 43:return modifiers&0x22?WM_BACK:WM_SWITCH;
 case 40:return WM_MAX;
 case 23:return WM_TEXT;
 case 22:return WM_CASCADE;
 case 16:return WM_MOSAIC;
 case 10:return WM_GRID;
 case 11:return WM_HORIZONTAL;
 case 25:return WM_VERTICAL;
 case 7:return WM_DEV;
 case 79:return WM_RIGHT;
 case 80:return WM_LEFT;
 case 81:return WM_DOWN;
 case 82:return WM_UP;
 case 33:return WM_40;
 case 37:return WM_80;
 case 30:return WM_NATIVE;
 default:return 0;
 }
}
void q9_hid_keyboard_report(struct q9_hid_input *s,struct q9_hid_keyboard *k,const uint8_t r[8],uint32_t now)
{
 for(unsigned int i=2;i<8;i++) if(r[i] && r[i]<4) return; /* rollover/error: retain previous state */
 k->modifiers=r[0];
 for(unsigned int i=2;i<8;i++) if(r[i] && !contains(k->previous,r[i])) {
  int duplicate=0;for(unsigned int j=2;j<i;j++) if(r[j]==r[i]) duplicate=1;
  if(duplicate) continue;
  /* AltGr characters must not trigger window shortcuts. */
  unsigned event=s->window_keys?shortcut(r[i],k->modifiers&~altgr_modifier(s)):0;
  if(event) {emit(s,event);k->repeat_key=0;continue;}
  if(r[i]==57) k->locks^=2;
  else if(r[i]==83) k->locks^=1;
  else { key(s,k,r[i]);k->repeat_key=r[i];k->repeat_at=now+500; }
 }
 if(k->repeat_key && !contains(r,k->repeat_key)) k->repeat_key=0;
 for(unsigned int i=0;i<8;i++) k->previous[i]=r[i];
}
int q9_hid_keymap_set(struct q9_hid_input *s,const struct q9_keymap *map,size_t size)
{
 if(!map) { s->keymap_loaded=0;return 0; }
 if(!q9_keymap_valid(map,size)) return -Q9_ERR_PARAM;
 s->keymap_loaded=0;
 const uint8_t *from=(const uint8_t *)map;uint8_t *to=(uint8_t *)&s->keymap;
 for(size_t i=0;i<sizeof(*map);i++) to[i]=from[i];
 s->keymap_loaded=1;return 0;
}
int q9_hid_keymap_name(const struct q9_hid_input *s,char *name,size_t size)
{
 if(!name || size!=Q9_KEYMAP_NAME) return -Q9_ERR_PARAM;
 for(size_t i=0;i<Q9_KEYMAP_NAME;i++) name[i]=s->keymap_loaded?s->keymap.name[i]:i<2?"us"[i]:0;
 return 0;
}
void q9_hid_keyboard_repeat(struct q9_hid_input *s,struct q9_hid_keyboard *k,uint32_t now)
{
 if(k->repeat_key && (int32_t)(now-k->repeat_at)>=0) {
  key(s,k,k->repeat_key);k->repeat_at=now+33;
 }
}

static void motion(struct q9_hid_input *s,unsigned dx,unsigned dy,unsigned wheel)
{
 unsigned buttons=0;
 for (const struct q9_hid_mouse *m = s->mice; m; m = m->next) buttons |= m->buttons;
 unsigned next=(s->motion_in+1)%32;
 if(next==s->motion_out) { s->motion_out=(s->motion_out+1)%32;s->dropped++; }
 s->motion[s->motion_in]=s->mice ? (UINT64_C(1)<<32)|buttons|(dx<<8)|(dy<<16)|(wheel<<24) : 0;
 s->motion_in=next;
}
int64_t q9_hid_mouse_event(struct q9_hid_input *s)
{
 if(s->motion_in==s->motion_out) return -1;
 uint64_t event=s->motion[s->motion_out];s->motion_out=(s->motion_out+1)%32;
 return (int64_t)event;
}
int q9_hid_getchar(struct q9_hid_input *s)
{ if(s->tail==s->head) return -1;int c=s->queue[s->tail];s->queue[s->tail]=0;s->tail=(s->tail+1)%Q9_HID_KEY_QUEUE;return c; }

void q9_hid_mouse_attach(struct q9_hid_input *input, struct q9_hid_mouse *mouse)
{
    mouse->buttons = 0;
    mouse->next = input->mice;
    input->mice = mouse;
    motion(input, 0, 0, 0);
}

void q9_hid_mouse_detach(struct q9_hid_input *input, struct q9_hid_mouse *mouse)
{
    struct q9_hid_mouse **link = &input->mice;
    while (*link && *link != mouse) link = &(*link)->next;
    if (!*link) return;
    *link = mouse->next;
    mouse->next = NULL;
    mouse->buttons = 0;
    motion(input, 0, 0, 0);
}

void q9_hid_mouse_report(struct q9_hid_input *input, struct q9_hid_mouse *mouse,
                         uint8_t buttons, uint8_t dx, uint8_t dy, uint8_t wheel)
{
    mouse->buttons = buttons & 7;
    motion(input, dx, dy, wheel);
}
