/* Terrain under transparent ramp/opening art belongs to the complete scene.
 * Never combine the owned main viewport with retired live lower buffers. */
typedef struct {
    FrameKey key;uint64_t timestamp;int valid;size_t capacity,scratch_capacity;
    uint8_t *storage,*scratch;
    const void *source;
    _Alignas(8) uint8_t viewport[VIEWPORT_BYTES];
} LowerFrame;
static LowerFrame lower_frames[8];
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
