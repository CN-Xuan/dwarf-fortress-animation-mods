/* Native resolved-layer observer. The default build is private QA only.
 * DA_PLAYTEST enables an exact-hash-gated manual preview without SDL IAT hooks.
 * Layer observers preserve registers and never change gameplay data. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "vendor/minhook/include/MinHook.h"

typedef struct lua_State lua_State;
typedef int (*LuaFn)(lua_State *);
static struct {
 double (*number)(lua_State *,int,int *);
 void (*table)(lua_State *,int,int);
 void (*field)(lua_State *,int,const char *);
 void (*integer)(lua_State *,int64_t);
 void (*boolean)(lua_State *,int);
 const char *(*string)(lua_State *,const char *,size_t);
 const char *(*tolstring)(lua_State *,int,size_t *);
 void (*closure)(lua_State *,LuaFn,int);
} L;
typedef struct {int x,y,w,h;} Rect;
typedef struct {uint32_t flags,padding;void *format;int w,h,pitch,padding2;void *pixels;} Surface;
_Static_assert(offsetof(Surface,w)==16 && offsetof(Surface,pixels)==32,"SDL2 surface prefix");
typedef int (*Blit)(Surface *,const Rect *,Surface *,Rect *);
typedef Surface *(*CreateSurface)(uint32_t,int,int,int,uint32_t,uint32_t,uint32_t,uint32_t);
typedef void (*RGBA)(uint32_t,const void *,uint8_t *,uint8_t *,uint8_t *,uint8_t *);
typedef int (*ColorMod)(Surface *,uint8_t *,uint8_t *,uint8_t *);
typedef int (*AlphaMod)(Surface *,uint8_t *);
typedef int (*BlendMode)(Surface *,int *);
#define LIMIT 512
#define MAX_SIDE 64
typedef struct {
 uintptr_t source,destination,caller;
 int sw,sh,dw,dh,pixels_ok,blend;
 int event;uintptr_t stack[12];int stack_count;
 uintptr_t unit,layer;int tile_x,tile_y;char token[128];
 Rect sr,dr;
 uint8_t color[4];size_t bytes;
 uint8_t pixels[MAX_SIDE*MAX_SIDE*4];
} Record;
static Record records[LIMIT];
static SRWLOCK lock=SRWLOCK_INIT;
static size_t count;
static volatile LONG active;
static volatile LONG64 calls,dropped;
static Blit original;
static CreateSurface original_create;
static RGBA get_rgba;
static ColorMod color_mod;
static AlphaMod alpha_mod;
static BlendMode blend_mode;
static void **slot;
static void **create_slot;
static uintptr_t base;
void *dwarf_actions_original_begin,*dwarf_actions_original_pixel,*dwarf_actions_original_end;
extern void dwarf_actions_layer_begin_stub(void),dwarf_actions_layer_pixel_stub(void),dwarf_actions_layer_end_stub(void);
typedef struct {uintptr_t r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,flags;} Registers;
_Static_assert(sizeof(Registers)==128,"Observer saved context size");
static int layer_hooks;
#ifdef DA_DF5317
#define DA_PLAYTEST_VERSION "0.2.0-playtest.2-5317"
#define DA_GAME_VERSION "53.17"
enum { LAYER_BEGIN_RVA=0x73b285, LAYER_PIXEL_RVA=0x73b61f, LAYER_END_RVA=0x73ba1d };
static const uint8_t layer_end_bytes[]={0x48,0x8b,0xce,0xff,0x15,0xa2,0x4d,0xec,0};
#else
#define DA_PLAYTEST_VERSION "0.2.0-playtest.1"
#define DA_GAME_VERSION "53.16"
enum { LAYER_BEGIN_RVA=0x721c95, LAYER_PIXEL_RVA=0x72202f, LAYER_END_RVA=0x72242d };
static const uint8_t layer_end_bytes[]={0x48,0x8b,0xce,0xff,0x15,0x92,0x33,0xec,0};
#endif
#ifdef DA_PLAYTEST
static int supported_game(void);
#endif
static uintptr_t watched_unit;
typedef void (*Present)(void *);
typedef int (*OutputSize)(void *,int *,int *);
typedef int (*ReadPixels)(void *,const Rect *,uint32_t,void *,int);
static Present original_present;
static OutputSize output_size;
static ReadPixels read_pixels;
static void **present_slot;
static SRWLOCK frame_lock=SRWLOCK_INIT;
static uint8_t *frame_pixels;
static int frame_width,frame_height,frame_error;
static volatile LONG frame_request,frame_serial;
static __thread Record *current_layer;
static __thread Surface current_destination;
static int readable(const void *ptr,size_t bytes){
 uintptr_t at=(uintptr_t)ptr,end=at+bytes;if(!at || end<at)return 0;
 while(at<end){MEMORY_BASIC_INFORMATION info;
  if(!VirtualQuery((void *)at,&info,sizeof(info)) || info.State!=MEM_COMMIT || (info.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return 0;
  DWORD p=info.Protect&255;
  if(p!=PAGE_READONLY && p!=PAGE_READWRITE && p!=PAGE_WRITECOPY && p!=PAGE_EXECUTE_READ && p!=PAGE_EXECUTE_READWRITE && p!=PAGE_EXECUTE_WRITECOPY)return 0;
  uintptr_t next=(uintptr_t)info.BaseAddress+info.RegionSize;if(next<=at)return 0;at=next<end?next:end;
 }return 1;
}
static int surface(Surface *p,Surface *out){
 if(!readable(p,sizeof(*p)))return 0;memcpy(out,p,sizeof(*p));
 return out->w>0 && out->h>0 && out->w<=2048 && out->h<=2048;
}
static void capture_pixels(Surface *p,const Surface *s,Record *r){
 if(!get_rgba || s->w>MAX_SIDE || s->h>MAX_SIDE || (s->flags&2) || !readable(s->format,20))return;
 uint8_t bytes=*((const uint8_t *)s->format+17);
 if(bytes<1 || bytes>4 || s->pitch<s->w*bytes || s->pitch>1048576 ||
    !readable(s->pixels,(size_t)s->pitch*s->h))return;
 for(int y=0;y<s->h;y++)for(int x=0;x<s->w;x++){
  uint32_t pixel=0;memcpy(&pixel,(const uint8_t *)s->pixels+(size_t)y*s->pitch+x*bytes,bytes);
  uint8_t *out=r->pixels+((size_t)y*s->w+x)*4;
  get_rgba(pixel,s->format,out,out+1,out+2,out+3);
 }
 r->bytes=(size_t)s->w*s->h*4;r->pixels_ok=1;
 r->color[0]=r->color[1]=r->color[2]=r->color[3]=255;
 if(color_mod)color_mod(p,r->color,r->color+1,r->color+2);
 if(alpha_mod)alpha_mod(p,r->color+3);
 if(blend_mode)blend_mode(p,&r->blend);
}
void dwarf_actions_layer_begin(const Registers *regs){
 current_layer=NULL;
 if(!InterlockedCompareExchange(&active,0,0))return;
 const uint8_t *rsp=(const uint8_t *)(regs+1);
 uintptr_t unit=0,entry=0,layer=0;
 if(!readable(rsp+0x78,8) || !readable(rsp+0x50,8))return;
 memcpy(&unit,rsp+0x78,8);if(unit!=watched_unit)return;
 if(!readable((void *)(regs->r13+0x68),8) || (*(const uint64_t *)(regs->r13+0x68)&1))return;
 memcpy(&entry,rsp+0x50,8);if(!readable((void *)entry,8))return;
 memcpy(&layer,(void *)entry,8);if(!readable((void *)layer,32))return;
 Surface dst;if(!surface((Surface *)regs->rsi,&dst) || dst.w>MAX_SIDE || dst.h>MAX_SIDE ||
    !readable(dst.format,20) || *((const uint8_t *)dst.format+17)!=4)return;
 AcquireSRWLockExclusive(&lock);
 if(count<LIMIT){Record *r=records+count++;memset(r,0,sizeof(*r));
  r->event=2;r->unit=unit;r->layer=layer;r->tile_x=(int)regs->r12;r->tile_y=(int)regs->r14;
  r->source=regs->r15;r->destination=regs->rsi;r->sw=dst.w;r->sh=dst.h;r->dw=dst.w;r->dh=dst.h;
  const char *str=(const char *)layer;size_t length=0,capacity=0;
  memcpy(&length,(const uint8_t *)layer+16,8);memcpy(&capacity,(const uint8_t *)layer+24,8);
  if(capacity>=16)memcpy(&str,(void *)layer,8);
  if(length<sizeof(r->token) && readable(str,length)){memcpy(r->token,str,length);r->token[length]=0;}
  r->pixels_ok=1;r->bytes=(size_t)dst.w*dst.h*4;
  current_layer=r;current_destination=dst;
 }else InterlockedIncrement64(&dropped);
 ReleaseSRWLockExclusive(&lock);
}
void dwarf_actions_layer_pixel(const Registers *regs){
 Record *r=current_layer;if(!r || !InterlockedCompareExchange(&active,0,0))return;
 uintptr_t start=(uintptr_t)current_destination.pixels;
 uintptr_t pixel=regs->rbx;if(pixel<start)return;
 size_t delta=pixel-start;if(current_destination.pitch<1)return;
 size_t y=delta/(size_t)current_destination.pitch,x=(delta%(size_t)current_destination.pitch)/4;
 if(x>=(size_t)r->sw || y>=(size_t)r->sh)return;
 uint8_t *out=r->pixels+(y*r->sw+x)*4;
 out[0]=(uint8_t)regs->r15;out[1]=(uint8_t)regs->r12;out[2]=(uint8_t)regs->r13;out[3]=(uint8_t)regs->rax;
}
void dwarf_actions_layer_end(const Registers *regs){(void)regs;current_layer=NULL;}
static int wrapped_blit(Surface *src,const Rect *sr,Surface *dst,Rect *dr){
 uintptr_t caller=(uintptr_t)__builtin_return_address(0);
 int result=original(src,sr,dst,dr);
 if(!InterlockedCompareExchange(&active,0,0))return result;
 InterlockedIncrement64(&calls);
 Surface s,d;
 if(result || !surface(src,&s) || !surface(dst,&d) || d.w>192 || d.h>192)return result;
 AcquireSRWLockExclusive(&lock);
 if(count<LIMIT){Record *r=records+count++;memset(r,0,sizeof(*r));
  r->source=(uintptr_t)src;r->destination=(uintptr_t)dst;r->caller=caller-base;
  r->sw=s.w;r->sh=s.h;r->dw=d.w;r->dh=d.h;
  r->sr=sr&&readable(sr,sizeof(*sr))?*sr:(Rect){0,0,s.w,s.h};
  r->dr=dr&&readable(dr,sizeof(*dr))?*dr:(Rect){0,0,d.w,d.h};
  capture_pixels(src,&s,r);
 }else InterlockedIncrement64(&dropped);
 ReleaseSRWLockExclusive(&lock);return result;
}
static Surface *wrapped_create(uint32_t flags,int w,int h,int depth,uint32_t r,uint32_t g,uint32_t b,uint32_t a){
 uintptr_t caller=(uintptr_t)__builtin_return_address(0);
 Surface *result=original_create(flags,w,h,depth,r,g,b,a);
 if(!InterlockedCompareExchange(&active,0,0) || !result || w>192 || h>192)return result;
 AcquireSRWLockExclusive(&lock);
 if(count<LIMIT){Record *rec=records+count++;memset(rec,0,sizeof(*rec));
  rec->event=1;rec->source=(uintptr_t)result;rec->sw=w;rec->sh=h;rec->caller=caller-base;
  void *frames[24];USHORT n=CaptureStackBackTrace(0,24,frames,NULL);
  for(USHORT i=0;i<n && rec->stack_count<12;i++){
   uintptr_t address=(uintptr_t)frames[i];
   if(address>=base && address-base<0x3000000)rec->stack[rec->stack_count++]=address-base;
  }
 }else InterlockedIncrement64(&dropped);
 ReleaseSRWLockExclusive(&lock);return result;
}
static int exchange(void **location,void *expected,void *replacement){
 DWORD old,ignored;
 if(!readable(location,8) || !VirtualProtect(location,8,PAGE_READWRITE,&old))return 0;
 void *seen=InterlockedCompareExchangePointer((void *volatile *)location,replacement,expected);
 int restored=VirtualProtect(location,8,old,&ignored)!=0;
 return seen==expected && restored;
}
static void wrapped_present(void *renderer){
 if(InterlockedExchange(&frame_request,0)){
  int w=0,h=0;uint8_t *pixels=NULL;int error=0;
  if(output_size(renderer,&w,&h) || w<1 || h<1 || w>4096 || h>2160)error=1;
  else {pixels=malloc((size_t)w*h*4);if(!pixels)error=2;else if(read_pixels(renderer,NULL,0x16762004,pixels,w*4))error=3;}
  AcquireSRWLockExclusive(&frame_lock);
  free(frame_pixels);frame_pixels=error?NULL:pixels;if(error)free(pixels);
  frame_width=w;frame_height=h;frame_error=error;InterlockedIncrement(&frame_serial);
  ReleaseSRWLockExclusive(&frame_lock);
 }
 original_present(renderer);
}
static void intfield(lua_State *s,const char *key,int64_t value){L.integer(s,value);L.field(s,-2,key);}
static void boolfield(lua_State *s,const char *key,int value){L.boolean(s,value);L.field(s,-2,key);}
static void strfield(lua_State *s,const char *key,const char *value){L.string(s,value,strlen(value));L.field(s,-2,key);}
/* Frame readback is available only in a build pinned to a private QA executable. */
#ifndef DA_PRIVATE_QA_EXE
#define DA_PRIVATE_QA_EXE L""
#endif
static int request_frame(lua_State *s){
 wchar_t path[1024];HMODULE self=NULL,sdl=GetModuleHandleW(L"SDL2.dll");int ok=0;
#ifdef DA_DF5317
 const uintptr_t present_rva=0x16006b0;
#else
 const uintptr_t present_rva=0x15e56c0;
#endif
 if(GetModuleFileNameW(NULL,path,1024) && !_wcsicmp(path,DA_PRIVATE_QA_EXE) && sdl){
#ifdef DA_DF5317
  if (!supported_game()){L.boolean(s,0);return 1;}
#endif
  base=(uintptr_t)GetModuleHandleW(NULL);present_slot=(void **)(base+present_rva);
  original_present=(Present)GetProcAddress(sdl,"SDL_RenderPresent");
  output_size=(OutputSize)GetProcAddress(sdl,"SDL_GetRendererOutputSize");
  read_pixels=(ReadPixels)GetProcAddress(sdl,"SDL_RenderReadPixels");
  if(original_present && output_size && read_pixels && readable(present_slot,8) &&
     (*present_slot==(void *)original_present || *present_slot==(void *)wrapped_present) &&
     GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)&wrapped_present,&self)){
   ok=*present_slot==(void *)wrapped_present || exchange(present_slot,(void *)original_present,(void *)wrapped_present);
   if(ok)InterlockedExchange(&frame_request,1);
  }
 }
 L.boolean(s,ok);return 1;
}
static int frame(lua_State *s){
 AcquireSRWLockShared(&frame_lock);L.table(s,0,5);
 intfield(s,"serial",InterlockedCompareExchange(&frame_serial,0,0));
 intfield(s,"width",frame_width);intfield(s,"height",frame_height);intfield(s,"error",frame_error);
 if(frame_pixels){L.string(s,(const char *)frame_pixels,(size_t)frame_width*frame_height*4);L.field(s,-2,"rgba");}
 ReleaseSRWLockShared(&frame_lock);return 1;
}
static int stop_frame(lua_State *s){
 InterlockedExchange(&frame_request,0);
 int ok=!present_slot || (readable(present_slot,8) && (*present_slot==(void *)original_present || exchange(present_slot,(void *)wrapped_present,(void *)original_present)));
 L.boolean(s,ok);return 1;
}
static int status(lua_State *s){
 L.table(s,0,5);boolfield(s,"active",InterlockedCompareExchange(&active,0,0));
 AcquireSRWLockShared(&lock);intfield(s,"records",count);ReleaseSRWLockShared(&lock);
 intfield(s,"calls",InterlockedCompareExchange64(&calls,0,0));intfield(s,"dropped",InterlockedCompareExchange64(&dropped,0,0));return 1;
}
static int arm(lua_State *s){
 wchar_t path[1024];HMODULE module=GetModuleHandleW(NULL),sdl=GetModuleHandleW(L"SDL2.dll"),self=NULL;
 int ok=0;const char *err="Only the exact Dwarf Actions private runtime may arm the probe";
#ifdef DA_PLAYTEST
 if(sdl && supported_game()){
  base=(uintptr_t)module;get_rgba=(RGBA)GetProcAddress(sdl,"SDL_GetRGBA");
  if(get_rgba && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)&dwarf_actions_layer_begin,&self)){
   AcquireSRWLockExclusive(&lock);count=0;InterlockedExchange64(&calls,0);InterlockedExchange64(&dropped,0);ReleaseSRWLockExclusive(&lock);
   InterlockedExchange(&active,1);ok=1;
  }
 }
 err="Unsupported game executable; expected the verified DF " DA_GAME_VERSION " Windows build";
#else
 if(GetModuleFileNameW(NULL,path,1024) && !_wcsicmp(path,DA_PRIVATE_QA_EXE) && sdl){
  base=(uintptr_t)module;slot=(void **)(base+0x15e57c0);create_slot=(void **)(base+0x15e56e0);
  original=(Blit)GetProcAddress(sdl,"SDL_UpperBlit");
  original_create=(CreateSurface)GetProcAddress(sdl,"SDL_CreateRGBSurface");
  get_rgba=(RGBA)GetProcAddress(sdl,"SDL_GetRGBA");
  color_mod=(ColorMod)GetProcAddress(sdl,"SDL_GetSurfaceColorMod");
  alpha_mod=(AlphaMod)GetProcAddress(sdl,"SDL_GetSurfaceAlphaMod");
  blend_mode=(BlendMode)GetProcAddress(sdl,"SDL_GetSurfaceBlendMode");
  err="Unexpected SDL import binding";
  if(original && original_create && get_rgba && readable(slot,8) && readable(create_slot,8) &&
     (*slot==(void *)original || *slot==(void *)wrapped_blit) &&
     (*create_slot==(void *)original_create || *create_slot==(void *)wrapped_create)){
   if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,(LPCWSTR)&wrapped_blit,&self)){
    AcquireSRWLockExclusive(&lock);count=0;InterlockedExchange64(&calls,0);InterlockedExchange64(&dropped,0);ReleaseSRWLockExclusive(&lock);
    ok=*slot==(void *)wrapped_blit || exchange(slot,(void *)original,(void *)wrapped_blit);
    if(ok)ok=*create_slot==(void *)wrapped_create || exchange(create_slot,(void *)original_create,(void *)wrapped_create);
    if(ok)InterlockedExchange(&active,1);
    else if(*slot==(void *)wrapped_blit)exchange(slot,(void *)wrapped_blit,(void *)original);
   }
  }
 }
#endif
 L.table(s,0,2);boolfield(s,"ok",ok);if(!ok)strfield(s,"error",err);return 1;
}
static int stop(lua_State *s){
 InterlockedExchange(&active,0);
 int ok=!slot || (readable(slot,8) && (*slot==(void *)original || exchange(slot,(void *)wrapped_blit,(void *)original)));
 if(layer_hooks){
  static const uintptr_t sites[]={LAYER_BEGIN_RVA,LAYER_PIXEL_RVA,LAYER_END_RVA};
  for(int i=0;i<3;i++){MH_STATUS result=MH_DisableHook((void *)(base+sites[i]));if(result!=MH_OK && result!=MH_ERROR_DISABLED)ok=0;}
 }
 if(create_slot && (!readable(create_slot,8) || (*create_slot!=(void *)original_create && !exchange(create_slot,(void *)wrapped_create,(void *)original_create))))ok=0;
 L.boolean(s,ok);return 1;
}
static int arm_layers(lua_State *s){
 int numeric=0;double address=L.number(s,1,&numeric);
 if(!numeric || address<=0 || address>9007199254740991.0 || floor(address)!=address){L.table(s,0,1);boolfield(s,"ok",0);return 1;}
 arm(s);int ok=InterlockedCompareExchange(&active,0,0)!=0;const char *err="Cannot arm private runtime";
 if(ok){
  static const uint8_t begin_bytes[]={0x48,0x8b,0x4c,0x24,0x50,0x48,0x8b,0x01};
  static const uint8_t pixel_bytes[]={0x3c,0xff,0x0f,0x85,0xa3,0x02,0x00,0x00};
  void *begin=(void *)(base+LAYER_BEGIN_RVA),*pixel=(void *)(base+LAYER_PIXEL_RVA),*end=(void *)(base+LAYER_END_RVA);
  ok=readable(begin,sizeof(begin_bytes)) && readable(pixel,sizeof(pixel_bytes)) && readable(end,sizeof(layer_end_bytes)) &&
    !memcmp(begin,begin_bytes,sizeof(begin_bytes)) && !memcmp(pixel,pixel_bytes,sizeof(pixel_bytes)) && !memcmp(end,layer_end_bytes,sizeof(layer_end_bytes));
  err="Unexpected composition code bytes";
  if(ok && !layer_hooks){
   MH_STATUS init=MH_Initialize();ok=init==MH_OK || init==MH_ERROR_ALREADY_INITIALIZED;
   int made=0;
   if(ok){ok=MH_CreateHook(begin,(void *)dwarf_actions_layer_begin_stub,&dwarf_actions_original_begin)==MH_OK;if(ok)made++;}
   if(ok){ok=MH_CreateHook(pixel,(void *)dwarf_actions_layer_pixel_stub,&dwarf_actions_original_pixel)==MH_OK;if(ok)made++;}
   if(ok){ok=MH_CreateHook(end,(void *)dwarf_actions_layer_end_stub,&dwarf_actions_original_end)==MH_OK;if(ok)made++;}
   if(!ok){if(made>=1)MH_RemoveHook(begin);if(made>=2)MH_RemoveHook(pixel);}
   err="Could not create layer observers";if(ok)layer_hooks=1;
  }
 }
 if(ok){
  watched_unit=(uintptr_t)address;
  ok=MH_EnableHook((void *)(base+LAYER_BEGIN_RVA))==MH_OK && MH_EnableHook((void *)(base+LAYER_PIXEL_RVA))==MH_OK && MH_EnableHook((void *)(base+LAYER_END_RVA))==MH_OK;
  err="Could not enable all layer observers";
 }
 if(!ok)stop(s);
 L.table(s,0,2);boolfield(s,"ok",ok);if(!ok)strfield(s,"error",err);return 1;
}
static void push_record(lua_State *s,const Record *r){
 L.table(s,0,18);intfield(s,"source",r->source);intfield(s,"destination",r->destination);intfield(s,"caller_rva",r->caller);
 intfield(s,"event",r->event);intfield(s,"stack_count",r->stack_count);
 intfield(s,"unit",r->unit);intfield(s,"layer",r->layer);intfield(s,"tile_x",r->tile_x);intfield(s,"tile_y",r->tile_y);strfield(s,"token",r->token);
 for(int i=0;i<r->stack_count;i++){char key[32];snprintf(key,sizeof(key),"stack_%d",i);intfield(s,key,r->stack[i]);}
 intfield(s,"source_width",r->sw);intfield(s,"source_height",r->sh);intfield(s,"destination_width",r->dw);intfield(s,"destination_height",r->dh);
 intfield(s,"source_x",r->sr.x);intfield(s,"source_y",r->sr.y);intfield(s,"dest_x",r->dr.x);intfield(s,"dest_y",r->dr.y);
 boolfield(s,"pixels_ok",r->pixels_ok);intfield(s,"blend",r->blend);
 intfield(s,"mod_r",r->color[0]);intfield(s,"mod_g",r->color[1]);intfield(s,"mod_b",r->color[2]);intfield(s,"mod_a",r->color[3]);
 if(r->pixels_ok){L.string(s,(const char *)r->pixels,r->bytes);L.field(s,-2,"rgba");}
}
static int record(lua_State *s){
 int numeric=0;double index=L.number(s,1,&numeric);
 if(!numeric || index<1 || index>LIMIT || floor(index)!=index){L.table(s,0,0);return 1;}
 Record *copy=malloc(sizeof(*copy));if(!copy){L.table(s,0,0);return 1;}
 AcquireSRWLockShared(&lock);int valid=(size_t)index<=count;if(valid)memcpy(copy,records+(size_t)index-1,sizeof(*copy));ReleaseSRWLockShared(&lock);
 if(valid)push_record(s,copy);else L.table(s,0,0);free(copy);return 1;
}
static int inspect_surface(lua_State *s){
 int numeric=0;double value=L.number(s,1,&numeric);Surface surf;Record *r=calloc(1,sizeof(*r));
 if(!r){L.table(s,0,0);return 1;}
 if(numeric && value>0 && value<=9007199254740991.0 && floor(value)==value && surface((Surface *)(uintptr_t)value,&surf)){
  HMODULE sdl=GetModuleHandleW(L"SDL2.dll");
  if(sdl){get_rgba=(RGBA)GetProcAddress(sdl,"SDL_GetRGBA");color_mod=(ColorMod)GetProcAddress(sdl,"SDL_GetSurfaceColorMod");alpha_mod=(AlphaMod)GetProcAddress(sdl,"SDL_GetSurfaceAlphaMod");blend_mode=(BlendMode)GetProcAddress(sdl,"SDL_GetSurfaceBlendMode");}
  r->source=(uintptr_t)value;r->sw=surf.w;r->sh=surf.h;capture_pixels((Surface *)(uintptr_t)value,&surf,r);
 }
 push_record(s,r);free(r);return 1;
}
static FARPROC lua_export(HMODULE module,const char *name){
 FARPROC value=GetProcAddress(module,name);if(value)return value;
 uint8_t *p=(uint8_t *)module;IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)p;
 IMAGE_NT_HEADERS64 *pe=(IMAGE_NT_HEADERS64 *)(p+dos->e_lfanew);
 IMAGE_EXPORT_DIRECTORY *e=(IMAGE_EXPORT_DIRECTORY *)(p+pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
 DWORD *names=(DWORD *)(p+e->AddressOfNames);char prefix[96];snprintf(prefix,sizeof(prefix),"?%s@@",name);
 for(DWORD i=0;i<e->NumberOfNames;i++)if(!strncmp((const char *)p+names[i],prefix,strlen(prefix)))return GetProcAddress(module,(const char *)p+names[i]);
 return NULL;
}
#ifdef DA_PLAYTEST
#include "playtest-render.h"
#if defined(DA_DF5317) && !defined(DA_WORK_ONLY)
#include "walk-render.h"
#endif
#ifdef DA_WHOLE
#include "whole-render.h"
#endif
#define DA_OPEN luaopen_dwarf_actions_native
#else
#define DA_OPEN luaopen_dwarf_actions_composition_probe
#endif
__declspec(dllexport) int DA_OPEN(lua_State *s){
 HMODULE lua=GetModuleHandleW(L"lua53.dll");if(!lua)return 0;
#define BIND(field,name) do{*(FARPROC *)&L.field=lua_export(lua,name);if(!L.field)return 0;}while(0)
 BIND(number,"lua_tonumberx");BIND(table,"lua_createtable");BIND(field,"lua_setfield");BIND(integer,"lua_pushinteger");
 BIND(boolean,"lua_pushboolean");BIND(string,"lua_pushlstring");BIND(closure,"lua_pushcclosure");
 BIND(tolstring,"lua_tolstring");
#undef BIND
 L.table(s,0,6);
#define FN(name,fn) L.closure(s,fn,0);L.field(s,-2,name)
#ifdef DA_PLAYTEST
#ifdef DA_WHOLE
 FN("whole",build_whole);strfield(s,"version","0.3.0-whole.1");return 1;
#else
 FN("capture",arm_layers);FN("stop",stop);FN("status",status);FN("build",build_playtest);
#ifdef DA_DF5317
#ifndef DA_WORK_ONLY
 FN("build_walk",build_walk);
#endif
 FN("build_targeted_swing",build_targeted_swing);
 FN("request_frame",request_frame);FN("frame",frame);FN("stop_frame",stop_frame);
#endif
 strfield(s,"version",DA_PLAYTEST_VERSION);return 1;
#endif
#else
 FN("arm",arm);FN("arm_layers",arm_layers);FN("stop",stop);FN("status",status);FN("record",record);FN("surface",inspect_surface);
 FN("request_frame",request_frame);FN("frame",frame);FN("stop_frame",stop_frame);
 strfield(s,"version","composition-probe-5");return 1;
#endif
}
