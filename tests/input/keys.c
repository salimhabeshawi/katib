// keys LAYOUT DELAY_MS KEYS : a physical-like keyboard. KEYS are positions on a US keyboard; ^ = Escape, % = Enter, @ = Ctrl+Alt+V
#define _GNU_SOURCE
#include "vk.h"
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static struct wl_seat *seat; static struct zwp_virtual_keyboard_manager_v1 *mgr;
static void g(void*d,struct wl_registry*r,uint32_t n,const char*i,uint32_t v){
 if(!strcmp(i,"wl_seat"))seat=wl_registry_bind(r,n,&wl_seat_interface,1);
 if(!strcmp(i,"zwp_virtual_keyboard_manager_v1"))mgr=wl_registry_bind(r,n,&zwp_virtual_keyboard_manager_v1_interface,1);}
static void gr(void*d,struct wl_registry*r,uint32_t n){}
static const struct wl_registry_listener l={g,gr};
static uint32_t now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000+t.tv_nsec/1000000;}
int main(int c,char**a){
 struct wl_display*d=wl_display_connect(0);struct wl_registry*r=wl_display_get_registry(d);wl_registry_add_listener(r,&l,0);wl_display_roundtrip(d);
 struct xkb_context*x=xkb_context_new(0);struct xkb_rule_names n={.layout=a[1]};struct xkb_keymap*m=xkb_keymap_new_from_names(x,&n,0);
 char*s=xkb_keymap_get_as_string(m,1);int f=memfd_create("k",0);write(f,s,strlen(s)+1);
 struct zwp_virtual_keyboard_v1*k=zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(mgr,seat);
 zwp_virtual_keyboard_v1_keymap(k,1,f,strlen(s)+1);wl_display_roundtrip(d);usleep(400000);
 const char*pos="1234567890-=..qwertyuiop[]..asdfghjkl;'`.\\zxcvbnm,./...",*sh="!.#$%.&*()_+..QWERTYUIOP{}..ASDFGHJKL:\"~.|ZXCVBNM<>?...";int D=atoi(a[2])*1000;
 for(const char*p=a[3];*p;p++){int code=0,mods=0;
  if(*p==' ')code=57;else if(*p=='^')code=1;else if(*p=='%')code=28;else if(*p=='@'){code=47;mods=4|8;}
  else if(*p!='.'&&strchr(pos,*p))code=2+strchr(pos,*p)-pos;else if(*p=='.')code=52;else{code=2+strchr(sh,*p)-sh;mods=1;}
  if(mods&1)zwp_virtual_keyboard_v1_key(k,now(),42,1);
  zwp_virtual_keyboard_v1_modifiers(k,mods,0,0,0);zwp_virtual_keyboard_v1_key(k,now(),code,1);wl_display_roundtrip(d);usleep(D/3);
  zwp_virtual_keyboard_v1_key(k,now(),code,0);if(mods&1)zwp_virtual_keyboard_v1_key(k,now(),42,0);zwp_virtual_keyboard_v1_modifiers(k,0,0,0,0);wl_display_roundtrip(d);usleep(D*2/3);}
 usleep(300000);return 0;}
