/* Each strike uses one geometry submission above the verified actor draw.
 * The local axes follow the target direction in screen coordinates. */
typedef int (*GetDrawBlendFn)(void *,int *);
typedef int (*SetDrawBlendFn)(void *,int);
static GetDrawBlendFn get_draw_blend;
static SetDrawBlendFn set_draw_blend;
static volatile LONG64 strike_fx_draws,strike_fx_last_id;
static volatile LONG64 thrust_fx_draws,thrust_fx_last_id;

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
    const float reach=draw->strike_thrust ? .42f+.24f*draw->strike_travel/1000.0f : .53f;
    return (FPoint){draw->rect.x+(.50f+axis.x*reach)*draw->rect.w,
                    draw->rect.y+(.48f+axis.y*reach)*draw->rect.h};
}

static void strike_mesh(const Draw *draw,TextureVertex *vertices) {
    /* Each pair of triangles is a narrow stroke tapering outward in both
     * directions. The center is brighter than the two tips. */
    static const float strokes[][5]={
        {-.26f,-.34f,.24f,.34f,.045f},
        {-.29f,.15f,.34f,-.10f,.038f},
        { .07f,-.28f,.32f,-.40f,.023f},
        {-.09f,.19f,.20f,.39f,.024f},
    };
    FPoint axis=strike_axis(draw->strike_direction);
    FPoint center=strike_center(draw);
    for(size_t i=0;i<sizeof(strokes)/sizeof(*strokes);++i){
        const float *line=strokes[i];
        float x=(line[0]+line[2])*.5f,y=(line[1]+line[3])*.5f;
        float dx=line[2]-line[0],dy=line[3]-line[1];
        float width=line[4]/hypotf(dx,dy);
        FPoint points[]={{line[0],line[1]},{x-dy*width,y+dx*width},{x+dy*width,y-dx*width},
                         {x-dy*width,y+dx*width},{line[2],line[3]},{x+dy*width,y-dx*width}};
        for(int j=0;j<6;++j){
            int alpha=(j==0 || j==4) ? draw->strike_alpha/9:draw->strike_alpha;
            if(i>=2)alpha=alpha*3/5;
            float u=points[j].x,v=points[j].y;
            vertices[i*6+j]=(TextureVertex){
                {center.x+(u*axis.x-v*axis.y)*draw->rect.w,
                 center.y+(u*axis.y+v*axis.x)*draw->rect.h},
                {255,243,222,(uint8_t)alpha},{0,0}};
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
        TextureVertex vertices[24];
        if(draw->strike_thrust)thrust_mesh(draw,vertices);
        else strike_mesh(draw,vertices);
        if(render_texture_geometry(ctx->renderer,NULL,vertices,24,NULL,0)==0){
            InterlockedIncrement64(&strike_fx_draws);
            InterlockedExchange64(&strike_fx_last_id,draw->id);
            if(draw->strike_thrust){
                InterlockedIncrement64(&thrust_fx_draws);
                InterlockedExchange64(&thrust_fx_last_id,draw->id);
            }
        }
    }
    if(blend!=1)set_draw_blend(ctx->renderer,blend);
}
