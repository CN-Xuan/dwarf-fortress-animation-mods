/* SDL textures are owned by the render thread. Lua can stage pixels but does
 * not create, update or free a texture while SDL is using it. */
#if DRC_ACTIONS /* profile */
enum { SWING_CACHE_LIMIT=8, WALK_CACHE_LIMIT=24, SWING_FRAME_COUNT=24, SWING_W=96, SWING_H=80,
       SWING_ATLAS_W=SWING_FRAME_COUNT*SWING_W, SWING_ATLAS_H=SWING_H*8, WALK_ATLAS_H=72 };
#else /* DRC_ACTIONS */
enum { SWING_CACHE_LIMIT=8, SWING_FRAME_COUNT=24, SWING_W=96, SWING_H=80,
       SWING_ATLAS_W=SWING_FRAME_COUNT*SWING_W, SWING_ATLAS_H=8*SWING_H, LEGACY_SWING_H=64 };
#endif /* DRC_ACTIONS */
typedef void *(*SwingCreateFn)(void *,uint32_t,int,int,int);
typedef int (*SwingUploadFn)(void *,const void *,const void *,int);
typedef int (*SwingBlendFn)(void *,int);
typedef void (*SwingDestroyFn)(void *);
static SwingCreateFn swing_create;
static SwingUploadFn swing_upload;
static SwingBlendFn swing_blend;
static SwingDestroyFn swing_destroy;
static volatile LONG64 swing_clipped_draws;
#if DRC_ACTIONS /* profile */
static volatile LONG64 swing_draws,swing_last_id,swing_last_frame,swing_last_direction;
static volatile LONG64 swing_last_mirror,swing_turn_draws;
#else /* DRC_ACTIONS */
static volatile LONG64 swing_draws,swing_last_id,swing_last_frame;
static volatile LONG64 swing_last_direction,swing_last_mirror,swing_turn_draws;
#endif /* DRC_ACTIONS */
static SRWLOCK swing_lock=SRWLOCK_INIT;
static uint64_t swing_serial;
typedef struct {
    int32_t id,texpos;
    uint64_t serial,uploaded;
    uint8_t *pixels;
    void *texture,*renderer;
    SwingRect bounds;
    uint16_t coverage[8][SWING_FRAME_COUNT];
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
    int banks;
#endif /* DRC_ACTIONS */
} SwingAtlas;
enum { SWING_TILE=32, SWING_GRID=3, SWING_HOME=1<<(SWING_GRID+1) };

static uint16_t mirror_swing_coverage(uint16_t tiles) {
    return ((tiles&0x049)<<2) | (tiles&0x092) | ((tiles&0x124)>>2);
}
static SwingAtlas swing_cache[SWING_CACHE_LIMIT];
#if DRC_ACTIONS /* profile */
static SwingAtlas walk_cache[WALK_CACHE_LIMIT];
static volatile LONG64 walk_draws,walk_last_id,walk_last_frame,walk_last_mirror;
static volatile LONG64 walk_mesh_draws,walk_atlas_draws;
static volatile LONG64 walk_last_x,walk_last_y,walk_last_tile;
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */

#if DRC_ACTIONS /* profile */
static int stage_atlas(SwingAtlas *cache,int height,int32_t id,int32_t texpos,const char *file,size_t size) {
#else /* DRC_ACTIONS */
static int stage_swing_atlas(int32_t id,int32_t texpos,const char *file,size_t size,int32_t victim) {
    int height=size==18+(size_t)SWING_ATLAS_W*LEGACY_SWING_H*4 ? LEGACY_SWING_H:SWING_ATLAS_H;
    int frame_height=height==LEGACY_SWING_H?LEGACY_SWING_H:SWING_H,banks=height/frame_height;
#endif /* DRC_ACTIONS */
    const uint8_t header[18]={0,0,2,0,0,0,0,0,0,0,0,0,0,9,(uint8_t)height,(uint8_t)(height>>8),32,0x28};
#if DRC_ACTIONS /* profile */
    size_t bytes=(size_t)SWING_ATLAS_W*height*4;
    if (!file || size!=sizeof(header)+bytes || memcmp(file,header,sizeof(header))) return 0;
#else /* DRC_ACTIONS */
    if (!file || size!=sizeof(header)+(size_t)SWING_ATLAS_W*height*4 || memcmp(file,header,sizeof(header))) return 0;
#endif /* DRC_ACTIONS */
    const uint8_t *source=(const uint8_t *)file+sizeof(header);
#if DRC_ACTIONS /* profile */
    int frame_height=cache==swing_cache?SWING_H:WALK_ATLAS_H;
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
    uint16_t coverage[8][SWING_FRAME_COUNT]={0};
    int left=SWING_W,top=frame_height,right=-1,bottom=-1;
    for(int y=0;y<height;++y) for(int x=0;x<SWING_ATLAS_W;++x) {
        if(!source[(y*SWING_ATLAS_W+x)*4+3]) continue;
        int px=x%SWING_W,py=y%frame_height;
#if DRC_ACTIONS
        if(cache==swing_cache)
#endif
            coverage[y/frame_height][x/SWING_W]|=1<<((py/SWING_TILE)*SWING_GRID+px/SWING_TILE);
        if(px<left) left=px;
        if(px>right) right=px;
        if(py<top) top=py;
        if(py>bottom) bottom=py;
    }
    if(right<left) return 0;
    SwingRect bounds={left,top,right-left+1,bottom-top+1};
#if DRC_ACTIONS /* profile */
    int packed_width=SWING_FRAME_COUNT*bounds.w,banks=height/frame_height;
    uint8_t *pixels=malloc((size_t)packed_width*bounds.h*banks*4);
    if(!pixels)return 0;
    for(int bank=0;bank<banks;++bank)for(int y=0;y<bounds.h;++y)for(int f=0;f<SWING_FRAME_COUNT;++f) {
#else /* DRC_ACTIONS */
    int width=SWING_FRAME_COUNT*bounds.w;
    uint8_t *pixels=malloc((size_t)width*bounds.h*banks*4);
    if (!pixels) return 0;
    for(int bank=0;bank<banks;++bank) for(int y=0;y<bounds.h;++y) for(int f=0;f<SWING_FRAME_COUNT;++f) {
#endif /* DRC_ACTIONS */
        size_t from=(size_t)(bank*frame_height+bounds.y+y)*SWING_ATLAS_W+f*SWING_W+bounds.x;
#if DRC_ACTIONS /* profile */
        size_t to=(size_t)(bank*bounds.h+y)*packed_width+f*bounds.w;
#else /* DRC_ACTIONS */
        size_t to=(size_t)(bank*bounds.h+y)*width+f*bounds.w;
#endif /* DRC_ACTIONS */
        memcpy(pixels+to*4,source+from*4,(size_t)bounds.w*4);
    }
    AcquireSRWLockExclusive(&swing_lock);
#if DRC_ACTIONS /* profile */
    SwingAtlas *entry=cache;
    size_t limit=cache==walk_cache ? WALK_CACHE_LIMIT:SWING_CACHE_LIMIT;
    for (size_t i=0;i<limit;++i) {
        SwingAtlas *candidate=cache+i;
#else /* DRC_ACTIONS */
    SwingAtlas *entry=NULL,*oldest=swing_cache,*replaced=NULL;
    for (size_t i=0;i<SWING_CACHE_LIMIT;++i) {
        SwingAtlas *candidate=swing_cache+i;
#endif /* DRC_ACTIONS */
        if (candidate->serial && candidate->id==id) { entry=candidate;break; }
#if DRC_ACTIONS /* profile */
        if (candidate->serial<entry->serial) entry=candidate;
#else /* DRC_ACTIONS */
        if (candidate->serial && candidate->id==victim) replaced=candidate;
        if (candidate->serial<oldest->serial) oldest=candidate;
#endif /* DRC_ACTIONS */
    }
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
    if(!entry)entry=victim<0?oldest:replaced;
    if(!entry){ReleaseSRWLockExclusive(&swing_lock);free(pixels);return 0;}
#endif /* DRC_ACTIONS */
    free(entry->pixels);
    entry->id=id;entry->texpos=texpos;entry->serial=++swing_serial;entry->pixels=pixels;
    memcpy(entry->coverage,coverage,sizeof(coverage));
#if DRC_ACTIONS /* profile */
    entry->bounds=bounds;
#else /* DRC_ACTIONS */
    entry->bounds=bounds;entry->banks=banks;
#endif /* DRC_ACTIONS */
    ReleaseSRWLockExclusive(&swing_lock);
    return 1;
}

static int swing_bank(int direction,int mirrored) {
    if(direction==2)return 2;
    if(direction==-2)return 3;
    if(abs(direction)==3)return 4+((direction<0)!=mirrored);
    if(abs(direction)==4)return 6+((direction<0)!=mirrored);
    return (direction<0)!=mirrored;
}

#if DRC_ACTIONS /* profile */
static void *get_atlas_texture(SwingAtlas *cache,int height,void *renderer,int32_t id,int32_t texpos,SwingRect *bounds,
                              int bank,int frame,uint16_t *coverage) {
#else /* DRC_ACTIONS */
static void *get_swing_texture(void *renderer,int32_t id,int32_t texpos,int targeted,SwingRect *bounds,
                              int bank,int frame,uint16_t *coverage) {
#endif /* DRC_ACTIONS */
    if (!renderer || !swing_create) return NULL;
    void *texture=NULL;
    AcquireSRWLockExclusive(&swing_lock);
#if DRC_ACTIONS /* profile */
    size_t limit=cache==walk_cache ? WALK_CACHE_LIMIT:SWING_CACHE_LIMIT;
    for (size_t i=0;i<limit;++i) {
        SwingAtlas *entry=cache+i;
        if (!entry->serial || entry->id!=id || entry->texpos!=texpos) continue;
#else /* DRC_ACTIONS */
    for (size_t i=0;i<SWING_CACHE_LIMIT;++i) {
        SwingAtlas *entry=swing_cache+i;
        if (!entry->serial || entry->id!=id || entry->texpos!=texpos || (entry->banks==8)!=targeted) continue;
#endif /* DRC_ACTIONS */
        if (entry->renderer!=renderer || entry->uploaded!=entry->serial) {
            if (entry->renderer==renderer && entry->texture) swing_destroy(entry->texture);
            entry->texture=NULL;entry->renderer=renderer;entry->uploaded=entry->serial;
            if (entry->pixels) {
                /* The TGA contains top-down BGRA bytes, ARGB8888 on Windows. */
#if DRC_ACTIONS /* profile */
                int packed_width=SWING_FRAME_COUNT*entry->bounds.w;
                int frame_height=cache==swing_cache?SWING_H:WALK_ATLAS_H;
                void *next=swing_create(renderer,UINT32_C(0x16362004),0,packed_width,entry->bounds.h*(height/frame_height));
                if (next && !swing_blend(next,1) && !swing_upload(next,NULL,entry->pixels,packed_width*4))
#else /* DRC_ACTIONS */
                int width=SWING_FRAME_COUNT*entry->bounds.w;
                void *next=swing_create(renderer,UINT32_C(0x16362004),0,width,entry->bounds.h*entry->banks);
                if (next && !swing_blend(next,1) && !swing_upload(next,NULL,entry->pixels,width*4))
#endif /* DRC_ACTIONS */
                    entry->texture=next;
                else if (next) swing_destroy(next);
            }
        }
        texture=entry->texture;
        *bounds=entry->bounds;
        if(coverage)*coverage=entry->coverage[bank][frame];
        break;
    }
    ReleaseSRWLockExclusive(&swing_lock);
    return texture;
}

#if DRC_ACTIONS /* profile */
static void clear_atlases(void) {
#else /* DRC_ACTIONS */
static void clear_swing_atlases(void) {
#endif /* DRC_ACTIONS */
    AcquireSRWLockExclusive(&swing_lock);
    for (size_t i=0;i<SWING_CACHE_LIMIT;++i) {
        free(swing_cache[i].pixels);
        swing_cache[i].pixels=NULL;
        swing_cache[i].serial=0;
    }
#if DRC_ACTIONS /* profile */
    for (size_t i=0;i<WALK_CACHE_LIMIT;++i) {
        free(walk_cache[i].pixels);
        walk_cache[i].pixels=NULL;
        walk_cache[i].serial=0;
    }
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
    /* Handles remain bounded and are reused on the render thread. */
    ReleaseSRWLockExclusive(&swing_lock);
}
