/* A software tile surface models a vanilla target outside cached coverage.
 * Every viewport, unit snapshot, pixel and virtual function is privately owned. */
static int cleanup_fixture_surface[12*8],cleanup_fixture_calls,cleanup_fixture_errors;
static uint8_t cleanup_fixture_color[4];
static void *cleanup_fixture_lower;
static int cleanup_fixture_partial,cleanup_fixture_lower_calls,cleanup_fixture_readiness_calls;
static unsigned char cleanup_fixture_readable(void *vp){++cleanup_fixture_readiness_calls;return vp==cleanup_fixture_lower;}
static int cleanup_fixture_fill(void *sdl,const DirtyRect *rect){
    int x=rect->x/32,y=rect->y/32;
    if(sdl!=cleanup_fixture_surface || x<0 || y<0 || x>=12 || y>=8){++cleanup_fixture_errors;return -1;}
    cleanup_fixture_surface[x*8+y]=0;return 0;
}
static int cleanup_fixture_get(void *sdl,uint8_t *r,uint8_t *g,uint8_t *b,uint8_t *a){
    (void)sdl;*r=cleanup_fixture_color[0];*g=cleanup_fixture_color[1];*b=cleanup_fixture_color[2];*a=cleanup_fixture_color[3];return 0;
}
static int cleanup_fixture_set(void *sdl,uint8_t r,uint8_t g,uint8_t b,uint8_t a){
    (void)sdl;cleanup_fixture_color[0]=r;cleanup_fixture_color[1]=g;cleanup_fixture_color[2]=b;cleanup_fixture_color[3]=a;return 0;
}
static void cleanup_fixture_tile(void *renderer,void *vp,int x,int y){
    (void)renderer;++cleanup_fixture_calls;
    if(vp==cleanup_fixture_lower){++cleanup_fixture_lower_calls;cleanup_fixture_surface[x*8+y]=0xa0;return;}
    if(vp!=render_frame.viewport || x<0 || y<0 || x>=12 || y>=8){++cleanup_fixture_errors;return;}
    if(cleanup_fixture_partial){cleanup_fixture_surface[x*8+y]|=0x0f;return;}
    int value=((int32_t *)render_frame.arrays[13])[x*8+y];
    cleanup_fixture_surface[x*8+y]=value?value:1;
}
static int continuity_cleanup_tests(void){
    int checks=0,failures=0;
#define CLEAN_CHECK(c) do{++checks;if(!(c)){++failures;printf("continuity cleanup line %d failed\n",__LINE__);}}while(0)
    RenderFrame saved_frame=render_frame;Snapshot *saved_snapshot=snapshot_data,*saved_actors=actor_data;
    actor_data=NULL;
    FrameUse *saved_use=current_frame_use;
    FillRectFn saved_fill=dirty_fill_rect;GetColorFn saved_get=dirty_get_color;SetColorFn saved_set=dirty_set_color;
    ReadableFn saved_readable=original_readable;
    /* No earlier fixture may retain a live transition. */
    CLEAN_CHECK(!transition_dirty.valid);
    render_frame=(RenderFrame){0};uint8_t renderer[0x188]={0};void *vt[5]={0};
    vt[4]=(void *)cleanup_fixture_tile;void *table=vt,*surface=cleanup_fixture_surface;
    memcpy(renderer,&table,8);memcpy(renderer+0x108,&surface,8);int32_t zoom=128;memcpy(renderer+0x184,&zoom,4);
    int32_t geometry[6]={12,8,0,11,0,7};render_frame.viewport[0]=1;memcpy(render_frame.viewport+4,geometry,sizeof(geometry));memcpy(render_frame.key.view,geometry,sizeof(geometry));
    int32_t center[12*8]={0},unchanged[12*8],background[12*8];for(int i=0;i<12*8;++i)background[i]=1;
    center[2*8+3]=5;memcpy(unchanged,center,sizeof(center));render_frame.arrays[13]=center;render_frame.arrays[0]=background;
    const char text[]="42 7 3 1 1\n";Snapshot *s=parse_snapshot(text,sizeof(text)-1);
    CLEAN_CHECK(s!=NULL);if(!s){actor_data=saved_actors;render_frame=saved_frame;return failures+1;}
    const void *slot=render_frame.viewport;s->viewport=render_frame.viewport;s->viewport_slot=&slot;
    FrameUse use={.authorized_slot=&slot,.foreground_transition=1};current_frame_use=&use;snapshot_data=s;
    dirty_fill_rect=cleanup_fixture_fill;dirty_get_color=cleanup_fixture_get;dirty_set_color=cleanup_fixture_set;
    memset(cleanup_fixture_surface,0,sizeof(cleanup_fixture_surface));cleanup_fixture_surface[2*8+3]=7;
    cleanup_fixture_surface[7*8+3]=9;cleanup_fixture_calls=cleanup_fixture_errors=0;
    memcpy(cleanup_fixture_color,(uint8_t[]){10,20,30,40},4);
    /* The new target at x7 is outside the cached x2 animation and its previous
     * coverage. Skipping interpolation or replaying only x2 leaves both people. */
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use));
    CLEAN_CHECK(cleanup_fixture_surface[7*8+3]==1);
    CLEAN_CHECK(cleanup_fixture_surface[2*8+3]==5);
    CLEAN_CHECK(cleanup_fixture_calls==18 && !cleanup_fixture_errors);
    CLEAN_CHECK(!memcmp(center,unchanged,sizeof(center)));
    CLEAN_CHECK(!memcmp(cleanup_fixture_color,(uint8_t[]){10,20,30,40},4));
    CLEAN_CHECK(transition_dirty.valid);
    /* An independently observed prone dwarf/cat outside the citizen footprint. */
    const char all_actors[]="42 7 3 1\n900 10 5 1\n";
    actor_data=parse_snapshot(all_actors,sizeof(all_actors)-1);CLEAN_CHECK(actor_data!=NULL);
    actor_data->viewport=render_frame.viewport;actor_data->viewport_slot=&slot;
    cleanup_fixture_surface[10*8+5]=900;
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use));
    CLEAN_CHECK(cleanup_fixture_surface[10*8+5]==1);
    free(actor_data);actor_data=NULL;
    /* On the complete landing frame, clear the prior cache position too. */
    center[2*8+3]=0;center[7*8+3]=5;use.foreground_transition=0;
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use));
    CLEAN_CHECK(cleanup_fixture_surface[2*8+3]==1 && cleanup_fixture_surface[7*8+3]==5);
    CLEAN_CHECK(!transition_dirty.valid);
    int calls=cleanup_fixture_calls;
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use) && cleanup_fixture_calls==calls);
    use.foreground_transition=1;background[7*8+3]=0;cleanup_fixture_surface[7*8+3]=99;
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use) && cleanup_fixture_surface[7*8+3]==99);
    calls=cleanup_fixture_calls;
    use.foreground_transition=1;s->timestamp=GetTickCount64()-SNAPSHOT_TTL_MS-1;
    CLEAN_CHECK(!cleanup_render_footprints(renderer,&use) && cleanup_fixture_calls==calls);
    /* A nonzero main background can be a partially transparent ramp. Clearing
     * and repainting main alone leaves the missing0xa0 lower terrain black. */
    s->timestamp=GetTickCount64();background[7*8+3]=7;
    uint8_t lower[VIEWPORT_BYTES]={0};lower[0]=1;memcpy(lower+4,geometry,sizeof(geometry));
    cleanup_fixture_lower=lower;cleanup_fixture_partial=1;cleanup_fixture_lower_calls=0;
    original_readable=cleanup_fixture_readable;
    memcpy(render_frame.gps+0x20,&cleanup_fixture_lower,8);
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use));
    CLEAN_CHECK(cleanup_fixture_surface[7*8+3]==0xaf && cleanup_fixture_surface[6*8+3]==0xaf);
    CLEAN_CHECK(cleanup_fixture_lower_calls>0 && !cleanup_fixture_errors);
    CLEAN_CHECK(!memcmp(cleanup_fixture_color,(uint8_t[]){10,20,30,40},4));
    int pixels_before[12*8];memcpy(pixels_before,cleanup_fixture_surface,sizeof(pixels_before));
    LowerFrame saved_lower=lower_frames[0];lower_frames[0]=(LowerFrame){0};
    memcpy(lower_frames[0].viewport,lower,sizeof(lower));lower_frames[0].valid=1;
    lower_frames[0].key=render_frame.key;lower_frames[0].timestamp=GetTickCount64();
    cleanup_fixture_lower=lower_frames[0].viewport;memcpy(render_frame.gps+0x20,&cleanup_fixture_lower,8);
    cleanup_fixture_readiness_calls=0;
    LONG64 stack_before=InterlockedCompareExchange64(&stack_cleanup_tiles,0,0);
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use));
    CLEAN_CHECK(!memcmp(pixels_before,cleanup_fixture_surface,sizeof(pixels_before)));
    CLEAN_CHECK(InterlockedCompareExchange64(&stack_cleanup_tiles,0,0)-stack_before==9);
    printf("owned lower readiness calls for9 tiles: %d\n",cleanup_fixture_readiness_calls);
#ifndef DS_CLEANUP_PER_TILE_CHECK
    CLEAN_CHECK(cleanup_fixture_readiness_calls==1);
#else
    CLEAN_CHECK(cleanup_fixture_readiness_calls==9);
#endif
    CleanupLower prepared;prepare_cleanup_lower(&prepared,0);
    CLEAN_CHECK(cleanup_lower_inside(&prepared,0,0) && cleanup_lower_inside(&prepared,11,7));
    CLEAN_CHECK(!cleanup_lower_inside(&prepared,-1,0) && !cleanup_lower_inside(&prepared,12,7));
    int lower_calls=cleanup_fixture_lower_calls;original_readable=NULL;
    CLEAN_CHECK(cleanup_render_footprints(renderer,&use) && cleanup_fixture_lower_calls==lower_calls);
    lower_frames[0]=saved_lower;
    cleanup_fixture_lower=NULL;cleanup_fixture_partial=0;
    free(s);snapshot_data=saved_snapshot;actor_data=saved_actors;current_frame_use=saved_use;render_frame=saved_frame;
    dirty_fill_rect=saved_fill;dirty_get_color=saved_get;dirty_set_color=saved_set;
    original_readable=saved_readable;
    free(transition_dirty.bits);memset(&transition_dirty,0,sizeof(transition_dirty));
    printf("producer transition cleanup: %d checks; failures=%d\n",checks,failures);return failures;
#undef CLEAN_CHECK
}
