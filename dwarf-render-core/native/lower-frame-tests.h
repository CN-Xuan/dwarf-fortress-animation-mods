/* Owned lower scene lifetime, producer gaps and context isolation. */
static int lower_frame_tests(void){
    int checks=0,failures=0;
#define LOWER_CHECK(c) do{++checks;if(!(c)){++failures;printf("lower frame line %d failed\n",__LINE__);}}while(0)
    RenderFrame prior=render_frame;render_frame=(RenderFrame){0};
    LowerFrame prior_lower[8];memcpy(prior_lower,lower_frames,sizeof(prior_lower));memset(lower_frames,0,sizeof(lower_frames));
    uint8_t vp[VIEWPORT_BYTES]={0},gps[GPS_RENDER_BYTES]={0};int32_t geometry[]={2,2,0,1,0,1};
    vp[0]=1;memcpy(vp+4,geometry,sizeof(geometry));memcpy(render_frame.viewport,vp,sizeof(vp));
    int32_t bg[4]={1,2,3,4},center[4]={5,0,0,0};void *arrays[FRAME_ARRAYS]={0};arrays[0]=bg;arrays[13]=center;
    memcpy(vp+0x28,arrays,sizeof(arrays));void *source=vp;memcpy(gps+0x20,&source,8);
    FrameKey key={0};memcpy(key.view,geometry,sizeof(geometry));key.z=68;
    uint8_t unchanged[VIEWPORT_BYTES];memcpy(unchanged,vp,sizeof(vp));
    LOWER_CHECK(prepare_lower_frames(gps,(void *)1,&key,1)==1);
    void *owned=NULL;memcpy(&owned,render_frame.gps+0x20,8);
    LOWER_CHECK(owned==lower_frames[0].viewport && lower_frames[0].valid);
    LOWER_CHECK(lower_frames[0].capacity==sizeof(bg)+sizeof(center));
    LOWER_CHECK(!memcmp(unchanged,vp,sizeof(vp)));
    const int32_t *copy;memcpy(&copy,(uint8_t *)owned+0x28,8);
    LOWER_CHECK(copy!=bg && copy[0]==1 && copy[3]==4);
    LOWER_CHECK(lower_visual_matches(vp,lower_frames));
    LOWER_CHECK(lower_cover_mask(1,2,2)==1 && lower_background_matches(vp,lower_frames));
    LOWER_CHECK(!lower_cover_mask(0,2,2)); /* Never rely on a stale copy. */
    bg[3]=0;LOWER_CHECK(!lower_background_matches(vp,lower_frames));bg[3]=4;
    center[0]=999;LOWER_CHECK(!lower_visual_matches(vp,lower_frames));center[0]=5;
    const char *row="42 0 0 1 0 3 100 1 0 1\n";
    Snapshot *main=parse_snapshot("",0),*below=parse_snapshot(row,strlen(row));
    LOWER_CHECK(main && below);
    if(main && below){
        main->floor_view_valid=1;main->view_z=key.z;main->lower_mask=1;main->lower[0]=below;
        below->depth=1;render_frame.key=key;
        LOWER_CHECK(visible_lower_steps(main,1,2,2)==1);
        LOWER_CHECK(visible_lower_steps(main,0,2,2)==0);
        below->units[0].x=1;LOWER_CHECK(visible_lower_steps(main,1,2,2)==0);
        FrameUse frame={.lower_mask=1};FrameUse *prior_use=current_frame_use;current_frame_use=&frame;
        LOWER_CHECK(lower_view_snapshot(main,lower_frames[0].viewport)==below);
        LOWER_CHECK(!lower_view_snapshot(main,lower_frames[1].viewport));
        main->view_z++;LOWER_CHECK(!lower_view_snapshot(main,lower_frames[0].viewport));
        current_frame_use=prior_use;free_snapshot(main);
    }else{free(main);free(below);}
    memset(bg,0,sizeof(bg));center[0]=99;
    prepare_lower_frames(gps,(void *)1,&key,0);
    LOWER_CHECK(copy[0]==1 && copy[3]==4);
    LOWER_CHECK(lower_frame_valid(lower_frames,&key,GetTickCount64()));
    prepare_lower_frames(gps,(void *)1,&key,1);
    LOWER_CHECK(lower_frames[0].valid && copy[0]==1);
    void *no_source=NULL;
    memcpy(gps+0x20,&no_source,8);memcpy(render_frame.gps,gps,sizeof(gps));
    LOWER_CHECK(prepare_lower_frames(gps,(void *)1,&key,1)==0);
    memcpy(&owned,render_frame.gps+0x20,8);
    LOWER_CHECK(!owned && !lower_frames[0].valid);
    memcpy(gps+0x20,&source,8);
    key.z++;
    prepare_lower_frames(gps,(void *)1,&key,0);
    LOWER_CHECK(!lower_frames[0].valid);
    bg[0]=7;prepare_lower_frames(gps,(void *)1,&key,1);
    LOWER_CHECK(lower_frames[0].valid);
    LOWER_CHECK(!lower_frame_valid(lower_frames,&key,lower_frames[0].timestamp+FRAME_TTL_MS+1));
    FrameKey pan=key;pan.x++;LOWER_CHECK(!lower_frame_valid(lower_frames,&pan,GetTickCount64()));
    pan=key;pan.epoch++;LOWER_CHECK(!lower_frame_valid(lower_frames,&pan,GetTickCount64()));
    void *bad=(void *)1;memcpy(vp+0x28+13*8,&bad,8);
    LOWER_CHECK(!capture_lower_frame(lower_frames,vp,&key));
    memcpy(vp+0x28,arrays,sizeof(arrays));
    int32_t clip=1;memcpy(vp+12,&clip,4);
    LOWER_CHECK(capture_lower_frame(lower_frames,vp,&key));
    LOWER_CHECK(*(int32_t *)(lower_frames[0].viewport+12)==1);
    LOWER_CHECK(!lower_cover_mask(1,2,2)); /* Lower clipping leaves a hole. */
    uint16_t narrow[4]={9,10,11,12};arrays[13]=NULL;arrays[51]=narrow;
    memcpy(vp+0x28,arrays,sizeof(arrays));LOWER_CHECK(capture_lower_frame(lower_frames,vp,&key));
    void *compacted[FRAME_ARRAYS];memcpy(compacted,lower_frames[0].viewport+0x28,sizeof(compacted));
    LOWER_CHECK(!compacted[13] && compacted[51] && !memcmp(compacted[51],narrow,sizeof(narrow)));
    arrays[13]=center;arrays[51]=NULL;memcpy(vp+0x28,arrays,sizeof(arrays));
    LOWER_CHECK(capture_lower_frame(lower_frames,vp,&key));
    memcpy(compacted,lower_frames[0].viewport+0x28,sizeof(compacted));
    LOWER_CHECK(compacted[13] && !compacted[51] && *(int32_t *)compacted[13]==99);
    prepare_lower_frames(gps,vp,&key,0);memcpy(&owned,render_frame.gps+0x20,8);
    LOWER_CHECK(owned==render_frame.viewport);
    for(int i=0;i<8;++i){free(lower_frames[i].storage);free(lower_frames[i].scratch);}
    memcpy(lower_frames,prior_lower,sizeof(prior_lower));render_frame=prior;
    printf("lower scene cache: %d checks; failures=%d\n",checks,failures);return failures;
#undef LOWER_CHECK
}
