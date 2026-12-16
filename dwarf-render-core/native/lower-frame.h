/* Terrain under transparent ramp/opening art belongs to the complete scene.
 * Never combine the owned main viewport with retired live lower buffers. */
typedef struct {
    FrameKey key;uint64_t timestamp;int valid;size_t capacity,scratch_capacity;
    uint8_t *storage,*scratch;
    const void *source;
    _Alignas(8) uint8_t viewport[VIEWPORT_BYTES];
} LowerFrame;
static LowerFrame lower_frames[8];
/* Prove coverage from this pass only. The main plane can be entirely
 * transparent above outdoor terrain. Never use a cached floor to authorize
 * that case, and never clear over a hole in the captured background. */
static unsigned lower_cover_mask(unsigned fresh,int w,int h){
    int32_t clip[4];memcpy(clip,render_frame.viewport+12,sizeof(clip));
    if(clip[0]<0 || clip[1]>=w || clip[2]<0 || clip[3]>=h || clip[0]>clip[1] || clip[2]>clip[3])return 0;
    const int32_t *bg[8]={0};
    unsigned mask=0;
    for(int i=0;i<8;++i)if(fresh&(1u<<i)){
        const uint8_t *v=lower_frames[i].viewport;
        if(memcmp(v+4,render_frame.viewport+4,24))continue;
        memcpy(&bg[i],v+0x28,sizeof(bg[i]));
        if(bg[i])mask|=1u<<i;
    }
    for(int x=clip[0];x<=clip[1];++x)for(int y=clip[2];y<=clip[3];++y){
        size_t tile=(size_t)x*h+y;unsigned left=mask;
        while(left && !bg[__builtin_ctz(left)][tile])left&=left-1;
        if(!left)return 0;
    }
    return mask;
}
static int lower_background_matches(const void *source,const LowerFrame *f){
    int32_t w,h;const void *live,*owned;
    memcpy(&w,f->viewport+4,4);memcpy(&h,f->viewport+8,4);
    memcpy(&live,(const uint8_t *)source+0x28,8);memcpy(&owned,f->viewport+0x28,8);
    size_t bytes=(size_t)w*h*4;
    return owned && readable(live,bytes) && !memcmp(live,owned,bytes);
}
/* The caller already validated the live viewport header and active bit. */
static int lower_visual_matches(const void *source,const LowerFrame *f){
    if(memcmp((const uint8_t *)source+4,f->viewport+4,24))return 0;
    int32_t w,h;void *owned[FRAME_ARRAYS];
    memcpy(&w,f->viewport+4,4);memcpy(&h,f->viewport+8,4);
    memcpy(owned,f->viewport+0x28,sizeof(owned));
    return visual_layers_match(source,owned,(size_t)w*h);
}
static volatile LONG64 lower_frame_captures,lower_frame_reuses,stack_cleanup_tiles;
static int lower_frame_valid(const LowerFrame *f,const FrameKey *key,uint64_t now){
    return f->valid && now>=f->timestamp && now-f->timestamp<=FRAME_TTL_MS && !memcmp(&f->key,key,sizeof(*key));
}
static int capture_lower_frame(LowerFrame *f,const void *source,const FrameKey *key){
    if(!readable(source,VIEWPORT_BYTES) || !(*(const uint8_t *)source&1) ||
        memcmp((const uint8_t *)source+4,render_frame.viewport+4,8) || background_state(source)!=1)return 0;
    uint8_t header[VIEWPORT_BYTES];void *arrays[FRAME_ARRAYS],*owned[FRAME_ARRAYS];
    memcpy(header,source,sizeof(header));memcpy(arrays,header+0x28,sizeof(arrays));
    int32_t w,h;memcpy(&w,header+4,4);memcpy(&h,header+8,4);
    size_t n=(size_t)w*h,bytes=0;
    for(int i=0;i<FRAME_ARRAYS;++i){size_t part=n*frame_array_width(i);if(arrays[i]){if(!readable(arrays[i],part))return 0;bytes+=part;}}
    int initialized=f->scratch_capacity>=bytes;
    if(f->scratch_capacity<bytes){uint8_t *next=realloc(f->scratch,bytes);if(!next)return 0;f->scratch=next;f->scratch_capacity=bytes;}
    size_t at=0;
    for(int i=0;i<FRAME_ARRAYS;++i){size_t part=n*frame_array_width(i);owned[i]=arrays[i]?f->scratch+at:NULL;if(arrays[i]){copy_frame_array(owned[i],arrays[i],part,initialized);at+=part;}}
    if(background_state(source)!=1 || memcmp((const uint8_t *)source+4,header+4,24) ||
        memcmp((const uint8_t *)source+0x28,arrays,sizeof(arrays)))return 0;
    uint8_t *old=f->storage;size_t old_capacity=f->capacity;
    f->storage=f->scratch;f->capacity=f->scratch_capacity;f->scratch=old;f->scratch_capacity=old_capacity;
    memcpy(f->viewport,header,sizeof(header));memcpy(f->viewport+0x28,owned,sizeof(owned));
    f->key=*key;f->timestamp=GetTickCount64();f->valid=1;
    InterlockedIncrement64(&lower_frame_captures);return 1;
}
static unsigned prepare_lower_frames(const uint8_t *gps,const void *main,const FrameKey *key,int captured){
    uint64_t now=GetTickCount64();
    unsigned fresh_mask=0;
    for(int i=0;i<8;++i){
        void *source;memcpy(&source,gps+0x20+i*8,8);
        LowerFrame *f=lower_frames+i;
        if(source && source==main){
            f->valid=0;
            void *owned=render_frame.viewport;memcpy(render_frame.gps+0x20+i*8,&owned,8);continue;
        }
        if(!readable(source,VIEWPORT_BYTES) || !(*(const uint8_t *)source&1)){
            f->valid=0;f->source=NULL;continue;
        }
        if(!lower_frame_valid(f,key,now))f->valid=0;
        int fresh=captured && capture_lower_frame(f,source,key);
        if(fresh)fresh_mask|=1u<<i;
        if(!fresh && f->source!=source)f->valid=0;
        now=GetTickCount64();
        if(lower_frame_valid(f,key,now)){
            f->source=source;
            void *owned=f->viewport;memcpy(render_frame.gps+0x20+i*8,&owned,8);
            if(!fresh)InterlockedIncrement64(&lower_frame_reuses);
        }
    }
    return fresh_mask;
}
