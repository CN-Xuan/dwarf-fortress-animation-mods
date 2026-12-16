/* Offline only. All globals, viewports, buffers and import storage are local. */
static uint8_t *cache_fixture_base;
static Snapshot *cache_fixture_snapshot;
static int cache_fixture_draws,cache_fixture_errors,cache_fixture_drift;
static void cache_fixture_draw(void *renderer) {
    ++cache_fixture_draws;
    void *binding=*(void **)(cache_fixture_base+GPS_IMPORT_RVA);
    if(binding!=&frame_gps_pointer || *(void **)binding!=render_frame.gps ||
       *(void **)(render_frame.gps+0x18)!=render_frame.viewport ||
       !viewport_matches(cache_fixture_snapshot,render_frame.viewport) ||
       viewport_matches(cache_fixture_snapshot,(void *)123))++cache_fixture_errors;
    if(cache_fixture_drift)*(void **)(cache_fixture_base+GPS_IMPORT_RVA)=(void *)1;
}
static int frame_cache_fixture(void) {
    int checks=0,failures=0;
#define FRAME_CHECK(c) do{++checks;if(!(c)){++failures;printf("frame-cache fixture line %d failed\n",__LINE__);}}while(0)
    uint8_t *base=calloc(1,0x47400);
    _Alignas(8) uint8_t gps[GPS_RENDER_BYTES]={0},vp[VIEWPORT_BYTES]={0},renderer[0x188]={0},source[2048]={0};
    if(!base)return 1;
    HMODULE prior_module=smooth_module;void *prior_import=original_gps_import;RenderFn prior_render=original_render;
    RenderFrame prior_frame=render_frame;render_frame=(RenderFrame){0};LONG prior_epoch=frame_epoch;
    int32_t x=78,y=78,z=67,*px=&x,*py=&y,*pz=&z,dim=2,zoom=192;
    void *real_gps=gps,*real_vp=vp;memcpy(gps+0x18,&real_vp,8);
    *(void **)(base+GPS_IMPORT_RVA)=&real_gps;*(void **)(base+0x473f0)=&px;
    *(void **)(base+0x473e8)=&py;*(void **)(base+WINDOW_Z_IMPORT_RVA)=&pz;
    vp[0]=1;memcpy(vp+4,&dim,4);memcpy(vp+8,&dim,4);memcpy(renderer+0x184,&zoom,4);
    int32_t screenw=150,screenh=66;memcpy(gps+0x710,&screenw,4);memcpy(gps+0x714,&screenh,4);
    void *arrays[FRAME_ARRAYS];size_t used=0;
    for(int i=0;i<FRAME_ARRAYS;++i){size_t bytes=4*frame_array_width(i);arrays[i]=source+used;memset(source+used,i+1,bytes);used+=bytes;}
    memcpy(vp+0x28,arrays,sizeof(arrays));
    Snapshot *s=parse_snapshot("42 0 0 1\n",9);if(!s){free(base);return 1;}
    s->viewport=vp;s->viewport_slot=(const void *const *)(gps+0x18);
    smooth_module=(HMODULE)base;original_gps_import=&real_gps;original_render=cache_fixture_draw;
    cache_fixture_base=base;cache_fixture_snapshot=s;cache_fixture_draws=cache_fixture_errors=cache_fixture_drift=0;
    FrameUse use={0};uint8_t before_vp[VIEWPORT_BYTES],before_gps[GPS_RENDER_BYTES],before_source[2048];
    memcpy(before_vp,vp,sizeof(vp));memcpy(before_gps,gps,sizeof(gps));memcpy(before_source,source,sizeof(source));
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
#if DRC_ACTIONS /* profile */
    FRAME_CHECK(background_state(render_frame.viewport)==1 && !use.camera_pan);
#else /* DRC_ACTIONS */
    FRAME_CHECK(background_state(render_frame.viewport)==1);
#endif /* DRC_ACTIONS */
    for(int i=0;i<FRAME_ARRAYS;++i){FRAME_CHECK(render_frame.arrays[i]!=arrays[i]);FRAME_CHECK(!memcmp(render_frame.arrays[i],arrays[i],4*frame_array_width(i)));}
    FRAME_CHECK(!memcmp(before_vp,vp,sizeof(vp)) && !memcmp(before_gps,gps,sizeof(gps)) && !memcmp(before_source,source,sizeof(source)));
    /* The camera has never panned. A stale engine old center/upper buffer
     * must not be fed back as a newly observed previous frame. All fragments
     * of the current capture must share the immediately preceding capture. */
    {
        static const int visual[]={14,13,12,22,21,20,10,9,23};
        int32_t prior[9],raw_old[9];
        for(int j=0;j<9;++j){int i=visual[j];prior[j]=*(int32_t *)arrays[i];raw_old[j]=*(int32_t *)arrays[i+25];*(int32_t *)arrays[i]=9000+j;*(int32_t *)arrays[i+25]=7000+j;}
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        FRAME_CHECK(!render_frame.history_armed && !render_frame.history_ready);
        for(int j=0;j<9;++j){int i=visual[j];FRAME_CHECK(*(int32_t *)render_frame.arrays[i+25]==prior[j]);FRAME_CHECK(*(int32_t *)arrays[i+25]==7000+j);}
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        for(int j=0;j<9;++j){int i=visual[j];FRAME_CHECK(*(int32_t *)render_frame.arrays[i+25]==9000+j);*(int32_t *)arrays[i]=prior[j];*(int32_t *)arrays[i+25]=raw_old[j];}
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    }
    FRAME_CHECK(draw_render_frame(renderer,&use) && cache_fixture_draws==1 && !cache_fixture_errors);
    FRAME_CHECK(*(void **)(base+GPS_IMPORT_RVA)==&real_gps && !current_frame_use);
    FRAME_CHECK(!replay_viewport_matches(s,render_frame.viewport));
    x++;
    *(int32_t *)arrays[13]=1234;*(int32_t *)arrays[38]=9876;
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(*(int32_t *)render_frame.arrays[13]==1234 && *(int32_t *)render_frame.arrays[38]==9876);
#if DRC_ACTIONS /* profile */
    FRAME_CHECK(use.camera_pan && render_frame.camera_until>render_frame.timestamp);
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
    FRAME_CHECK(*(int32_t *)arrays[38]==9876);
    x+=3;*(int32_t *)arrays[13]=4321;
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(*(int32_t *)render_frame.arrays[38]==9876);
#if DRC_ACTIONS /* profile */
    z++;FRAME_CHECK(prepare_render_frame(renderer,s,&use) && !use.camera_pan);
#else /* DRC_ACTIONS */
    z++;FRAME_CHECK(prepare_render_frame(renderer,s,&use));
#endif /* DRC_ACTIONS */
    FRAME_CHECK(*(int32_t *)render_frame.arrays[38]==9876);
    x-=3;z--;FRAME_CHECK(prepare_render_frame(renderer,s,&use));
#if DRC_ACTIONS /* profile */
    int32_t pixel_pan=8;memcpy(renderer+0x170,&pixel_pan,4);
    FRAME_CHECK(prepare_render_frame(renderer,s,&use) && use.camera_pan);
    render_frame.camera_until=GetTickCount64();
    FRAME_CHECK(prepare_render_frame(renderer,s,&use) && !use.camera_pan);
    pixel_pan=0;memcpy(renderer+0x170,&pixel_pan,4);
    FRAME_CHECK(prepare_render_frame(renderer,s,&use) && use.camera_pan);
#else /* DRC_ACTIONS */
#endif /* DRC_ACTIONS */
    *(int32_t *)arrays[0]=99;void *bad=(void *)1;memcpy(vp+0x38,&bad,8);
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(*(int32_t *)render_frame.arrays[0]!=99 && render_frame.valid);
    memcpy(vp+0x38,&arrays[2],8);
    memset(arrays[0],0,16);FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(background_state(vp)==0 && background_state(render_frame.viewport)==1);
    /* Live foreground can advance while the producer's background is empty.
     * Replaying the old creature grid then paints a second, stale creature. */
    {
        int32_t saved[4];memcpy(saved,arrays[13],sizeof(saved));
        ((int32_t *)arrays[13])[0]=0;((int32_t *)arrays[13])[1]=123456;
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        FRAME_CHECK(use.foreground_transition && !use.visual_rejected && *(void **)(base+GPS_IMPORT_RVA)==&real_gps);
        memcpy(arrays[13],saved,sizeof(saved));
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        /* Also cover a foreground change after preparation, before drawing. */
        ((int32_t *)arrays[13])[0]=0;
        FRAME_CHECK(!draw_render_frame(renderer,&use));
        FRAME_CHECK(use.visual_rejected && !current_frame_use && *(void **)(base+GPS_IMPORT_RVA)==&real_gps);
        FRAME_CHECK(cache_fixture_draws==1);
        memcpy(arrays[13],saved,sizeof(saved));
    }
    int32_t cursor=999;memcpy(vp+0x1c,&cursor,4);memcpy(vp+0x20,&cursor,4);
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(draw_render_frame(renderer,&use) && cache_fixture_draws==2 && !cache_fixture_errors);
    /* The engine may rotate the viewport slot without changing any tiles.
     * Content-equivalent rotation must keep the cached animation working. */
    {
        _Alignas(8) uint8_t rotated[VIEWPORT_BYTES];memcpy(rotated,vp,sizeof(rotated));
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        *(void **)(gps+0x18)=rotated;
        FRAME_CHECK(draw_render_frame(renderer,&use) && cache_fixture_draws==3 && !use.visual_rejected);
        *(void **)(gps+0x18)=vp;
        FRAME_CHECK(prepare_render_frame(renderer,s,&use));
        int32_t different=3;memcpy(rotated+4,&different,4);*(void **)(gps+0x18)=rotated;
        FRAME_CHECK(!draw_render_frame(renderer,&use) && use.visual_rejected && cache_fixture_draws==3);
        *(void **)(gps+0x18)=vp;
    }
    x++;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));x--;
    y++;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));y--;
    z++;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));z--;
    zoom=160;memcpy(renderer+0x184,&zoom,4);FRAME_CHECK(!prepare_render_frame(renderer,s,&use));zoom=192;memcpy(renderer+0x184,&zoom,4);
    int32_t shift=1;memcpy(renderer+0x170,&shift,4);FRAME_CHECK(!prepare_render_frame(renderer,s,&use));shift=0;memcpy(renderer+0x170,&shift,4);
    screenw++;memcpy(gps+0x710,&screenw,4);FRAME_CHECK(!prepare_render_frame(renderer,s,&use));screenw--;memcpy(gps+0x710,&screenw,4);
    shift=1;memcpy(vp+12,&shift,4);FRAME_CHECK(!prepare_render_frame(renderer,s,&use));shift=0;memcpy(vp+12,&shift,4);
    render_frame.timestamp=GetTickCount64()-FRAME_TTL_MS-1;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));render_frame.timestamp=GetTickCount64();
    render_frame.timestamp=GetTickCount64()-FRAME_TTL_MS-1;
    ((int32_t *)arrays[0])[0]=77;((int32_t *)arrays[13])[0]=987654;((int32_t *)arrays[38])[0]=333333;
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    FRAME_CHECK(((int32_t *)render_frame.arrays[38])[0]==987654);
    FRAME_CHECK(((int32_t *)arrays[38])[0]==333333);
    memset(arrays[0],0,16);
    InterlockedIncrement(&frame_epoch);FRAME_CHECK(!prepare_render_frame(renderer,s,&use));InterlockedExchange(&frame_epoch,prior_epoch);
    vp[0]=0;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));vp[0]=1;
    *(void **)(base+GPS_IMPORT_RVA)=NULL;FRAME_CHECK(!prepare_render_frame(renderer,s,&use));*(void **)(base+GPS_IMPORT_RVA)=&real_gps;
    FRAME_CHECK(prepare_render_frame(renderer,s,&use));
    *(void **)(base+GPS_IMPORT_RVA)=(void *)1;FRAME_CHECK(!draw_render_frame(renderer,&use) && *(void **)(base+GPS_IMPORT_RVA)==(void *)1);*(void **)(base+GPS_IMPORT_RVA)=&real_gps;
    cache_fixture_drift=1;FRAME_CHECK(draw_render_frame(renderer,&use) && restart_required && *(void **)(base+GPS_IMPORT_RVA)==(void *)1);
    FRAME_CHECK(!memcmp(before_gps,gps,sizeof(gps)) && *(void **)(gps+0x18)==real_vp);
    /* An open sky needs a freshly covered lower stack, never a replay. */
    {
        LowerFrame prior_lower[8];memcpy(prior_lower,lower_frames,sizeof(prior_lower));
        memset(lower_frames,0,sizeof(lower_frames));
        cache_fixture_drift=0;*(void **)(base+GPS_IMPORT_RVA)=&real_gps;
        int32_t geometry[]={2,2,0,1,0,1},floor_bg[]={1,2,3,4},actors[]={0,0,17,0};
        _Alignas(8) uint8_t floor_vp[VIEWPORT_BYTES]={1};
        void *below=floor_vp,*planes[FRAME_ARRAYS]={0};planes[0]=floor_bg;planes[13]=actors;
        memcpy(floor_vp+4,geometry,sizeof(geometry));memcpy(vp+4,geometry,sizeof(geometry));
        memcpy(floor_vp+0x28,planes,sizeof(planes));memcpy(gps+0x20,&below,sizeof(below));
        const char *row="42 1 0 1 0 3 100 -1 0 1\n";
        Snapshot *moving=parse_snapshot(row,strlen(row));FRAME_CHECK(valid_lower_snapshot(moving));
        if(moving){
            s->floor_view_valid=1;s->view_x=x;s->view_y=y;s->view_z=z;
            s->lower_mask=1;s->lower[0]=moving;moving->depth=1;
            FRAME_CHECK(prepare_render_frame(renderer,s,&use) && use.fresh_capture &&
                use.lower_cover==1 && use.lower_mask==1 && background_state(render_frame.viewport)==0);
            int draws=cache_fixture_draws;
            FRAME_CHECK(draw_render_frame(renderer,&use) && cache_fixture_draws==draws+1);
            s->view_x=++x;
            FRAME_CHECK(prepare_render_frame(renderer,s,&use) && use.camera_pan && use.lower_mask);
            FRAME_CHECK(draw_render_frame(renderer,&use) && use.lower_mask && cache_fixture_draws==draws+2);
            FRAME_CHECK(prepare_render_frame(renderer,s,&use));
            actors[2]=20;
            FRAME_CHECK(!draw_render_frame(renderer,&use) && use.visual_rejected);
            actors[2]=17;
            FRAME_CHECK(prepare_render_frame(renderer,s,&use));
            floor_bg[3]=0;
            FRAME_CHECK(!draw_render_frame(renderer,&use) && use.visual_rejected);
            FRAME_CHECK(!prepare_render_frame(renderer,s,&use) && use.visual_rejected);
            floor_bg[3]=4;actors[2]=0;
            FRAME_CHECK(!prepare_render_frame(renderer,s,&use) && use.visual_rejected);
            actors[2]=17;s->lower_mask=0;
            FRAME_CHECK(!prepare_render_frame(renderer,s,&use));
            s->lower_mask=1;s->view_z++;
            FRAME_CHECK(!prepare_render_frame(renderer,s,&use));
            s->view_z=z;
            FRAME_CHECK(prepare_render_frame(renderer,s,&use));
            ((int32_t *)arrays[0])[1]=77;
            FRAME_CHECK(!draw_render_frame(renderer,&use) && use.visual_rejected && cache_fixture_draws==draws+2);
            FRAME_CHECK(prepare_render_frame(renderer,s,&use) && !use.lower_cover && use.lower_mask);
            free(moving);s->lower[0]=NULL;
        }
        for(int i=0;i<8;++i){free(lower_frames[i].storage);free(lower_frames[i].scratch);}
        memcpy(lower_frames,prior_lower,sizeof(lower_frames));
    }
    free(render_frame.terrain.work);free(render_frame.storage);free(render_frame.scratch);render_frame=prior_frame;smooth_module=prior_module;original_gps_import=prior_import;original_render=prior_render;
    InterlockedExchange(&frame_epoch,prior_epoch);InterlockedExchange(&enabled,0);InterlockedExchange(&restart_required,0);error_text[0]=0;
    cache_fixture_base=NULL;cache_fixture_snapshot=NULL;free(s);free(base);
    printf("owned frame-cache fixture: %d checks; failures=%d\n",checks,failures);return failures;
#undef FRAME_CHECK
}
