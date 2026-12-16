/* Shared native renderer; compiled with the owning mod profile.
 * No writes to units, world state, the simulation clock, or original DLL files.
 * MinHook scopes SDL metadata and preserves animation state across buffer swaps.
 * SDL and animation-clock slots are exchanged only inside smooth-movement.plug.dll.
 */
#if !defined(DRC_ACTIONS) || !defined(DRC_VERSION) || !defined(DRC_LUA_OPEN)
#error "Compile a Walking or Actions entry point; do not compile render-core.c directly."
#endif
#if DRC_ACTIONS != 0 && DRC_ACTIONS != 1
#error "Unsupported renderer profile."
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include "MinHook.h"

#define MAX_PROXIES 4096
#define MAX_SNAPSHOT 10000
#define SNAPSHOT_TTL_MS 500
#include "smooth-layout.h"
#define VISUAL_CONTEXT_RVA 0x57080
#define VIEWPORTS_RVA 0x57060
#define HAS_CONTEXT_RVA 0x5747a
#define WINDOW_Z_IMPORT_RVA 0x473d0
#define VIEWPORT_STATE_STRIDE 152
#define TICK_RVA 0x47478
#define TICK_EXPORT "?getTickCount@Process@DFHack@@QEAAIXZ"
#define RAMP_MOTION_FLAG UINT64_C(0x4000000000000000)
#define STAIR_MOTION_FLAG UINT64_C(0x2000000000000000)
#define RECOVERED_MOTION_FLAG UINT64_C(0x8000000000000000)
#define MOTION_KIND_MASK (RECOVERED_MOTION_FLAG | RAMP_MOTION_FLAG | STAIR_MOTION_FLAG)
#define STAIR_MOTION_KIND (RECOVERED_MOTION_FLAG | STAIR_MOTION_FLAG)
#define RAMP_MOTION_KIND (RECOVERED_MOTION_FLAG | RAMP_MOTION_FLAG)
#define STATIONARY_POSE_FLAG UINT64_C(0x1000000000000000)

typedef struct { float x,y,w,h; } FRect;
typedef struct { float x,y; } FPoint;
typedef int (*CopyFn)(void *,void *,const void *,const FRect *);
typedef int (*CopyExFn)(void *,void *,const void *,const FRect *,double,const FPoint *,int);
typedef void (*StageFn)(void *,void *,const void *,const void *);
typedef void (*ProxyFn)(void *,const void *);
typedef void (*ContextFn)(void *,void *);
typedef void (*RenderFn)(void *);
typedef unsigned char (*ReadableFn)(void *);
typedef uint32_t (*TickFn)(void *);
enum CreatureGait { DWARF_GAIT, HUMANOID_GAIT, QUADRUPED_GAIT, SMOOTH_GAIT };
typedef struct { int32_t id,x,y,side,retarget_ok,gait,lean_percent,floor_dx,floor_dy,floor_serial,stair_direction; } Unit;
typedef struct { uint32_t real,visual,remainder,duration; int anchored; } VisualClock;
typedef struct Snapshot {
    size_t count;
    uint64_t timestamp;
    const void *viewport;
    const void *const *viewport_slot;
    size_t floor_step_count;
    int floor_view_valid;
    int32_t view_x,view_y,view_z;
    unsigned lower_mask,depth;
    struct Snapshot *lower[8];
    Unit units[];
} Snapshot;
typedef struct {
    uint8_t layer; uint8_t pad0[3]; float sx,sy; int16_t tx,ty;
    int32_t texpos; float progress; void *texture; uint8_t mirrored; uint8_t pad1[3];
    int32_t mirror_shift; uint8_t coverage[16]; uint64_t movement_id;
} Proxy;
_Static_assert(sizeof(Proxy)==64,"MSVC render_proxy stride");
_Static_assert(offsetof(Proxy,texture)==24 && offsetof(Proxy,movement_id)==56,"MSVC proxy offsets");
typedef struct { int x,y,w,h; } SwingRect;
typedef struct {
    void *texture; FRect rect; FPoint pivot;
    double angle; int32_t id; int mirrored, eligible,side,gait;
    unsigned depth,bubble,work;
    int32_t breath_permille;
    int hit,hit_tint;
    float hit_x,hit_y;
    int strike_alpha,strike_direction,strike_kind,strike_travel,work_flash,strike_seen;
    int attack_direction,attack_turn;
    float attack_y;
    void *swing_texture;
    int swing_frame,swing_mirror,swing_center,swing_direction,swing_bank,swing_banks,swing_result,swing_blocked;
    uint16_t swing_visible;
    int swing_clipped;
    size_t swing_anchor;
    SwingRect swing_bounds;
    float progress,lift; uint64_t movement_id;
} Draw;
typedef struct Context { void *renderer; Draw *draws; Draw **index; size_t count; struct Context *previous; int has_strikes; } Context;
typedef struct PreparedStage {Context *context;void *renderer;const void *viewport;const Proxy *proxies;size_t count;struct PreparedStage *previous;} PreparedStage;
static __thread PreparedStage *prepared_stage;
typedef struct {
    int32_t z;
    int16_t dimx,dimy,clipx0,clipy0,clipx1,clipy1;
    int32_t zoom;
    int16_t ox,oy,screenx,screeny;
} ViewSignature;
_Static_assert(sizeof(ViewSignature)==28 && offsetof(ViewSignature,zoom)==16,"Verified upstream visual_context layout");

static SRWLOCK snapshot_lock=SRWLOCK_INIT, control_lock=SRWLOCK_INIT, clock_lock=SRWLOCK_INIT;
static Snapshot *snapshot_data;
static Snapshot *actor_data;
typedef struct {uint8_t active,pad0[3];float sx,sy,progress;uint8_t inherited,pad1[7];uint64_t movement_id;} MotionResult;
_Static_assert(sizeof(MotionResult)==32 && offsetof(MotionResult,movement_id)==24,"Verified movement result ABI");
typedef MotionResult *(*GetMovementFn)(void *,MotionResult *,const void *,uint8_t,int,int);
static GetMovementFn original_get_movement;
static void *get_movement_address;
static int resolve_visual_unit(const Snapshot *,int32_t,int,int,Unit *);
static int is_head_status(int32_t);
static volatile LONG installed,enabled;
static volatile LONG64 draws_count,rotated_count,skipped_count,stages_count,last_id,last_angle_mdeg;
static volatile LONG64 work_rotations,work_last_id,work_last_angle_mdeg;
static volatile LONG64 breath_draws,breath_last_id,breath_last_permille,breath_failed_draws;
static volatile LONG64 humanoid_rotations,quadruped_hops,last_hop_id,last_hop_millipixels;
static volatile LONG64 ramp_rotations,stair_rotations;
static volatile LONG64 lower_rotations,lower_depth_mask,hop_bubble_draws;
static void *ramp_redraw_address;
static void *ramp_redraw_original __attribute__((used));
static void *ramp_redraw_resume __attribute__((used));
static const void *ramp_redraw_viewport __attribute__((used));
static volatile LONG64 positive_count,negative_count,slot_drift_count;
static volatile LONG64 last_side,last_progress_milli,last_movement_id;
static volatile LONG64 excluded_viewport_stages,unscoped_proxy_calls;
static volatile LONG64 clock_calls,last_clock_real,last_clock_virtual;
static volatile LONG64 context_calls,continuity_rebinds,context_resets;
static volatile LONG64 render_calls,empty_frames_skipped,unready_frames_skipped;
static volatile LONG64 last_render_tick_ms,max_render_gap_ms,max_frame_prepare_ms,max_interpolation_pass_ms;
static volatile LONG64 late_readiness_calls,late_empty_frames_skipped;
static volatile LONG restart_required,module_pinned;
/* Protected by control_lock. Prepared trampolines remain pinned across handoffs. */
static int hooks_attached;
static double max_angle=DRC_ACTIONS ? 0.0 : 10.0;
static char error_text[256];
static StageFn original_stage;
static ProxyFn original_proxy;
static ContextFn original_context;
static RenderFn original_render;
static ReadableFn original_readable;
static CopyFn original_copy;
static CopyExFn original_copy_ex;
static TickFn original_tick;
static VisualClock visual_clock={.duration=200};
static void **copy_slot,**copy_ex_slot,**tick_slot,*stage_address,*proxy_address,*context_address,*render_address,*readable_address,*main_readable_return;
static HMODULE smooth_module;
static void *original_gps_import;
static __thread Context *current_context;
static int copy_wrapper(void *,void *,const void *,const FRect *);
static int copy_ex_wrapper(void *,void *,const void *,const FRect *,double,const FPoint *,int);
static uint32_t tick_wrapper(void *);
static int replay_viewport_matches(const Snapshot *,const void *);
static int swap_slot(void **,void *,void *);
static void record_max_ms(volatile LONG64 *slot,uint64_t value) {
    LONG64 prior=InterlockedCompareExchange64(slot,0,0);
    while(value>(uint64_t)prior){LONG64 seen=InterlockedCompareExchange64(slot,(LONG64)value,prior);if(seen==prior)break;prior=seen;}
}

static int render_bindings_ready(void) {
    /* The slot storage is pinned before any scope hook is enabled. Exact
     * checks here are cheap; VirtualQuery/loader checks belong in status(). */
    if (!copy_slot || !copy_ex_slot || !tick_slot ||
        __atomic_load_n(copy_slot,__ATOMIC_ACQUIRE)!=(void *)copy_wrapper ||
        __atomic_load_n(copy_ex_slot,__ATOMIC_ACQUIRE)!=(void *)copy_ex_wrapper ||
        __atomic_load_n(tick_slot,__ATOMIC_ACQUIRE)!=(void *)tick_wrapper) {
        if (InterlockedExchange(&enabled,0)) InterlockedIncrement64(&slot_drift_count);
        return 0;
    }
    return 1;
}

static int duration_valid(double value) { return isfinite(value) && value>=100 && value<=300 && floor(value)==value; }
static uint32_t advance_clock(VisualClock *clock,uint32_t real,int active) {
    if (!active || !clock->anchored) {
        clock->real=clock->visual=real; clock->remainder=0; clock->anchored=active;
        return real;
    }
    /* Unsigned subtraction preserves the upstream 32-bit clock's wraparound.
     * The remainder avoids losing fractional milliseconds at high frame rates. */
    uint32_t delta=real-clock->real;
    uint64_t scaled=(uint64_t)delta*100+clock->remainder;
    clock->real=real; clock->visual+=(uint32_t)(scaled/clock->duration);
    clock->remainder=(uint32_t)(scaled%clock->duration);
    return clock->visual;
}
static void change_clock_duration(VisualClock *clock,uint32_t duration) {
    clock->remainder=(uint32_t)((uint64_t)clock->remainder*duration/clock->duration);
    clock->duration=duration;
}
static uint32_t tick_wrapper(void *process) {
    /* Do not hold our lock while entering DFHack. Only this plugin's verified
     * imported call is redirected; DFHack and Lua still read the real clock. */
    uint32_t real=original_tick(process);
    int active=InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready();
    uint32_t result=real;
    if (!DRC_ACTIONS) {
        AcquireSRWLockExclusive(&clock_lock);
        result=advance_clock(&visual_clock,real,active);
        ReleaseSRWLockExclusive(&clock_lock);
    }
    InterlockedIncrement64(&clock_calls);
    InterlockedExchange64(&last_clock_real,real); InterlockedExchange64(&last_clock_virtual,result);
    return result;
}

static int readable(const void *address,size_t length) {
    uintptr_t p=(uintptr_t)address,end=p+length;
    if (!p || end<p) return 0;
    while (p<end) {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery((void *)p,&info,sizeof(info)) || info.State!=MEM_COMMIT ||
            (info.Protect & (PAGE_GUARD|PAGE_NOACCESS))) return 0;
        DWORD access=info.Protect & 0xff;
        if (access!=PAGE_READONLY && access!=PAGE_READWRITE && access!=PAGE_WRITECOPY &&
            access!=PAGE_EXECUTE_READ && access!=PAGE_EXECUTE_READWRITE && access!=PAGE_EXECUTE_WRITECOPY) return 0;
        uintptr_t next=(uintptr_t)info.BaseAddress+info.RegionSize;
        if (next<=p) return 0;
        p=next<end ? next:end;
    }
    return 1;
}
static int executable(const void *address) {
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(address,&info,sizeof(info)) || info.State!=MEM_COMMIT ||
        (info.Protect & (PAGE_GUARD|PAGE_NOACCESS))) return 0;
    DWORD access=info.Protect & 0xff;
    return access==PAGE_EXECUTE || access==PAGE_EXECUTE_READ || access==PAGE_EXECUTE_READWRITE || access==PAGE_EXECUTE_WRITECOPY;
}
static int near_float(float a,float b) { return isfinite(a) && isfinite(b) && fabsf(a-b)<0.02f; }
static int same_rect(const FRect *a,const FRect *b) {
    return near_float(a->x,b->x) && near_float(a->y,b->y) && near_float(a->w,b->w) && near_float(a->h,b->h);
}
static int angle_valid(double angle) { return isfinite(angle) && angle>=0 && angle<=20; }
static int unit_id_compare(const void *a,const void *b) {
    int32_t x=((const Unit *)a)->id,y=((const Unit *)b)->id;
    return (x>y)-(x<y);
}
static int unit_position_compare(const void *a,const void *b) {
    const Unit *x=a,*y=b;
    if (x->x!=y->x) return (x->x>y->x)-(x->x<y->x);
    return (x->y>y->y)-(x->y<y->y);
}
static int parse_integer(const char **cursor,const char *end,int32_t *out) {
    const char *p=*cursor; int negative=0; int64_t n=0;
    if (p<end && *p=='-') { negative=1; ++p; }
    if (p==end || *p<'0' || *p>'9') return 0;
    while (p<end && *p>='0' && *p<='9') {
        n=n*10+(*p++-'0'); if (n>(int64_t)INT32_MAX+negative) return 0;
    }
    *out=(int32_t)(negative ? -n:n); *cursor=p; return 1;
}
static Snapshot *parse_snapshot(const char *text,size_t length) {
    if (!text || length>1024*1024) return NULL;
    size_t count=0;
    for (size_t i=0;i<length;++i) if (text[i]=='\n') ++count;
    if (length && text[length-1]!='\n') ++count;
    if (count>MAX_SNAPSHOT) return NULL;
    Snapshot *next=calloc(1,sizeof(*next)+count*sizeof(Unit));
    if (!next) return NULL;
    const char *p=text,*end=text+length;
    while (p<end) {
        const char *line_end=memchr(p,'\n',(size_t)(end-p));
        const char *finish=line_end ? line_end:end;
        if (finish>p && finish[-1]=='\r') --finish;
        Unit u={0};
        int32_t *fields[]={&u.id,&u.x,&u.y,&u.side};
        for (int f=0;f<4;++f) {
            if (!parse_integer(&p,finish,fields[f])) goto invalid;
            if (f<3) { if (p==finish || *p++!=' ') goto invalid; }
        }
        if (p<finish) {
            if (*p++!=' ' || !parse_integer(&p,finish,&u.retarget_ok)) goto invalid;
        }
        if (p<finish) {
            if (*p++!=' ' || !parse_integer(&p,finish,&u.gait)) goto invalid;
            if (u.gait<DWARF_GAIT || u.gait>SMOOTH_GAIT) goto invalid;
            if (p<finish) {
                if (*p++!=' ' || !parse_integer(&p,finish,&u.lean_percent) ||
                    u.lean_percent<(u.gait==HUMANOID_GAIT?45:100) || u.lean_percent>100) goto invalid;
            }
            if (p<finish) {
                int32_t *floor_fields[]={&u.floor_dx,&u.floor_dy,&u.floor_serial};
                for(size_t i=0;i<sizeof(floor_fields)/sizeof(*floor_fields);++i)
                    if(p==finish || *p++!=' ' || !parse_integer(&p,finish,floor_fields[i])) goto invalid;
                if(u.floor_serial<=0 || u.floor_dx< -2 || u.floor_dx>2 ||
                   u.floor_dy< -2 || u.floor_dy>2) goto invalid;
                if(p<finish){
                    if(*p++!=' ' || !parse_integer(&p,finish,&u.stair_direction) || u.floor_dx || u.floor_dy ||
                       (u.stair_direction!=1 && u.stair_direction!=-1))goto invalid;
                }else if(!u.floor_dx && !u.floor_dy)goto invalid;
            } else if (u.gait!=HUMANOID_GAIT && (u.gait!=QUADRUPED_GAIT || u.lean_percent)) goto invalid;
        }
        if (p!=finish || u.id<0 || u.x<-32768 || u.x>32767 || u.y<-32768 || u.y>32767 ||
            (u.side!=-1 && u.side!=1) || (u.retarget_ok!=0 && u.retarget_ok!=1)) goto invalid;
        if(u.floor_serial)++next->floor_step_count;
        next->units[next->count++]=u;
        p=line_end ? line_end+1:end;
    }
    /* Sorting avoids a quadratic validation pass on every Lua snapshot. */
    qsort(next->units,next->count,sizeof(Unit),unit_id_compare);
    for (size_t i=1;i<next->count;++i) if (next->units[i-1].id==next->units[i].id) goto invalid;
    qsort(next->units,next->count,sizeof(Unit),unit_position_compare);
    next->timestamp=GetTickCount64(); return next;
invalid:
    free(next); return NULL;
}
/* Only observed adjacent moves belong to a lower plane. A floor arrival
 * (including a zero-XY stair) must be handled by the main viewport. */
static int valid_lower_snapshot(const Snapshot *s) {
    if (!s || s->floor_step_count!=s->count) return 0;
    for (size_t i=0;i<s->count;++i) {
        const Unit *u=s->units+i;
        if (u->stair_direction || abs(u->floor_dx)>1 || abs(u->floor_dy)>1 ||
            (!u->floor_dx && !u->floor_dy)) return 0;
    }
    return 1;
}
#include "swing-render.h"
#include "work-poses.h"
static const WorkPose *matching_stationary_pose(int32_t,int,int);
static const WorkPose *matching_combat_pose(int32_t,int,int);
static int matching_dodge(int,int);
static uint16_t swing_visible_tiles(int32_t,int,int,uint16_t);

static void free_snapshot(Snapshot *s){
    if(!s)return;
    for(int i=0;i<8;++i)free(s->lower[i]);
    free(s);
}
static int find_unit(const Snapshot *s,int x,int y,Unit *out) {
    if (!s) return 0;
    Unit key={.x=x,.y=y}; size_t low=0,high=s->count;
    while (low<high) { size_t m=low+(high-low)/2;
        if (unit_position_compare(&s->units[m],&key)<0) low=m+1; else high=m;
    }
    if (low==s->count || unit_position_compare(&s->units[low],&key) ||
        (low+1<s->count && !unit_position_compare(&s->units[low+1],&key))) return 0;
    *out=s->units[low]; return 1;
}
static int valid_proxy(const Proxy *p) {
    return p->texture && isfinite(p->sx) && isfinite(p->sy) && isfinite(p->progress) &&
        p->progress>=0 && p->progress<=1 && fabsf(p->sx)<65536 && fabsf(p->sy)<65536 &&
        p->mirrored<=1 && p->mirror_shift>=-2 && p->mirror_shift<=2;
}
static int anchor_offsets(uint8_t layer,int *x,int *y) {
    static const int offsets[6][2]={{-1,0},{0,0},{1,0},{-1,1},{0,1},{1,1}};
    if (layer>=6) return 0;
    *x=offsets[layer][0]; *y=offsets[layer][1]; return 1;
}
static FRect proxy_rect(const Proxy *p,int ox,int oy,int tile) {
    /* Preserve upstream arithmetic order, including integer target pixels. */
    float tx=(float)(tile*p->tx+ox),ty=(float)(tile*p->ty+oy);
    float sx=tx+(p->sx-p->tx)*tile,sy=ty+(p->sy-p->ty)*tile;
    return (FRect){sx+(tx-sx)*p->progress+p->mirror_shift*tile,
        sy+(ty-sy)*p->progress,(float)tile,(float)tile};
}
static double step_angle(float progress,int side,double degrees) {
    if (!(progress>0 && progress<1) || !angle_valid(degrees) || (side!=1 && side!=-1)) return 0;
    /* Invert upstream smoothstep so the peak follows elapsed step time. */
    double low=0,high=1;
    for (int i=0;i<16;++i) { double m=(low+high)*0.5; if (m*m*(3-2*m)<progress) low=m; else high=m; }
    double t=(low+high)*0.5;
    double rise=t/0.18,fall=(t-0.48)/0.38;
    if (rise>1) rise=1;
    if (fall<0) fall=0; else if (fall>1) fall=1;
    double lean=rise*rise*(3-2*rise)*(1-fall*fall*(3-2*fall));
    double settle=(t-0.86)/0.07,release=(t-0.93)/0.07;
    if (settle<0) settle=0; else if (settle>1) settle=1;
    if (release<0) release=0; else if (release>1) release=1;
    double recoil=-0.05*settle*settle*(3-2*settle)*(1-release*release*(3-2*release));
    /* The same quick rise, held lean and small settle as prototype v5.
     * Translation remains upstream-owned; this adds no vertical movement. */
    return side*degrees*(lean+recoil);
}
static double walking_angle(const Snapshot *,const Proxy *,const Unit *,double,int *);
static float quadruped_lift(float progress,int tile,double strength) {
    /* The horizontal step already uses eased progress. Return to ground
     * before it ends, with zero lift at both ends of the jump. */
    if (!(progress>0.0f && progress<0.82f) || !angle_valid(strength)) return 0;
    float t=progress/0.82f;
    return (float)(tile * 0.18 * (strength/10.0)) * (4*t*(1-t));
}
static FRect posed_rect(const Draw *d) {
    FRect rect=d->rect;
    rect.x+=d->hit_x;
    rect.y+=d->hit_y+d->attack_y;
    if(d->attack_turn)rect.x+=2*d->pivot.x-rect.w;
    SwingRect bounds=d->swing_bounds;
    int mirror=d->swing_mirror,is_atlas=d->swing_center;
    if (is_atlas) {
        int x=mirror ? SWING_W-bounds.x-bounds.w : bounds.x;
        return (FRect){rect.x+(x-32)*rect.w/32,rect.y+(bounds.y-32)*rect.h/32,
            bounds.w*rect.w/32,bounds.h*rect.h/32};
    }
    rect.y-=d->lift;
    return rect;
}
static FPoint posed_pivot(const Draw *d) {
    return (FPoint){d->attack_turn ? d->rect.w-d->pivot.x:d->pivot.x,d->pivot.y};
}
#include "breathing-render.h"
#include "strike-effects.h"

static int draw_transformed(const Draw *d) {
    return d->eligible && (d->strike_alpha || d->hit || fabs(d->angle)>0.01 ||
        d->attack_turn || fabsf(d->attack_y)>0.01f || d->lift>0.01f || d->breath_permille>0 || d->swing_center);
}
static int center_compare(const void *a,const void *b) {
    const Proxy *x=*(const Proxy *const *)a,*y=*(const Proxy *const *)b;
    if (x->tx!=y->tx) return (x->tx>y->tx)-(x->tx<y->tx);
    if (x->ty!=y->ty) return (x->ty>y->ty)-(x->ty<y->ty);
    return (x->movement_id>y->movement_id)-(x->movement_id<y->movement_id);
}
static const Proxy *find_center(const Proxy *const *centers,size_t count,int x,int y,uint64_t movement) {
    Proxy key={.tx=(int16_t)x,.ty=(int16_t)y,.movement_id=movement}; const Proxy *key_ptr=&key;
    size_t low=0,high=count;
    if (x<INT16_MIN || x>INT16_MAX || y<INT16_MIN || y>INT16_MAX) return NULL;
    while (low<high) { size_t m=low+(high-low)/2;
        if (center_compare(&centers[m],&key_ptr)<0) low=m+1; else high=m;
    }
    if (low==count || center_compare(&centers[low],&key_ptr) ||
        (low+1<count && !center_compare(&centers[low+1],&key_ptr))) return NULL;
    return centers[low];
}
static int draw_key_compare(const Draw *x,const Draw *y) {
    uintptr_t a=(uintptr_t)x->texture,b=(uintptr_t)y->texture;
    if (a!=b) return (a>b)-(a<b);
    if (x->mirrored!=y->mirrored) return (x->mirrored>y->mirrored)-(x->mirrored<y->mirrored);
    return (x->rect.x>y->rect.x)-(x->rect.x<y->rect.x);
}
static int draw_index_compare(const void *a,const void *b) {
    return draw_key_compare(*(Draw *const *)a,*(Draw *const *)b);
}
static void free_draws(Context *ctx) { free(ctx->index); free(ctx->draws); ctx->index=NULL; ctx->draws=NULL; ctx->count=0; }
static Draw *match_draw(Context *,void *,void *,const void *,const FRect *,int);
static int prepare_draws(Context *ctx,const Proxy *proxies,size_t count,int ox,int oy,int tile,
                          const Snapshot *s,double degrees) {
    if (!count || count>MAX_PROXIES || !proxies || tile<1 || tile>4096 || !angle_valid(degrees)) return 0;
    ctx->draws=calloc(count,sizeof(Draw)); if (!ctx->draws) return 0;
    ctx->index=malloc(count*sizeof(*ctx->index));
    const Proxy **centers=malloc(count*sizeof(*centers));
    if (!centers || !ctx->index) { free(centers); free_draws(ctx); return 0; }
    size_t center_count=0;
    for (size_t i=0;i<count;++i) if (proxies[i].layer==1 && valid_proxy(&proxies[i])) centers[center_count++]=&proxies[i];
    qsort(centers,center_count,sizeof(*centers),center_compare);
    ctx->count=count;
    for (size_t i=0;i<count;++i) {
        const Proxy *p=&proxies[i]; Draw *d=&ctx->draws[i];
        if (!valid_proxy(p)) continue;
        d->texture=p->texture; d->rect=proxy_rect(p,ox,oy,tile); d->mirrored=p->mirrored;
        int ax,ay; Unit u;
        int bubble=p->layer==8 && is_head_status(p->texpos);
        if(bubble){ax=0;ay=1;}
        else if (!anchor_offsets(p->layer,&ax,&ay)) continue;
        int anchor_x=p->tx+ax,anchor_y=p->ty+ay;
        const Proxy *center=find_center(centers,center_count,anchor_x,anchor_y,p->movement_id);
        if(!center || matching_dodge(anchor_x,anchor_y))continue;
        int stationary_pose=(center->movement_id&STATIONARY_POSE_FLAG)!=0;
        const WorkPose *combat_pose=stationary_pose && !s->depth && !bubble ?
            matching_combat_pose(center->texpos,anchor_x,anchor_y):NULL;
        if(combat_pose)u=(Unit){.id=combat_pose->id,.gait=HUMANOID_GAIT};
        else if(!resolve_visual_unit(s,center->texpos,anchor_x,anchor_y,&u) ||
                (bubble && u.gait!=QUADRUPED_GAIT))continue;
        const WorkPose *pose=NULL;
        if (stationary_pose) {
            if (s->depth || bubble || center->movement_id!=(STATIONARY_POSE_FLAG|(uint32_t)u.id) ||
                center->progress!=1) continue;
            pose=matching_stationary_pose(u.id,anchor_x,anchor_y);
            if (!pose) continue;
        }
        if (!near_float(center->progress,p->progress) ||
            !near_float(center->sx,p->sx+ax) || !near_float(center->sy,p->sy+ay) ||
            fabsf(center->sx-center->tx)>(u.retarget_ok ? 4.01f:1.01f) ||
            fabsf(center->sy-center->ty)>(u.retarget_ok ? 4.01f:1.01f) ||
            stationary_pose!=(near_float(center->sx,center->tx) && near_float(center->sy,center->ty))) continue;
        FRect center_rect=proxy_rect(center,ox,oy,tile);
        /* Every creature fragment rotates around the same MOVING center foot.
         * A fragment-local bottom pivot would tear tall/wide sprites apart. */
        d->pivot=(FPoint){center_rect.x+tile*0.5f-d->rect.x,
                          center_rect.y+tile-d->rect.y};
        d->gait=u.gait;d->depth=s->depth;d->bubble=bubble;d->side=u.side;
        const WorkPose *hit=combat_pose && combat_pose->hit ? combat_pose:NULL;
        if (hit) {
            d->hit=1;
            d->hit_tint=hit->hit_tint;
            d->hit_x=hit->hit_x*tile/1000.0f;
            d->hit_y=hit->hit_y*tile/1000.0f;
            d->angle=hit->millidegrees/1000.0;
            d->swing_anchor=(size_t)(center-proxies);
        } else if (pose) {
            if(pose->hit)continue;
            if (!DRC_ACTIONS && pose->breath_permille && breathing_intersects(d)) d->breath_permille=pose->breath_permille;
            d->work=pose->breath_permille==0;
            d->angle=pose->millidegrees/1000.0;
            if(pose->attack_direction){
                const int direction=pose->attack_direction;
                const FPoint axis=strike_axis(direction);
                d->attack_direction=direction;
                d->attack_turn=axis.x!=0 && (axis.x>0)!=center->mirrored;
                /* Side-view art only has horizontal facing. Keep its facing for
                 * north/south, and make the lunge follow the vertical axis. */
                float reach=(direction>0 ? pose->millidegrees:-pose->millidegrees)*tile/120000.0f;
                d->attack_y=reach*axis.y;
                if(axis.x==0)d->angle=0;
                d->swing_anchor=(size_t)(center-proxies);
            }
            if(p==center && pose->strike_alpha && strike_effects_available()){
                d->strike_alpha=pose->strike_alpha;
                d->strike_direction=pose->attack_direction;
                d->strike_kind=pose->strike_kind;
                d->strike_travel=pose->strike_travel;
                d->work_flash=pose->work_flash;
                ctx->has_strikes=1;
            }
            if (!DRC_ACTIONS && pose->swing_texpos==center->texpos && pose->swing_texpos>0 && !center->mirror_shift) {
                uint16_t coverage=0;
                d->swing_frame=pose->swing_frame;
                d->swing_mirror=pose->swing_facing ? pose->swing_facing>0:center->mirrored;
                d->swing_direction=pose->swing_direction;
#if DRC_ACTIONS /* profile */
                d->swing_banks=8;
                d->swing_bank=swing_bank(d->swing_direction,d->swing_mirror);
                d->swing_texture=get_actions_swing(ctx->renderer,u.id,
                    center->texpos,&d->swing_bounds,d->swing_bank,d->swing_frame,&coverage);
#else /* DRC_ACTIONS */
                d->swing_banks=pose->targeted ? 8:1;
                if(pose->targeted)d->swing_bank=swing_bank(d->swing_direction,d->swing_mirror);
                d->swing_texture=get_swing_texture(ctx->renderer,u.id,center->texpos,pose->targeted,
                    &d->swing_bounds,d->swing_bank,d->swing_frame,&coverage);
#endif /* DRC_ACTIONS */
                if (d->swing_texture) {
                    if(d->swing_mirror)coverage=mirror_swing_coverage(coverage);
                    d->swing_visible=swing_visible_tiles(u.id,anchor_x,anchor_y,coverage);
                    d->swing_clipped=d->swing_visible!=coverage;
                    if(d->swing_visible && (!d->swing_clipped || render_texture_geometry)) {
                        d->swing_center=p==center;
                        d->swing_anchor=(size_t)(center-proxies);
                        d->angle=0;
                    } else d->swing_texture=NULL;
                }
            }
        }
        else if (!DRC_ACTIONS && u.gait==QUADRUPED_GAIT) d->lift=quadruped_lift(center->progress,tile,degrees);
        else if (!DRC_ACTIONS && u.gait!=SMOOTH_GAIT) {
            double amount=u.lean_percent ? degrees*u.lean_percent/100.0 : degrees;
            if((center->movement_id&MOTION_KIND_MASK)==STAIR_MOTION_KIND) amount*=0.55;
            d->angle=walking_angle(s,center,&u,amount,&d->side);
        }
        d->id=u.id; d->progress=center->progress; d->movement_id=center->movement_id; d->eligible=1;
    }
    free(centers);
    for (size_t i=0;i<count;++i) ctx->index[i]=&ctx->draws[i];
    qsort(ctx->index,count,sizeof(*ctx->index),draw_index_compare);
    for(size_t i=0;i<count;++i) {
        Draw *part=ctx->draws+i;
        if((part->swing_texture || part->hit || part->attack_direction) &&
           match_draw(ctx,ctx->renderer,part->texture,NULL,&part->rect,part->mirrored)!=part)
            ctx->draws[part->swing_anchor].swing_blocked=1;
    }
    for(size_t i=0;i<count;++i){
        Draw *part=ctx->draws+i;
        if(part->attack_direction && ctx->draws[part->swing_anchor].swing_blocked){
            part->attack_turn=part->attack_direction=part->strike_alpha=0;
            part->attack_y=0;
            part->angle=0;
        }
    }
    return 1;
}
static Draw *match_draw(Context *ctx,void *renderer,void *texture,const void *src,
                         const FRect *dest,int mirrored) {
    if (!ctx || renderer!=ctx->renderer || src || !dest || !readable(dest,sizeof(*dest))) return NULL;
    if (!isfinite(dest->x) || !isfinite(dest->y) || !isfinite(dest->w) || !isfinite(dest->h) || !ctx->index) return NULL;
    Draw key={.texture=texture,.mirrored=mirrored,.rect={.x=dest->x-0.02f}};
    size_t low=0,high=ctx->count;
    while (low<high) { size_t m=low+(high-low)/2;
        if (draw_key_compare(ctx->index[m],&key)<0) low=m+1; else high=m;
    }
    Draw *found=NULL; int matches=0;
    for (size_t i=low;i<ctx->count;++i) {
        Draw *d=ctx->index[i];
        if (d->texture!=texture || d->mirrored!=mirrored || d->rect.x>dest->x+0.02f) break;
        if (d->texture==texture && d->mirrored==mirrored && same_rect(&d->rect,dest)) { found=d; ++matches; }
    }
    /* Match the complete draw identity, including unselected layers; two
     * plausible draws can never authorize a transform by their array order. */
    return matches==1 && found->eligible ? found:NULL;
}
static void record_rotation(const Draw *d) {
    if (d->work) {
        InterlockedExchange64(&work_last_id,d->id);
        InterlockedExchange64(&work_last_angle_mdeg,(LONG64)llround(d->angle*1000));
        InterlockedIncrement64(&work_rotations);
        return;
    }
    if(d->gait==HUMANOID_GAIT) InterlockedIncrement64(&humanoid_rotations);
    if((d->movement_id&MOTION_KIND_MASK)==RAMP_MOTION_KIND) InterlockedIncrement64(&ramp_rotations);
    if((d->movement_id&MOTION_KIND_MASK)==STAIR_MOTION_KIND) InterlockedIncrement64(&stair_rotations);
    if(d->depth){
        InterlockedIncrement64(&lower_rotations);
        InterlockedOr64(&lower_depth_mask,(LONG64)1<<(d->depth-1));
    }
    InterlockedIncrement64(&rotated_count);
    if (d->angle>0) InterlockedIncrement64(&positive_count); else InterlockedIncrement64(&negative_count);
    InterlockedExchange64(&last_id,d->id);
    InterlockedExchange64(&last_angle_mdeg,(LONG64)llround(d->angle*1000));
    InterlockedExchange64(&last_side,d->side);
    InterlockedExchange64(&last_progress_milli,(LONG64)llround(d->progress*1000));
    InterlockedExchange64(&last_movement_id,(LONG64)d->movement_id);
}
static void record_hop(const Draw *d) {
    if(d->bubble){InterlockedIncrement64(&hop_bubble_draws);return;}
    InterlockedExchange64(&last_hop_id,d->id);
    InterlockedExchange64(&last_hop_millipixels,(LONG64)llround(d->lift*1000));
    InterlockedIncrement64(&quadruped_hops);
}
static int try_breathing(void *renderer,void *texture,const Draw *draw,int mirror) {
    if (!draw->breath_permille) return 0;
    if (!draw_breathing(renderer,texture,draw,mirror)) {
        InterlockedIncrement64(&breath_failed_draws);
        return 0;
    }
    InterlockedExchange64(&breath_last_id,draw->id);
    InterlockedExchange64(&breath_last_permille,draw->breath_permille);
    InterlockedIncrement64(&breath_draws);
    return 1;
}
static volatile LONG64 hit_draws,hit_flash_draws,hit_last_id,dodge_passthrough;
static int try_hit(Context *ctx,void *texture,const Draw *d,int mirror) {
    if(!d->hit || ctx->draws[d->swing_anchor].swing_blocked)return 0;
    FRect rect=posed_rect(d);
    VertexColor color;
    int drawn=0;
    if(d->hit_tint && texture_vertex_color(texture,&color)){
        color.g=(uint8_t)(color.g*(255-d->hit_tint)/255);
        color.b=(uint8_t)(color.b*(255-d->hit_tint)/255);
        double radians=d->angle*(3.14159265358979323846/180.0);
        float cs=(float)cos(radians),sn=(float)sin(radians);
        TextureVertex vertices[4];
        const int triangles[]={0,1,2,1,3,2};
        for(int i=0;i<4;++i){
            float x=(i&1 ? rect.w:0)-d->pivot.x,y=(i&2 ? rect.h:0)-d->pivot.y;
            vertices[i]=(TextureVertex){{rect.x+d->pivot.x+x*cs-y*sn,rect.y+d->pivot.y+x*sn+y*cs},
                color,{(float)((i&1)!=mirror),(float)(i>>1)}};
        }
        drawn=render_texture_geometry(ctx->renderer,texture,vertices,4,triangles,6)==0;
        if(drawn && d==ctx->draws+d->swing_anchor)InterlockedIncrement64(&hit_flash_draws);
    }
    if(!drawn)drawn=original_copy_ex(ctx->renderer,texture,NULL,&rect,d->angle,&d->pivot,mirror)==0;
    if(drawn && d==ctx->draws+d->swing_anchor){
        InterlockedExchange64(&hit_last_id,d->id);
        InterlockedIncrement64(&hit_draws);
    }
    return drawn;
}

/* Submit the surviving pieces together so a failed replacement can replay
 * every original fragment. Source coordinates stay pixel-aligned after flips. */
static int draw_clipped_swing(void *renderer,const Draw *draw,const SwingRect *src,const FRect *dest) {
    TextureVertex vertices[SWING_GRID*SWING_GRID*4];
    int indices[SWING_GRID*SWING_GRID*6],quads=0;
    SwingRect b=draw->swing_bounds;
    int left=draw->swing_mirror ? SWING_W-b.x-b.w:b.x;
    float u_scale=1.0f/(SWING_FRAME_COUNT*b.w),v_scale=1.0f/(draw->swing_banks*b.h);
    for(int ty=0;ty<SWING_GRID;++ty) for(int tx=0;tx<SWING_GRID;++tx) {
        if(!(draw->swing_visible&(1<<(ty*SWING_GRID+tx))))continue;
        int x0=tx*SWING_TILE-left,x1=x0+SWING_TILE;
        int y0=ty*SWING_TILE-b.y,y1=y0+SWING_TILE;
        if(x0<0)x0=0;
        if(y0<0)y0=0;
        if(x1>b.w)x1=b.w;
        if(y1>b.h)y1=b.h;
        if(x0>=x1 || y0>=y1)continue;
        int base=quads*4;
        for(int corner=0;corner<4;++corner) {
            int x=corner&1 ? x1:x0,y=corner&2 ? y1:y0;
            int u=src->x+(draw->swing_mirror ? b.w-x:x);
            vertices[base+corner]=(TextureVertex){
                {dest->x+x*draw->rect.w/SWING_TILE,dest->y+y*draw->rect.h/SWING_TILE},
                {255,255,255,255},{u*u_scale,(src->y+y)*v_scale}};
        }
        const int quad[]={base,base+1,base+2,base+1,base+3,base+2};
        memcpy(indices+quads*6,quad,sizeof(quad));
        ++quads;
    }
    return quads && render_texture_geometry(renderer,draw->swing_texture,vertices,quads*4,indices,quads*6)==0;
}

static int try_swing(void *renderer,const Draw *draw) {
    if (!draw->swing_texture || !draw->swing_center) return 0;
    SwingRect b=draw->swing_bounds;
    SwingRect src={draw->swing_frame*b.w,draw->swing_bank*b.h,b.w,b.h};
    FRect dest=posed_rect(draw);
    if(draw->swing_clipped) {
        if(!draw_clipped_swing(renderer,draw,&src,&dest))return 0;
        InterlockedIncrement64(&swing_clipped_draws);
    } else if(original_copy_ex(renderer,draw->swing_texture,&src,&dest,0,NULL,draw->swing_mirror)!=0)return 0;
    InterlockedExchange64(&swing_last_id,draw->id);
    InterlockedExchange64(&swing_last_frame,draw->swing_frame);
    InterlockedExchange64(&swing_last_direction,draw->swing_direction);
    InterlockedExchange64(&swing_last_mirror,draw->swing_mirror);
    if(draw->swing_mirror!=draw->mirrored)InterlockedIncrement64(&swing_turn_draws);
    InterlockedIncrement64(&swing_draws);
    return 1;
}
static int try_swing_fragment(Context *ctx,Draw *part) {
    if(!part->swing_texture)return 0;
    Draw *center=ctx->draws+part->swing_anchor;
    if(center->swing_blocked)return 0;
    /* Only a successful composite can suppress the original fragments. The
     * center is known even when DFHack draws an arm or the head first. */
    if(!center->swing_result) center->swing_result=try_swing(ctx->renderer,center)?1:-1;
    return center->swing_result>0;
}
static volatile LONG64 combat_turn_draws,combat_turn_last_id,combat_turn_last_direction;
static int draw_combat_attack(Context *ctx,void *texture,const Draw *d,int mirror) {
    const FRect rect=posed_rect(d);
    const FPoint pivot=posed_pivot(d);
    int result=original_copy_ex(ctx->renderer,texture,NULL,&rect,d->angle,&pivot,mirror ^ d->attack_turn);
    if(!result){
        if(fabs(d->angle)>0.01)record_rotation(d);
        if(d->attack_turn && d==ctx->draws+d->swing_anchor){
            InterlockedExchange64(&combat_turn_last_id,d->id);
            InterlockedExchange64(&combat_turn_last_direction,d->attack_direction);
            InterlockedIncrement64(&combat_turn_draws);
        }
    }
    return result;
}
static int copy_wrapper(void *r,void *t,const void *src,const FRect *dest) {
    InterlockedIncrement64(&draws_count);
    if (InterlockedCompareExchange(&enabled,0,0)) {
        Draw *d=match_draw(current_context,r,t,src,dest,0);
        if (d && d->strike_alpha) d->strike_seen=1;
        if (d && d->attack_direction && draw_transformed(d)) return draw_combat_attack(current_context,t,d,0);
        if (d && try_hit(current_context,t,d,0)) return 0;
        if (!DRC_ACTIONS && d && try_swing_fragment(current_context,d)) return 0;
        if (!DRC_ACTIONS && d && try_breathing(r,t,d,0)) return 0;
        if (d && d->lift>0.01f) {
            FRect lifted=posed_rect(d);
            record_hop(d);
            return original_copy(r,t,src,&lifted);
        }
        if (d && fabs(d->angle)>0.01) { record_rotation(d); return original_copy_ex(r,t,src,dest,d->angle,&d->pivot,0); }
    }
    InterlockedIncrement64(&skipped_count);
    return original_copy(r,t,src,dest);
}
static int copy_ex_wrapper(void *r,void *t,const void *src,const FRect *dest,double angle,const FPoint *pivot,int flip) {
    InterlockedIncrement64(&draws_count);
    if (InterlockedCompareExchange(&enabled,0,0) && angle==0.0 && !pivot && (flip==0 || flip==1)) {
        Draw *d=match_draw(current_context,r,t,src,dest,flip==1);
        if (d && d->strike_alpha) d->strike_seen=1;
        if (d && d->attack_direction && draw_transformed(d)) return draw_combat_attack(current_context,t,d,flip);
        if (d && try_hit(current_context,t,d,flip)) return 0;
        if (!DRC_ACTIONS && d && try_swing_fragment(current_context,d)) return 0;
        if (!DRC_ACTIONS && d && try_breathing(r,t,d,flip==1)) return 0;
        if (d && d->lift>0.01f) {
            FRect lifted=posed_rect(d);
            record_hop(d);
            return original_copy_ex(r,t,src,&lifted,0,NULL,flip);
        }
        /* SDL flips texture coordinates, not the geometry rotation angle. */
        if (d && fabs(d->angle)>0.01) { record_rotation(d); return original_copy_ex(r,t,src,dest,d->angle,&d->pivot,flip); }
    }
    InterlockedIncrement64(&skipped_count);
    return original_copy_ex(r,t,src,dest,angle,pivot,flip);
}
static int renderer_info(void *renderer,void **sdl,int *ox,int *oy,int *tile) {
    if (!readable(renderer,0x188)) return 0;
    uint8_t *r=renderer;
    *sdl=*(void **)(r+0x108);
    *ox=*(int32_t *)(r+0x170); *oy=*(int32_t *)(r+0x174); int zoom=*(int32_t *)(r+0x184);
    if (!*sdl || zoom<1 || zoom>16384 || *ox<-10000000 || *ox>10000000 || *oy<-10000000 || *oy>10000000) return 0;
    *tile=zoom*32/128; if (*tile<1) *tile=1;
    return 1;
}
static int viewport_matches(const Snapshot *s,const void *viewport) {
    if (!s || !viewport) return 0;
    if (replay_viewport_matches(s,viewport)) return 1;
    /* DF may swap viewport buffers between Lua updates and rendering. Resolve
     * the main viewport in the render scope instead of retaining one buffer's
     * identity. Lower viewports still cannot authorize a transform. */
    if (s->viewport_slot)
        return readable(s->viewport_slot,sizeof(*s->viewport_slot)) && *s->viewport_slot==viewport;
    return s->viewport && s->viewport==viewport;
}
static int background_state(const void *viewport) {
    if (!readable(viewport,0x30)) return -1;
    const uint8_t *vp=viewport;
    int32_t x,y; const int32_t *background;
    memcpy(&x,vp+4,4); memcpy(&y,vp+8,4); memcpy(&background,vp+0x28,8);
    if (x<1 || y<1 || x>2048 || y>2048 || (size_t)x*y>1024*1024) return -1;
    size_t count=(size_t)x*y;
    if (!readable(background,count*sizeof(*background))) return -1;
    for (size_t i=0;i<count;++i) if (background[i]) return 1;
    return 0;
}
#include "frame-cache.h"
#include "movement-continuity.h"
static unsigned char guard_main_readability(void *vp,const void *caller,unsigned char result) {
    if (result && caller==main_readable_return && InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready()) {
        InterlockedIncrement64(&late_readiness_calls);
        /* The original pass captures its main viewport independently of our
         * entry check. Validate that exact argument at its existing early-out,
         * after synchronization and before any coverage is cleared. Other
         * viewport_readable callers retain the original semantics. */
        if (background_state(vp)!=1 && !(current_frame_use && current_frame_use->lower_cover &&
            current_frame_use->lower_mask && current_frame_use->fresh_capture && vp==render_frame.viewport)) {
            InterlockedIncrement64(&late_empty_frames_skipped);
            return 0;
        }
    }
    return result;
}
static unsigned char readable_wrapper(void *vp) {
    const void *caller=__builtin_return_address(0);
    return guard_main_readability(vp,caller,original_readable(vp));
}
/* The pinned build inlines its idle check. R12 holds the main viewport here.
 * Both continuations overwrite flags before using them. No C call or register
 * changes are permitted inside the inlined decision. */
__attribute__((naked)) static void ramp_redraw_gate(void){
    __asm__ volatile(
        "cmpq %r12, ramp_redraw_viewport(%rip)\n\t"
        "jne 1f\n\t"
        "jmpq *ramp_redraw_resume(%rip)\n"
        "1: jmpq *ramp_redraw_original(%rip)\n");
}
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
#include "render-phase-diagnostic.h"
#endif /* DRC_ACTIONS */
static void render_pass(void *renderer) {
    InterlockedIncrement64(&render_calls);
    uint64_t entered=GetTickCount64();
    int measuring=InterlockedCompareExchange(&enabled,0,0)!=0;
    if(measuring){uint64_t previous=(uint64_t)InterlockedExchange64(&last_render_tick_ms,(LONG64)entered);if(previous && entered>=previous)record_max_ms(&max_render_gap_ms,entered-previous);}
    if (InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready()) {
        int ready=-1,cached=0;FrameUse frame_use={0};uint64_t now=GetTickCount64();
        AcquireSRWLockShared(&snapshot_lock);
        const Snapshot *s=snapshot_data;
        if (s && s->viewport_slot && now>=s->timestamp && now-s->timestamp<=SNAPSHOT_TTL_MS &&
            readable(s->viewport_slot,sizeof(*s->viewport_slot)))
        { ready=background_state(*s->viewport_slot);cached=prepare_render_frame(renderer,s,&frame_use); }
        ReleaseSRWLockShared(&snapshot_lock);
#ifdef DS_STATUS_MOTION_TRACE
        trace_status_frame(ready,cached,&frame_use);
#endif
        record_max_ms(&max_frame_prepare_ms,GetTickCount64()-entered);
        if(cached){uint64_t pass=GetTickCount64();int drawn=draw_render_frame(renderer,&frame_use);record_max_ms(&max_interpolation_pass_ms,GetTickCount64()-pass);if(drawn)return;}
        /* An incoherent copy must not fall through to the upstream pass with
         * a different live foreground. Leave this game frame intact. */
        if(frame_use.visual_rejected){InterlockedIncrement64(&incoherent_frames_skipped);return;}
        /* A reusable viewport can be active with allocated foreground buffers
         * while its current background is entirely empty. Clearing previous
         * coverage in that phase destroys the cached map and cannot repaint it.
         * Leave the game's existing frame intact; resume the whole upstream
         * pass once its base layer is ready. No buffers or world data change. */
        if (ready!=1) {
            InterlockedIncrement64(ready ? &unready_frames_skipped:&empty_frames_skipped);
            return;
        }
    }
    uint64_t pass=GetTickCount64();original_render(renderer);
    if(measuring)record_max_ms(&max_interpolation_pass_ms,GetTickCount64()-pass);
}
static void render_wrapper(void *renderer){
#if DRC_ACTIONS /* profile */
    render_pass(renderer);
#else /* DRC_ACTIONS */
    phase_begin(renderer);render_pass(renderer);
#ifdef DS_PHASE_DIAGNOSTIC
    phase_end();
#endif
#endif /* DRC_ACTIONS */
}
static int writable_pointer(void *address) {
    MEMORY_BASIC_INFORMATION info;
    if ((uintptr_t)address%sizeof(void *) || !readable(address,sizeof(void *)) ||
        !VirtualQuery(address,&info,sizeof(info))) return 0;
    DWORD p=info.Protect&0xff;
    return p==PAGE_READWRITE || p==PAGE_WRITECOPY || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY;
}
#include "pan-sync.h"
/* This changes only the upstream plugin's tracking key. Its movement vector,
 * source positions, start times and coverage remain owned by upstream. */
static int transfer_main_state(void **previous,const void *next,uintptr_t begin,uintptr_t end,
                               uintptr_t capacity,uint64_t revision,const ViewSignature *before,
                               const ViewSignature *after) {
    if (!previous || !writable_pointer(previous) || !*previous || !next || *previous==next ||
        !before || !after || memcmp(before,after,sizeof(*before)) ||
        !begin || end<begin || capacity<end || (end-begin)%VIEWPORT_STATE_STRIDE ||
        end-begin>64*VIEWPORT_STATE_STRIDE || !readable((void *)begin,end-begin)) return 0;
    uint8_t *found=NULL; size_t matches=0;
    for (uintptr_t p=begin;p<end;p+=VIEWPORT_STATE_STRIDE) {
        const uint8_t *state=(const uint8_t *)p;
        const void *key; memcpy(&key,state,sizeof(key));
        if (key==next) return 0; /* Never merge two independent viewports. */
        if (key==*previous) { found=(uint8_t *)p; ++matches; }
    }
    if (matches!=1 || !writable_pointer(found) || found[24]!=1 ||
        memcmp(found+8,&after->dimx,4) || memcmp(found+16,&revision,8)) return 0;
    InterlockedExchangePointer((void *volatile *)found,(void *)next);
    InterlockedExchangePointer((void *volatile *)previous,(void *)next);
    return 1;
}
static int live_signature(void *renderer,void *viewport,const Snapshot *s,ViewSignature *out) {
    if (!s || !s->viewport_slot || !viewport_matches(s,viewport) ||
        !readable(renderer,0x188) || !readable(viewport,28) || !smooth_module) return 0;
    uintptr_t slot=(uintptr_t)s->viewport_slot;
    if (slot<0x18 || !readable((void *)(slot-0x18),0x718)) return 0;
    uint8_t *gps=(uint8_t *)(slot-0x18),*r=renderer,*vp=viewport,*base=(uint8_t *)smooth_module;
    if (!readable(base+WINDOW_Z_IMPORT_RVA,8)) return 0;
    const void *z_variable=*(const void **)(base+WINDOW_Z_IMPORT_RVA);
    if (!readable(z_variable,8)) return 0;
    const int32_t *z=*(const int32_t *const *)z_variable;
    if (!readable(z,4)) return 0;
    /* Match the compiled function's narrowing and field order exactly. */
    memset(out,0,sizeof(*out)); out->z=*z;
    memcpy(&out->dimx,vp+4,2); memcpy(&out->dimy,vp+8,2);
    memcpy(&out->clipx0,vp+12,2); memcpy(&out->clipy0,vp+20,2);
    memcpy(&out->clipx1,vp+16,2); memcpy(&out->clipy1,vp+24,2);
    memcpy(&out->zoom,r+0x184,4);
    memcpy(&out->ox,r+0x170,2); memcpy(&out->oy,r+0x174,2);
    memcpy(&out->screenx,gps+0x710,2); memcpy(&out->screeny,gps+0x714,2);
    return out->dimx>0 && out->dimy>0 && out->zoom>0;
}
static void context_wrapper(void *renderer,void *viewport) {
    InterlockedIncrement64(&context_calls);
    uint8_t *base=(uint8_t *)smooth_module;
    uint64_t revision=base ? *(uint64_t *)(base+active_layout->revision):0;
    if (base && *(void **)(base+active_layout->previous_viewport)!=viewport &&
        InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready() &&
        *(uint8_t *)(base+HAS_CONTEXT_RVA)) {
        AcquireSRWLockShared(&snapshot_lock);
        Snapshot *s=snapshot_data; uint64_t now=GetTickCount64(); ViewSignature next;
        if (s && now>=s->timestamp && now-s->timestamp<=SNAPSHOT_TTL_MS &&
            live_signature(renderer,viewport,s,&next)) {
            const uintptr_t *vector=(const uintptr_t *)(base+VIEWPORTS_RVA);
            if (transfer_main_state((void **)(base+active_layout->previous_viewport),viewport,
                    vector[0],vector[1],vector[2],revision,
                    (const ViewSignature *)(base+VISUAL_CONTEXT_RVA),&next))
                InterlockedIncrement64(&continuity_rebinds);
        }
        ReleaseSRWLockShared(&snapshot_lock);
    }
    original_context(renderer,viewport);
    if (base && revision!=*(uint64_t *)(base+active_layout->revision)) InterlockedIncrement64(&context_resets);
}
static int valid_viewport_address(double address) {
    return isfinite(address) && address>0 && address<=9007199254740991.0 && floor(address)==address &&
        readable((const void *)(uintptr_t)address,1);
}
static int begin_view_context(Context *ctx,void *renderer,const void *viewport,const Proxy *proxies,size_t count,int allow_lower) {
    memset(ctx,0,sizeof(*ctx)); ctx->previous=current_context;
    if (!InterlockedCompareExchange(&enabled,0,0) || !render_bindings_ready() ||
        !count || count>MAX_PROXIES || !readable(proxies,count*sizeof(*proxies))) return 0;
    void *sdl; int ox,oy,tile;
    if (!renderer_info(renderer,&sdl,&ox,&oy,&tile)) return 0;
    ctx->renderer=sdl;
    uint64_t now=GetTickCount64(); int ready=0;
    AcquireSRWLockShared(&snapshot_lock);
    const Snapshot *s=viewport_matches(snapshot_data,viewport)?snapshot_data:
        (allow_lower?lower_view_snapshot(snapshot_data,viewport):NULL);
    if (!s) InterlockedIncrement64(&excluded_viewport_stages);
    else if (now>=s->timestamp && now-s->timestamp<=SNAPSHOT_TTL_MS) {
        ready=prepare_draws(ctx,proxies,count,ox,oy,tile,s,max_angle);
    }
    ReleaseSRWLockShared(&snapshot_lock);
    if (ready) { ctx->renderer=sdl; current_context=ctx; }
    return ready;
}
static int begin_context(Context *ctx,void *renderer,const void *viewport,const Proxy *proxies,size_t count){
    return begin_view_context(ctx,renderer,viewport,proxies,count,0);
}
static void end_context(Context *ctx) { current_context=ctx->previous; free_draws(ctx); }
static void stage_wrapper(void *renderer,void *vp,const void *vector,const void *coverage) {
    InterlockedIncrement64(&stages_count);
    Context ctx; int ready=0,borrowed=0;Context *outside=current_context;
    if (readable(vector,3*sizeof(void *))) {
        const uintptr_t *v=vector;
        if (v[0] && v[1]>=v[0] && v[2]>=v[1] && v[1]-v[0]<=MAX_PROXIES*sizeof(Proxy) &&
            !((v[1]-v[0])%sizeof(Proxy))){
            size_t count=(v[1]-v[0])/sizeof(Proxy);
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
            phase_proxies((const Proxy *)v[0],count,renderer);
#endif /* DRC_ACTIONS */
            PreparedStage *p=prepared_stage;
            while(p && (p->renderer!=renderer || p->viewport!=vp || p->proxies!=(const Proxy *)v[0] || p->count!=count))p=p->previous;
            if(p &&
                InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready()){
                current_context=p->context;ready=borrowed=1;
            }else ready=begin_context(&ctx,renderer,vp,(const Proxy *)v[0],count);
        }
    }
    /* An invalid inner context must never inherit its caller's metadata. */
    if (!ready) current_context=NULL;
    else for(size_t i=0;i<current_context->count;++i) {
        current_context->draws[i].swing_result=0;
        current_context->draws[i].strike_seen=0;
    }
    original_stage(renderer,vp,vector,coverage);
    if(ready && current_context->has_strikes)draw_strike_effects(current_context);
    if (ready && !borrowed) end_context(&ctx); else current_context=outside;
}
static void proxy_wrapper(void *renderer,const void *proxy) {
    /* The verified source only calls draw_proxy inside a viewport stage. An
     * excluded/invalid stage must not reacquire metadata through this hook:
     * that would bypass main-viewport and whole-creature validation. */
    if (!current_context) InterlockedIncrement64(&unscoped_proxy_calls);
    original_proxy(renderer,proxy);
}
#include "redraw-guard.h"
#include "continuity-cleanup.h"
#include "facing-scan.h"

static const SmoothLayout *module_layout(HMODULE module) {
    wchar_t path[32768]; BCRYPT_ALG_HANDLE alg=NULL; BCRYPT_HASH_HANDLE hash=NULL;
    HANDLE file=INVALID_HANDLE_VALUE; uint8_t *object=NULL; uint8_t digest[32],buffer[65536];
    DWORD object_size=0,got=0,bytes=0; const SmoothLayout *layout=NULL;
    DWORD len=GetModuleFileNameW(module,path,32768);
    if (!len || len>=32768) goto done;
    file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE || BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0 ||
        BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,(PUCHAR)&object_size,sizeof(object_size),&got,0)<0) goto done;
    object=malloc(object_size); if (!object) goto done;
    if (BCryptCreateHash(alg,&hash,object,object_size,NULL,0,0)<0) goto done;
    for (;;) {
        if (!ReadFile(file,buffer,sizeof(buffer),&bytes,NULL)) goto done;
        if (!bytes) break;
        if (BCryptHashData(hash,buffer,bytes,0)<0) goto done;
    }
    if (BCryptFinishHash(hash,digest,sizeof(digest),0)<0) goto done;
    layout=layout_for_digest(digest);
done:
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);
    free(object); return layout;
}
static int tick_call_valid(HMODULE module, const SmoothLayout *layout) {
    const uint8_t call[]={0xff,0x15,layout->tick_byte,0xa7,0x02,0x00};
    if (!module) return 0;
    const uint8_t *address=(const uint8_t *)module+layout->tick_call;
    return readable(address,sizeof(call)) && !memcmp(address,call,sizeof(call));
}
static int verify_module(HMODULE module) {
    const SmoothLayout *layout=module_layout(module);
    if (!layout || (active_layout && layout!=active_layout)) return 0;
    static const uint8_t movement_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x54,0x41,0x55};
    static const uint8_t collect_bytes[]={0x48,0x8b,0xc4,0x44,0x88,0x48,0x20,0x4c,0x89,0x40,0x18,0x48,0x89,0x50,0x10,0x48,0x89,0x48,0x08};
    static const uint8_t stage_bytes[]={0x40,0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x88,0,0,0,0x0f,0x29,0x74,0x24};
    const uint8_t proxy_bytes[]={0x48,0x83,0xec,0x78,0x0f,0x29,0x74,0x24,0x60,0x48,0x8b,0x05,layout->proxy_byte,0xc1,0x03,0,0x48,0x33,0xc4,0x48,0x89,0x44,0x24,0x50};
    static const uint8_t context_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20};
    static const uint8_t render_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x55,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
    static const uint8_t sync_bytes[]={0x48,0x8b,0xc4,0x48,0x89,0x50,0x10,0x48,0x89,0x48,0x08,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48};
    static const uint8_t ratio_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41};
    static const uint8_t readable_bytes[]={0x48,0x81,0xec,0x88,0x01,0,0,0x48,0x85,0xc9,0x0f,0x84,0xc9,0,0,0};
    const uint8_t main_readable_call[]={0xe8,layout->readable_byte,0x2f,0,0,0x84,0xc0};
    static const uint8_t draw_all_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x4c,0x89,0x44,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56};
    static const uint8_t redraw_tile_bytes[]={0x44,0x89,0x4c,0x24,0x20,0x44,0x89,0x44,0x24,0x18,0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x57,0x48,0x8b,0xec};
    const uint8_t ramp_gate_bytes[]={0x48,0x83,0x3d,layout->ramp_byte,0xa4,0x03,0x00,0x00,0x75,0x58};
    static const uint8_t ramp_resume_bytes[]={0x4c,0x8d,0x44,0x24,0x70,0x49,0x8b,0xd5};
    uint8_t *base=(uint8_t *)module;
    if(!readable(base+layout->movement,sizeof(movement_bytes)) || memcmp(base+layout->movement,movement_bytes,sizeof(movement_bytes)))return 0;
    if(!readable(base+layout->collect,sizeof(collect_bytes)) || memcmp(base+layout->collect,collect_bytes,sizeof(collect_bytes)))return 0;
    if (!readable(base,sizeof(IMAGE_DOS_HEADER))) return 0;
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)base;
    if (dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || dos->e_lfanew>1024*1024 ||
        !readable(base+dos->e_lfanew,sizeof(IMAGE_NT_HEADERS64))) return 0;
    IMAGE_NT_HEADERS64 *pe=(IMAGE_NT_HEADERS64 *)(base+dos->e_lfanew);
    if (pe->Signature!=IMAGE_NT_SIGNATURE || pe->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
        pe->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC || pe->OptionalHeader.SizeOfImage<layout->previous_viewport+8 ||
        !readable(base+layout->stage,sizeof(stage_bytes)) || !readable(base+layout->proxy,sizeof(proxy_bytes)) ||
        !readable(base+layout->context,sizeof(context_bytes)) || memcmp(base+layout->context,context_bytes,sizeof(context_bytes)) ||
        !readable(base+layout->render,sizeof(render_bytes)) || memcmp(base+layout->render,render_bytes,sizeof(render_bytes)) ||
        !readable(base+layout->sync,sizeof(sync_bytes)) || memcmp(base+layout->sync,sync_bytes,sizeof(sync_bytes)) ||
        !readable(base+layout->shift_ratio,sizeof(ratio_bytes)) || memcmp(base+layout->shift_ratio,ratio_bytes,sizeof(ratio_bytes)) ||
        !readable(base+layout->readable_fn,sizeof(readable_bytes)) || memcmp(base+layout->readable_fn,readable_bytes,sizeof(readable_bytes)) ||
        !readable(base+layout->draw_all,sizeof(draw_all_bytes)) || memcmp(base+layout->draw_all,draw_all_bytes,sizeof(draw_all_bytes)) ||
        !readable(base+layout->redraw,sizeof(redraw_tile_bytes)) || memcmp(base+layout->redraw,redraw_tile_bytes,sizeof(redraw_tile_bytes)) ||
        !readable(base+layout->ramp_gate,sizeof(ramp_gate_bytes)) || memcmp(base+layout->ramp_gate,ramp_gate_bytes,sizeof(ramp_gate_bytes)) ||
        !readable(base+layout->ramp_resume,sizeof(ramp_resume_bytes)) || memcmp(base+layout->ramp_resume,ramp_resume_bytes,sizeof(ramp_resume_bytes)) ||
        !readable(base+layout->readable_return-5,sizeof(main_readable_call)) || memcmp(base+layout->readable_return-5,main_readable_call,sizeof(main_readable_call)) ||
        memcmp(base+layout->stage,stage_bytes,sizeof(stage_bytes)) || memcmp(base+layout->proxy,proxy_bytes,sizeof(proxy_bytes)) ||
        !readable(base+layout->copy,8) || !readable(base+layout->copy_ex,8) ||
        !readable(base+TICK_RVA,8) || !tick_call_valid(module,layout)) return 0;
    copy_slot=(void **)(base+layout->copy); copy_ex_slot=(void **)(base+layout->copy_ex);
    draw_all_address=base+layout->draw_all;original_redraw_tile=(RedrawTileFn)(base+layout->redraw);
    tick_slot=(void **)(base+TICK_RVA);
    original_copy=(CopyFn)*copy_slot; original_copy_ex=(CopyExFn)*copy_ex_slot; original_tick=(TickFn)*tick_slot;
    if (!executable((void *)original_copy) || !executable((void *)original_copy_ex) || !executable((void *)original_tick)) return 0;
    original_gps_import=(void *)GetProcAddress(GetModuleHandleW(L"dfhack.dll"),"?gps@global@df@@3PEAUgraphic@2@EA");
    if(!original_gps_import || !readable(base+GPS_IMPORT_RVA,8) || *(void **)(base+GPS_IMPORT_RVA)!=original_gps_import) return 0;
    HMODULE copy_owner=NULL,copy_ex_owner=NULL,tick_owner=NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCWSTR)original_copy,&copy_owner) ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCWSTR)original_copy_ex,&copy_ex_owner) || copy_owner!=copy_ex_owner ||
        GetProcAddress(copy_owner,"SDL_RenderCopyF")!=(FARPROC)original_copy ||
        GetProcAddress(copy_owner,"SDL_RenderCopyExF")!=(FARPROC)original_copy_ex ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCWSTR)original_tick,&tick_owner) || tick_owner!=GetModuleHandleW(L"dfhack.dll") ||
        GetProcAddress(tick_owner,TICK_EXPORT)!=(FARPROC)original_tick) return 0;
    dirty_fill_rect=(FillRectFn)GetProcAddress(copy_owner,"SDL_RenderFillRect");
    dirty_get_color=(GetColorFn)GetProcAddress(copy_owner,"SDL_GetRenderDrawColor");
    dirty_set_color=(SetColorFn)GetProcAddress(copy_owner,"SDL_SetRenderDrawColor");
    if(!executable((void *)dirty_fill_rect) || !executable((void *)dirty_get_color) || !executable((void *)dirty_set_color))return 0;
    render_texture_geometry=(TextureGeometryFn)GetProcAddress(copy_owner,"SDL_RenderGeometry");
    query_work_texture=(QueryWorkTextureFn)GetProcAddress(copy_owner,"SDL_QueryTexture");
    get_draw_blend=(GetDrawBlendFn)GetProcAddress(copy_owner,"SDL_GetRenderDrawBlendMode");
    set_draw_blend=(SetDrawBlendFn)GetProcAddress(copy_owner,"SDL_SetRenderDrawBlendMode");
    if(!executable((void *)get_draw_blend) || !executable((void *)set_draw_blend)){
        get_draw_blend=NULL;
        set_draw_blend=NULL;
    }
    get_texture_color=(TextureColorFn)GetProcAddress(copy_owner,"SDL_GetTextureColorMod");
    get_texture_alpha=(TextureAlphaFn)GetProcAddress(copy_owner,"SDL_GetTextureAlphaMod");
    if (!executable((void *)render_texture_geometry) || !executable((void *)get_texture_color) ||
        !executable((void *)get_texture_alpha)) render_texture_geometry=NULL;
    swing_create=(SwingCreateFn)GetProcAddress(copy_owner,"SDL_CreateTexture");
    swing_upload=(SwingUploadFn)GetProcAddress(copy_owner,"SDL_UpdateTexture");
    swing_blend=(SwingBlendFn)GetProcAddress(copy_owner,"SDL_SetTextureBlendMode");
    swing_destroy=(SwingDestroyFn)GetProcAddress(copy_owner,"SDL_DestroyTexture");
    if (!executable((void *)swing_create) || !executable((void *)swing_upload) ||
        !executable((void *)swing_blend) || !executable((void *)swing_destroy)) swing_create=NULL;
    stage_address=base+layout->stage; proxy_address=base+layout->proxy; context_address=base+layout->context;
    render_address=base+layout->render; readable_address=base+layout->readable_fn;main_readable_return=base+layout->readable_return;
    collect_proxies_address=base+layout->collect;
    ramp_redraw_address=base+layout->ramp_gate;ramp_redraw_resume=base+layout->ramp_resume;
    sync_address=base+layout->sync;shift_ratio_address=base+layout->shift_ratio;get_movement_address=base+layout->movement;
    if (!active_layout) active_layout=layout;
    return 1;
}
static int swap_slot(void **slot,void *expected,void *replacement) {
    DWORD previous=0; if (!slot || !VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&previous)) return 0;
    void *found=InterlockedCompareExchangePointer((void *volatile *)slot,replacement,expected);
    DWORD ignored; VirtualProtect(slot,sizeof(*slot),previous,&ignored);
    return found==expected || found==replacement;
}
static void restore_slots(void) {
    if (tick_slot) swap_slot(tick_slot,(void *)tick_wrapper,(void *)original_tick);
    if (copy_slot) swap_slot(copy_slot,(void *)copy_wrapper,(void *)original_copy);
    if (copy_ex_slot) swap_slot(copy_ex_slot,(void *)copy_ex_wrapper,(void *)original_copy_ex);
}
typedef enum { SLOT_UNBOUND,SLOT_ORIGINAL,SLOT_WRAPPER,SLOT_FOREIGN,SLOT_UNREADABLE } SlotState;
static SlotState classify_slot(void *value,void *original,void *wrapper) {
    if (!value) return SLOT_UNBOUND;
    if (value==original) return SLOT_ORIGINAL;
    if (value==wrapper) return SLOT_WRAPPER;
    return SLOT_FOREIGN;
}
static const char *slot_name(SlotState state) {
    static const char *names[]={"unbound","original","wrapper","foreign","unreadable"};
    return names[state];
}
static SlotState read_slot(void **slot,void *original,void *wrapper) {
    if (!slot || !readable(slot,sizeof(*slot))) return SLOT_UNREADABLE;
    /* Unlike a compare-exchange, an atomic load also works on a readable slot
     * page that another component has made read-only. */
    return classify_slot(__atomic_load_n(slot,__ATOMIC_ACQUIRE),original,wrapper);
}
static int known_slot(SlotState state) { return state<=SLOT_WRAPPER; }
static int bound_slot(SlotState state) { return state==SLOT_ORIGINAL || state==SLOT_WRAPPER; }
/* Caller holds control_lock. The render path can only turn enabled off. */
static int health_native(SlotState *copy,SlotState *copy_ex,SlotState *tick) {
    *copy=read_slot(copy_slot,(void *)original_copy,(void *)copy_wrapper);
    *copy_ex=read_slot(copy_ex_slot,(void *)original_copy_ex,(void *)copy_ex_wrapper);
    *tick=read_slot(tick_slot,(void *)original_tick,(void *)tick_wrapper);
    if (!hooks_attached) return 0;
    if (GetModuleHandleW(L"smooth-movement.plug.dll")!=smooth_module ||
        !known_slot(*copy) || !known_slot(*copy_ex) || !bound_slot(*tick) || !tick_call_valid(smooth_module,active_layout)) {
        InterlockedExchange(&restart_required,1); InterlockedExchange(&enabled,0);
        restore_slots();
        snprintf(error_text,sizeof(error_text),"Native binding changed; restart Dwarf Fortress before using " DRC_BINDING_LABEL " (slots %s/%s/%s)",slot_name(*copy),slot_name(*copy_ex),slot_name(*tick));
        return 0;
    }
    if (InterlockedCompareExchange(&enabled,0,0) && (*copy!=SLOT_WRAPPER || *copy_ex!=SLOT_WRAPPER || *tick!=SLOT_WRAPPER)) {
        InterlockedExchange(&enabled,0); InterlockedIncrement64(&slot_drift_count);
        /* Upstream disable/re-enable clears and rebinds its slots. Never write
         * into a NULL slot; remove only our own surviving wrapper. */
        restore_slots();
        *copy=read_slot(copy_slot,(void *)original_copy,(void *)copy_wrapper);
        *copy_ex=read_slot(copy_ex_slot,(void *)original_copy_ex,(void *)copy_ex_wrapper);
        *tick=read_slot(tick_slot,(void *)original_tick,(void *)tick_wrapper);
    }
    if (InterlockedCompareExchange(&restart_required,0,0)) {
        snprintf(error_text,sizeof(error_text),"Native bridge suspended; restart Dwarf Fortress with the supported binaries"); return 0;
    }
    return 1;
}
static int pin_address(const void *address) {
    HMODULE pinned=NULL;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        (LPCWSTR)address,&pinned)!=0;
}
static int install_native(void) {
    if (InterlockedCompareExchange(&restart_required,0,0)) { snprintf(error_text,sizeof(error_text),"Restart Dwarf Fortress before installing this native bridge again"); return 0; }
    if (InterlockedCompareExchange(&installed,0,0)) {
        if (hooks_attached) { SlotState a,b,c; return health_native(&a,&b,&c); }
        if (GetModuleHandleW(L"smooth-movement.plug.dll")!=smooth_module || !verify_module(smooth_module)) {
            snprintf(error_text,sizeof(error_text),"Cannot acquire the smooth-movement hooks");
            return 0;
        }
        MH_STATUS status=MH_EnableHook(MH_ALL_HOOKS);
        if (status!=MH_OK) {
            MH_DisableHook(MH_ALL_HOOKS);
            InterlockedExchange(&restart_required,1);
            snprintf(error_text,sizeof(error_text),"MinHook attach failed: %s",MH_StatusToString(status));
            return 0;
        }
        hooks_attached=1; error_text[0]=0; return 1;
    }
    HMODULE module=NULL;
    /* Hold a loader reference while inspecting the image. A weak handle from
     * GetModuleHandle could become dangling during an external plugin unload. */
    if (!GetModuleHandleExW(0,L"smooth-movement.plug.dll",&module)) { snprintf(error_text,sizeof(error_text),"smooth-movement.plug.dll is not loaded; enable smooth-movement first"); return 0; }
    if (!verify_module(module)) { FreeLibrary(module); snprintf(error_text,sizeof(error_text),"Unsupported or uninitialized smooth-movement binary (SHA-256, entry bytes, SDL slots)"); return 0; }
    /* Hooks and in-flight SDL callbacks must outlive a logical plugin unload.
     * PIN is intentionally process-lifetime: hot-swapping native DLLs requires
     * a game restart. SDL exports are pinned too, avoiding stale tail calls. */
    if (!pin_address(module) || !pin_address((void *)install_native) ||
        !pin_address((void *)original_copy) || !pin_address((void *)original_copy_ex) || !pin_address((void *)original_tick)) {
        FreeLibrary(module); snprintf(error_text,sizeof(error_text),"Could not pin native callback modules for this game session"); return 0;
    }
    FreeLibrary(module); /* PIN now owns the process-lifetime residency. */
    InterlockedExchange(&module_pinned,1);
    MH_STATUS result=MH_Initialize();
    if (result!=MH_OK && result!=MH_ERROR_ALREADY_INITIALIZED) goto fail;
    struct {void *target,*wrapper;void **original;} hooks[]={
        {stage_address,(void *)stage_wrapper,(void **)&original_stage},
        {proxy_address,(void *)proxy_wrapper,(void **)&original_proxy},
        {context_address,(void *)context_wrapper,(void **)&original_context},
        {render_address,(void *)render_wrapper,(void **)&original_render},
        {readable_address,(void *)readable_wrapper,(void **)&original_readable},
        {draw_all_address,(void *)draw_all_wrapper,(void **)&original_draw_all},
        {sync_address,(void *)sync_wrapper,(void **)&original_sync},
        {shift_ratio_address,(void *)shift_ratio_wrapper,(void **)&original_shift_ratio},
        {get_movement_address,(void *)get_movement_wrapper,(void **)&original_get_movement},
        {collect_proxies_address,(void *)collect_proxies_wrapper,(void **)&original_collect_proxies},
        {ramp_redraw_address,(void *)ramp_redraw_gate,&ramp_redraw_original}};
    size_t count=sizeof(hooks)/sizeof(*hooks);
    for(size_t i=0;i<count;++i){
        result=MH_CreateHook(hooks[i].target,hooks[i].wrapper,hooks[i].original);
        if(result!=MH_OK){for(size_t j=0;j<i;++j)MH_RemoveHook(hooks[j].target);goto fail;}
    }
    for(size_t i=0;i<count;++i){
        result=MH_EnableHook(hooks[i].target);
        if(result!=MH_OK){
            for(size_t j=0;j<count;++j)MH_DisableHook(hooks[j].target);
            /* Retain all pinned trampolines if any callback could be in flight. */
            InterlockedExchange(&restart_required,1);goto fail;
        }
    }
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
#ifdef DS_PHASE_DIAGNOSTIC
    if(!phase_install()){snprintf(error_text,sizeof(error_text),"Private phase probe setup failed");goto fail;}
#endif
#endif /* DRC_ACTIONS */
    smooth_module=module; hooks_attached=1; InterlockedExchange(&installed,1); error_text[0]=0; return 1;
fail:
    snprintf(error_text,sizeof(error_text),"MinHook install failed: %s",MH_StatusToString(result)); return 0;
}
static int enable_native(int value) {
    if (!value) {
        InterlockedExchange64(&last_render_tick_ms,0);
        InterlockedIncrement(&frame_epoch);
        InterlockedExchange(&enabled,0); restore_slots();
        AcquireSRWLockExclusive(&clock_lock); visual_clock.anchored=0; visual_clock.remainder=0; ReleaseSRWLockExclusive(&clock_lock);
        if (!InterlockedCompareExchange(&restart_required,0,0)) error_text[0]=0;
        return 1;
    }
    if (!InterlockedCompareExchange(&installed,0,0)) { snprintf(error_text,sizeof(error_text),"Call install() before enabling"); return 0; }
    SlotState a,b,c;
    if (!health_native(&a,&b,&c)) return 0;
    if (!active_layout || module_layout(smooth_module)!=active_layout) {
        InterlockedExchange(&enabled,0); InterlockedExchange(&restart_required,1); restore_slots();
        snprintf(error_text,sizeof(error_text),"smooth-movement file changed or cannot be verified; restart with the supported binary"); return 0;
    }
    if (!bound_slot(a) || !bound_slot(b) || !bound_slot(c)) {
        InterlockedExchange(&enabled,0); restore_slots(); snprintf(error_text,sizeof(error_text),"smooth-movement bindings are unbound; enable smooth-movement before activation"); return 0;
    }
    if (InterlockedCompareExchange(&enabled,0,0) && a==SLOT_WRAPPER && b==SLOT_WRAPPER && c==SLOT_WRAPPER) { error_text[0]=0; return 1; }
    InterlockedExchange(&enabled,0);
    if (!swap_slot(copy_slot,(void *)original_copy,(void *)copy_wrapper) ||
        !swap_slot(copy_ex_slot,(void *)original_copy_ex,(void *)copy_ex_wrapper) ||
        !swap_slot(tick_slot,(void *)original_tick,(void *)tick_wrapper)) {
        restore_slots(); snprintf(error_text,sizeof(error_text),"Animation slot changed during activation; refusing activation"); return 0;
    }
    AcquireSRWLockExclusive(&clock_lock); visual_clock.anchored=0; visual_clock.remainder=0; ReleaseSRWLockExclusive(&clock_lock);
    error_text[0]=0; InterlockedExchange(&enabled,1); return 1;
}

/* Release the SDL slots and inline entries. In-flight calls can still use our
 * pinned trampolines when returning to the original function. */
static int release_hooks_native(void) {
    enable_native(0);
    if (!hooks_attached) return !InterlockedCompareExchange(&restart_required,0,0);
    MH_STATUS status=MH_DisableHook(MH_ALL_HOOKS);
    if (status!=MH_OK) {
        InterlockedExchange(&restart_required,1);
        snprintf(error_text,sizeof(error_text),"MinHook detach failed: %s",MH_StatusToString(status));
        return 0;
    }
    hooks_attached=0;
    return 1;
}

typedef struct lua_State lua_State;
typedef int (*LuaFn)(lua_State *);
static struct {
    int (*gettop)(lua_State *);
    int (*toboolean)(lua_State *,int);
    double (*tonumberx)(lua_State *,int,int *);
    const char *(*tolstring)(lua_State *,int,size_t *);
    void (*createtable)(lua_State *,int,int);
    void (*setfield)(lua_State *,int,const char *);
    void (*pushinteger)(lua_State *,int64_t);
    void (*pushnumber)(lua_State *,double);
    void (*pushboolean)(lua_State *,int);
    const char *(*pushlstring)(lua_State *,const char *,size_t);
    void (*pushcclosure)(lua_State *,LuaFn,int);
} L;
static void intfield(lua_State *s,const char *k,int64_t n) { L.pushinteger(s,n); L.setfield(s,-2,k); }
static void numfield(lua_State *s,const char *k,double n) { L.pushnumber(s,n); L.setfield(s,-2,k); }
static void boolfield(lua_State *s,const char *k,int n) { L.pushboolean(s,n); L.setfield(s,-2,k); }
static void strfield(lua_State *s,const char *k,const char *v) { L.pushlstring(s,v,strlen(v)); L.setfield(s,-2,k); }
static int finish_result(lua_State *s,int ok) {
    char message[sizeof(error_text)]; memcpy(message,error_text,sizeof(message));
    ReleaseSRWLockExclusive(&control_lock);
    L.pushboolean(s,ok); if (!ok) { L.pushlstring(s,message,strlen(message)); return 2; } return 1;
}
/* Lua error messages and all install/slot mutations share this lock. Rendering
 * never takes it, and can only atomically suspend enabled on binding drift. */
static int install(lua_State *s) { AcquireSRWLockExclusive(&control_lock); return finish_result(s,install_native()); }
static int release_hooks(lua_State *s) { AcquireSRWLockExclusive(&control_lock); return finish_result(s,release_hooks_native()); }
static int set_enabled(lua_State *s) { int active=L.toboolean(s,1); AcquireSRWLockExclusive(&control_lock); return finish_result(s,enable_native(active)); }
#ifdef DS_FACING_SCAN_DIAGNOSTIC
static int set_facing_scan_optimization(lua_State *s){
    InterlockedExchange(&facing_scan_optimization,L.toboolean(s,1));L.pushboolean(s,1);return 1;
}
#endif
#ifdef DS_CLIP_DIAGNOSTIC
static int set_owned_clip_fastpath(lua_State *s) {
    InterlockedExchange(&owned_clip_fastpath,L.toboolean(s,1));L.pushboolean(s,1);return 1;
}
#endif
static int snapshot(lua_State *s) {
    size_t length=0; const char *text=L.tolstring(s,1,&length); Snapshot *next=parse_snapshot(text,length);
    int has_viewport=L.gettop(s)>=2,numeric=0; double viewport=has_viewport ? L.tonumberx(s,2,&numeric):0;
    int has_slot=L.gettop(s)>=3,slot_numeric=0;
    double slot=has_slot ? L.tonumberx(s,3,&slot_numeric):0;
    AcquireSRWLockExclusive(&control_lock);
    if (!next) { snprintf(error_text,sizeof(error_text),"Invalid snapshot; previous snapshot retained"); return finish_result(s,0); }
    if (has_viewport && (!numeric || !valid_viewport_address(viewport))) {
        free(next); snprintf(error_text,sizeof(error_text),"Snapshot viewport must be a readable main-viewport address; previous snapshot retained"); return finish_result(s,0);
    }
    next->viewport=has_viewport ? (const void *)(uintptr_t)viewport:NULL;
    if (has_slot && (!has_viewport || !slot_numeric || !valid_viewport_address(slot) ||
        (uintptr_t)slot%sizeof(void *) || !readable((void *)(uintptr_t)slot,sizeof(void *)))) {
        free(next); snprintf(error_text,sizeof(error_text),"Snapshot main-viewport slot is invalid; previous snapshot retained"); return finish_result(s,0);
    }
    next->viewport_slot=has_slot ? (const void *const *)(uintptr_t)slot:NULL;
    Snapshot *actors=NULL;
    if(L.gettop(s)>=4){size_t alength=0;const char *atext=L.tolstring(s,4,&alength);actors=parse_snapshot(atext,alength);
        if(!actors){free(next);snprintf(error_text,sizeof(error_text),"Invalid actor occupancy; previous snapshot retained");return finish_result(s,0);}
        actors->timestamp=next->timestamp;actors->viewport=next->viewport;actors->viewport_slot=next->viewport_slot;
    }
    if(L.gettop(s)>=7){
        int32_t *coords[]={&next->view_x,&next->view_y,&next->view_z};
        for(int i=0;i<3;++i){
            int valid=0;double coord=L.tonumberx(s,5+i,&valid);
            if(!valid || !isfinite(coord) || coord<INT32_MIN || coord>INT32_MAX || coord!=trunc(coord)){
                free(next);free(actors);snprintf(error_text,sizeof(error_text),"Invalid floor transition viewport coordinates; previous snapshot retained");return finish_result(s,0);
            }
            *coords[i]=(int32_t)coord;
        }
        next->floor_view_valid=1;
    }
    int top=L.gettop(s);
    if(top>15){free_snapshot(next);free(actors);snprintf(error_text,sizeof(error_text),"Too many lower viewports");return finish_result(s,0);}
    for(int i=0;i<top-7;++i){
        size_t bytes=0;const char *wire=L.tolstring(s,8+i,&bytes);
        Snapshot *lower=parse_snapshot(wire,bytes);
        if(!valid_lower_snapshot(lower)){
            free(lower);free_snapshot(next);free(actors);snprintf(error_text,sizeof(error_text),"Invalid lower viewport snapshot");return finish_result(s,0);
        }
        if(!lower->count){free(lower);continue;}
        lower->depth=i+1;lower->timestamp=next->timestamp;
        next->lower[i]=lower;next->lower_mask|=1u<<i;
    }
    AcquireSRWLockExclusive(&snapshot_lock); Snapshot *old=snapshot_data,*old_actors=actor_data;snapshot_data=next;actor_data=actors;ReleaseSRWLockExclusive(&snapshot_lock);
    free_snapshot(old);free(old_actors);return finish_result(s,1);
}
static int clear(lua_State *s) {
    AcquireSRWLockExclusive(&control_lock);
    InterlockedIncrement(&frame_epoch);
    InterlockedExchange64(&last_render_tick_ms,0);
    AcquireSRWLockExclusive(&snapshot_lock);
    Snapshot *old=snapshot_data,*old_actors=actor_data;
    WorkSnapshot *old_work=work_data;
    snapshot_data=NULL;actor_data=NULL;work_data=NULL;
    ReleaseSRWLockExclusive(&snapshot_lock);
#if DRC_ACTIONS /* profile */
    clear_atlases();
#else /* DRC_ACTIONS */
    clear_swing_atlases();
#endif /* DRC_ACTIONS */
    free(old_work);
    free_snapshot(old);free(old_actors);return finish_result(s,1);
}
static int work_snapshot(lua_State *s) {
    size_t length=0;
    const char *text=L.tolstring(s,1,&length);
    WorkSnapshot *next=NULL;
    if (!text) goto invalid;
    if (length) {
        next=parse_work_snapshot(text,length);
        if (!next) goto invalid;
        int32_t *view[]={&next->x,&next->y,&next->z};
        for (int i=0;i<3;++i) {
            int numeric=0;
            double coord=L.tonumberx(s,2+i,&numeric);
            if (!numeric || !isfinite(coord) || coord<INT32_MIN || coord>INT32_MAX || coord!=trunc(coord)) goto invalid;
            *view[i]=(int32_t)coord;
        }
    }
    AcquireSRWLockExclusive(&snapshot_lock);
    WorkSnapshot *old=work_data;
    work_data=next;
    ReleaseSRWLockExclusive(&snapshot_lock);
    free(old);
    L.pushboolean(s,1);
    return 1;
invalid:
    free(next);
    L.pushboolean(s,0);
    return 1;
}
static int work_status(lua_State *s) {
    AcquireSRWLockShared(&snapshot_lock);
    uint64_t now=GetTickCount64();
    const WorkSnapshot *fresh=work_data && now-work_data->timestamp<=SNAPSHOT_TTL_MS ? work_data:NULL;
    size_t breath_count=fresh ? fresh->breath_count:0;
    size_t dodge_count=fresh ? fresh->dodge_count:0;
    size_t count=fresh ? fresh->count-breath_count-dodge_count:0;
    ReleaseSRWLockShared(&snapshot_lock);
    L.createtable(s,0,12);
    intfield(s,"poses",count);
    intfield(s,"rotated",InterlockedCompareExchange64(&work_rotations,0,0));
    intfield(s,"last_id",InterlockedCompareExchange64(&work_last_id,0,0));
    numfield(s,"last_angle",InterlockedCompareExchange64(&work_last_angle_mdeg,0,0)/1000.0);
    intfield(s,"breathing_poses",breath_count);
    intfield(s,"breathing_draws",InterlockedCompareExchange64(&breath_draws,0,0));
    intfield(s,"breathing_last_id",InterlockedCompareExchange64(&breath_last_id,0,0));
    intfield(s,"breathing_last_permille",InterlockedCompareExchange64(&breath_last_permille,0,0));
    intfield(s,"breathing_failed_draws",InterlockedCompareExchange64(&breath_failed_draws,0,0));
    intfield(s,"swing_draws",InterlockedCompareExchange64(&swing_draws,0,0));
    intfield(s,"hit_draws",InterlockedCompareExchange64(&hit_draws,0,0));
    intfield(s,"hit_flash_draws",InterlockedCompareExchange64(&hit_flash_draws,0,0));
    intfield(s,"dodge_passthrough",InterlockedCompareExchange64(&dodge_passthrough,0,0));
    intfield(s,"strike_fx_draws",InterlockedCompareExchange64(&strike_fx_draws,0,0));
    intfield(s,"mining_pick_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_PICK],0,0));
    intfield(s,"vanilla_pick_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_VANILLA_PICK],0,0));
    intfield(s,"vanilla_chop_draws",InterlockedCompareExchange64(&vanilla_work_draws[STRIKE_AXE],0,0));
    intfield(s,"vanilla_construction_draws",InterlockedCompareExchange64(&vanilla_work_draws[STRIKE_MALLET],0,0));
    intfield(s,"vanilla_demolition_draws",InterlockedCompareExchange64(&vanilla_work_draws[STRIKE_SLEDGE],0,0));
    intfield(s,"vanilla_workshop_draws",InterlockedCompareExchange64(&vanilla_work_draws[STRIKE_CRAFT],0,0));
    intfield(s,"vanilla_pick_last_id",InterlockedCompareExchange64(&strike_kind_last_id[STRIKE_VANILLA_PICK],0,0));
    intfield(s,"mining_pick_last_id",InterlockedCompareExchange64(&strike_kind_last_id[STRIKE_PICK],0,0));
    intfield(s,"chop_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_AXE],0,0));
    intfield(s,"construction_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_MALLET],0,0));
    intfield(s,"demolition_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_SLEDGE],0,0));
    intfield(s,"workshop_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_CRAFT],0,0));
    intfield(s,"slash_fx_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_SLASH],0,0));
    intfield(s,"slash_fx_last_id",InterlockedCompareExchange64(&strike_kind_last_id[STRIKE_SLASH],0,0));
    intfield(s,"impact_fx_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_IMPACT],0,0));
    intfield(s,"impact_fx_last_id",InterlockedCompareExchange64(&strike_kind_last_id[STRIKE_IMPACT],0,0));
    intfield(s,"lash_fx_draws",InterlockedCompareExchange64(&strike_kind_draws[STRIKE_LASH],0,0));
    intfield(s,"lash_fx_last_id",InterlockedCompareExchange64(&strike_kind_last_id[STRIKE_LASH],0,0));
    intfield(s,"thrust_fx_draws",InterlockedCompareExchange64(&thrust_fx_draws,0,0));
    intfield(s,"thrust_fx_last_id",InterlockedCompareExchange64(&thrust_fx_last_id,0,0));
    intfield(s,"combat_turn_draws",InterlockedCompareExchange64(&combat_turn_draws,0,0));
    intfield(s,"combat_turn_last_id",InterlockedCompareExchange64(&combat_turn_last_id,0,0));
    intfield(s,"combat_turn_last_direction",InterlockedCompareExchange64(&combat_turn_last_direction,0,0));
    intfield(s,"strike_fx_last_id",InterlockedCompareExchange64(&strike_fx_last_id,0,0));
    intfield(s,"hit_last_id",InterlockedCompareExchange64(&hit_last_id,0,0));
    intfield(s,"swing_clipped_draws",InterlockedCompareExchange64(&swing_clipped_draws,0,0));
    intfield(s,"swing_last_id",InterlockedCompareExchange64(&swing_last_id,0,0));
    intfield(s,"swing_last_frame",InterlockedCompareExchange64(&swing_last_frame,0,0));
    intfield(s,"swing_last_direction",InterlockedCompareExchange64(&swing_last_direction,0,0));
    intfield(s,"swing_last_mirror",InterlockedCompareExchange64(&swing_last_mirror,0,0));
    intfield(s,"swing_turn_draws",InterlockedCompareExchange64(&swing_turn_draws,0,0));
    return 1;
}
static int swing_atlas(lua_State *s) {
    int valid_id=0,valid_texpos=0;
    double id=L.tonumberx(s,1,&valid_id),texpos=L.tonumberx(s,2,&valid_texpos);
    size_t length=0;
    const char *data=L.tolstring(s,3,&length);
    int ok=0;
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
    int valid_victim=0;
    double victim=L.gettop(s)>=4?L.tonumberx(s,4,&valid_victim):-1;
    if(L.gettop(s)<4)valid_victim=1;
#endif /* DRC_ACTIONS */
    if (valid_id && valid_texpos && id>=0 && id<=INT32_MAX && id==trunc(id) &&
#if DRC_ACTIONS /* profile */
        texpos>0 && texpos<=INT32_MAX && texpos==trunc(texpos)) {
#else /* DRC_ACTIONS */
        texpos>0 && texpos<=INT32_MAX && texpos==trunc(texpos) &&
        valid_victim && victim>=-1 && victim<=INT32_MAX && victim==trunc(victim)) {
#endif /* DRC_ACTIONS */
        AcquireSRWLockExclusive(&snapshot_lock);
#if DRC_ACTIONS /* profile */
        ok=stage_actions_swing((int32_t)id,(int32_t)texpos,data,length);
#else /* DRC_ACTIONS */
        ok=stage_swing_atlas((int32_t)id,(int32_t)texpos,data,length,(int32_t)victim);
#endif /* DRC_ACTIONS */
        ReleaseSRWLockExclusive(&snapshot_lock);
    }
    L.pushboolean(s,ok);
    return 1;

}
static int set_angle(lua_State *s) {
    int numeric=0; double angle=L.tonumberx(s,1,&numeric);
    AcquireSRWLockExclusive(&control_lock);
    if (!numeric || !angle_valid(angle)) { snprintf(error_text,sizeof(error_text),"Angle must be between 0 and 20 degrees"); return finish_result(s,0); }
    AcquireSRWLockExclusive(&snapshot_lock); max_angle=angle; ReleaseSRWLockExclusive(&snapshot_lock);
    return finish_result(s,1);
}
static int set_foot_status_tiles(lua_State *s) {
    int count=L.gettop(s);int32_t tiles[FOOT_STATUS_LIMIT];
    AcquireSRWLockExclusive(&control_lock);
    if(count>FOOT_STATUS_LIMIT){snprintf(error_text,sizeof(error_text),"Too many foot status textures");return finish_result(s,0);}
    for(int i=0;i<count;++i){int numeric=0;double n=L.tonumberx(s,i+1,&numeric);
        if(!numeric || !isfinite(n) || n<1 || n>INT32_MAX || floor(n)!=n){snprintf(error_text,sizeof(error_text),"Invalid foot status texture");return finish_result(s,0);}
        tiles[i]=(int32_t)n;
    }
    AcquireSRWLockExclusive(&snapshot_lock);
    memcpy(foot_status_tiles,tiles,(size_t)count*sizeof(*tiles));foot_status_count=(size_t)count;
    ReleaseSRWLockExclusive(&snapshot_lock);
    return finish_result(s,1);
}
static int set_head_status_tiles(lua_State *s) {
    int count=L.gettop(s);int32_t tiles[HEAD_STATUS_LIMIT];
    AcquireSRWLockExclusive(&control_lock);
    if(count>HEAD_STATUS_LIMIT){snprintf(error_text,sizeof(error_text),"Too many head status textures");return finish_result(s,0);}
    for(int i=0;i<count;++i){int numeric=0;double n=L.tonumberx(s,i+1,&numeric);
        if(!numeric || !isfinite(n) || n<1 || n>INT32_MAX || floor(n)!=n){snprintf(error_text,sizeof(error_text),"Invalid head status texture");return finish_result(s,0);}
        tiles[i]=(int32_t)n;
    }
    AcquireSRWLockExclusive(&snapshot_lock);
    memcpy(head_status_tiles,tiles,(size_t)count*sizeof(*tiles));head_status_count=(size_t)count;
    memset(status_bindings,0,sizeof(status_bindings));
    ReleaseSRWLockExclusive(&snapshot_lock);return finish_result(s,1);
}
#ifdef DS_STATUS_MOTION_TRACE
static int status_motion_trace(lua_State *s){
    size_t capacity=STATUS_TRACE_ROWS*180+128;char *buffer=malloc(capacity);if(!buffer)return 0;
    size_t at=(size_t)snprintf(buffer,capacity,"wall_ms,tick,stage,x,y,active,sx,sy,progress,movement_id\n");
    AcquireSRWLockExclusive(&status_trace_lock);
    for(size_t i=0;i<status_trace_count;++i){const StatusMotionRow *r=status_trace_rows+i;
        at+=(size_t)snprintf(buffer+at,capacity-at,"%llu,%u,%d,%d,%d,%d,%.7g,%.7g,%.7g,%llu\n",
            (unsigned long long)r->wall,r->tick,r->stage,r->x,r->y,r->active,r->sx,r->sy,r->p,(unsigned long long)r->id);
    }
    status_trace_count=0;memset(status_trace_tick,0,sizeof(status_trace_tick));ReleaseSRWLockExclusive(&status_trace_lock);
    L.pushlstring(s,buffer,at);free(buffer);return 1;
}
static int status_frame_trace(lua_State *s){
    size_t capacity=2048*160+128;char *buffer=malloc(capacity);if(!buffer)return 0;
    size_t at=(size_t)snprintf(buffer,capacity,"wall_ms,cache_age_ms,ready,cached,rejected,transition,reason,valid\n");
    AcquireSRWLockExclusive(&status_trace_lock);
    for(size_t i=0;i<status_frame_count;++i){const StatusFrameRow *r=status_frame_rows+i;
        at+=(size_t)snprintf(buffer+at,capacity-at,"%llu,%llu,%d,%d,%d,%d,%d,%d\n",(unsigned long long)r->wall,(unsigned long long)r->age,
            r->ready,r->cached,r->rejected,r->transition,r->reason,r->key_equal);
    }
    status_frame_count=0;status_frame_last=0;ReleaseSRWLockExclusive(&status_trace_lock);
    L.pushlstring(s,buffer,at);free(buffer);return 1;
}
#endif
static int set_duration(lua_State *s) {
    int numeric=0; double value=L.tonumberx(s,1,&numeric);
    AcquireSRWLockExclusive(&control_lock);
    if (!numeric || !duration_valid(value)) { snprintf(error_text,sizeof(error_text),"Duration must be an integer between 100 and 300 milliseconds"); return finish_result(s,0); }
    AcquireSRWLockExclusive(&clock_lock);
    uint32_t next=(uint32_t)value;
    change_clock_duration(&visual_clock,next);
    ReleaseSRWLockExclusive(&clock_lock);
    return finish_result(s,1);
}
static int status(lua_State *s) {
    size_t count=0,occupancy_count=0,foot_count=0,head_count=0; uint64_t timestamp=0; double angle; const void *viewport=NULL;
    const void *const *viewport_slot=NULL;
    AcquireSRWLockExclusive(&control_lock);
    SlotState a,b,c; int healthy=health_native(&a,&b,&c);
    AcquireSRWLockShared(&clock_lock); uint32_t duration=visual_clock.duration; ReleaseSRWLockShared(&clock_lock);
    AcquireSRWLockShared(&snapshot_lock);
    if (snapshot_data) { count=snapshot_data->count; timestamp=snapshot_data->timestamp; viewport=snapshot_data->viewport; viewport_slot=snapshot_data->viewport_slot; }
    if(actor_data)occupancy_count=actor_data->count;
    foot_count=foot_status_count;head_count=head_status_count;angle=max_angle; ReleaseSRWLockShared(&snapshot_lock);
    uint64_t now=GetTickCount64();
    int is_installed=InterlockedCompareExchange(&installed,0,0),is_enabled=InterlockedCompareExchange(&enabled,0,0);
    int needs_restart=InterlockedCompareExchange(&restart_required,0,0),is_pinned=InterlockedCompareExchange(&module_pinned,0,0);
    const SmoothLayout *verified=active_layout;
    int attached=hooks_attached;
    char message[sizeof(error_text)]; memcpy(message,error_text,sizeof(message));
    ReleaseSRWLockExclusive(&control_lock);
    L.createtable(s,0,29);
    boolfield(s,"installed",is_installed);
    boolfield(s,"hooks_attached",attached);
    boolfield(s,"enabled",is_enabled);
    boolfield(s,"active",is_installed && is_enabled);
    strfield(s,"error",message); strfield(s,"version",DRC_VERSION);
    strfield(s,"supported_sha256",verified ? verified->sha256 : "");
    strfield(s,"plugin_build",verified ? verified->release : "unverified");
    boolfield(s,"viewport_guard",1);
    boolfield(s,"viewport_live_binding",1);
    boolfield(s,"viewport_continuity",1);
    boolfield(s,"empty_frame_guard",1);
    boolfield(s,"late_empty_frame_guard",1);
    boolfield(s,"complete_frame_reuse",1);
    boolfield(s,"stationary_frame_history",1);
    boolfield(s,"expanded_redraw_guard",1);
    boolfield(s,"facing_scan_optimization",__atomic_load_n(&facing_scan_optimization,__ATOMIC_ACQUIRE));
    intfield(s,"lower_facing_scans_skipped",InterlockedCompareExchange64(&lower_facing_scans_skipped,0,0));
#ifdef DS_CLIP_DIAGNOSTIC
    strfield(s,"experimental_build","zoom-perf.1");
    boolfield(s,"owned_clip_fastpath",__atomic_load_n(&owned_clip_fastpath,__ATOMIC_ACQUIRE));
#endif
    intfield(s,"expanded_redraw_frames",InterlockedCompareExchange64(&expanded_redraw_frames,0,0));
    intfield(s,"expanded_redraw_tiles",InterlockedCompareExchange64(&expanded_redraw_tiles,0,0));
    intfield(s,"max_expanded_redraw_tiles",InterlockedCompareExchange64(&max_expanded_redraw_tiles,0,0));
    intfield(s,"last_render_tick_ms",InterlockedCompareExchange64(&last_render_tick_ms,0,0));
    intfield(s,"max_render_gap_ms",InterlockedCompareExchange64(&max_render_gap_ms,0,0));
    intfield(s,"max_frame_prepare_ms",InterlockedCompareExchange64(&max_frame_prepare_ms,0,0));
    intfield(s,"max_interpolation_pass_ms",InterlockedCompareExchange64(&max_interpolation_pass_ms,0,0));
    boolfield(s,"coherent_frame_history",1);
    boolfield(s,"terrain_pan_sync",1);
    intfield(s,"terrain_sync_frames",InterlockedCompareExchange64(&terrain_sync_frames,0,0));
    intfield(s,"terrain_ratio_calls",InterlockedCompareExchange64(&terrain_ratio_calls,0,0));
    intfield(s,"pan_tracking_recoveries",InterlockedCompareExchange64(&pan_tracking_recoveries,0,0));
    intfield(s,"coherent_history_frames",InterlockedCompareExchange64(&coherent_history_frames,0,0));
    intfield(s,"pan_history_frames",InterlockedCompareExchange64(&pan_history_frames,0,0));
    intfield(s,"camera_pan_frames",InterlockedCompareExchange64(&camera_pan_frames,0,0));
    intfield(s,"camera_pan_moves_suppressed",InterlockedCompareExchange64(&camera_pan_moves_suppressed,0,0));
    intfield(s,"camera_pan_actors_followed",InterlockedCompareExchange64(&camera_pan_actors_followed,0,0));
    intfield(s,"camera_pan_unit_rebases",InterlockedCompareExchange64(&camera_pan_unit_rebases,0,0));
    intfield(s,"camera_pan_smooth_moves",InterlockedCompareExchange64(&camera_pan_smooth_moves,0,0));
    intfield(s,"camera_pan_shared_moves",InterlockedCompareExchange64(&camera_pan_shared_moves,0,0));
    intfield(s,"frame_captures",InterlockedCompareExchange64(&frame_captures,0,0));
    intfield(s,"frame_replays",InterlockedCompareExchange64(&frame_replays,0,0));
    intfield(s,"replay_visual_drift",InterlockedCompareExchange64(&replay_visual_drift,0,0));
    boolfield(s,"ghost_diagnostics",1);
    boolfield(s,"foreground_replay_guard",1);
    boolfield(s,"producer_transition_cleanup",1);
    boolfield(s,"lower_scene_cache",1);
    boolfield(s,"differential_cache_copy",1);
    boolfield(s,"all_actor_cleanup",1);
    intfield(s,"gap_history_rebases",InterlockedCompareExchange64(&gap_history_rebases,0,0));
    intfield(s,"cache_source_bytes",InterlockedCompareExchange64(&cache_source_bytes,0,0));
    intfield(s,"cache_written_bytes",InterlockedCompareExchange64(&cache_written_bytes,0,0));
    intfield(s,"lower_frame_captures",InterlockedCompareExchange64(&lower_frame_captures,0,0));
    intfield(s,"lower_frame_reuses",InterlockedCompareExchange64(&lower_frame_reuses,0,0));
    intfield(s,"stack_cleanup_tiles",InterlockedCompareExchange64(&stack_cleanup_tiles,0,0));
    boolfield(s,"overlap_motion_continuity",1);boolfield(s,"head_bubble_follow",1);
    boolfield(s,"foot_status_follow",1);intfield(s,"foot_status_tiles",(int64_t)foot_count);
    intfield(s,"head_status_tiles",(int64_t)head_count);
    intfield(s,"foot_status_followed",InterlockedCompareExchange64(&foot_status_followed,0,0));
    intfield(s,"occupancy_count",(int64_t)occupancy_count);
    intfield(s,"overlap_motion_recoveries",InterlockedCompareExchange64(&overlap_motion_recoveries,0,0));
    intfield(s,"walking_handoffs",InterlockedCompareExchange64(&walking_handoffs,0,0));
    intfield(s,"bubble_motion_followed",InterlockedCompareExchange64(&bubble_motion_followed,0,0));
    intfield(s,"ambiguous_texture_skips",InterlockedCompareExchange64(&ambiguous_texture_skips,0,0));
    intfield(s,"continuity_cleanup_frames",InterlockedCompareExchange64(&continuity_cleanup_frames,0,0));
    intfield(s,"continuity_cleanup_tiles",InterlockedCompareExchange64(&continuity_cleanup_tiles,0,0));
    intfield(s,"incoherent_frames_skipped",InterlockedCompareExchange64(&incoherent_frames_skipped,0,0));
    intfield(s,"capture_slot_drift",InterlockedCompareExchange64(&capture_slot_drift,0,0));
    intfield(s,"draw_visual_drift",InterlockedCompareExchange64(&draw_slot_drift,0,0));
    intfield(s,"frame_cache_misses",InterlockedCompareExchange64(&frame_cache_misses,0,0));
    intfield(s,"frame_import_restores",InterlockedCompareExchange64(&frame_import_restores,0,0));
    intfield(s,"frame_import_failures",InterlockedCompareExchange64(&frame_import_failures,0,0));
    intfield(s,"render_calls",InterlockedCompareExchange64(&render_calls,0,0));
    intfield(s,"empty_frames_skipped",InterlockedCompareExchange64(&empty_frames_skipped,0,0));
    intfield(s,"unready_frames_skipped",InterlockedCompareExchange64(&unready_frames_skipped,0,0));
    intfield(s,"late_readiness_calls",InterlockedCompareExchange64(&late_readiness_calls,0,0));
    intfield(s,"late_empty_frames_skipped",InterlockedCompareExchange64(&late_empty_frames_skipped,0,0));
    intfield(s,"context_calls",InterlockedCompareExchange64(&context_calls,0,0));
    intfield(s,"continuity_rebinds",InterlockedCompareExchange64(&continuity_rebinds,0,0));
    intfield(s,"context_resets",InterlockedCompareExchange64(&context_resets,0,0));
    boolfield(s,"healthy",healthy);
    boolfield(s,"restart_required",needs_restart);
    boolfield(s,"module_pinned",is_pinned);
    boolfield(s,"binding_ready",healthy && bound_slot(a) && bound_slot(b) && bound_slot(c));
    boolfield(s,"slots_consistent",a==b && known_slot(a) && (c==SLOT_ORIGINAL || (a==SLOT_WRAPPER && c==SLOT_WRAPPER)));
    strfield(s,"copy_slot_state",slot_name(a)); strfield(s,"copy_ex_slot_state",slot_name(b));
    strfield(s,"clock_slot_state",slot_name(c)); boolfield(s,"animation_timing",1);
    boolfield(s,"clock_bound",bound_slot(c)); boolfield(s,"timing_healthy",healthy && bound_slot(c));
    intfield(s,"duration_ms",DRC_ACTIONS ? 100 : duration);
    intfield(s,"clock_calls",InterlockedCompareExchange64(&clock_calls,0,0));
    intfield(s,"last_clock_real",InterlockedCompareExchange64(&last_clock_real,0,0));
    intfield(s,"last_clock_virtual",InterlockedCompareExchange64(&last_clock_virtual,0,0));
    intfield(s,"snapshot_count",(int64_t)count); intfield(s,"snapshot_age_ms",timestamp ? (int64_t)(now-timestamp):-1);
    boolfield(s,"snapshot_fresh",timestamp && now>=timestamp && now-timestamp<=SNAPSHOT_TTL_MS);
    boolfield(s,"viewport_bound",viewport!=NULL); intfield(s,"snapshot_viewport",(int64_t)(uintptr_t)viewport);
    intfield(s,"main_viewport_slot",(int64_t)(uintptr_t)viewport_slot);
    numfield(s,"angle",angle); intfield(s,"ttl_ms",SNAPSHOT_TTL_MS);
    intfield(s,"stages",InterlockedCompareExchange64(&stages_count,0,0));
    intfield(s,"draws",InterlockedCompareExchange64(&draws_count,0,0));
    intfield(s,"humanoid_rotations",InterlockedCompareExchange64(&humanoid_rotations,0,0));
    intfield(s,"ramp_rotations",InterlockedCompareExchange64(&ramp_rotations,0,0));
    intfield(s,"ramp_motion_starts",InterlockedCompareExchange64(&ramp_motion_starts,0,0));
    intfield(s,"stair_rotations",InterlockedCompareExchange64(&stair_rotations,0,0));
    intfield(s,"stair_motion_starts",InterlockedCompareExchange64(&stair_motion_starts,0,0));
    intfield(s,"lower_rotations",InterlockedCompareExchange64(&lower_rotations,0,0));
    intfield(s,"lower_pan_steps",InterlockedCompareExchange64(&lower_pan_steps,0,0));
    intfield(s,"lower_step_starts",InterlockedCompareExchange64(&lower_step_starts,0,0));
    intfield(s,"lower_creature_steps",InterlockedCompareExchange64(&lower_creature_steps,0,0));
    intfield(s,"lower_pet_steps",InterlockedCompareExchange64(&lower_pet_steps,0,0));
    intfield(s,"lower_smooth_steps",InterlockedCompareExchange64(&lower_smooth_steps,0,0));
    intfield(s,"creature_floor_steps",InterlockedCompareExchange64(&creature_floor_steps,0,0));
    intfield(s,"hop_bubble_draws",InterlockedCompareExchange64(&hop_bubble_draws,0,0));
    intfield(s,"lower_depth_mask",InterlockedCompareExchange64(&lower_depth_mask,0,0));
    intfield(s,"quadruped_hops",InterlockedCompareExchange64(&quadruped_hops,0,0));
    intfield(s,"last_hop_id",InterlockedCompareExchange64(&last_hop_id,0,0));
    numfield(s,"last_hop_pixels",InterlockedCompareExchange64(&last_hop_millipixels,0,0)/1000.0);
    intfield(s,"rotated",InterlockedCompareExchange64(&rotated_count,0,0));
    intfield(s,"rotated_positive",InterlockedCompareExchange64(&positive_count,0,0));
    intfield(s,"rotated_negative",InterlockedCompareExchange64(&negative_count,0,0));
    intfield(s,"slot_drifts",InterlockedCompareExchange64(&slot_drift_count,0,0));
    intfield(s,"excluded_viewport_stages",InterlockedCompareExchange64(&excluded_viewport_stages,0,0));
    intfield(s,"unscoped_proxy_calls",InterlockedCompareExchange64(&unscoped_proxy_calls,0,0));
    intfield(s,"skipped",InterlockedCompareExchange64(&skipped_count,0,0));
    intfield(s,"last_id",InterlockedCompareExchange64(&last_id,0,0));
    numfield(s,"last_angle",InterlockedCompareExchange64(&last_angle_mdeg,0,0)/1000.0);
    intfield(s,"last_side",InterlockedCompareExchange64(&last_side,0,0));
    intfield(s,"last_movement_id",InterlockedCompareExchange64(&last_movement_id,0,0));
    numfield(s,"last_progress",InterlockedCompareExchange64(&last_progress_milli,0,0)/1000.0);
    return 1;
}

static int engine_self_test(int *checks) {
    int failures=0; *checks=0;
#define CHECK(condition) do { ++*checks; if (!(condition)) { ++failures; fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#condition); } } while (0)
    const char *wire="42 10 20 1\n43 12 20 -1\n";
    Snapshot *s=parse_snapshot(wire,strlen(wire)); CHECK(s && s->count==2);
    int main_vp=1,lower_vp=2;
    CHECK(!viewport_matches(NULL,&main_vp) && !viewport_matches(s,&main_vp));
    s->viewport=&main_vp;
    CHECK(viewport_matches(s,&main_vp) && !viewport_matches(s,&lower_vp) && !viewport_matches(s,NULL));
    const void *live_main=&main_vp;
    s->viewport_slot=&live_main;
    CHECK(viewport_matches(s,&main_vp) && !viewport_matches(s,&lower_vp));
    live_main=&lower_vp;
    CHECK(!viewport_matches(s,&main_vp) && viewport_matches(s,&lower_vp));
    live_main=NULL;
    CHECK(!viewport_matches(s,&main_vp) && !viewport_matches(s,NULL));
    s->viewport_slot=(const void *const *)(uintptr_t)1;
    CHECK(!viewport_matches(s,&main_vp));
    s->viewport_slot=NULL;
    /* Rebinding a render buffer must preserve every byte of its trajectory. */
    {
        _Alignas(8) uint8_t states[2*VIEWPORT_STATE_STRIDE]={0};
        int buffers[3]={0}; void *previous=&buffers[0];
        uint64_t revision=7;
        ViewSignature before={.z=67,.dimx=80,.dimy=45,.clipx1=79,.clipy1=44,.zoom=256,.screenx=480,.screeny=180};
        memcpy(states,&previous,8); memcpy(states+8,&before.dimx,4);
        memcpy(states+16,&revision,8); states[24]=states[25]=1;
        memset(states+32,0xa5,VIEWPORT_STATE_STRIDE-32);
        uint8_t retained[VIEWPORT_STATE_STRIDE]; memcpy(retained,states,sizeof(retained));
        uintptr_t begin=(uintptr_t)states,end=begin+VIEWPORT_STATE_STRIDE;
        for (int i=0;i<64;++i) {
            void *next=&buffers[(i+1)%2];
            CHECK(transfer_main_state(&previous,next,begin,end,end,revision,&before,&before));
            CHECK(previous==next && !memcmp(states,&previous,8) && !memcmp(states+8,retained+8,sizeof(retained)-8));
        }
        for (int field=0;field<7;++field) {
            ViewSignature changed=before;
            switch(field) {
                case 0:++changed.z;break;case 1:++changed.zoom;break;case 2:++changed.dimx;break;
                case 3:++changed.clipx0;break;case 4:++changed.oy;break;
                case 5:++changed.screenx;break;default:++changed.dimy;break;
            }
            CHECK(!transfer_main_state(&previous,&buffers[2],begin,end,end,revision,&before,&changed));
            CHECK(!memcmp(states,&previous,8) && !memcmp(states+8,retained+8,sizeof(retained)-8));
        }
        CHECK(!transfer_main_state(&previous,&buffers[2],begin,end,end,revision+1,&before,&before));
        states[24]=0;
        CHECK(!transfer_main_state(&previous,&buffers[2],begin,end,end,revision,&before,&before));
        states[24]=1;
        memcpy(states+VIEWPORT_STATE_STRIDE,states,VIEWPORT_STATE_STRIDE);
        CHECK(!transfer_main_state(&previous,&buffers[2],begin,end+VIEWPORT_STATE_STRIDE,end+VIEWPORT_STATE_STRIDE,revision,&before,&before));
        void *other=&buffers[2]; memcpy(states+VIEWPORT_STATE_STRIDE,&other,8);
        CHECK(!transfer_main_state(&previous,other,begin,end+VIEWPORT_STATE_STRIDE,end+VIEWPORT_STATE_STRIDE,revision,&before,&before));
        CHECK(!transfer_main_state(&previous,other,begin,end-1,end,revision,&before,&before));
        CHECK(!transfer_main_state(&previous,other,1,1+VIEWPORT_STATE_STRIDE,1+VIEWPORT_STATE_STRIDE,revision,&before,&before));
        CHECK(!transfer_main_state(&previous,other,begin,end,end-1,revision,&before,&before));
        CHECK(!transfer_main_state(&previous,NULL,begin,end,end,revision,&before,&before));
        CHECK(!transfer_main_state(&previous,previous,begin,end,end,revision,&before,&before));
        CHECK(!writable_pointer((void *)1) && !writable_pointer(NULL));
    }
    CHECK(valid_viewport_address((double)(uintptr_t)&main_vp));
    CHECK(!valid_viewport_address(0) && !valid_viewport_address(-1) && !valid_viewport_address(0.5));
    CHECK(!valid_viewport_address(NAN) && !valid_viewport_address(INFINITY) && !valid_viewport_address(1e30));
    CHECK(angle_valid(0) && angle_valid(20) && !angle_valid(-0.01) && !angle_valid(20.01));
    CHECK(!angle_valid(NAN) && !angle_valid(INFINITY) && !angle_valid(-INFINITY));
    CHECK(!readable(NULL,1) && !readable((void *)UINTPTR_MAX,8));
    {
        _Alignas(8) uint8_t vp[0x30]={0}; int32_t cells[64]={0};
        int32_t x=8,y=8;const int32_t *p=cells;
        memcpy(vp+4,&x,4);memcpy(vp+8,&y,4);memcpy(vp+0x28,&p,8);
        CHECK(background_state(vp)==0);
        cells[63]=123;CHECK(background_state(vp)==1);
        cells[63]=0;cells[0]=456;CHECK(background_state(vp)==1);
        int32_t before[64];memcpy(before,cells,sizeof(cells));
        CHECK(background_state(vp)==1 && !memcmp(before,cells,sizeof(cells)));
        cells[0]=0;CHECK(background_state(vp)==0);
        p=NULL;memcpy(vp+0x28,&p,8);CHECK(background_state(vp)==-1);
        p=(const int32_t *)(uintptr_t)1;memcpy(vp+0x28,&p,8);CHECK(background_state(vp)==-1);
        p=cells;memcpy(vp+0x28,&p,8);
        x=0;memcpy(vp+4,&x,4);CHECK(background_state(vp)==-1);
        x=-1;memcpy(vp+4,&x,4);CHECK(background_state(vp)==-1);
        x=2049;memcpy(vp+4,&x,4);CHECK(background_state(vp)==-1);
        x=2048;y=2048;memcpy(vp+4,&x,4);memcpy(vp+8,&y,4);CHECK(background_state(vp)==-1);
        CHECK(background_state(NULL)==-1 && background_state((void *)(uintptr_t)1)==-1);
    }
    Unit u; CHECK(find_unit(s,10,20,&u) && u.id==42 && u.side==1);
    CHECK(find_unit(s,12,20,&u) && u.id==43 && u.side==-1);
    CHECK(!parse_snapshot("1 1 2 0\n",8));
    CHECK(!parse_snapshot(NULL,0));
    CHECK(!parse_snapshot("2147483648 1 2 1\n",17));
    CHECK(!parse_snapshot("1 -32769 2 1\n",13));
    CHECK(!parse_snapshot("1 1 32768 1\n",13));
    CHECK(!parse_snapshot("1 1 2 1\n\n",9));
    CHECK(!parse_snapshot("1 1 2 1 2\n",10) && !parse_snapshot("1 1 2 1 -1\n",11));
    CHECK(!parse_snapshot("1 1 2 1 \n",9) && !parse_snapshot("1 1 2 1 1 0\n",12));
    const char *creature_wire="10 1 2 -1 0 1\n11 1 3 1 1 2\n";
    Snapshot *creatures=parse_snapshot(creature_wire,strlen(creature_wire));
    CHECK(creatures && find_unit(creatures,1,2,&u) && u.gait==HUMANOID_GAIT);
    CHECK(creatures && find_unit(creatures,1,3,&u) && u.gait==QUADRUPED_GAIT && u.retarget_ok==1);
    free(creatures);
    const char *bad_gait="10 1 2 -1 0 3\n";
    CHECK(!parse_snapshot(bad_gait,strlen(bad_gait)));
    const char *bad_events[]={"10 1 2 -1 0 4 100 -1 0 1\n","10 1 2 -1 0 2 57 -1 0 1\n",
        "10 1 2 -1 0 3 100 -1 0 0\n","10 1 2 -1 0 1 44 0 0 7 1\n","10 1 2 -1 0 3 100 0 0 7\n",
        "10 1 2 -1 0 2 100 1 0 7 -1\n","10 1 2 -1 0 1 100 -1 0\n"};
    for(size_t i=0;i<sizeof(bad_events)/sizeof(*bad_events);++i)
        CHECK(!parse_snapshot(bad_events[i],strlen(bad_events[i])));
    const char *main_only[]={"10 1 2 -1 0 1 77 0 -2 2\n","10 1 2 -1 0 3 100 0 0 7 -1\n",
        "10 1 2 -1 0 2 100 0 0 8 1\n","10 1 2 -1 0 2\n","10 1 2 -1 0\n"};
    for(size_t i=0;i<sizeof(main_only)/sizeof(*main_only);++i){
        Snapshot *rows=parse_snapshot(main_only[i],strlen(main_only[i]));
        CHECK(rows && !valid_lower_snapshot(rows));free(rows);
    }
    const char *scaled_wire="10 1 2 -1 0 1 57\n";
    Snapshot *scaled=parse_snapshot(scaled_wire,strlen(scaled_wire));
    CHECK(scaled && find_unit(scaled,1,2,&u) && u.lean_percent==57);
    if (scaled) {
        Proxy p={.layer=1,.sx=0,.sy=2,.tx=1,.ty=2,.progress=0.35f,
            .texture=(void *)123,.texpos=100,.movement_id=1};
        Context c={0};
        CHECK(prepare_draws(&c,&p,1,0,0,32,scaled,10) && c.draws[0].eligible &&
            fabs(c.draws[0].angle+(DRC_ACTIONS ? 0 : 5.7))<0.0001);
        free_draws(&c);
    }
    free(scaled);
    const char *bad_scale="10 1 2 -1 0 2 57\n";
    CHECK(!parse_snapshot(bad_scale,strlen(bad_scale)));
    CHECK(quadruped_lift(0,32,10)==0 && quadruped_lift(0.82f,32,10)==0);
    CHECK(near_float(quadruped_lift(0.41f,32,10),5.76f));
    CHECK(quadruped_lift(NAN,32,10)==0 && quadruped_lift(0.41f,32,0)==0);
    Snapshot *retarget=parse_snapshot("42 10 20 1 1\n43 12 20 -1 0\n",27);
    CHECK(retarget && find_unit(retarget,10,20,&u) && u.retarget_ok==1);
    CHECK(find_unit(s,10,20,&u) && u.retarget_ok==0); /* Four-column callers stay strict. */
    Snapshot *empty=parse_snapshot("",0); CHECK(empty && empty->count==0); free(empty);
    CHECK(!parse_snapshot("1 1 2 1\n1 2 3 -1\n",17));
    Snapshot *collision=parse_snapshot("7 10 20 1\n8 10 20 -1\n",21);
    CHECK(collision && !find_unit(collision,10,20,&u));
    CHECK(fabs(step_angle(0.5f,1,10)+step_angle(0.5f,-1,10))<0.0001);
    CHECK(step_angle(0,1,10)==0 && step_angle(1,-1,10)==0 && step_angle(0.5f,1,10)>9.9);
    CHECK(step_angle(NAN,1,10)==0 && step_angle(INFINITY,1,10)==0 && step_angle(-1,1,10)==0);
    CHECK(step_angle(0.5f,0,10)==0 && step_angle(0.5f,1,NAN)==0 && step_angle(0.5f,1,21)==0);
    for (int i=0;i<=1000;++i) {
        float progress=(float)i/1000;
        CHECK(isfinite(step_angle(progress,1,20)) && fabs(step_angle(progress,1,20))<=20.00001);
        CHECK(fabs(step_angle(progress,1,20)+step_angle(progress,-1,20))<0.00001);
    }
    void *o=(void *)1,*w=(void *)2,*f=(void *)3;
    CHECK(classify_slot(NULL,o,w)==SLOT_UNBOUND && classify_slot(o,o,w)==SLOT_ORIGINAL);
    CHECK(classify_slot(w,o,w)==SLOT_WRAPPER && classify_slot(f,o,w)==SLOT_FOREIGN);
    CHECK(known_slot(SLOT_UNBOUND) && !bound_slot(SLOT_UNBOUND) && bound_slot(SLOT_ORIGINAL));
    CHECK(!known_slot(SLOT_FOREIGN) && !known_slot(SLOT_UNREADABLE));
    CHECK(duration_valid(100) && duration_valid(200) && duration_valid(300));
    CHECK(!duration_valid(99) && !duration_valid(301) && !duration_valid(100.5));
    CHECK(!duration_valid(NAN) && !duration_valid(INFINITY));
    VisualClock clock={.duration=200};
    CHECK(advance_clock(&clock,1000,0)==1000 && !clock.anchored);
    CHECK(advance_clock(&clock,1000,1)==1000 && clock.anchored);
    CHECK(advance_clock(&clock,1100,1)==1050 && advance_clock(&clock,1200,1)==1100);
    CHECK(advance_clock(&clock,1200,1)==1100); /* Duplicate frames spend no time. */
    change_clock_duration(&clock,300); CHECK(clock.visual==1100 && clock.duration==300);
    CHECK(advance_clock(&clock,1500,1)==1200); /* Hot duration changes preserve phase. */
    CHECK(advance_clock(&clock,1600,0)==1600 && !clock.anchored);
    CHECK(advance_clock(&clock,2000,1)==2000); /* Off/on starts in the real clock domain. */
    clock=(VisualClock){.duration=180};advance_clock(&clock,0,1);
    for (uint32_t now=1;now<=180;++now) advance_clock(&clock,now,1);
    CHECK(clock.visual==100 && clock.remainder==0); /* No sub-ms truncation drift. */
    clock=(VisualClock){.duration=200};advance_clock(&clock,0,1);
    CHECK(advance_clock(&clock,199,1)==99 && advance_clock(&clock,200,1)==100);
    clock=(VisualClock){.duration=100};advance_clock(&clock,0,1);
    CHECK(advance_clock(&clock,100,1)==100); /* Original 100ms mode. */
    clock=(VisualClock){.duration=200};advance_clock(&clock,UINT32_MAX-49,1);
    CHECK(advance_clock(&clock,50,1)==0); /* Real and visual wrap safely. */
    clock=(VisualClock){.duration=200};advance_clock(&clock,0,1);
    CHECK(advance_clock(&clock,UINT32_MAX,1)==UINT32_MAX/2 && clock.remainder==100);
    CHECK(advance_clock(&clock,0,1)==UINT32_C(2147483648) && clock.remainder==0);
    clock=(VisualClock){.duration=180};advance_clock(&clock,0,1);advance_clock(&clock,1,1);
    change_clock_duration(&clock,300);
    CHECK(clock.visual==0 && clock.remainder==166 && advance_clock(&clock,4,1)==1);
    void *local_slot=o;
    CHECK(swap_slot(&local_slot,o,w) && local_slot==w);
    CHECK(swap_slot(&local_slot,o,w) && local_slot==w); /* Idempotent activation. */
    CHECK(!swap_slot(&local_slot,f,o) && local_slot==w); /* Foreign owner preserved. */
    CHECK(swap_slot(&local_slot,w,o) && local_slot==o);
    local_slot=NULL; CHECK(!swap_slot(&local_slot,o,w) && !local_slot); /* Disabled upstream not rebound. */
    CHECK(read_slot(NULL,o,w)==SLOT_UNREADABLE);
    void **protected_slot=VirtualAlloc(NULL,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    CHECK(protected_slot!=NULL);
    if (protected_slot) {
        *protected_slot=o; DWORD old_protection=0; MEMORY_BASIC_INFORMATION info;
        CHECK(VirtualProtect(protected_slot,4096,PAGE_READONLY,&old_protection));
        CHECK(read_slot(protected_slot,o,w)==SLOT_ORIGINAL);
        CHECK(swap_slot(protected_slot,o,w) && read_slot(protected_slot,o,w)==SLOT_WRAPPER);
        CHECK(VirtualQuery(protected_slot,&info,sizeof(info)) && info.Protect==PAGE_READONLY);
        CHECK(VirtualProtect(protected_slot,4096,PAGE_NOACCESS,&old_protection));
        CHECK(read_slot(protected_slot,o,w)==SLOT_UNREADABLE);
        CHECK(VirtualFree(protected_slot,0,MEM_RELEASE));
    }
    uint8_t *renderer=calloc(1,0x188); void *sdl=NULL; int ox=0,oy=0,tile=0;
    CHECK(renderer && !renderer_info(renderer,&sdl,&ox,&oy,&tile));
    *(void **)(renderer+0x108)=(void *)123; *(int32_t *)(renderer+0x184)=128;
    CHECK(renderer_info(renderer,&sdl,&ox,&oy,&tile) && sdl==(void *)123 && tile==32);
    *(int32_t *)(renderer+0x184)=1;
    CHECK(renderer_info(renderer,&sdl,&ox,&oy,&tile) && tile==1);
    *(int32_t *)(renderer+0x184)=16385; CHECK(!renderer_info(renderer,&sdl,&ox,&oy,&tile));
    *(int32_t *)(renderer+0x184)=128; *(int32_t *)(renderer+0x170)=10000001;
    CHECK(!renderer_info(renderer,&sdl,&ox,&oy,&tile)); free(renderer);
    /* Whole tall/wide creature: all six layers must share a single world
     * pivot despite different destinations. Verify round-trip attachment. */
    Proxy p[9]={0};
    for (int i=0;i<6;++i) {
        int ax,ay; anchor_offsets((uint8_t)i,&ax,&ay);
        p[i]=(Proxy){.layer=(uint8_t)i,.sx=9-ax,.sy=20-ay,.tx=(int16_t)(10-ax),.ty=(int16_t)(20-ay),
            .progress=0.5f,.texture=(void *)(uintptr_t)(100+i),.movement_id=123};
    }
    for (int i=6;i<9;++i) p[i]=(Proxy){.layer=(uint8_t)i,.sx=9,.sy=20,.tx=10,.ty=20,.progress=0.5f,.texture=(void *)(uintptr_t)(100+i),.movement_id=123};
    Context c={.renderer=(void *)3};
    CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    for (int i=0;i<6;++i) {
        Draw *d=&c.draws[i];
        CHECK(d->eligible && d->id==42 && (DRC_ACTIONS ? d->angle==0 : d->angle>9.9) &&
            near_float(d->rect.x+d->pivot.x,337) && near_float(d->rect.y+d->pivot.y,703));
        CHECK(match_draw(&c,(void *)3,p[i].texture,NULL,&d->rect,0)==d);
    }
    for (int i=6;i<9;++i) CHECK(!c.draws[i].eligible);
    FRect wrong=c.draws[1].rect; wrong.x+=1;
    CHECK(!match_draw(&c,(void *)3,p[1].texture,NULL,&wrong,0));
    CHECK(!match_draw(&c,(void *)9,p[1].texture,NULL,&c.draws[1].rect,0));
    CHECK(!match_draw(&c,(void *)3,p[1].texture,(void *)1,&c.draws[1].rect,0));
    CHECK(!match_draw(NULL,(void *)3,p[1].texture,NULL,&c.draws[1].rect,0));
    FRect invalid=c.draws[1].rect; invalid.x=NAN;
    CHECK(!match_draw(&c,(void *)3,p[1].texture,NULL,&invalid,0));
    free_draws(&c);
    p[6]=p[1]; p[6].layer=7; /* A plausible item draw must block an identical match. */
    CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    CHECK(!match_draw(&c,(void *)3,p[1].texture,NULL,&c.draws[1].rect,0)); free_draws(&c);
    p[6].texture=(void *)999;
    CHECK(prepare_draws(&c,p,9,17,31,32,collision,10));
    CHECK(!c.draws[1].eligible); free_draws(&c);
    p[0].movement_id=999;
    CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    CHECK(!c.draws[0].eligible && c.draws[1].eligible); free_draws(&c);
    p[0].movement_id=123; p[0].mirrored=1; p[0].mirror_shift=1;
    CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    CHECK(c.draws[0].eligible && near_float(c.draws[0].rect.x+c.draws[0].pivot.x,337) && (DRC_ACTIONS ? c.draws[0].angle==0 : c.draws[0].angle>0));
    free_draws(&c);
    p[0].progress=NAN; CHECK(!valid_proxy(&p[0]));
    p[0].progress=0.5f; p[0].mirrored=2; CHECK(!valid_proxy(&p[0]));
    p[0].mirrored=0; p[0].mirror_shift=3; CHECK(!valid_proxy(&p[0]));
    p[0].mirror_shift=0;
    p[6]=p[1]; CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    CHECK(!c.draws[0].eligible && !c.draws[1].eligible); free_draws(&c); /* Duplicate center. */
    p[6].layer=7; p[6].texture=(void *)999;
    p[1].sx=7; CHECK(prepare_draws(&c,p,9,17,31,32,s,10));
    CHECK(!c.draws[1].eligible); free_draws(&c); /* Non-adjacent movement. */
    for (int i=0;i<6;++i) { int ax,ay;anchor_offsets((uint8_t)i,&ax,&ay);p[i].sx=7-ax; }
    CHECK(prepare_draws(&c,p,9,17,31,32,retarget,10));
    for (int i=0;i<6;++i) CHECK(c.draws[i].eligible && near_float(c.draws[i].rect.x+c.draws[i].pivot.x,305));
    free_draws(&c);
    CHECK(prepare_draws(&c,p,9,17,31,32,s,10) && !c.draws[1].eligible);free_draws(&c);
    for (int i=0;i<6;++i) { int ax,ay;anchor_offsets((uint8_t)i,&ax,&ay);p[i].sx=5.9f-ax; }
    CHECK(prepare_draws(&c,p,9,17,31,32,retarget,10) && !c.draws[1].eligible);free_draws(&c);
    CHECK(!prepare_draws(&c,p,0,0,0,32,s,10) && !prepare_draws(&c,p,MAX_PROXIES+1,0,0,32,s,10));
    CHECK(!prepare_draws(&c,p,9,0,0,0,s,10) && !prepare_draws(&c,p,9,0,0,32,s,NAN));
    free(s); free(collision); free(retarget);
#undef CHECK
    return failures;
}
static int self_test(lua_State *s) {
    int checks=0,failures=engine_self_test(&checks);
    L.createtable(s,0,3); boolfield(s,"ok",!failures); intfield(s,"checks",checks); intfield(s,"failures",failures); return 1;
}
static FARPROC find_lua(HMODULE module,const char *name) {
    FARPROC plain=GetProcAddress(module,name); if (plain) return plain;
    uint8_t *base=(uint8_t *)module;
    if (!readable(base,sizeof(IMAGE_DOS_HEADER))) return NULL;
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER *)base;
    if (dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || dos->e_lfanew>1024*1024 ||
        !readable(base+dos->e_lfanew,sizeof(IMAGE_NT_HEADERS64))) return NULL;
    IMAGE_NT_HEADERS64 *pe=(IMAGE_NT_HEADERS64 *)(base+dos->e_lfanew);
    DWORD rva=pe->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
    if (!rva || !readable(base+rva,sizeof(IMAGE_EXPORT_DIRECTORY))) return NULL;
    IMAGE_EXPORT_DIRECTORY *exports=(IMAGE_EXPORT_DIRECTORY *)(base+rva);
    DWORD *strings=(DWORD *)(base+exports->AddressOfNames);
    if (exports->NumberOfNames>100000 || !readable(strings,exports->NumberOfNames*sizeof(DWORD))) return NULL;
    char prefix[128]; snprintf(prefix,sizeof(prefix),"?%s@@",name); size_t n=strlen(prefix);
    for (DWORD i=0;i<exports->NumberOfNames;++i) {
        const char *symbol=(const char *)(base+strings[i]);
        if (readable(symbol,n) && !strncmp(symbol,prefix,n)) return GetProcAddress(module,symbol);
    }
    return NULL;
}
#ifdef DS_DESIGNATION_TRACE
static int designation_trace(lua_State *s){
    L.createtable(s,0,3);
    intfield(s,"terrain",InterlockedCompareExchange64(&designation_terrain_seen,0,0));
    intfield(s,"actor_below",InterlockedCompareExchange64(&designation_actor_below,0,0));
    intfield(s,"moving_below",InterlockedCompareExchange64(&designation_moving_below,0,0));
    intfield(s,"head_below",InterlockedCompareExchange64(&designation_head_below,0,0));
    intfield(s,"head_texture",InterlockedCompareExchange64(&designation_last_head,0,0));
    return 1;
}
#endif
__declspec(dllexport) int DRC_LUA_OPEN(lua_State *s) {
    HMODULE module=GetModuleHandleW(L"lua53.dll"); if (!module) return 0;
#define BIND(field,name) do { *(FARPROC *)&L.field=find_lua(module,name); if (!L.field) return 0; } while (0)
    BIND(gettop,"lua_gettop"); BIND(toboolean,"lua_toboolean"); BIND(tonumberx,"lua_tonumberx"); BIND(tolstring,"lua_tolstring");
    BIND(createtable,"lua_createtable"); BIND(setfield,"lua_setfield"); BIND(pushinteger,"lua_pushinteger");
    BIND(pushnumber,"lua_pushnumber"); BIND(pushboolean,"lua_pushboolean"); BIND(pushlstring,"lua_pushlstring");
    BIND(pushcclosure,"lua_pushcclosure");
#undef BIND
    L.createtable(s,0,8);
#define FUNCTION(name) L.pushcclosure(s,name,0); L.setfield(s,-2,#name)
    FUNCTION(install); FUNCTION(release_hooks); FUNCTION(snapshot); FUNCTION(set_enabled); FUNCTION(set_angle); FUNCTION(set_duration); FUNCTION(status); FUNCTION(clear); FUNCTION(self_test);
    FUNCTION(set_foot_status_tiles);
    FUNCTION(set_head_status_tiles);
#ifdef DS_DESIGNATION_TRACE
    FUNCTION(designation_trace);
#endif
    FUNCTION(work_snapshot); FUNCTION(work_status);
    intfield(s,"work_snapshot_version",1);
    boolfield(s,"combat_hit_pose",1);
    boolfield(s,"combat_strike_fx",1);
    boolfield(s,"combat_spear_fx",1);
    boolfield(s,"combat_attack_variants",1);
    boolfield(s,"mining_pick_fx",1);
    boolfield(s,"work_tool_fx",1);
    boolfield(s,"work_flash_fx",1);
    boolfield(s,"vanilla_work_fx",1);
    boolfield(s,"vanilla_pick_fx",1);
    boolfield(s,"combat_facing",1);
    boolfield(s,"combat_dodge_passthrough",1);
    if (DRC_ACTIONS) {
        boolfield(s,"stationary_actions",1);
    } else {
        /* Older Actions builds can still send work and idle poses to Walking. */
        FUNCTION(swing_atlas);
        boolfield(s,"targeted_swings",1);
        boolfield(s,"swing_replace",1);
        intfield(s,"targeted_directions",8);
        boolfield(s,"work_facing",1);
        intfield(s,"idle_breathing",2);
    }

#ifdef DS_FACING_SCAN_DIAGNOSTIC
    FUNCTION(set_facing_scan_optimization);
#endif
#ifdef DS_CLIP_DIAGNOSTIC
    FUNCTION(set_owned_clip_fastpath);
#endif
#ifdef DS_STATUS_MOTION_TRACE
    FUNCTION(status_motion_trace);
    FUNCTION(status_frame_trace);
#endif
#undef FUNCTION
    boolfield(s,"occupancy_snapshot",1);boolfield(s,"lower_steps",1);strfield(s,"version",DRC_VERSION); return 1;
}
#ifdef DS_SELFTEST_MAIN
static LONG mock_rotations,mock_copies;
static const void *mock_nested_viewport;
static uint32_t mock_tick(void *process) { return *(const uint32_t *)process; }
static int mock_copy(void *r,void *t,const void *src,const FRect *rect) { ++mock_copies; return 0; }
static int mock_copy_ex(void *r,void *t,const void *src,const FRect *rect,double angle,const FPoint *pivot,int flip) {
    ++mock_rotations; return 0;
}
static void mock_proxy(void *renderer,const void *proxy) {
    const Proxy *p=proxy; FRect rect=proxy_rect(p,0,0,32);
    copy_wrapper((void *)3,p->texture,NULL,&rect);
}
static void mock_stage(void *renderer,void *viewport,const void *vector,const void *coverage) {
    const uintptr_t *v=vector;
    if (mock_nested_viewport) {
        const void *nested=mock_nested_viewport; mock_nested_viewport=NULL;
        stage_wrapper(renderer,(void *)nested,vector,coverage);
    }
    for (uintptr_t address=v[0];address<v[1];address+=sizeof(Proxy)) proxy_wrapper(renderer,(const void *)address);
}
static int scope_fixture(void) {
    int failures=0,main_viewport_fixture=1,lower_viewport_fixture=2;
    uint8_t *renderer=calloc(1,0x188);
    Proxy *proxies=calloc(MAX_PROXIES+1,sizeof(*proxies));
    Snapshot *s=parse_snapshot("42 10 20 1\n",11);
    const char row[]="42 10 20 10000\n";
    WorkSnapshot *work=parse_work_snapshot(row,sizeof(row)-1);
    Snapshot *actors=parse_snapshot("42 10 20 1\n",11);
    FrameUse use={0};
    if (!renderer || !proxies || !s || !work || !actors) {
        free(renderer); free(proxies); free(s); free(work); free(actors); return 1;
    }
    *(void **)(renderer+0x108)=(void *)3; *(int32_t *)(renderer+0x184)=128;
    for (size_t i=0;i<MAX_PROXIES+1;++i) proxies[i]=(Proxy){.layer=1,.sx=10,.sy=20,.tx=10,.ty=20,
        .progress=1,.texture=(void *)123,.movement_id=STATIONARY_POSE_FLAG|42};
    uintptr_t vector[]={(uintptr_t)proxies,(uintptr_t)(proxies+1),(uintptr_t)(proxies+MAX_PROXIES+1)};
    void *copy_value=(void *)copy_wrapper,*copy_ex_value=(void *)copy_ex_wrapper,*tick_value=(void *)tick_wrapper;
    copy_slot=&copy_value; copy_ex_slot=&copy_ex_value; tick_slot=&tick_value;original_tick=mock_tick;
    original_copy=mock_copy; original_copy_ex=mock_copy_ex; original_proxy=mock_proxy; original_stage=mock_stage;
    snapshot_data=s; s->viewport=&main_viewport_fixture; InterlockedExchange(&enabled,1);
    work_data=work;actor_data=actors;current_frame_use=&use;
    s->floor_view_valid=1;
    s->view_x=work->x=render_frame.key.x;
    s->view_y=work->y=render_frame.key.y;
    s->view_z=work->z=render_frame.key.z;
    mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&main_viewport_fixture,vector,NULL);
    if (mock_rotations!=1 || mock_copies || current_context) ++failures;
    mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&lower_viewport_fixture,vector,NULL);
    if (mock_rotations || mock_copies!=1 || current_context) ++failures;
    mock_rotations=mock_copies=0; mock_nested_viewport=&lower_viewport_fixture;
    stage_wrapper(renderer,&main_viewport_fixture,vector,NULL);
    if (mock_rotations!=1 || mock_copies!=1 || current_context) ++failures;
    mock_rotations=mock_copies=0; vector[1]=(uintptr_t)(proxies+MAX_PROXIES+1);
    stage_wrapper(renderer,&main_viewport_fixture,vector,NULL);
    if (mock_rotations || mock_copies!=MAX_PROXIES+1 || current_context) ++failures;
    vector[1]=(uintptr_t)(proxies+1); s->viewport=NULL; mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&main_viewport_fixture,vector,NULL);
    if (mock_rotations || mock_copies!=1 || current_context) ++failures;
    /* Retain a stale buffer identity while the live main slot changes. */
    const void *live_main=&main_viewport_fixture;
    s->viewport=&lower_viewport_fixture; s->viewport_slot=&live_main;
    mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&main_viewport_fixture,vector,NULL);
    if (mock_rotations!=1 || mock_copies || current_context) ++failures;
    mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&lower_viewport_fixture,vector,NULL);
    if (mock_rotations || mock_copies!=1 || current_context) ++failures;
    live_main=&lower_viewport_fixture; mock_rotations=mock_copies=0;
    stage_wrapper(renderer,&lower_viewport_fixture,vector,NULL);
    if (mock_rotations!=1 || mock_copies || current_context) ++failures;
    InterlockedExchange(&enabled,0); snapshot_data=NULL; copy_slot=copy_ex_slot=tick_slot=NULL;
    work_data=NULL; actor_data=NULL; current_frame_use=NULL;
    free(renderer); free(proxies); free(s); free(work); free(actors);
    printf("viewport scope fixture: 8 scenarios; failures=%d\n",failures);
    return failures;
}
static int clock_fixture(void) {
    int failures=0; uint32_t real=1000;
    void *copy_value=(void *)copy_wrapper,*copy_ex_value=(void *)copy_ex_wrapper,*tick_value=(void *)tick_wrapper;
    copy_slot=&copy_value;copy_ex_slot=&copy_ex_value;tick_slot=&tick_value;
    original_copy=mock_copy;original_copy_ex=mock_copy_ex;original_tick=mock_tick;
    visual_clock=(VisualClock){.duration=200};InterlockedExchange(&enabled,1);
    if(tick_wrapper(&real)!=1000)++failures;
    real=1200;if(tick_wrapper(&real)!=(DRC_ACTIONS ? 1200 : 1100))++failures;
    change_clock_duration(&visual_clock,300);real=1500;if(tick_wrapper(&real)!=(DRC_ACTIONS ? 1500 : 1200))++failures;
    InterlockedExchange(&enabled,0);real=2000;if(tick_wrapper(&real)!=2000)++failures;
    InterlockedExchange(&enabled,1);real=2100;if(tick_wrapper(&real)!=2100)++failures;
    copy_value=(void *)mock_copy;real=2200;
    if(tick_wrapper(&real)!=2200 || InterlockedCompareExchange(&enabled,0,0))++failures;
    copy_value=(void *)copy_wrapper;InterlockedExchange(&enabled,1);tick_value=(void *)1;real=2300;
    if(tick_wrapper(&real)!=2300 || InterlockedCompareExchange(&enabled,0,0))++failures;
    tick_value=(void *)tick_wrapper;restore_slots();
    if(copy_value!=(void *)mock_copy || copy_ex_value!=(void *)mock_copy_ex || tick_value!=(void *)mock_tick)++failures;
    tick_value=(void *)1;restore_slots();if(tick_value!=(void *)1)++failures;
    copy_slot=copy_ex_slot=tick_slot=NULL;visual_clock=(VisualClock){.duration=200};
    printf("animation clock fixture: 9 scenarios; failures=%d\n",failures);
    return failures;
}
static int mock_render_calls;
static void mock_render(void *renderer){++mock_render_calls;}
static int render_guard_fixture(void) {
    int failures=0;_Alignas(8) uint8_t vp[0x30]={0};int32_t cells[4]={1,1,1,1};
    int32_t dim=2;const int32_t *bg=cells;const void *live=vp;
    memcpy(vp+4,&dim,4);memcpy(vp+8,&dim,4);memcpy(vp+0x28,&bg,8);
    Snapshot *s=parse_snapshot("42 0 0 1\n",9);if(!s)return 1;
    s->viewport=vp;s->viewport_slot=&live;snapshot_data=s;
    void *a=(void *)copy_wrapper,*b=(void *)copy_ex_wrapper,*c=(void *)tick_wrapper;
    copy_slot=&a;copy_ex_slot=&b;tick_slot=&c;original_render=mock_render;
    InterlockedExchange(&enabled,1);mock_render_calls=0;
    render_wrapper((void *)3);if(mock_render_calls!=1)++failures;
    memset(cells,0,sizeof(cells));render_wrapper((void *)3);if(mock_render_calls!=1)++failures;
    cells[2]=7;render_wrapper((void *)3);if(mock_render_calls!=2)++failures;
    s->timestamp=GetTickCount64()-SNAPSHOT_TTL_MS-1;
    render_wrapper((void *)3);if(mock_render_calls!=2)++failures;
    s->timestamp=GetTickCount64();live=NULL;
    render_wrapper((void *)3);if(mock_render_calls!=2)++failures;
    live=vp;dim=-1;memcpy(vp+4,&dim,4);
    render_wrapper((void *)3);if(mock_render_calls!=2)++failures;
    InterlockedExchange(&enabled,0);render_wrapper((void *)3);if(mock_render_calls!=3)++failures;
    InterlockedExchange(&enabled,1);a=(void *)1;render_wrapper((void *)3);
    if(mock_render_calls!=4 || enabled || a!=(void *)1)++failures;
    a=(void *)copy_wrapper;InterlockedExchange(&enabled,1);main_readable_return=(void *)123;
    dim=2;memcpy(vp+4,&dim,4);
    if(guard_main_readability(vp,(void *)123,1)!=1)++failures;
    memset(cells,0,sizeof(cells));
    if(guard_main_readability(vp,(void *)123,1)!=0)++failures;
    if(guard_main_readability(vp,(void *)456,1)!=1)++failures;
    if(guard_main_readability(NULL,(void *)123,1)!=0)++failures;
    if(guard_main_readability(vp,(void *)123,0)!=0)++failures;
    InterlockedExchange(&enabled,0);
    if(guard_main_readability(vp,(void *)123,1)!=1)++failures;
    main_readable_return=NULL;
    snapshot_data=NULL;copy_slot=copy_ex_slot=tick_slot=NULL;original_render=NULL;free(s);
    printf("empty background entry/late fixture: 14 scenarios; failures=%d\n",failures);return failures;
}
static int benchmark_engine(size_t count,int iterations) {
    char *wire=malloc(1024*1024); Proxy *proxies=calloc(count,sizeof(*proxies));
    if (!wire || !proxies) { free(wire); free(proxies); return 1; }
    size_t length=0;
    for (int i=0;i<MAX_SNAPSHOT;++i) length+=(size_t)snprintf(wire+length,1024*1024-length,"%d %d %d %d\n",i,i%100,i/100,(i&1) ? 1:-1);
    Snapshot *s=parse_snapshot(wire,length); int failures=!(s && s->count==MAX_SNAPSHOT);
    for (size_t i=0;i<count;++i) proxies[i]=(Proxy){.layer=1,.sx=(float)(i%100)-1,.sy=(float)(i/100),
        .tx=(int16_t)(i%100),.ty=(int16_t)(i/100),.progress=0.5f,.texture=(void *)123,.movement_id=i};
    LARGE_INTEGER frequency,start,end; QueryPerformanceFrequency(&frequency); QueryPerformanceCounter(&start);
    for (int pass=0;pass<iterations;++pass) {
        Context c={.renderer=(void *)3};
        if (!prepare_draws(&c,proxies,count,0,0,32,s,10)) { ++failures; break; }
        for (size_t i=0;i<count;++i) if (match_draw(&c,(void *)3,(void *)123,NULL,&c.draws[i].rect,0)!=&c.draws[i] || !c.draws[i].eligible) ++failures;
        free_draws(&c);
    }
    QueryPerformanceCounter(&end);
    printf("crowd benchmark: snapshot=%d proxies=%zu iterations=%d prepare+match=%.3f ms/stage; failures=%d\n",
        MAX_SNAPSHOT,count,iterations,1000.0*(end.QuadPart-start.QuadPart)/frequency.QuadPart/iterations,failures);
    /* Over-limit snapshots must fail without partially accepting the data. */
    memcpy(wire+length,"10000 1 1 1\n",12); if (parse_snapshot(wire,length+12)) ++failures;
    free(s); free(wire); free(proxies); return failures;
}
#include "frame-cache-tests.h"
#include "pan-tests.h"
#include "redraw-guard-tests.h"
#include "continuity-cleanup-tests.h"
#include "lower-frame-tests.h"
#include "copy-blocks-tests.h"
#include "movement-continuity-tests.h"
#include "facing-scan-tests.h"
#include "work-poses-tests.h"
static int layout_tests(void) {
    uint8_t digest[32]={0};
    int failures=layout_for_digest(digest)!=NULL;
    for(size_t n=0;n<sizeof(smooth_builds)/sizeof(smooth_builds[0]);n++) {
        const SmoothLayout *p=&smooth_builds[n];
        for(int i=0;i<32;i++) {
            unsigned value;
            if(sscanf(p->sha256+2*i,"%2x",&value)!=1)return 1;
            digest[i]=(uint8_t)value;
        }
        failures+=layout_for_digest(digest)!=p;
        digest[31]^=1;
        failures+=layout_for_digest(digest)!=NULL;
        failures+=p->tick_call+6+0x2a700+p->tick_byte!=TICK_RVA;
        failures+=p->readable_return+0x2f00+p->readable_byte!=p->readable_fn;
        failures+=p->ramp_gate+10+0x58!=p->ramp_resume;
        failures+=p->ramp_gate+8+0x3a400+p->ramp_byte!=0x57488;
        failures+=p->copy==p->copy_ex || (p->copy&7) || (p->copy_ex&7);
    }
    printf("smooth-movement builds, unknown hashes and call targets: failures=%d\n",failures);
    return failures;
}
int main(void) {
    int checks=0,failures=engine_self_test(&checks);
    failures+=layout_tests();
    printf(DRC_SELFTEST_LABEL ": %d isolated checks; failures=%d\n",checks,failures);
    failures+=benchmark_engine(200,1000);
    failures+=benchmark_engine(MAX_PROXIES,100);
    failures+=scope_fixture();
    failures+=clock_fixture();
    failures+=render_guard_fixture();
    failures+=frame_cache_fixture();
    failures+=pan_tests();
    failures+=redraw_guard_tests();
    failures+=continuity_cleanup_tests();
    failures+=lower_frame_tests();
    failures+=copy_blocks_tests();
    failures+=movement_continuity_tests();
    failures+=facing_scan_tests();
    failures+=work_pose_tests();
    return failures ? 1:0;
}
#endif
