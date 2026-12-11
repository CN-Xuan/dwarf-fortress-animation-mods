/* Read-only views of the verified MSVC containers. Private trees are passed
 * only to const traversal functions; upstream never owns or frees our nodes.
 * No game buffers or upstream coverage containers are modified. */
#define DRAW_ALL_RVA 0x1b0c0
#define REDRAW_TILE_RVA 0x1c910
#define VIEWPORT_RENDER_BYTES 192
typedef struct DirtyNode {struct DirtyNode *left,*parent,*right;uint8_t color,nil;int16_t x,y;uint16_t padding;} DirtyNode;
typedef struct {DirtyNode *head;size_t count;} DirtySet;
typedef struct {DirtySet set;DirtyNode *storage;} OwnedDirtySet;
_Static_assert(sizeof(DirtyNode)==32 && offsetof(DirtyNode,x)==26 && offsetof(DirtyNode,y)==28,"Verified const MSVC set node ABI");
_Static_assert(sizeof(DirtySet)==16,"Verified const MSVC set object ABI");
typedef struct {int32_t x,y,w,h;} DirtyRect;
typedef void (*DrawAllFn)(void *,const void *,const void *);
typedef void (*RedrawTileFn)(void *,const void *,int,int,uint8_t);
typedef int (*FillRectFn)(void *,const DirtyRect *);
typedef int (*GetColorFn)(void *,uint8_t *,uint8_t *,uint8_t *,uint8_t *);
typedef int (*SetColorFn)(void *,uint8_t,uint8_t,uint8_t,uint8_t);
static DrawAllFn original_draw_all;
static RedrawTileFn original_redraw_tile;
static FillRectFn dirty_fill_rect;
static GetColorFn dirty_get_color;
static SetColorFn dirty_set_color;
static void *draw_all_address;
static volatile LONG64 expanded_redraw_frames,expanded_redraw_tiles,max_expanded_redraw_tiles;
static struct {FrameKey key;uint8_t *bits;size_t capacity;int valid;} previous_dirty;

static int dirty_read_set(const void *address,uint8_t *bits,int w,int h) {
    if(!readable(address,sizeof(DirtySet)))return 0;
    DirtySet set;memcpy(&set,address,sizeof(set));size_t n=(size_t)w*h;
    if(!set.head || set.count>n || !readable(set.head,sizeof(DirtyNode)) || !set.head->nil)return 0;
    DirtyNode *stack[64],*node=set.head->parent;size_t depth=0,seen=0;int last_x=-1,last_y=-1;
    while(node!=set.head || depth){
        while(node!=set.head){
            if(depth==64 || !readable(node,sizeof(*node)) || node->nil)return 0;
            stack[depth++]=node;node=node->left;
        }
        node=stack[--depth];int x=node->x,y=node->y;
        if(++seen>set.count || x<0 || y<0 || x>=w || y>=h || x<last_x || (x==last_x && y<=last_y))return 0;
        bits[(size_t)x*h+y]=1;last_x=x;last_y=y;node=node->right;
    }
    return seen==set.count;
}
static DirtyNode *dirty_build_nodes(DirtyNode *nodes,size_t lo,size_t hi,DirtyNode *parent,DirtyNode *head,int level,int red) {
    if(lo==hi)return head;
    size_t mid=lo+(hi-lo)/2;DirtyNode *node=&nodes[mid];node->parent=parent;node->color=level==red?0:1;
    node->left=dirty_build_nodes(nodes,lo,mid,node,head,level+1,red);
    node->right=dirty_build_nodes(nodes,mid+1,hi,node,head,level+1,red);return node;
}
static int dirty_build_set(OwnedDirtySet *out,const uint8_t *bits,int w,int h) {
    size_t n=(size_t)w*h,count=0;for(size_t i=0;i<n;++i)count+=bits[i]!=0;
    DirtyNode *nodes=calloc(count+1,sizeof(*nodes));if(!nodes)return 0;
    *out=(OwnedDirtySet){.set={nodes,count},.storage=nodes};nodes->color=nodes->nil=1;
    nodes->left=nodes->right=nodes->parent=nodes;
    size_t at=1;for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(bits[(size_t)x*h+y]){nodes[at].x=(int16_t)x;nodes[at++].y=(int16_t)y;}
    int red=0;for(int64_t m=(int64_t)count-1;m>=0;m=m/2-1)++red;
    if(count){nodes->left=nodes+1;nodes->right=nodes+count;nodes->parent=dirty_build_nodes(nodes+1,0,count,nodes,nodes,0,red);}
    return 1;
}
static void dirty_mark_draw(uint8_t *bits,int w,int h,const Draw *d,int ox,int oy,int tile) {
    if(!draw_transformed(d))return;
    const FRect rect=posed_rect(d);
    const FPoint pivot=posed_pivot(d);
    double a=d->angle*(3.14159265358979323846/180),cs=cos(a),sn=sin(a);
    double px=rect.x+pivot.x,py=rect.y+pivot.y,minx=1e30,miny=1e30,maxx=-1e30,maxy=-1e30;
    for(int i=0;i<4;++i){double x=rect.x+(i&1?rect.w:0)-px,y=rect.y+(i&2?rect.h:0)-py;
        double rx=px+x*cs-y*sn,ry=py+x*sn+y*cs;
        minx=fmin(minx,rx);maxx=fmax(maxx,rx);miny=fmin(miny,ry);maxy=fmax(maxy,ry);}
    if(d->strike_alpha){
        FPoint center=strike_center(d);
        double pad=d->rect.w*.55;
        minx=fmin(minx,center.x-pad);maxx=fmax(maxx,center.x+pad);
        miny=fmin(miny,center.y-pad);maxy=fmax(maxy,center.y+pad);
    }
    int x0=(int)floor((minx-ox-1)/tile),x1=(int)floor((maxx-ox+1)/tile);
    int y0=(int)floor((miny-oy-1)/tile),y1=(int)floor((maxy-oy+1)/tile);
    if(x0<0)x0=0;if(y0<0)y0=0;if(x1>=w)x1=w-1;if(y1>=h)y1=h-1;
    for(int x=x0;x<=x1;++x)for(int y=y0;y<=y1;++y)bits[(size_t)x*h+y]=1;
}
#ifdef DS_CLIP_DIAGNOSTIC
/* Experimental-build-only A/B control. No file or world-state writes. */
static volatile LONG owned_clip_fastpath=1;
#endif
static int dirty_inside(const void *viewport,int x,int y) {
    /* These exact headers have static storage in this pinned module. Their
     * address cannot retire with the game's producer buffers. This only avoids
     * querying their memory pages; scene/TTL/readiness checks stay at callers.
     * Every other pointer, including interiors of these headers, keeps the
     * original VirtualQuery guard. Never extend this to game-owned memory. */
    int owned=viewport==render_frame.viewport;
    if(!owned)for(int i=0;i<8;++i)if(viewport==lower_frames[i].viewport){owned=1;break;}
#ifdef DS_CLIP_DIAGNOSTIC
    owned=owned && __atomic_load_n(&owned_clip_fastpath,__ATOMIC_ACQUIRE);
#endif
    int32_t clip[4];if(!owned && !readable(viewport,28))return 0;memcpy(clip,(const uint8_t *)viewport+12,sizeof(clip));
    return x>=clip[0] && x<=clip[1] && y>=clip[2] && y<=clip[3];
}
typedef struct {Context context;PreparedStage stage;OwnedDirtySet sets[3];} LowerDraw;
static int prepare_lower_dirty(LowerDraw *draw,uint8_t *record,void *renderer,uint8_t *current,
                               int w,int h,int ox,int oy,int tile,Context *outside){
    void *vp;uintptr_t p[3];
    memcpy(&vp,record,8);memcpy(p,record+8,24);
    if(!p[0] || p[1]<=p[0] || p[2]<p[1] || (p[1]-p[0])%sizeof(Proxy) ||
       p[1]-p[0]>MAX_PROXIES*sizeof(Proxy))return 1;
    const Proxy *proxies=(const Proxy *)p[0];size_t count=(p[1]-p[0])/sizeof(Proxy);
    int prepared=begin_view_context(&draw->context,renderer,vp,proxies,count,1);
    current_context=outside;
    if(!prepared)return 1;
    int transformed=0;
    for(size_t i=0;i<count && !transformed;++i){const Draw *d=draw->context.draws+i;
        transformed=draw_transformed(d);}
    if(!transformed)return 1;
    size_t n=(size_t)w*h;uint8_t *bits=calloc(3,n);
    if(!bits)return 0;
    int ready=dirty_read_set(record+32,bits,w,h) && dirty_read_set(record+80,bits+n,w,h) &&
        dirty_read_set(record+96,bits+2*n,w,h);
    if(ready)for(size_t i=0;i<count;++i){const Draw *d=draw->context.draws+i;
        dirty_mark_draw(current,w,h,d,ox,oy,tile);dirty_mark_draw(bits,w,h,d,ox,oy,tile);
        if(proxies[i].layer<6)dirty_mark_draw(bits+(proxies[i].layer<3?1:2)*n,w,h,d,ox,oy,tile);
    }
    static const size_t offsets[]={32,80,96};
    for(size_t i=0;ready && i<3;++i){
        ready=dirty_build_set(draw->sets+i,bits+i*n,w,h);
        if(ready)memcpy(record+offsets[i],&draw->sets[i].set,sizeof(DirtySet));
    }
    if(ready)draw->stage=(PreparedStage){&draw->context,renderer,vp,proxies,count,NULL};
    free(bits);return ready;
}
static void draw_all_wrapper(void *renderer,const void *vector,const void *coverage) {
    if(!InterlockedCompareExchange(&enabled,0,0) || !current_frame_use || prepared_stage || !readable(vector,24)){
        original_draw_all(renderer,vector,coverage);return;
    }
    uintptr_t v[3];memcpy(v,vector,sizeof(v));size_t bytes=v[1]>=v[0]?v[1]-v[0]:SIZE_MAX;
    if(!v[0] || v[2]<v[1] || bytes%VIEWPORT_RENDER_BYTES || bytes>9*VIEWPORT_RENDER_BYTES || !readable((void *)v[0],bytes)){
        original_draw_all(renderer,vector,coverage);return;
    }
    int32_t w,h;memcpy(&w,render_frame.viewport+4,4);memcpy(&h,render_frame.viewport+8,4);
    if(w<1 || h<1 || w>512 || h>512 || (size_t)w*h>65536){original_draw_all(renderer,vector,coverage);return;}
    size_t n=(size_t)w*h,count=bytes/VIEWPORT_RENDER_BYTES,main_index=SIZE_MAX;
    _Alignas(8) uint8_t copies[9*VIEWPORT_RENDER_BYTES];memcpy(copies,(void *)v[0],bytes);
    for(size_t i=0;i<count;++i){void *vp;memcpy(&vp,copies+i*VIEWPORT_RENDER_BYTES,8);if(vp==render_frame.viewport){if(main_index!=SIZE_MAX){original_draw_all(renderer,vector,coverage);return;}main_index=i;}}
    if(main_index==SIZE_MAX){original_draw_all(renderer,vector,coverage);return;}
    uint8_t *main=copies+main_index*VIEWPORT_RENDER_BYTES;uintptr_t p[3];memcpy(p,main+8,24);
    size_t proxy_bytes=p[1]>=p[0]?p[1]-p[0]:SIZE_MAX;
    if((proxy_bytes && !p[0]) || p[2]<p[1] || proxy_bytes%sizeof(Proxy) || proxy_bytes>MAX_PROXIES*sizeof(Proxy)){
        original_draw_all(renderer,vector,coverage);return;
    }
    Context context={0};Context *outside=current_context;
    int prepared=proxy_bytes?begin_context(&context,renderer,render_frame.viewport,(const Proxy *)p[0],proxy_bytes/sizeof(Proxy)):
        previous_dirty.valid && previous_dirty.capacity>=(size_t)w*h && !memcmp(&previous_dirty.key,&render_frame.key,sizeof(FrameKey));
    current_context=outside;
    if(!prepared && !current_frame_use->lower_mask){original_draw_all(renderer,vector,coverage);return;}
    uint8_t *work=calloc(6,n);OwnedDirtySet owned[4]={0};void *sdl;int ox,oy,tile;
    LowerDraw lower[9]={0};int lower_prepared=0;
    int ready=work && renderer_info(renderer,&sdl,&ox,&oy,&tile);
    uint8_t *original=work,*current=work?work+n:NULL,*main_bits=work?work+2*n:NULL,*upper_bits=work?work+3*n:NULL,*all=work?work+4*n:NULL,*main_all=work?work+5*n:NULL;
    if(ready)ready=dirty_read_set(coverage,original,w,h) && dirty_read_set(main+32,main_all,w,h) && dirty_read_set(main+80,main_bits,w,h) && dirty_read_set(main+96,upper_bits,w,h);
    if(ready){
        const Proxy *proxies=(const Proxy *)p[0];
        for(size_t i=0;i<context.count;++i){dirty_mark_draw(current,w,h,&context.draws[i],ox,oy,tile);
            if(proxies[i].layer<3)dirty_mark_draw(main_bits,w,h,&context.draws[i],ox,oy,tile);
            int upper=context.draws[i].swing_center || (proxies[i].layer>=3 && proxies[i].layer<6);
            if(upper)
                dirty_mark_draw(upper_bits,w,h,&context.draws[i],ox,oy,tile);}
        for(size_t i=0;i<n;++i)main_all[i]|=current[i];
        if(current_frame_use->lower_mask)for(size_t i=0;ready && i<count;++i){
            if(i==main_index)continue;
            ready=prepare_lower_dirty(lower+i,copies+i*VIEWPORT_RENDER_BYTES,renderer,current,w,h,ox,oy,tile,outside);
            lower_prepared|=lower[i].stage.context!=NULL;
        }
        int previous=previous_dirty.valid && previous_dirty.capacity>=n && !memcmp(&previous_dirty.key,&render_frame.key,sizeof(FrameKey));
        size_t extra=0;for(size_t i=0;i<n;++i){all[i]=original[i] || current[i] || (previous && previous_dirty.bits[i]);extra+=all[i] && !original[i];}
        int commit=0;
        if(ready && (extra || lower_prepared)){
            ready=dirty_build_set(&owned[0],all,w,h) && dirty_build_set(&owned[1],main_all,w,h) && dirty_build_set(&owned[2],main_bits,w,h) && dirty_build_set(&owned[3],upper_bits,w,h);
            if(ready){
                memcpy(main+32,&owned[1].set,16);memcpy(main+80,&owned[2].set,16);memcpy(main+96,&owned[3].set,16);
                uint8_t red=0,green=0,blue=0,alpha=255;
                dirty_get_color(sdl,&red,&green,&blue,&alpha);dirty_set_color(sdl,0,0,0,255);
                for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(all[(size_t)x*h+y] && !original[(size_t)x*h+y] && dirty_inside(render_frame.viewport,x,y)){
                    DirtyRect rect={ox+x*tile,oy+y*tile,tile,tile};dirty_fill_rect(sdl,&rect);}
                dirty_set_color(sdl,red,green,blue,alpha);
                for(int x=0;x<w;++x)for(int y=0;y<h;++y)if(all[(size_t)x*h+y] && !original[(size_t)x*h+y]){
                    for(size_t i=0;i<count;++i){void *vp;memcpy(&vp,copies+i*VIEWPORT_RENDER_BYTES,8);
                        if(dirty_inside(vp,x,y)){original_redraw_tile(renderer,copies+i*VIEWPORT_RENDER_BYTES,x,y,1);break;}}}
                uintptr_t private_vector[3]={(uintptr_t)copies,(uintptr_t)copies+bytes,(uintptr_t)copies+bytes};
                PreparedStage *prior_stage=prepared_stage;
                PreparedStage stage={&context,renderer,render_frame.viewport,(const Proxy *)p[0],proxy_bytes/sizeof(Proxy),prior_stage};
                if(context.count)prepared_stage=&stage;
                for(size_t i=0;i<count;++i)if(lower[i].stage.context){
                    lower[i].stage.previous=prepared_stage;prepared_stage=&lower[i].stage;
                }
                original_draw_all(renderer,private_vector,&owned[0].set);prepared_stage=prior_stage;
                if(extra){InterlockedIncrement64(&expanded_redraw_frames);InterlockedAdd64(&expanded_redraw_tiles,(LONG64)extra);record_max_ms(&max_expanded_redraw_tiles,extra);}
                commit=1;
            }
        }else if(ready){ready=0;commit=1;}
        if(commit){
            if(previous_dirty.capacity<n){uint8_t *next=realloc(previous_dirty.bits,n);if(next){previous_dirty.bits=next;previous_dirty.capacity=n;}else previous_dirty.valid=0;}
            if(previous_dirty.capacity>=n){memcpy(previous_dirty.bits,current,n);previous_dirty.key=render_frame.key;previous_dirty.valid=1;}
        }
    }
    for(size_t i=0;i<count;++i){
        for(size_t j=0;j<3;++j)free(lower[i].sets[j].storage);
        free_draws(&lower[i].context);
    }
    for(int i=0;i<4;++i)free(owned[i].storage);
    free(work);free_draws(&context);current_context=outside;
    if(!ready)original_draw_all(renderer,vector,coverage);
}
