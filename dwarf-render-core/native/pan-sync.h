#define SYNC_RVA 0x1e3f0
#define SHIFT_RATIO_RVA 0x1dc60
typedef struct {const void *viewport;int16_t w,h;uint32_t padding;uint64_t revision;const int32_t *current[9],*previous[9];int16_t px,py;uint32_t tail;} PanInput;
_Static_assert(sizeof(PanInput)==176 && offsetof(PanInput,previous)==96 && offsetof(PanInput,px)==168,"Verified viewport input ABI");
typedef void (*SyncFn)(void *,const PanInput *);
typedef double (*ShiftRatioFn)(const PanInput *,int,int);
typedef struct PanScope {const PanInput *input;int dx,dy;struct PanScope *previous;} PanScope;
static SyncFn original_sync;
static ShiftRatioFn original_shift_ratio;
static void *sync_address,*shift_ratio_address;
static __thread PanScope *current_pan_scope;
static volatile LONG64 terrain_sync_frames,terrain_ratio_calls,pan_tracking_recoveries;
static uint8_t *pan_find_state(void *manager,const PanInput *input) {
    if(!smooth_module || manager!=(uint8_t *)smooth_module+0x57050)return NULL;
    const uintptr_t *v=(const uintptr_t *)((uint8_t *)manager+16);if(!readable(v,24))return NULL;
    uintptr_t begin=v[0],end=v[1],cap=v[2];
    if(!begin || end<begin || cap<end || (end-begin)%152 || end-begin>64*152 || !readable((void *)begin,end-begin))return NULL;
    uint8_t *found=NULL;
    for(uintptr_t p=begin;p<end;p+=152){const void *vp;memcpy(&vp,(void *)p,8);if(vp==input->viewport){if(found)return NULL;found=(uint8_t *)p;}}
    if(!found || !found[24] || !found[86] || found[144] || memcmp(found+8,&input->w,4) || memcmp(found+16,&input->revision,8))return NULL;
    return found;
}
static int pan_prepare_input(uint8_t *state,const PanInput *input,int dx,int dy,PanInput *out) {
    if(!state || !readable(state,152) || !writable_pointer(state))return 0;
    int16_t px,py;memcpy(&px,state+82,2);memcpy(&py,state+84,2);
    int64_t nx=(int64_t)px+dx,ny=(int64_t)py+dy;if(nx<INT16_MIN || nx>INT16_MAX || ny<INT16_MIN || ny>INT16_MAX)return 0;
    uintptr_t pb,pe,pc,mb,me,mc;memcpy(&pb,state+88,8);memcpy(&pe,state+96,8);memcpy(&pc,state+104,8);
    memcpy(&mb,state+32,8);memcpy(&me,state+40,8);memcpy(&mc,state+48,8);
    if(pe<pb || pc<pe || (pe-pb)%4 || pe-pb>8*4 || me<mb || mc<me || (me-mb)%32 || me-mb>MAX_SNAPSHOT*9*32)return 0;
    if((pe>pb && !readable((void *)pb,pe-pb)) || (me>mb && !readable((void *)mb,me-mb)))return 0;
    int32_t counters[3];memcpy(counters,state+112,12);
    if(pe!=pb || counters[0] || counters[1] || counters[2]){
        /* Pending input camera deltas refer to an older unknown pairing. The
         * coherent pair and terrain shift now prove the current correspondence.
         * Drop only POD trajectory/pending elements; keep allocated ownership. */
        memcpy(state+40,&mb,8);memcpy(state+96,&pb,8);memset(state+112,0,12);
        InterlockedIncrement64(&pan_tracking_recoveries);
    }
    *out=*input;out->px=(int16_t)nx;out->py=(int16_t)ny;return 1;
}
static double shift_ratio_wrapper(const PanInput *input,int dx,int dy) {
    PanScope *s=current_pan_scope;
    if(s && s->input==input){InterlockedIncrement64(&terrain_ratio_calls);return dx==s->dx && dy==s->dy?1.0:0.0;}
    return original_shift_ratio(input,dx,dy);
}
static void sync_wrapper(void *manager,const PanInput *input) {
    FrameUse *f=current_frame_use;
    int main=f && readable(input,sizeof(*input)) && input->viewport==render_frame.viewport;
    int scope=main && render_frame.history_ready;
    if(scope){
        int fresh=f->fresh_capture && !f->pan_sync_seen;f->pan_sync_seen=1;
        scope=InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready() &&
          input->current[0]==render_frame.arrays[14] && input->previous[0]==render_frame.arrays[39] &&
          (fresh?render_frame.terrain.valid:render_frame.pan_sync_active);
        if(scope){
            int dx=fresh?render_frame.terrain.dx:0,dy=fresh?render_frame.terrain.dy:0;
            PanInput normalized;uint8_t *state=pan_find_state(manager,input);
            if(pan_prepare_input(state,input,dx,dy,&normalized)){
                PanScope s={&normalized,dx,dy,current_pan_scope};current_pan_scope=&s;
                original_sync(manager,&normalized);current_pan_scope=s.previous;render_frame.pan_sync_active=1;
                render_frame.pan_label_x=(int)normalized.px-input->px;render_frame.pan_label_y=(int)normalized.py-input->py;render_frame.pan_label_valid=1;
                InterlockedIncrement64(&terrain_sync_frames);return;
            }
        }
        render_frame.pan_sync_active=0;
    }
    /* A virtual pan label can differ by a constant from live camera input.
     * Keep that label convention when terrain becomes ambiguous; changing it
     * alone must not manufacture another scroll. Original matching stays in
     * charge of these ambiguous frames. */
    if(main && render_frame.pan_label_valid){
        int x=input->px+render_frame.pan_label_x,y=input->py+render_frame.pan_label_y;
        if(x>=INT16_MIN && x<=INT16_MAX && y>=INT16_MIN && y<=INT16_MAX){PanInput adjusted=*input;adjusted.px=(int16_t)x;adjusted.py=(int16_t)y;original_sync(manager,&adjusted);return;}
    }
    original_sync(manager,input);
}
