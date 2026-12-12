/* Each strike uses one geometry submission above the verified actor draw.
 * The local axes follow the target direction in screen coordinates. */
typedef int (*GetDrawBlendFn)(void *,int *);
typedef int (*SetDrawBlendFn)(void *,int);
static GetDrawBlendFn get_draw_blend;
static SetDrawBlendFn set_draw_blend;
static volatile LONG64 strike_fx_draws,strike_fx_last_id;
static volatile LONG64 thrust_fx_draws,thrust_fx_last_id;
static volatile LONG64 strike_kind_draws[STRIKE_COUNT],strike_kind_last_id[STRIKE_COUNT];

static int strike_effects_available(void) {
    return render_texture_geometry && get_draw_blend && set_draw_blend;
}

static FPoint strike_axis(int direction) {
    float side=direction<0?-1.0f:1.0f;
    switch(abs(direction)){
    case 1:return (FPoint){side,0};
    case 2:return (FPoint){0,side};
    case 3:return (FPoint){side*.7071f,.7071f};
    default:return (FPoint){side*.7071f,-.7071f};
    }
}

static FPoint strike_center(const Draw *draw) {
    FPoint axis=strike_axis(draw->strike_direction);
    const float reach=draw->strike_kind==STRIKE_THRUST ? .42f+.24f*draw->strike_travel/1000.0f : .53f;
    return (FPoint){draw->rect.x+(.50f+axis.x*reach)*draw->rect.w,
                    draw->rect.y+(.48f+axis.y*reach)*draw->rect.h};
}

static TextureVertex strike_vertex(const Draw *draw,FPoint center,FPoint axis,
                                   FPoint point,VertexColor color) {
    return (TextureVertex){
        {center.x+(point.x*axis.x-point.y*axis.y)*draw->rect.w,
         center.y+(point.x*axis.y+point.y*axis.x)*draw->rect.h},
        color,{0,0}};
}

static void sweep_mesh(const Draw *draw,TextureVertex *vertices,int lash) {
    const FPoint center=strike_center(draw),axis=strike_axis(draw->strike_direction);
    const uint8_t corners[]={0,1,2,1,3,2};
    /* Paired inner and outer edges make a tapered crescent or a fine whip curve. */
    for(int i=0;i<8;++i){
        for(int j=0;j<6;++j){
            int edge=corners[j];
            float t=(i+edge/2)/8.0f;
            float v=(t-.5f)*(lash?.95f:.86f);
            float u=lash ? .32f-.80f*t+.19f*sinf(t*6.2832f) : .32f-2.65f*v*v;
            float width=sinf(t*3.14159f)*(lash?.041f:.119f);
            int alpha=draw->strike_alpha*(edge%2 ? .30f : .13f+.87f*sinf(t*3.14159f));
            VertexColor color=lash ? (VertexColor){198,217,255,(uint8_t)alpha} :
                                  (VertexColor){228,248,255,(uint8_t)alpha};
            vertices[i*6+j]=strike_vertex(draw,center,axis,
                (FPoint){u-(edge%2)*width,v},color);
        }
    }
}

static void impact_mesh(const Draw *draw,TextureVertex *vertices) {
    static const FPoint axes[]={{1,0},{-.82f,.57f},{-.82f,-.57f},{.22f,1},{.22f,-1}};
    const FPoint center=strike_center(draw),axis=strike_axis(draw->strike_direction);
    float spread=1.0f-draw->strike_alpha/255.0f;
    for(int i=0;i<5;++i){
        FPoint ray=axes[i];
        const float inner_radius=.035f+.10f*spread, outer_radius=(i==0?.34f:.26f)+.12f*spread;
        const FPoint points[]={{ray.x*inner_radius-ray.y*.05f,ray.y*inner_radius+ray.x*.05f},
            {ray.x*inner_radius+ray.y*.05f,ray.y*inner_radius-ray.x*.05f},{ray.x*outer_radius,ray.y*outer_radius}};
        for(int j=0;j<3;++j){
            VertexColor color=j==2 ? (VertexColor){208,140,81,0} :
                                  (VertexColor){255,218,156,(uint8_t)draw->strike_alpha};
            vertices[i*3+j]=strike_vertex(draw,center,axis,points[j],color);
        }
    }
}

static void thrust_mesh(const Draw *draw,TextureVertex *vertices) {
    const FPoint axis=strike_axis(draw->strike_direction);
    const FPoint center=strike_center(draw);
    const float travel=draw->strike_travel/1000.0f;
    const float tail=-.23f-.14f*travel;
    const float tip=.31f+.15f*travel;
    /* A bright leading point, a warm trail, and two shorter wake strokes. */
    const FPoint shapes[][4]={
        {{tail,0},{.06f,-.080f},{.06f,.080f},{tip,0}},
        {{tail*.73f,0},{.17f,-.029f},{.17f,.029f},{tip,0}},
        {{tail,-.13f},{-.05f,-.107f},{-.07f,-.087f},{.12f,-.074f}},
        {{tail*.85f,.12f},{-.10f,.083f},{-.11f,.101f},{.07f,.066f}},
    };
    const uint8_t colors[][3]={{255,179,84},{255,251,232},{255,207,131},{255,221,164}};
    const uint8_t opacity[][4]={{0,132,132,20},{0,255,255,204},{0,178,178,0},{0,142,142,0}};
    const uint8_t indices[]={0,1,2,1,3,2};
    for(int layer=0;layer<4;++layer){
        for(int j=0;j<6;++j){
            const int i=indices[j];
            const float u=shapes[layer][i].x,v=shapes[layer][i].y;
            vertices[layer*6+j]=(TextureVertex){
                {center.x+(u*axis.x-v*axis.y)*draw->rect.w,
                 center.y+(u*axis.y+v*axis.x)*draw->rect.h},
                {colors[layer][0],colors[layer][1],colors[layer][2],
                 (uint8_t)(draw->strike_alpha*opacity[layer][i]/255)},{0,0}};
        }
    }
}

/* The same chips travel outward through the three fading frames. Positions
 * are snapped to the 32-pixel tile grid so paused frames never shimmer. */
static int work_chips(const Draw *draw,FPoint center,float side,TextureVertex *vertices) {
    static const FPoint rays[]={{-6,-9},{3,-11},{10,-6},{-10,-3},{8,3},{-4,5},{1,-6},{6,-4}};
    static const uint8_t corners[]={0,1,2,1,3,2};
    const int frame=draw->strike_travel;
    const int heavy=draw->strike_kind==STRIKE_SLEDGE;
    const int light=draw->strike_kind==STRIKE_CRAFT;
    const int wood=draw->strike_kind==STRIKE_AXE || draw->strike_kind==STRIKE_MALLET;
    const int particles=heavy ? 8 : (light ? 4:6);
    const float spread=(.27f+.30f*frame)*(heavy ? 1.25f : (light ? .73f:1.f));
    const VertexColor color={255,255,255,(uint8_t)(frame==3 ? 155:245)};
    int count=0;
    for(int i=0;i<particles;++i){
        const int size=frame==3 ? 1 : (heavy ? 3:2);
        const int x=(int)roundf(rays[i].x*spread);
        const int y=(int)roundf(rays[i].y*spread)+frame*(frame-1)/2;
        const int width=wood && i%2==0 && frame<3 ? size+2:size;
        const int height=light && frame==1 && i<2 ? 3 : (light || wood ? 1:size);
        for(int j=0;j<6;++j){
            const int k=corners[j];
            const float dx=(x+(k%2)*width)*side/32.f;
            const float dy=(y+(k/2)*height)/32.f;
            vertices[count++]=strike_vertex(draw,center,(FPoint){1,0},(FPoint){dx,dy},color);
        }
    }
    return count;
}

/* Local x follows the handle. Positive y is the leading edge on either side. */
static int work_tool_mesh(const Draw *draw,TextureVertex *vertices) {
    const FPoint direction=strike_axis(draw->strike_direction);
    const float travel=draw->strike_travel/1000.0f;
    const float side=direction.x==0 ? (draw->mirrored ? 1.f:-1.f) : (direction.x>0 ? 1.f:-1.f);
    const int kind=draw->strike_kind;
    const int compact=kind==STRIKE_CRAFT || kind==STRIKE_MALLET;
    const float start_angle=compact ? -1.55f : (kind==STRIKE_AXE ? -2.12f:-1.94f);
    const float end_angle=direction.x==0 ? direction.y*1.08f : -.18f+.79f*direction.y;
    const float flash_angle=compact ? -.72f+direction.y*.98f : -.87f;
    const float angle=draw->work_flash ? flash_angle : start_angle+(end_angle-start_angle)*travel;
    const FPoint axis={side*cosf(angle),sinf(angle)};
    FPoint grip={
        draw->rect.x+(.5f+side*(.12f+.41f*travel))*draw->rect.w,
        draw->rect.y+(-.15f+(.31f+.24f*direction.y)*travel)*draw->rect.h};
    const FPoint contact={draw->rect.x+(.50f+.74f*direction.x)*draw->rect.w,
                          draw->rect.y+((compact ? .53f:.32f)+.68f*direction.y)*draw->rect.h};
    if(draw->work_flash){
        /* Seat the striking face on the chip origin, including mirrored jobs. */
        const float offset=kind==STRIKE_MALLET ? .46f : kind==STRIKE_CRAFT ? .42f:.43f;
        const float face=kind==STRIKE_MALLET ? .24f : kind==STRIKE_CRAFT ? .21f:0;
        grip.x=contact.x-(offset*axis.x-face*side*axis.y)*draw->rect.w;
        grip.y=contact.y-(offset*axis.y+face*side*axis.x)*draw->rect.h;
    }
    static const FPoint pick[][4]={
        {{-.07f,-.036f},{.57f,-.036f},{-.07f,.036f},{.57f,.036f}},
        {{.48f,-.066f},{.61f,-.066f},{.48f,.066f},{.61f,.066f}},
        {{.49f,-.056f},{.60f,-.056f},{.47f,-.20f},{.55f,-.20f}},
        {{.47f,-.20f},{.55f,-.20f},{.37f,-.37f},{.37f,-.37f}},
        {{.49f,.056f},{.60f,.056f},{.47f,.20f},{.55f,.20f}},
        {{.47f,.20f},{.55f,.20f},{.37f,.37f},{.37f,.37f}},
    };
    static const FPoint axe[][4]={
        {{-.10f,-.04f},{.61f,-.04f},{-.10f,.04f},{.61f,.04f}},
        {{.45f,-.12f},{.62f,-.12f},{.45f,.10f},{.62f,.10f}},
        {{.45f,.10f},{.62f,.10f},{.31f,.28f},{.67f,.28f}},
        {{.31f,.28f},{.67f,.28f},{.26f,.34f},{.65f,.38f}},
    };
    static const FPoint mallet[][4]={
        {{-.04f,-.04f},{.46f,-.04f},{-.04f,.04f},{.46f,.04f}},
        {{.35f,-.22f},{.57f,-.22f},{.35f,.22f},{.57f,.22f}},
        {{.34f,-.24f},{.58f,-.24f},{.34f,-.18f},{.58f,-.18f}},
        {{.34f,.18f},{.58f,.18f},{.34f,.24f},{.58f,.24f}},
    };
    static const FPoint sledge[][4]={
        {{-.11f,-.045f},{.58f,-.045f},{-.11f,.045f},{.58f,.045f}},
        {{.45f,-.23f},{.71f,-.23f},{.45f,.23f},{.71f,.23f}},
        {{.45f,-.23f},{.71f,-.23f},{.48f,-.30f},{.68f,-.30f}},
        {{.45f,.23f},{.71f,.23f},{.48f,.30f},{.68f,.30f}},
    };
    static const FPoint craft[][4]={
        {{-.04f,-.035f},{.42f,-.035f},{-.04f,.035f},{.42f,.035f}},
        {{.35f,-.10f},{.49f,-.10f},{.35f,.13f},{.49f,.13f}},
        {{.35f,-.10f},{.49f,-.10f},{.39f,-.24f},{.44f,-.24f}},
        {{.35f,.13f},{.49f,.13f},{.33f,.21f},{.51f,.21f}},
    };
    const FPoint (*quads)[4];
    switch(kind){
    case STRIKE_PICK:quads=pick;break;
    case STRIKE_AXE:quads=axe;break;
    case STRIKE_MALLET:quads=mallet;break;
    case STRIKE_SLEDGE:quads=sledge;break;
    case STRIKE_CRAFT:quads=craft;break;
    default:return 0;
    }
    const int parts=kind==STRIKE_PICK ? 6:4;
    const uint8_t indices[]={0,1,2,1,3,2};
    int count=0;
    for(int i=0;i<parts;++i){
        for(int j=0;j<6;++j){
            const int k=indices[j];
            const uint8_t alpha=(uint8_t)draw->strike_alpha;
            VertexColor color=k%2 ? (VertexColor){250,254,255,alpha} : (VertexColor){146,205,232,alpha};
            if(i==0 || (kind==STRIKE_MALLET && i==1))color=(VertexColor){255,213,151,alpha};
            if(kind==STRIKE_AXE && i==3)color=(VertexColor){255,255,247,alpha};
            if(draw->work_flash){
                static const VertexColor fade[]={{255,255,255,255},{179,178,169,139},
                                                 {98,100,108,79},{67,69,75,36}};
                color=fade[draw->strike_travel];
            }
            FPoint point=quads[i][k];
            point.y*=side;
            vertices[count++]=strike_vertex(draw,grip,axis,point,color);
        }
    }
    if(draw->work_flash && draw->strike_travel>0)
        count+=work_chips(draw,contact,side,vertices+count);
    return count;
}

typedef void *(*LoadWorkTextureFn)(void *,const char *);
typedef int (*QueryWorkTextureFn)(void *,uint32_t *,int *,int *,int *);
static QueryWorkTextureFn query_work_texture;

enum { SHEET_MINING, SHEET_SWISH, SHEET_RAM, SHEET_SPARKS, SHEET_COUNT };
static volatile LONG64 vanilla_work_draws[STRIKE_COUNT];

/* Renderer-owned, render thread only. Cache failures as well so missing
 * sheets never cause repeated disk access. */
static void *work_texture(void *renderer,int sheet) {
    static const char *const names[]={"mining","swish","ram","sparks"};
    static const int heights[]={256,1024,128,1024};
    static void *owner[SHEET_COUNT],*texture[SHEET_COUNT];
    if(renderer==owner[sheet])return texture[sheet];
    owner[sheet]=renderer;
    texture[sheet]=NULL;
    HMODULE image=GetModuleHandleW(L"SDL2_image.dll");
    if(!image || !query_work_texture || !swing_destroy)return NULL;
    LoadWorkTextureFn load=(LoadWorkTextureFn)GetProcAddress(image,"IMG_LoadTexture");
    if(!load)return NULL;
    wchar_t path[MAX_PATH];
    DWORD size=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!size || size>=MAX_PATH)return NULL;
    wchar_t *name=wcsrchr(path,L'\\');
    if(!name)return NULL;
    *name=0;
    char utf8[MAX_PATH*4];
    int len=WideCharToMultiByte(CP_UTF8,0,path,-1,utf8,sizeof(utf8),NULL,NULL);
    if(!len)return NULL;
    size_t space=sizeof(utf8)-len+1;
    int n=snprintf(utf8+len-1,space,
        "/data/vanilla/vanilla_interface/graphics/images/combat_animations_%s.png",names[sheet]);
    if(n<0 || (size_t)n>=space)return NULL;
    void *candidate=load(renderer,utf8);
    if(!candidate)return NULL;
    int w,h;
    if(query_work_texture(candidate,NULL,NULL,&w,&h)!=0 || w!=128 || h!=heights[sheet]){
        swing_destroy(candidate);
        return NULL;
    }
    texture[sheet]=candidate;
    return candidate;
}

/* Target clockwise from north. Mining rows start at south, but the
 * handle must point back at the worker, so the two half turns cancel. */
static int work_octant(int direction) {
    static const int octants[]={7,5,0,6,-1,2,4,3,1};
    return octants[direction+4];
}

static int work_sheet_row(int sheet,int octant) {
    if(sheet==SHEET_MINING)return octant;
    if(sheet==SHEET_RAM)return octant/2;
    /* The outer edge of SWISH faces away from the HIT row's direction. */
    if(sheet==SHEET_SWISH)return (octant+6)%8;
    return (octant+2)%8; /* HIT rows start at W. */
}

/* SWISH trails all sweep the same way around the worker. For a tree
 * west of the worker, mirror the matching eastward stroke in place.
 * Keep the destination, pose, and bright-to-faint timing unchanged. */
static SwingRect work_source(int sheet,int octant,int frame,int *flip) {
    *flip=sheet==SHEET_SWISH && octant>4;
    int source_octant=*flip ? 8-octant : octant;
    return (SwingRect){32*frame,32*work_sheet_row(sheet,source_octant),32,32};
}

static int vanilla_work(void *renderer,const Draw *draw) {
    int sheet;
    switch(draw->strike_kind){
    case STRIKE_VANILLA_PICK:sheet=SHEET_MINING;break;
    case STRIKE_AXE:sheet=SHEET_SWISH;break;
    case STRIKE_SLEDGE:sheet=SHEET_RAM;break;
    case STRIKE_MALLET:case STRIKE_CRAFT:sheet=SHEET_SPARKS;break;
    default:return 0;
    }
    void *texture=work_texture(renderer,sheet);
    if(!texture)return 0;
    const FPoint axis=strike_axis(draw->strike_direction);
    int octant=work_octant(draw->strike_direction);
    /* RAM's opening cel includes an opaque battering ram. Hold the first
     * impact burst instead so a worker stays visible behind it. */
    int frame=sheet==SHEET_RAM && !draw->strike_travel ? 1 : draw->strike_travel;
    int flip;
    const SwingRect source=work_source(sheet,octant,frame,&flip);
    FRect dest=draw->rect;
    float reach=sheet==SHEET_RAM ? .50f : sheet==SHEET_SWISH ? .78f : .67f;
    dest.x+=axis.x*reach*dest.w;
    dest.y+=(axis.y*reach-.08f)*dest.h;
    /* The NW/NE contact sprites have a vertical handle on their inner
     * edge. Keep that edge at the raised hand, clear of the leaning face. */
    if(sheet==SHEET_MINING && abs(draw->strike_direction)==4){
        dest.x+=axis.x*.33f*dest.w;
        dest.y+=.08f*dest.h;
    }
    if(flip || (sheet==SHEET_RAM && (octant&1)))
        return original_copy_ex(renderer,texture,&source,&dest,flip ? 0.0:45.0,NULL,flip)==0;
    return original_copy(renderer,texture,&source,&dest)==0;
}

static void draw_strike_effects(Context *ctx) {
    int blend;
    if(!strike_effects_available() || get_draw_blend(ctx->renderer,&blend)!=0)return;
    if(blend!=1 && set_draw_blend(ctx->renderer,1)!=0)return;
    for(size_t i=0;i<ctx->count;++i){
        const Draw *draw=&ctx->draws[i];
        if(!draw->strike_seen || draw->swing_blocked)continue;
        if((draw->strike_kind==STRIKE_VANILLA_PICK || draw->work_flash==WORK_VANILLA)
                && vanilla_work(ctx->renderer,draw)){
            const int kind=draw->strike_kind;
            InterlockedIncrement64(&vanilla_work_draws[kind]);
            InterlockedIncrement64(&strike_kind_draws[kind]);
            InterlockedExchange64(&strike_kind_last_id[kind],draw->id);
            continue;
        }
        /* Four tool quads plus up to eight chips. */
        TextureVertex vertices[72];
        int count;
        switch(draw->strike_kind){
        case STRIKE_VANILLA_PICK:{
            Draw fallback=*draw;
            fallback.strike_kind=STRIKE_PICK;
            fallback.strike_travel=1000;
            count=work_tool_mesh(&fallback,vertices);
            break;
        }
        case STRIKE_PICK:case STRIKE_AXE:case STRIKE_MALLET:case STRIKE_SLEDGE:case STRIKE_CRAFT:
            count=work_tool_mesh(draw,vertices);break;
        case STRIKE_THRUST:thrust_mesh(draw,vertices);count=24;break;
        case STRIKE_IMPACT:impact_mesh(draw,vertices);count=15;break;
        default:sweep_mesh(draw,vertices,draw->strike_kind==STRIKE_LASH);count=48;break;
        }
        if(render_texture_geometry(ctx->renderer,NULL,vertices,count,NULL,0)==0){
            const int kind=draw->strike_kind==STRIKE_VANILLA_PICK ? STRIKE_PICK:draw->strike_kind;
            InterlockedIncrement64(&strike_kind_draws[kind]);
            InterlockedExchange64(&strike_kind_last_id[kind],draw->id);
            if(draw->strike_kind>=STRIKE_PICK)continue;
            InterlockedIncrement64(&strike_fx_draws);
            InterlockedExchange64(&strike_fx_last_id,draw->id);
            if(draw->strike_kind==STRIKE_THRUST){
                InterlockedIncrement64(&thrust_fx_draws);
                InterlockedExchange64(&thrust_fx_last_id,draw->id);
            }
        }
    }
    if(blend!=1)set_draw_blend(ctx->renderer,blend);
}
