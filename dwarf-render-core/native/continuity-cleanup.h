/* Producer transitions can draw a new vanilla target outside the cached
 * animation's coverage. Keep the coherent scene, but repaint both the live
 * citizen footprints and the last transition's footprints before interpolation.
 * Only owned viewport data is passed to the renderer; game arrays stay intact. */
static struct {FrameKey key;uint8_t *bits;size_t capacity;int valid;} transition_dirty;
static volatile LONG64 continuity_cleanup_frames,continuity_cleanup_tiles;
typedef void (*ViewportTileFn)(void *,void *,int,int);
typedef struct {void *viewport;int owned,ready;int32_t clip[4];} CleanupLower;
static void prepare_cleanup_lower(CleanupLower *out,int index){
    memset(out,0,sizeof(*out));memcpy(&out->viewport,render_frame.gps+0x20+index*8,8);
    if(!out->viewport || out->viewport==render_frame.viewport)return;
#ifndef DS_CLEANUP_PER_TILE_CHECK
    /* Only plugin-owned snapshots are stable for the entire synchronous pass.
     * Retiring live producer viewports retain the original per-tile checks. */
    LowerFrame *f=lower_frames+index;
    out->owned=out->viewport==f->viewport && lower_frame_valid(f,&render_frame.key,GetTickCount64());
    if(out->owned){
        out->ready=original_readable && original_readable(out->viewport);
        memcpy(out->clip,f->viewport+12,sizeof(out->clip));
    }
#endif
}
static int cleanup_lower_inside(const CleanupLower *lower,int x,int y){
    if(!lower->viewport || lower->viewport==render_frame.viewport)return 0;
    if(lower->owned)return lower->ready && x>=lower->clip[0] && x<=lower->clip[1] && y>=lower->clip[2] && y<=lower->clip[3];
    return readable(lower->viewport,VIEWPORT_BYTES) && original_readable && original_readable(lower->viewport) && dirty_inside(lower->viewport,x,y);
}
static void footprint_mark(uint8_t *bits,int w,int h,int x,int y){
    for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy){int xx=x+dx,yy=y+dy;
        if(xx>=0 && yy>=0 && xx<w && yy<h)bits[(size_t)xx*h+yy]=1;
    }
}
static int cleanup_render_footprints(void *renderer,FrameUse *use){
#ifdef DS_DISABLE_CONTINUITY_CLEANUP
    (void)renderer;(void)use;return 1;
#else
    int previous=transition_dirty.valid && !memcmp(&transition_dirty.key,&render_frame.key,sizeof(FrameKey));
    if(!use->foreground_transition && !previous)return 1;
    int32_t w,h;memcpy(&w,render_frame.viewport+4,4);memcpy(&h,render_frame.viewport+8,4);
    if(w<1 || h<1 || w>512 || h>512 || (size_t)w*h>65536)return 0;
    size_t n=(size_t)w*h;uint8_t *bits=calloc(2,n);if(!bits)return 0;
    void *sdl;int ox,oy,tile;void **vt=NULL;ViewportTileFn redraw=NULL;
    if(readable(renderer,8))memcpy(&vt,renderer,8);
    if(readable(vt,0x28))memcpy(&redraw,(uint8_t *)vt+0x20,8);
    int ready=renderer_info(renderer,&sdl,&ox,&oy,&tile) && executable((void *)redraw) &&
        dirty_fill_rect && dirty_get_color && dirty_set_color;
    if(ready && use->foreground_transition){
        uint64_t now=GetTickCount64();
        AcquireSRWLockShared(&snapshot_lock);
        const Snapshot *s=snapshot_data;
        ready=s && viewport_matches(s,render_frame.viewport) && now>=s->timestamp && now-s->timestamp<=SNAPSHOT_TTL_MS;
        /* Nonstanding dwarves and pets are absent from the lean snapshot, but
         * their newly drawn vanilla targets need the same footprint cleanup. */
        const Snapshot *actors=actor_data;
        if(actors && viewport_matches(actors,render_frame.viewport) && now>=actors->timestamp && now-actors->timestamp<=SNAPSHOT_TTL_MS)s=actors;
        if(ready)for(size_t i=0;i<s->count;++i)footprint_mark(bits,w,h,s->units[i].x,s->units[i].y);
        ReleaseSRWLockShared(&snapshot_lock);
        const int32_t *center=render_frame.arrays[13];
        if(center)for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(center[(size_t)x*h+y])footprint_mark(bits,w,h,x,y);
        if(previous_dirty.valid && previous_dirty.capacity>=n && !memcmp(&previous_dirty.key,&render_frame.key,sizeof(FrameKey)))
            for(size_t i=0;i<n;++i)bits[i]|=previous_dirty.bits[i];
    }
    if(ready){
        memcpy(bits+n,bits,n);
        if(previous && transition_dirty.capacity>=n)for(size_t i=0;i<n;++i)bits[i]|=transition_dirty.bits[i];
        if(transition_dirty.capacity<n){uint8_t *next=realloc(transition_dirty.bits,n);if(next){transition_dirty.bits=next;transition_dirty.capacity=n;}else ready=0;}
        uint8_t red=0,green=0,blue=0,alpha=255;
        ready=ready && dirty_get_color(sdl,&red,&green,&blue,&alpha)==0 && dirty_set_color(sdl,0,0,0,255)==0;
        size_t count=0,lower_count=0;const int32_t *background=render_frame.arrays[0];
        if(ready){
            CleanupLower lowers[8];for(int i=0;i<8;++i)prepare_cleanup_lower(lowers+i,i);
            /* Nonzero background is not opacity: ramp art can cover only part
             * of a tile. Rebuild every lower level before the main overlay. */
            for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(bits[(size_t)x*h+y] && background && background[(size_t)x*h+y] && dirty_inside(render_frame.viewport,x,y)){
                DirtyRect rect={ox+x*tile,oy+y*tile,tile,tile};dirty_fill_rect(sdl,&rect);
                for(int i=7;i>=0;--i){
                    if(cleanup_lower_inside(lowers+i,x,y)){
                        redraw(renderer,lowers[i].viewport,x,y);++lower_count;
                    }
                }
                redraw(renderer,render_frame.viewport,x,y);++count;
            }
            dirty_set_color(sdl,red,green,blue,alpha);
            InterlockedAdd64(&stack_cleanup_tiles,(LONG64)lower_count);
            InterlockedIncrement64(&continuity_cleanup_frames);InterlockedAdd64(&continuity_cleanup_tiles,(LONG64)count);
            if(ready){memcpy(transition_dirty.bits,bits+n,n);transition_dirty.key=render_frame.key;transition_dirty.valid=use->foreground_transition;}
        }
    }
    free(bits);return ready;
#endif
}
