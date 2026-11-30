typedef struct { uint8_t r,g,b,a; } VertexColor;
typedef struct { FPoint position; VertexColor color; FPoint uv; } TextureVertex;
typedef int (*TextureGeometryFn)(void *,void *,const TextureVertex *,int,const int *,int);
typedef int (*TextureColorFn)(void *,uint8_t *,uint8_t *,uint8_t *);
typedef int (*TextureAlphaFn)(void *,uint8_t *);
_Static_assert(sizeof(TextureVertex)==20 && offsetof(TextureVertex,uv)==12,"SDL2 vertex layout");

static TextureGeometryFn render_texture_geometry;
static TextureColorFn get_texture_color;
static TextureAlphaFn get_texture_alpha;
static const float torso_rows[]={0.36f,0.47f,0.59f,0.82f};
static const float torso_weights[]={0,0.6f,1,0};
enum { TORSO_ROW_COUNT=sizeof(torso_rows)/sizeof(*torso_rows),
    BREATHING_VERTICES=(TORSO_ROW_COUNT+2)*2, BREATHING_INDICES=(TORSO_ROW_COUNT+1)*6 };

static int breathing_intersects(const Draw *draw) {
    float top=1-draw->pivot.y/draw->rect.h;
    return top<torso_rows[TORSO_ROW_COUNT-1] && top+1>torso_rows[0];
}

static float breathing_weight(float row) {
    for (int i=1;i<TORSO_ROW_COUNT;++i) {
        if (row<torso_rows[i-1] || row>torso_rows[i]) continue;
        float t=(row-torso_rows[i-1])/(torso_rows[i]-torso_rows[i-1]);
        return torso_weights[i-1]+t*(torso_weights[i]-torso_weights[i-1]);
    }
    return 0;
}

/* Map the original rows to the drawn silhouette, with the top and bottom
 * bands fixed. Carry the texture's color and alpha into each vertex. */
static int breathing_mesh(const Draw *draw,VertexColor color,int mirror,
                          TextureVertex *vertices,int *indices,int *index_count) {
    const FRect *rect=&draw->rect;
    const float top=1-draw->pivot.y/rect->h;
    float rows[TORSO_ROW_COUNT+2]={0};
    int count=1;
    for (int i=0;i<TORSO_ROW_COUNT;++i) {
        float local=torso_rows[i]-top;
        if (local>0 && local<1) rows[count++]=local;
    }
    rows[count++]=1;
    float expansion=rect->h*draw->breath_permille/1000.0f;
    *index_count=0;
    for (int i=0;i<count;++i) {
        float v=rows[i];
        float y=rect->y+rect->h*v-expansion*breathing_weight(top+v);
        int left=i*2;
        vertices[left]=(TextureVertex){{rect->x,y},color,{(float)mirror,v}};
        vertices[left+1]=(TextureVertex){{rect->x+rect->w,y},color,{(float)!mirror,v}};
        if (i) {
            int band[]={left-2,left-1,left+1,left-2,left+1,left};
            memcpy(indices+*index_count,band,sizeof(band));
            *index_count+=6;
        }
    }
    return count*2;
}

#if DRC_ACTIONS /* profile */
static int texture_vertex_color(void *texture,VertexColor *color) {
    return render_texture_geometry && get_texture_color && get_texture_alpha &&
        get_texture_color(texture,&color->r,&color->g,&color->b)==0 &&
        get_texture_alpha(texture,&color->a)==0;
}

#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
static int draw_breathing(void *renderer,void *texture,const Draw *draw,int mirror) {
    VertexColor color;
#if DRC_ACTIONS /* profile */
    if(!texture_vertex_color(texture,&color)) return 0;
#else /* DRC_ACTIONS */
    if (!render_texture_geometry || !get_texture_color || !get_texture_alpha ||
        get_texture_color(texture,&color.r,&color.g,&color.b)!=0 ||
        get_texture_alpha(texture,&color.a)!=0) return 0;
#endif /* DRC_ACTIONS */
    TextureVertex vertices[BREATHING_VERTICES];
    int indices[BREATHING_INDICES],index_count;
    int count=breathing_mesh(draw,color,mirror,vertices,indices,&index_count);
    return render_texture_geometry(renderer,texture,vertices,count,indices,index_count)==0;
}
