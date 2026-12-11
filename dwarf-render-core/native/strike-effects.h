/* Each strike uses one geometry submission above the verified actor draw.
 * The local axes follow the target direction in screen coordinates. */
typedef int (*GetDrawBlendFn)(void *,int *);
typedef int (*SetDrawBlendFn)(void *,int);
static GetDrawBlendFn get_draw_blend;
static SetDrawBlendFn set_draw_blend;
static volatile LONG64 strike_fx_draws,strike_fx_last_id;
static volatile LONG64 thrust_fx_draws,thrust_fx_last_id;
static volatile LONG64 strike_kind_draws[4],strike_kind_last_id[4];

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

static void draw_strike_effects(Context *ctx) {
    int blend;
    if(!strike_effects_available() || get_draw_blend(ctx->renderer,&blend)!=0)return;
    if(blend!=1 && set_draw_blend(ctx->renderer,1)!=0)return;
    for(size_t i=0;i<ctx->count;++i){
        const Draw *draw=&ctx->draws[i];
        if(!draw->strike_seen || draw->swing_blocked)continue;
        TextureVertex vertices[48];
        int count;
        switch(draw->strike_kind){
        case STRIKE_THRUST:thrust_mesh(draw,vertices);count=24;break;
        case STRIKE_IMPACT:impact_mesh(draw,vertices);count=15;break;
        default:sweep_mesh(draw,vertices,draw->strike_kind==STRIKE_LASH);count=48;break;
        }
        if(render_texture_geometry(ctx->renderer,NULL,vertices,count,NULL,0)==0){
            InterlockedIncrement64(&strike_kind_draws[draw->strike_kind]);
            InterlockedExchange64(&strike_kind_last_id[draw->strike_kind],draw->id);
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
