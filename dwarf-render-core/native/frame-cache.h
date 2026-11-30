/* Private render copies. The game's GPS and viewport buffers are never changed.
 * Only this plugin's verified GPS import is redirected for its render pass. */
#define GPS_IMPORT_RVA 0x473f8
#define GPS_RENDER_BYTES 0x718
#define VIEWPORT_BYTES 456
#define FRAME_ARRAYS 52
#define FRAME_TTL_MS 500
#if DRC_ACTIONS /* profile */
#define CAMERA_SETTLE_MS 225
#else /* DRC_ACTIONS */
#define CAMERA_SETTLE_MARGIN_MS 25
#endif /* DRC_ACTIONS */
#include "pan-terrain.h"
/* screen_x/y at viewport+0x1c/0x20 are a mutable tile-draw cursor, not camera
 * coordinates. Only dimensions and clipping belong to this geometry key. */
typedef struct {uint8_t view[24];int32_t x,y,z,zoom,ox,oy,sw,sh;LONG epoch;} FrameKey;
typedef struct {
    FrameKey key;uint64_t timestamp,camera_until;int valid,history_armed,history_ready,pan_sync_active,pan_label_valid,pan_label_x,pan_label_y;size_t capacity,scratch_capacity;
    TerrainShift terrain;
    uint8_t *storage,*scratch;void *arrays[FRAME_ARRAYS];
    _Alignas(8) uint8_t viewport[VIEWPORT_BYTES],gps[GPS_RENDER_BYTES];
} RenderFrame;
#if DRC_ACTIONS /* profile */
typedef struct {const void *const *authorized_slot;void **import_slot;void *original_import;uint64_t animation_time;int fresh_capture,pan_sync_seen,visual_rejected,foreground_transition,camera_pan,motion_prepared,ramp_redraw,pose_redraw;unsigned lower_mask;} FrameUse;
#else /* DRC_ACTIONS */
typedef struct {const void *const *authorized_slot;void **import_slot;void *original_import;int fresh_capture,pan_sync_seen,visual_rejected,foreground_transition,camera_pan,motion_prepared,ramp_redraw,work_redraw;unsigned lower_mask;} FrameUse;
#endif /* DRC_ACTIONS */
static RenderFrame render_frame;
static void *frame_gps_pointer=render_frame.gps;
static __thread FrameUse *current_frame_use;
#if DRC_ACTIONS /* profile */
static uint64_t walking_frame_time(void) {
    return current_frame_use && current_frame_use->animation_time ? current_frame_use->animation_time : GetTickCount64();
}
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
static volatile LONG frame_epoch;
static volatile LONG64 frame_captures,frame_replays,frame_cache_misses;
static volatile LONG64 frame_import_restores,frame_import_failures;
static volatile LONG64 coherent_history_frames,pan_history_frames;
static volatile LONG64 replay_visual_drift,capture_slot_drift,draw_slot_drift;
static volatile LONG64 incoherent_frames_skipped;
static volatile LONG64 gap_history_rebases;
static volatile LONG64 camera_pan_frames,camera_pan_moves_suppressed;
#ifdef DS_STATUS_MOTION_TRACE
static volatile LONG frame_capture_rejection;
#define FRAME_CAPTURE_FAIL(code) do{InterlockedExchange(&frame_capture_rejection,code);return 0;}while(0)
#else
#define FRAME_CAPTURE_FAIL(code) return 0
#endif
static int cleanup_render_footprints(void *renderer,FrameUse *use);
static int frame_geometry_matches(const void *vp,const RenderFrame *f){
    return readable(vp,VIEWPORT_BYTES) && (*(const uint8_t *)vp&1) &&
        !memcmp((const uint8_t *)vp+4,f->key.view,sizeof(f->key.view));
}
static int frame_visual_matches(const void *vp,const RenderFrame *f,size_t n) {
    static const int visual[]={14,13,12,22,21,20,10,9,23};
    if(!frame_geometry_matches(vp,f))return 0;
    for(size_t j=0;j<sizeof(visual)/sizeof(*visual);++j){
        int i=visual[j];const void *source;memcpy(&source,(const uint8_t *)vp+0x28+i*8,8);
        if(!source!=!f->arrays[i])return 0;
        if(source && (!readable(source,n*4) || memcmp(source,f->arrays[i],n*4)))return 0;
    }
    return 1;
}
static size_t frame_array_width(int i){return i==1 || i==6 || i==26 || i==31 ? 8:i>=50 ? 2:4;}
#include "copy-blocks.h"
static int replay_viewport_matches(const Snapshot *s,const void *vp) {
    return current_frame_use && vp==render_frame.viewport && s && s->viewport_slot==current_frame_use->authorized_slot;
}
static int import_coordinate(uint8_t *base,size_t rva,int32_t *out) {
    if(!readable(base+rva,8))return 0;
    const void *global=*(const void **)(base+rva);if(!readable(global,8))return 0;
    const int32_t *value=*(const int32_t *const *)global;if(!readable(value,4))return 0;
    *out=*value;return 1;
}
static int capture_frame_buffers(RenderFrame *f,void *vp,size_t n,const FrameKey *key) {
    void *source[FRAME_ARRAYS],*owned[FRAME_ARRAYS];uint8_t header[VIEWPORT_BYTES];
    memcpy(header,vp,sizeof(header));memcpy(source,header+0x28,sizeof(source));
    size_t bytes=0;for(int i=0;i<FRAME_ARRAYS;++i){size_t part=n*frame_array_width(i);if(source[i]){if(!readable(source[i],part))FRAME_CAPTURE_FAIL(100+i);bytes+=part;}}
    int initialized=f->scratch_capacity>=bytes;
    if(f->scratch_capacity<bytes){uint8_t *next=realloc(f->scratch,bytes);if(!next)FRAME_CAPTURE_FAIL(200);f->scratch=next;f->scratch_capacity=bytes;}
    size_t at=0;for(int i=0;i<FRAME_ARRAYS;++i){size_t part=n*frame_array_width(i);owned[i]=source[i]?f->scratch+at:NULL;if(source[i]){copy_frame_array(owned[i],source[i],part,initialized);at+=part;}}
    /* A producer can retire the source during capture. Commit only a complete
     * same-geometry copy; keep the previous complete frame on any failure. */
    if(background_state(vp)!=1)FRAME_CAPTURE_FAIL(300);
    if(memcmp((uint8_t *)vp+4,key->view,sizeof(key->view)))FRAME_CAPTURE_FAIL(301);
    if(memcmp((uint8_t *)vp+0x28,source,sizeof(source)))FRAME_CAPTURE_FAIL(302);
    /* Pair successive complete captures, including a camera that has never
     * moved. Engine old sprite buffers can outlive more than one draw pass;
     * replaying them as our previous frame can rediscover an already-consumed
     * move and leave the vanilla target visible beside the animated sprite.
     * Once a pan has been armed, retain the terrain proof before rebasing old
     * buffers: a camera label alone does not prove when its pixels landed. */
    FrameKey comparable=*key;comparable.x=f->key.x;comparable.y=f->key.y;
    uint64_t now=GetTickCount64();
    int same_scene=f->valid && key->epoch==f->key.epoch && key->z==f->key.z && key->zoom==f->key.zoom &&
        key->sw==f->key.sw && key->sh==f->key.sh;
    if(!same_scene)f->camera_until=0;
#if DRC_ACTIONS /* profile */
    else if(key->x!=f->key.x || key->y!=f->key.y || key->ox!=f->key.ox || key->oy!=f->key.oy)
        f->camera_until=now+CAMERA_SETTLE_MS;
#else /* DRC_ACTIONS */
    else if(key->x!=f->key.x || key->y!=f->key.y || key->ox!=f->key.ox || key->oy!=f->key.oy){
        AcquireSRWLockShared(&clock_lock);
        f->camera_until=now+visual_clock.duration+CAMERA_SETTLE_MARGIN_MS;
        ReleaseSRWLockShared(&clock_lock);
    }
#endif /* DRC_ACTIONS */
    int compatible=f->valid && now>=f->timestamp && now-f->timestamp<=FRAME_TTL_MS && !memcmp(&comparable,&f->key,sizeof(comparable));
    int32_t w,h;memcpy(&w,header+4,4);memcpy(&h,header+8,4);
    int64_t panx=(int64_t)key->x-f->key.x,pany=(int64_t)key->y-f->key.y;
    if(panx>w/2 || panx<-(w/2) || pany>h/2 || pany<-(h/2))compatible=0;
    if(!compatible){f->history_armed=0;f->pan_sync_active=0;f->pan_label_valid=0;f->terrain.quality_known=0;}
    else if(key->x!=f->key.x || key->y!=f->key.y)f->history_armed=1;
    f->history_ready=compatible && f->history_armed;f->terrain.valid=0;
    if(f->history_ready){
        if(f->terrain.quality_known && terrain_same(f->arrays,owned,n)){
            f->terrain.valid=f->terrain.has_landmarks;f->terrain.dx=f->terrain.dy=0;
        }else terrain_measure(&f->terrain,f->arrays,owned,w,h);
        f->history_ready=f->terrain.valid;
    }
    int coherent_history=compatible && (!f->history_armed || f->history_ready);
    if(coherent_history){
        static const int visual[]={14,13,12,22,21,20,10,9,23};
        for(size_t j=0;j<sizeof(visual)/sizeof(*visual);++j){int i=visual[j];if(owned[i+25] && f->arrays[i])memcpy(owned[i+25],f->arrays[i],n*4);}
        InterlockedIncrement64(&coherent_history_frames);
        if(key->x!=f->key.x || key->y!=f->key.y)InterlockedIncrement64(&pan_history_frames);
    }
    else if(f->valid && now>=f->timestamp && now-f->timestamp>FRAME_TTL_MS && !memcmp(key,&f->key,sizeof(*key))){
        /* Vanilla may already have displayed new positions during a gap.
         * Resume at those positions, not an engine-old sprite from before it. */
        static const int visual[]={14,13,12,22,21,20,10,9,23};
        for(size_t j=0;j<sizeof(visual)/sizeof(*visual);++j){int i=visual[j];if(owned[i+25] && owned[i])memcpy(owned[i+25],owned[i],n*4);}
        InterlockedIncrement64(&gap_history_rebases);
    }
    uint8_t *old=f->storage;size_t old_capacity=f->capacity;
    f->storage=f->scratch;f->capacity=f->scratch_capacity;f->scratch=old;f->scratch_capacity=old_capacity;
    memcpy(f->arrays,owned,sizeof(owned));memcpy(f->viewport,header,sizeof(header));
    f->key=*key;f->timestamp=GetTickCount64();f->valid=1;InterlockedIncrement64(&frame_captures);return 1;
}
#include "lower-frame.h"
/* Callers hold snapshot_lock. A depth may animate only from the owned copy
 * captured for this pass and the same camera as the unit snapshot. */
static const Snapshot *lower_view_snapshot(const Snapshot *s,const void *vp){
    FrameUse *use=current_frame_use;
    if(!use || !use->lower_mask || !s || s->viewport_slot!=use->authorized_slot || !s->floor_view_valid ||
       s->view_x!=render_frame.key.x || s->view_y!=render_frame.key.y || s->view_z!=render_frame.key.z)return NULL;
    uint64_t now=GetTickCount64();
    if(now<s->timestamp || now-s->timestamp>SNAPSHOT_TTL_MS)return NULL;
    unsigned mask=use->lower_mask&s->lower_mask;
    while(mask){
        unsigned i=(unsigned)__builtin_ctz(mask);mask&=mask-1;
        if(vp==lower_frames[i].viewport)return s->lower[i];
    }
    return NULL;
}
static unsigned visible_lower_steps(const Snapshot *s,unsigned fresh,int w,int h){
    unsigned result=0,mask=fresh&s->lower_mask;
    while(mask){
        unsigned i=(unsigned)__builtin_ctz(mask);mask&=mask-1;
        const Snapshot *below=s->lower[i];const int32_t *centers;
        memcpy(&centers,lower_frames[i].viewport+0x28+13*sizeof(void *),sizeof(centers));
        if(!centers || !below)continue;
        for(size_t j=0;j<below->count;++j){
            const Unit *u=below->units+j;
            if(u->x>=0 && u->x<w && u->y>=0 && u->y<h && centers[(size_t)u->x*h+u->y]){
                result|=1u<<i;break;
            }
        }
    }
    return result;
}
static int prepare_render_frame(void *renderer,const Snapshot *s,FrameUse *use) {
    *use=(FrameUse){0};
    if(current_frame_use || !smooth_module || !s || !s->viewport_slot || !readable(renderer,0x188))return 0;
    uint8_t *base=(uint8_t *)smooth_module;void **slot=(void **)(base+GPS_IMPORT_RVA);
    if(!readable(slot,8) || *slot!=original_gps_import || !readable(*slot,8))return 0;
    void *global=*slot;uint8_t *gps=*(uint8_t **)global;
    if((uintptr_t)gps+0x18!=(uintptr_t)s->viewport_slot || !readable(gps,GPS_RENDER_BYTES))return 0;
    void *vp=*(void **)(gps+0x18);if(!readable(vp,VIEWPORT_BYTES) || !(*(uint8_t *)vp&1))return 0;
    int32_t x,y;memcpy(&x,(uint8_t *)vp+4,4);memcpy(&y,(uint8_t *)vp+8,4);
    if(x<1 || y<1 || x>512 || y>512 || (size_t)x*y>65536)return 0;
    FrameKey key={0};memcpy(key.view,(uint8_t *)vp+4,sizeof(key.view));uint8_t *r=renderer;
    if(!import_coordinate(base,0x473f0,&key.x) || !import_coordinate(base,0x473e8,&key.y) || !import_coordinate(base,WINDOW_Z_IMPORT_RVA,&key.z))return 0;
    memcpy(&key.zoom,r+0x184,4);memcpy(&key.ox,r+0x170,4);memcpy(&key.oy,r+0x174,4);
    memcpy(&key.sw,gps+0x710,4);memcpy(&key.sh,gps+0x714,4);key.epoch=InterlockedCompareExchange(&frame_epoch,0,0);
    int ready=background_state(vp);uint64_t now=GetTickCount64();
#ifdef DS_STATUS_MOTION_TRACE
    InterlockedExchange(&frame_capture_rejection,ready==1?0:-10);
#endif
    int allow_capture=1;
#ifdef DS_FORCE_PRODUCER_GAP
    /* Private regression only: withhold completed copies for 160ms/second. */
    allow_capture=GetTickCount64()%1000>=160;
#endif
    int captured=ready==1 && allow_capture && capture_frame_buffers(&render_frame,vp,(size_t)x*y,&key);
    if(*(void **)(gps+0x18)!=vp)InterlockedIncrement64(&capture_slot_drift);
    if(!captured){
        if(ready<0 || !render_frame.valid || now<render_frame.timestamp || now-render_frame.timestamp>FRAME_TTL_MS || memcmp(&key,&render_frame.key,sizeof(key))){InterlockedIncrement64(&frame_cache_misses);return 0;}
        /* Empty background does not imply unchanged foreground: the engine
         * can already have moved a creature. Never repaint its old location
         * over the newer game frame, even when the cached terrain is valid. */
        if(!frame_visual_matches(vp,&render_frame,(size_t)x*y)){
            InterlockedIncrement64(&replay_visual_drift);
#ifdef DS_DISABLE_CONTINUITY_CLEANUP
            use->visual_rejected=1;return 0;
#else
            if(!frame_geometry_matches(vp,&render_frame)){use->visual_rejected=1;return 0;}
            use->foreground_transition=1;
#endif
        }
        InterlockedIncrement64(&frame_replays);
    }
    memcpy(render_frame.viewport+0x28,render_frame.arrays,sizeof(render_frame.arrays));
    memcpy(render_frame.gps,gps,GPS_RENDER_BYTES);void *shadow=render_frame.viewport;memcpy(render_frame.gps+0x18,&shadow,8);
    unsigned fresh_lower=prepare_lower_frames(gps,vp,&key,captured);
    int transition=use->foreground_transition;
    int same_view=s->floor_view_valid && s->view_x==key.x && s->view_y==key.y && s->view_z==key.z;
    *use=(FrameUse){.authorized_slot=s->viewport_slot,.import_slot=slot,.original_import=global,.fresh_capture=captured,
        .foreground_transition=transition,.camera_pan=render_frame.camera_until>now,.ramp_redraw=same_view && s->floor_step_count,
#if DRC_ACTIONS /* profile */
        .pose_redraw=same_view && (s->walk_deadline>now || work_view_ready(key.x,key.y,key.z,now)),
#else /* DRC_ACTIONS */
        .work_redraw=same_view && work_view_ready(key.x,key.y,key.z,now),
#endif /* DRC_ACTIONS */
        .lower_mask=same_view?visible_lower_steps(s,fresh_lower,x,y):0};return 1;
}
static int draw_render_frame(void *renderer,FrameUse *use) {
    void *live=NULL,*vp=NULL;
    if(readable(use->original_import,8))memcpy(&live,use->original_import,8);
    if(readable(live,GPS_RENDER_BYTES)){
        memcpy(&vp,(uint8_t *)live+0x18,8);
    }
    /* Validate contents again after preparation. Pointer rotation is allowed
     * when the new buffer describes the same frame; stale visual data is not.
     * Reject before redirecting the import or calling any clear/draw helper. */
    if(!frame_visual_matches(vp,&render_frame,*(int32_t *)(render_frame.viewport+4)*(size_t)*(int32_t *)(render_frame.viewport+8))){
        InterlockedIncrement64(&draw_slot_drift);
#ifdef DS_DISABLE_CONTINUITY_CLEANUP
        use->visual_rejected=1;return 0;
#else
        if(!frame_geometry_matches(vp,&render_frame)){use->visual_rejected=1;return 0;}
        use->foreground_transition=1;
#endif
    }
    for(int i=0;i<8;++i){
        const void *owned;memcpy(&owned,render_frame.gps+0x20+i*8,8);
        const LowerFrame *f=lower_frames+i;
        if(owned!=f->viewport)continue;
        const void *source;memcpy(&source,(const uint8_t *)live+0x20+i*8,8);
        if(source!=f->source || !readable(source,VIEWPORT_BYTES) || !(*(const uint8_t *)source&1)){
            use->visual_rejected=1;return 0;
        }
    }
    if(use->foreground_transition || use->camera_pan)use->lower_mask=0;
    if(!swap_slot(use->import_slot,use->original_import,&frame_gps_pointer)){InterlockedIncrement64(&frame_import_failures);return 0;}
#if DRC_ACTIONS /* profile */
    use->animation_time=GetTickCount64();
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
    FrameUse *previous=current_frame_use;current_frame_use=use;
    int drawn=cleanup_render_footprints(renderer,use);
    if(drawn){
#if DRC_ACTIONS /* profile */
        /* Walking and work can both have a pose with no position delta.
         * Allow a final pass after the last such pose clears. */
        static int pose_previously_drawn;
        int pose_redraw=use->pose_redraw && !use->foreground_transition && !use->camera_pan;
        int force_pass=use->ramp_redraw || use->lower_mask || pose_redraw || pose_previously_drawn || (use->camera_pan && !use->foreground_transition);
        pose_previously_drawn=pose_redraw;
#else /* DRC_ACTIONS */
        /* A stationary worker can animate with no movement in the viewport.
         * Allow a final pass after work clears to erase its last footprint. */
        static int work_previously_drawn;
        int work_redraw=use->work_redraw && !use->foreground_transition && !use->camera_pan;
        int force_pass=use->ramp_redraw || use->lower_mask || work_redraw || work_previously_drawn || (use->camera_pan && !use->foreground_transition);
        work_previously_drawn=work_redraw;
#endif /* DRC_ACTIONS */
        if(use->camera_pan)InterlockedIncrement64(&camera_pan_frames);
        if(force_pass)__atomic_store_n(&ramp_redraw_viewport,render_frame.viewport,__ATOMIC_RELEASE);
        original_render(renderer);
        if(force_pass)__atomic_store_n(&ramp_redraw_viewport,NULL,__ATOMIC_RELEASE);
    }else use->visual_rejected=1;
    current_frame_use=previous;
    if(!swap_slot(use->import_slot,&frame_gps_pointer,use->original_import)){
        InterlockedIncrement64(&frame_import_failures);
        InterlockedExchange(&enabled,0);InterlockedExchange(&restart_required,1);
        snprintf(error_text,sizeof(error_text),"Render GPS import changed externally; restart required");
    }else InterlockedIncrement64(&frame_import_restores);
    return drawn;
}
