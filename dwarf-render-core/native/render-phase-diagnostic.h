#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
/* Compile-time, private-QA-only probes. Never included in release builds. */
#ifdef DS_PHASE_DIAGNOSTIC
typedef struct {int x,y,w,h;} PhaseRect;
typedef int (*PhaseCopyFn)(void *,void *,const void *,const PhaseRect *);
typedef int (*PhaseCopyExFn)(void *,void *,const void *,const PhaseRect *,double,const void *,int);
typedef void (*PhasePresentFn)(void *);
static CopyFn phase_copy_f_next;
static CopyExFn phase_copy_ex_f_next;
static PhaseCopyFn phase_copy_next;
static PhaseCopyExFn phase_copy_ex_next;
static PhasePresentFn phase_present_next;
static void *phase_targets[5];
typedef int (*PhasePixelsFn)(void *,const PhaseRect *,uint32_t,void *,int);
typedef void *(*PhaseTargetFn)(void *);
static PhasePixelsFn phase_read_pixels;
static PhaseTargetFn phase_get_target;
static struct {
    uint64_t pass;void *before_target,*after_target;PhaseRect rect;int before_ok,after_ok;
    uint32_t before[256*256],after[256*256];
} phase_pixels[8];
static int phase_pixel_count,phase_pixel_pending=-1;
static struct {
    LONG phase;void *sdl;size_t count;
    struct {void *texture;FRect rect;int tx,ty;} proxies[512];
    uint64_t passes,presents,pre_copies,inside_copies,post_copies,post_matched;
    size_t recorded;
    struct {uint64_t pass;int phase;float x,y,expected_x,expected_y;int tx,ty;} events[64];
} phase_diagnostic;
static void phase_note(void *renderer,void *texture,const FRect *dest){
    if(renderer!=phase_diagnostic.sdl || !dest)return;
    int phase=phase_diagnostic.phase;
    if(phase==1)++phase_diagnostic.inside_copies;
    else if(phase==2)++phase_diagnostic.post_copies;
    else ++phase_diagnostic.pre_copies;
    if(phase!=2)return;
    for(size_t i=0;i<phase_diagnostic.count;++i){
        if(texture!=phase_diagnostic.proxies[i].texture)continue;
        ++phase_diagnostic.post_matched;
        size_t j=phase_diagnostic.recorded;
        if(j<64){
            phase_diagnostic.events[j].pass=phase_diagnostic.passes;
            phase_diagnostic.events[j].phase=phase;
            phase_diagnostic.events[j].x=dest->x;phase_diagnostic.events[j].y=dest->y;
            phase_diagnostic.events[j].expected_x=phase_diagnostic.proxies[i].rect.x;
            phase_diagnostic.events[j].expected_y=phase_diagnostic.proxies[i].rect.y;
            phase_diagnostic.events[j].tx=phase_diagnostic.proxies[i].tx;
            phase_diagnostic.events[j].ty=phase_diagnostic.proxies[i].ty;
            phase_diagnostic.recorded=j+1;
        }break;
    }
}
static int phase_copy_f(void *r,void *t,const void *s,const FRect *d){phase_note(r,t,d);return phase_copy_f_next(r,t,s,d);}
static int phase_copy_ex_f(void *r,void *t,const void *s,const FRect *d,double a,const FPoint *p,int f){phase_note(r,t,d);return phase_copy_ex_f_next(r,t,s,d,a,p,f);}
static int phase_copy(void *r,void *t,const void *s,const PhaseRect *d){if(d){FRect f={(float)d->x,(float)d->y,(float)d->w,(float)d->h};phase_note(r,t,&f);}return phase_copy_next(r,t,s,d);}
static int phase_copy_ex(void *r,void *t,const void *s,const PhaseRect *d,double a,const void *p,int f){if(d){FRect q={(float)d->x,(float)d->y,(float)d->w,(float)d->h};phase_note(r,t,&q);}return phase_copy_ex_next(r,t,s,d,a,p,f);}
static void phase_present(void *r){if(r==phase_diagnostic.sdl){
    if(phase_pixel_pending>=0){int j=phase_pixel_pending;phase_pixels[j].after_target=phase_get_target(r);phase_pixels[j].after_ok=phase_read_pixels(r,&phase_pixels[j].rect,0x16362004,phase_pixels[j].after,256*4);phase_pixel_pending=-1;}
    ++phase_diagnostic.presents;phase_diagnostic.phase=0;
}phase_present_next(r);}
static int phase_install(void){
    wchar_t path[32768];DWORD len=GetModuleFileNameW(NULL,path,32768);
    if(!len || !wcsstr(path,L"\\dwarf-step\\tests\\runtime\\game-beta5-cold\\Dwarf Fortress.exe"))return 0;
    HMODULE sdl=NULL;if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,(LPCWSTR)original_copy,&sdl))return 0;
    phase_read_pixels=(PhasePixelsFn)GetProcAddress(sdl,"SDL_RenderReadPixels");phase_get_target=(PhaseTargetFn)GetProcAddress(sdl,"SDL_GetRenderTarget");if(!phase_read_pixels || !phase_get_target)return 0;
    const char *names[]={"SDL_RenderCopyF","SDL_RenderCopyExF","SDL_RenderCopy","SDL_RenderCopyEx","SDL_RenderPresent"};
    void *wrappers[]={(void *)phase_copy_f,(void *)phase_copy_ex_f,(void *)phase_copy,(void *)phase_copy_ex,(void *)phase_present};
    void **next[]={(void **)&phase_copy_f_next,(void **)&phase_copy_ex_f_next,(void **)&phase_copy_next,(void **)&phase_copy_ex_next,(void **)&phase_present_next};
    for(int i=0;i<5;++i){phase_targets[i]=(void *)GetProcAddress(sdl,names[i]);if(!phase_targets[i] || MH_CreateHook(phase_targets[i],wrappers[i],next[i])!=MH_OK)return 0;}
    for(int i=0;i<5;++i)if(MH_EnableHook(phase_targets[i])!=MH_OK)return 0;
    return 1;
}
static void phase_begin(void *renderer){
    void *sdl;int x,y,t;
    if(renderer_info(renderer,&sdl,&x,&y,&t)){phase_diagnostic.sdl=sdl;phase_diagnostic.count=0;++phase_diagnostic.passes;phase_diagnostic.phase=1;}
}
static void phase_proxies(const Proxy *p,size_t count,void *renderer){
    void *sdl;int x,y,t;if(!renderer_info(renderer,&sdl,&x,&y,&t))return;
    for(size_t i=0;i<count && phase_diagnostic.count<512;++i)if(p[i].layer==1){
        size_t j=phase_diagnostic.count++;
        phase_diagnostic.proxies[j].texture=p[i].texture;phase_diagnostic.proxies[j].rect=proxy_rect(p+i,x,y,t);
        phase_diagnostic.proxies[j].tx=p[i].tx;phase_diagnostic.proxies[j].ty=p[i].ty;
    }
}
static void phase_end(void){
    if(phase_pixel_count<8 && phase_pixel_pending<0 && phase_diagnostic.count){
        int x=(int)floorf(phase_diagnostic.proxies[0].rect.x)-24,y=(int)floorf(phase_diagnostic.proxies[0].rect.y)-24;
        if(x<0)x=0;if(y<0)y=0;
        int j=phase_pixel_count++;phase_pixels[j].pass=phase_diagnostic.passes;phase_pixels[j].rect=(PhaseRect){x,y,192,192};
        phase_pixels[j].before_target=phase_get_target(phase_diagnostic.sdl);
        phase_pixels[j].before_ok=phase_read_pixels(phase_diagnostic.sdl,&phase_pixels[j].rect,0x16362004,phase_pixels[j].before,256*4);
        phase_pixel_pending=j;
    }
    phase_diagnostic.phase=2;
}
#else
#define phase_begin(renderer) ((void)0)
#define phase_proxies(proxies,count,renderer) ((void)0)
#endif
#endif /* DRC_ACTIONS */
