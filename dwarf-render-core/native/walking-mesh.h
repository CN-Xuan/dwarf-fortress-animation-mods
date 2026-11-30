#if DRC_ACTIONS /* profile */
#include "walk-body.h"

/* Animate the live center tile before the unit's limb atlas is available.
 * Fix the head and side edges of the tile so its other fragments still join. */
enum { WALK_GRID=7, WALK_VERTICES=WALK_GRID*WALK_GRID, WALK_INDICES=(WALK_GRID-1)*(WALK_GRID-1)*6 };
static const float walk_cols[WALK_GRID]={0,.24f,.36f,.5f,.64f,.76f,1};
static const float walk_rows[WALK_GRID]={0,.38f,.51f,.64f,.75f,.87f,1};
static const float foot_weight[WALK_GRID]={0,.22f,1,0,-1,-.22f,0};
static const float arm_weight[WALK_GRID]={0,1,.28f,0,-.28f,-1,0};
static const float arm_band[WALK_GRID]={0,0,.40f,1,.20f,0,0};
static const float foot_band[WALK_GRID]={0,0,0,0,.14f,.72f,1};
static const float body_width[WALK_GRID]={0,.44f,.92f,1,.92f,.44f,0};
static const float body_band[WALK_GRID]={0,0,1,.64f,-.18f,0,0};

static void walking_mesh(const Draw *draw,VertexColor color,int mirror,TextureVertex *vertices,int *indices) {
    const FRect *rect=&draw->rect;
    const float pi=3.14159265358979323846f;
    float side=draw->side<0 ? -1.0f:1.0f;
    float canonical=cosf(pi*draw->walk_phase)*side;
    float body=(float)walk_body_drive(canonical,draw->walk_held);
    if(mirror) {side=-side;body=-body;}
    float lift=sinf(pi*draw->walk_phase);
    float right_arm=(float)walk_arm_scale(draw->walk_held,mirror?WALK_LEFT_HELD:WALK_RIGHT_HELD);
    float left_arm=(float)walk_arm_scale(draw->walk_held,mirror?WALK_RIGHT_HELD:WALK_LEFT_HELD);
    int at=0;
    for(int y=0;y<WALK_GRID;++y) for(int x=0;x<WALK_GRID;++x) {
        int i=y*WALK_GRID+x;
        float foot=foot_weight[x]*foot_band[y];
        float arm=arm_weight[x]*arm_band[y]*(x<WALK_GRID/2?right_arm:left_arm);
        float u=walk_cols[x],v=walk_rows[y];
        float lean=body*body_width[x]*body_band[y];
        float dx=canonical*(arm*.085f-foot*.12f);
        float dy=lift*(fmaxf(0,-foot*side)*.14f+fmaxf(0,-arm*side)*.022f);
        dx-=lean*(float)(walk_weight_shift+walk_lean_radians*(.69f-v));
        dy+=lean*(float)walk_lean_radians*(u-.5f);
        vertices[i]=(TextureVertex){{rect->x+rect->w*(u+dx),rect->y+rect->h*(v-dy)},
                                    color,{mirror?1-u:u,v}};
        if(x+1<WALK_GRID && y+1<WALK_GRID) {
            int quad[]={i,i+1,i+WALK_GRID+1,i,i+WALK_GRID+1,i+WALK_GRID};
            memcpy(indices+at,quad,sizeof(quad));at+=6;
        }
    }
}

static int draw_walking_mesh(void *renderer,void *texture,const Draw *draw,int mirror) {
    VertexColor color;
    if(!texture_vertex_color(texture,&color))return 0;
    TextureVertex vertices[WALK_VERTICES];
    int indices[WALK_INDICES];
    walking_mesh(draw,color,mirror,vertices,indices);
    return render_texture_geometry(renderer,texture,vertices,WALK_VERTICES,indices,WALK_INDICES)==0;
}

#ifdef DS_SELFTEST_MAIN
static int walking_mesh_tests(void) {
    int failures=0;
    for(unsigned held=0;held<=WALK_BOTH_HELD;++held) for(int mirror=0;mirror<2;++mirror)
    for(int side=-1;side<=1;side+=2) for(int step=0;step<=24;++step) {
        Draw draw={.rect={0,0,32,32},.side=side,.walk_phase=step/24.0f,.walk_held=held};
        TextureVertex v[WALK_VERTICES];
        int triangles[WALK_INDICES];
        walking_mesh(&draw,(VertexColor){255,255,255,255},mirror,v,triangles);
        if(mirror) {
            TextureVertex normal[WALK_VERTICES];
            walking_mesh(&draw,(VertexColor){255,255,255,255},0,normal,triangles);
            for(int y=0;y<WALK_GRID;++y) for(int x=0;x<WALK_GRID;++x) {
                FPoint a=v[y*WALK_GRID+x].position,b=normal[y*WALK_GRID+WALK_GRID-1-x].position;
                if(!near_float(a.x,32-b.x) || !near_float(a.y,b.y))++failures;
            }
        }
        for(int i=0;i<WALK_VERTICES;++i) {
            FPoint p=v[i].position;
            if(p.x<0 || p.x>32 || p.y<0 || p.y>32 ||
                (i<2*WALK_GRID && (p.x!=32*walk_cols[i%WALK_GRID] || p.y!=32*walk_rows[i/WALK_GRID])))++failures;
        }
        for(int i=0;i<WALK_INDICES;i+=3) {
            FPoint a=v[triangles[i]].position,b=v[triangles[i+1]].position,c=v[triangles[i+2]].position;
            if((b.x-a.x)*(c.y-a.y)<=(b.y-a.y)*(c.x-a.x))++failures;
        }
        if(step==12) {
            float left=v[(WALK_GRID-1)*WALK_GRID+2].position.y;
            float right=v[(WALK_GRID-1)*WALK_GRID+4].position.y;
            if((left>right)!=((side>0)!=mirror))++failures;
        }
        if(step==0) {
            float chest=v[2*WALK_GRID+3].position.x-16;
            float hips=v[4*WALK_GRID+3].position.x-16;
            int shoulder=(side>0)!=mirror ? WALK_GRID-2:1;
            float leading_arm=v[3*WALK_GRID+shoulder].position.x-32*walk_cols[shoulder];
            int leading=side>0?WALK_LEFT_HELD:WALK_RIGHT_HELD;
            if((chest<0)!=((side>0)!=mirror) || chest*hips>=0 ||
                (leading_arm<0)==mirror || (held&leading ? fabsf(chest)>.7f : fabsf(chest)<.9f))++failures;
        }
    }
    printf("Walking mesh: 400 frame geometries; failures=%d\n",failures);
    return failures;
}
#endif
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
