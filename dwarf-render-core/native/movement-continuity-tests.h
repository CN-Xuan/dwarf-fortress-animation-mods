static int motion_fixture_active;
static MotionResult *motion_fixture_get(void *m,MotionResult *out,const void *vp,uint8_t layer,int x,int y){
    (void)m;(void)vp;(void)y;
    *out=layer==1?(MotionResult){.active=motion_fixture_active && x==10,.sx=9,.sy=20,.progress=.5f,.movement_id=77}:
        (MotionResult){.active=1,.sx=99,.sy=99,.progress=.2f,.movement_id=999};return out;
}
static int movement_continuity_tests(void){
    int checks=0,failures=0;
#define MOTION_CHECK(c) do{++checks;if(!(c)){++failures;printf("movement continuity line %d failed\n",__LINE__);}}while(0)
    RenderFrame saved_frame=render_frame;Snapshot *saved_snapshot=snapshot_data,*saved_actors=actor_data;
    FrameUse *saved_use=current_frame_use;HMODULE saved_module=smooth_module;GetMovementFn saved_get=original_get_movement;
    void **saved_copy=copy_slot,**saved_copy_ex=copy_ex_slot,**saved_tick=tick_slot;LONG saved_enabled=enabled;
    memset(motion_tracks,0,sizeof(motion_tracks));render_frame=(RenderFrame){0};
    Unit unit={.id=42,.x=10,.y=20,.side=1,.retarget_ok=1,.gait=QUADRUPED_GAIT};MotionTrack track={.texpos=100};MotionResult out;
    MotionResult raw={.active=1,.sx=9,.sy=20,.progress=0,.movement_id=77},empty={.progress=1};
    MOTION_CHECK(!recover_center_motion(&track,&raw,10,20,&unit,100,&out));
    MOTION_CHECK(recover_center_motion(&track,&empty,10,20,&unit,150,&out));
    MOTION_CHECK(out.active && near_float(out.sx,9) && near_float(out.progress,.5f));
    float before=out.sx+(10-out.sx)*motion_progress(170,100);
    MOTION_CHECK(recover_center_motion(&track,&empty,11,20,&unit,170,&out));
    MOTION_CHECK(out.progress==0 && near_float(out.sx,before) && out.movement_id>>63);
    raw.sx=10;raw.progress=.5f;raw.movement_id=78;
    MOTION_CHECK(recover_center_motion(&track,&raw,11,20,&unit,270,&out) && !out.active && out.progress==1);
    MOTION_CHECK(recover_center_motion(&track,&raw,12,20,&unit,280,&out) && near_float(out.sx,11));
    MOTION_CHECK(!recover_center_motion(&track,&empty,100,20,&unit,290,&out));
    track=(MotionTrack){.texpos=100};raw=(MotionResult){.active=1,.sx=9,.sy=20,.progress=.5f,.movement_id=77};
    recover_center_motion(&track,&raw,10,20,&unit,100,&out);track.seen=GetTickCount64()-FRAME_TTL_MS-1;
    MOTION_CHECK(!recover_center_motion(&track,&empty,11,20,&unit,150,&out) && !track.motion.active);
    Unit other=unit;other.id=43;
    MOTION_CHECK(!recover_center_motion(&track,&empty,12,20,&other,160,&out) && track.id==43);
    {
        Unit walker={.id=42,.side=1,.retarget_ok=1};
        MotionTrack stride={.texpos=100};
        MotionResult first={.active=1,.sx=9,.sy=20,.progress=0,.movement_id=81};
        MotionResult next={.active=1,.sx=10,.sy=20,.progress=0,.movement_id=82};
        recover_center_motion(&stride,&first,10,20,&walker,100,&out);
        float previous=motion_progress(150,100);
        MOTION_CHECK(stride.walking.side==1 && !stride.walking.duration);
        recover_center_motion(&stride,&next,11,20,&walker,150,&out);
        MOTION_CHECK(out.active && out.progress==0 && near_float(out.sx,9+previous) && out.sy==20);
        MOTION_CHECK(stride.walking.side==-1 && stride.walking.duration==56);
        MOTION_CHECK(fabs(tracked_lean(&stride.walking,0)-step_angle(previous,1,1))<0.0001);
        uint64_t id=out.movement_id;
        recover_center_motion(&stride,&next,11,20,&walker,175,&out);
        MOTION_CHECK(id==out.movement_id && out.progress>.4f && stride.walking.side==-1);
        previous=tracked_progress(&stride,200);
        float x=out.sx+(11-out.sx)*previous;
        double lean=tracked_lean(&stride.walking,previous);
        recover_center_motion(&stride,&empty,11,21,&walker,200,&out);
        MOTION_CHECK(stride.walking.side==1 && out.movement_id!=id && near_float(out.sx,x) && out.sy==20);
        MOTION_CHECK(fabs(tracked_lean(&stride.walking,0)-lean)<0.0001);
        recover_center_motion(&stride,&empty,11,21,&walker,255,&out);
        MOTION_CHECK(out.active && out.progress>.99f);
        recover_center_motion(&stride,&empty,11,21,&walker,256,&out);
        MOTION_CHECK(!out.active && out.progress==1 && tracked_lean(&stride.walking,1)==0);
        recover_center_motion(&stride,&empty,11,21,&walker,350,&out);
        MOTION_CHECK(!out.active && stride.start==200);
        next.sx=11;next.sy=21;
        recover_center_motion(&stride,&next,12,21,&walker,360,&out);
        MOTION_CHECK(!stride.walking.duration && out.movement_id==82);
        MotionTrack distant=stride;
        MOTION_CHECK(!start_walking_handoff(&distant,&walker,15,21,380));
        MotionTrack floor=stride;floor.walking=(WalkingStep){0};
        MOTION_CHECK(!start_walking_handoff(&floor,&walker,13,21,380));
        walker.gait=QUADRUPED_GAIT;
        MOTION_CHECK(!start_walking_handoff(&stride,&walker,13,21,380));
    }
    memset(lower_motions,0,sizeof(lower_motions));
    Unit lower_unit={.id=72,.x=10,.y=20,.side=-1,.floor_serial=1,.floor_dx=-1};
    out=(MotionResult){.active=1,.sx=9,.sy=20,.progress=.5f,.movement_id=127};
    lower_center_motion(&out,&lower_unit,99,1,100);
    uint64_t lower_id=out.movement_id;
    MOTION_CHECK(out.active && out.progress==0 && lower_id!=127 && near_float(out.sx,9));
    lower_center_motion(&out,&lower_unit,99,1,150);
    MOTION_CHECK(out.active && near_float(out.progress,.5f) && out.movement_id==lower_id);
    render_frame.key.x=1;lower_unit.x=9;
    out=(MotionResult){.progress=1};lower_center_motion(&out,&lower_unit,99,1,160);
    MOTION_CHECK(out.active && near_float(out.sx,8) && out.progress>.5f && out.movement_id==lower_id);
    out=(MotionResult){.progress=1};lower_center_motion(&out,&lower_unit,100,1,165);
    MOTION_CHECK(!out.active); /* A different sprite cannot inherit the step. */
    render_frame.key.x=2;lower_unit.x=8;
    out=(MotionResult){.progress=1};lower_center_motion(&out,&lower_unit,99,1,170);
    MOTION_CHECK(out.active && near_float(out.sx,7) && out.progress>.6f && out.movement_id==lower_id);
    render_frame.key.z++;
    out=(MotionResult){.progress=1};lower_center_motion(&out,&lower_unit,99,1,180);
    MOTION_CHECK(!out.active);
    render_frame.key=(FrameKey){0};
    {
        const char steps[]="71 4 2 1 1 3 100 -1 0 19\n72 6 2 -1 0 2 100 1 0 20\n73 8 2 1 1 1 60 0 -1 21\n";
        Snapshot *below=parse_snapshot(steps,sizeof(steps)-1);
        MOTION_CHECK(valid_lower_snapshot(below));
        if(below){
            below->depth=2;
            Unit a=below->units[0],b=below->units[1];
            /* The actors share a texture and walk in opposite directions.
             * Preserve the event across a pixel pan and a paused tick. */
            lower_center_motion(&out,&a,123,2,60);uint64_t first=out.movement_id;
            MOTION_CHECK(out.active && out.progress==0 && out.sx==3);
            lower_center_motion(&out,&b,123,2,65);uint64_t second=out.movement_id;
            MOTION_CHECK(out.active && out.sx==7 && first!=second);
            render_frame.key.ox=12;
            lower_center_motion(&out,&a,123,2,110);
            MOTION_CHECK(out.active && out.movement_id==first && near_float(out.progress,.5f));
            lower_center_motion(&out,&a,123,2,110);
            MOTION_CHECK(out.active && out.movement_id==first && near_float(out.progress,.5f));
            a.x++;a.floor_serial++;
            lower_center_motion(&out,&a,123,2,110);
            MOTION_CHECK(out.active && near_float(out.sx,3.5f) && out.movement_id!=first);
            lower_center_motion(&out,&b,123,2,180);
            MOTION_CHECK(!out.active && out.progress==1);
            lower_center_motion(&out,&b,123,2,210);
            MOTION_CHECK(!out.active); /* Do not restart a repeated serial. */
            Proxy p[]={
                {.layer=1,.sx=3,.sy=2,.tx=4,.ty=2,.texpos=123,.texture=(void *)1,.progress=.35f,.movement_id=first},
                {.layer=1,.sx=7,.sy=2,.tx=6,.ty=2,.texpos=123,.texture=(void *)1,.progress=.35f,.movement_id=second},
                {.layer=1,.sx=8,.sy=1,.tx=8,.ty=2,.texpos=124,.texture=(void *)2,.progress=.35f,.movement_id=3}
            };
            Context c={0};
            MOTION_CHECK(prepare_draws(&c,p,3,0,0,32,below,10));
            if(c.count==3){
                MOTION_CHECK(c.draws[0].eligible && !c.draws[0].angle && !c.draws[0].lift);
                MOTION_CHECK(c.draws[1].eligible && !c.draws[1].angle && (DRC_ACTIONS || c.draws[1].lift>0));
                MOTION_CHECK(c.draws[2].eligible && (DRC_ACTIONS || fabs(fabs(c.draws[2].angle)-6.0)<.001));
            }
            free_draws(&c);free(below);
        }
        render_frame.key=(FrameKey){0};
    }
    {
        const char cat_wire[]="44 10 20 -1 0 2\n";
        Snapshot *cat=parse_snapshot(cat_wire,sizeof(cat_wire)-1);
        Proxy proxies[]={
            {.layer=1,.sx=9,.sy=20,.tx=10,.ty=20,.texpos=100,.progress=.4f,.texture=(void *)5,.movement_id=12},
            {.layer=8,.sx=9,.sy=19,.tx=10,.ty=19,.texpos=700,.progress=.4f,.texture=(void *)6,.movement_id=12},
            {.layer=8,.sx=9,.sy=20,.tx=10,.ty=20,.texpos=701,.progress=.4f,.texture=(void *)7,.movement_id=12},
        };
        Context context={0};head_status_count=1;head_status_tiles[0]=700;
        MOTION_CHECK(cat && prepare_draws(&context,proxies,3,0,0,48,cat,10));
        if(context.count==3){
            MOTION_CHECK(context.draws[1].bubble && context.draws[1].angle==0 && (DRC_ACTIONS ? context.draws[1].lift==0 : context.draws[1].lift>8));
            MOTION_CHECK(context.draws[0].lift==context.draws[1].lift && !context.draws[2].eligible);
        }
        head_status_count=0;free_draws(&context);free_snapshot(cat);
    }
    int dim=32;memcpy(render_frame.viewport+4,&dim,4);memcpy(render_frame.viewport+8,&dim,4);
    int32_t center[32*32]={0};center[10*32+20]=100;center[20*32+20]=200;render_frame.arrays[13]=center;
    FrameUse use={0};current_frame_use=&use;
    const char citizens[]="42 10 20 1 1\n43 20 20 -1 1\n",actors[]="42 10 20 1\n43 20 20 1\n900 10 20 1\n";
    snapshot_data=parse_snapshot(citizens,sizeof(citizens)-1);actor_data=parse_snapshot(actors,sizeof(actors)-1);
    MOTION_CHECK(snapshot_data && actor_data);
    if(snapshot_data && actor_data){
        MotionTrack *known=bind_motion(42,&(VisibleTexture){.texpos=100,.count=1});
        *known=(MotionTrack){.texpos=100,.id=42,.tx=10,.ty=20,.seen=GetTickCount64(),.key=render_frame.key};Unit found;
        MOTION_CHECK(resolve_visual_unit(snapshot_data,100,10,20,&found) && found.id==42);
        center[10*32+20]=999;use.motion_prepared=0;
        MOTION_CHECK(!resolve_visual_unit(snapshot_data,999,10,20,&found));
        center[10*32+20]=100;center[20*32+20]=100;use.motion_prepared=0;
        MOTION_CHECK(!resolve_visual_unit(snapshot_data,100,10,20,&found));
        MOTION_CHECK(resolve_visual_unit(snapshot_data,100,20,20,&found) && found.id==43);
        free(actor_data);const char one[]="42 10 20 1\n";actor_data=parse_snapshot(one,sizeof(one)-1);
        center[20*32+20]=0;use.motion_prepared=0;memset(motion_tracks,0,sizeof(motion_tracks));
        uint8_t *base=calloc(1,0x57080);MOTION_CHECK(base!=NULL);
        if(base){
            smooth_module=(HMODULE)base;uint32_t *manager=(uint32_t *)(base+0x57050);*manager=150;
            void *a=(void *)copy_wrapper,*b=(void *)copy_ex_wrapper,*c=(void *)tick_wrapper;
            copy_slot=&a;copy_ex_slot=&b;tick_slot=&c;enabled=1;original_get_movement=motion_fixture_get;motion_fixture_active=1;
#if DRC_ACTIONS
            const char pose_row[]="42 10 20 -3000\n";
            WorkSnapshot *previous_work=work_data;
            work_data=parse_work_snapshot(pose_row,sizeof(pose_row)-1);
            MOTION_CHECK(work_data!=NULL);
            snapshot_data->floor_view_valid=1;

            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.progress==.5f && out.movement_id==77);
            use.camera_pan=1;use.foreground_transition=1;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.progress==.5f && out.movement_id==77);
            use.camera_pan=0;use.foreground_transition=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
            MOTION_CHECK(out.active && out.sx==99 && out.sy==99 && out.progress==.2f && out.movement_id==999);
            motion_fixture_active=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && out.sx==10 && out.sy==20 && out.progress==1 &&
                out.movement_id==(STATIONARY_POSE_FLAG|42));

            free(work_data);work_data=previous_work;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(!out.active && out.movement_id==77);
#else
            int32_t designations[32*32]={0};render_frame.arrays[23]=designations;
            head_status_count=1;head_status_tiles[0]=700;designations[10*32+19]=700;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.active && near_float(out.sx,9) && near_float(out.sy,19) && out.progress==.5f);
            MOTION_CHECK(!out.inherited && out.movement_id==77);
            get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
            MOTION_CHECK(out.active && out.inherited && out.movement_id==77 && near_float(out.sy,19));
            snapshot_data->floor_view_valid=1;
            use.camera_pan=1;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && near_float(out.sx,9) && near_float(out.progress,.5f));
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.active && near_float(out.sy,19) && out.movement_id==77);
            /* Pixel scrolling must preserve the source, phase and actor. */
            render_frame.key.ox=7;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && near_float(out.sx,9) && near_float(out.progress,.5f));
            /* A one-cell camera move translates both ends, not the phase. */
            render_frame.key.x=1;snapshot_data->view_x=1;
            snapshot_data->units[0].x=9;actor_data->units[0].x=9;
            center[10*32+20]=0;center[9*32+20]=100;use.motion_prepared=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,9,20);
            MOTION_CHECK(out.active && near_float(out.sx,8) && near_float(out.progress,.5f) && out.movement_id==77);
            /* A real step during the pan starts at the prior visible point. */
            snapshot_data->units[0].x=10;actor_data->units[0].x=10;
            center[9*32+20]=0;center[10*32+20]=100;use.motion_prepared=0;*manager=175;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && near_float(out.sx,8+motion_progress(175,100)) && out.progress==0);
            /* A fresh stationary association ignores bogus camera motion. */
            memset(motion_tracks,0,sizeof(motion_tracks));
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(!out.active && out.sx==10);
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(!out.active && out.sx==10);
            /* Mismatched camera samples and torn foreground remain guarded. */
            snapshot_data->view_x=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(!out.active && out.progress==1);
            snapshot_data->view_x=1;use.foreground_transition=1;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(!out.active && out.progress==1);
            use.foreground_transition=0;
            {
                /* Actors 52 and 8244 even collide in the actor hash. All three
                 * share one texture, and 52 has occupancy but no gait row. */
                const char gait_rows[]="8244 16 20 -1 1 2\n67 24 20 1 1 2\n";
                const char occupancy_rows[]="52 10 20 1\n8244 16 20 1\n67 24 20 1\n";
                Snapshot *previous_snapshot=snapshot_data,*previous_actors=actor_data;
                snapshot_data=parse_snapshot(gait_rows,sizeof(gait_rows)-1);
                actor_data=parse_snapshot(occupancy_rows,sizeof(occupancy_rows)-1);
                MOTION_CHECK(snapshot_data && actor_data);
                if(snapshot_data && actor_data){
                    snapshot_data->floor_view_valid=1;render_frame.key=(FrameKey){0};
                    use.camera_pan=0;*manager=150;
                    memset(motion_tracks,0,sizeof(motion_tracks));
                    center[16*32+20]=center[24*32+20]=100;use.motion_prepared=0;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(out.active && out.progress==.5f && out.movement_id==77);
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
                    MOTION_CHECK(out.active && out.movement_id==999); /* No pan yet, leave producer untouched. */
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,16,20);
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,24,20);
                    MOTION_CHECK(!bound_motion(100) && motion_track(52,100,0)!=motion_track(8244,100,0));
                    use.camera_pan=1;render_frame.key.x=snapshot_data->view_x=1;
                    actor_data->units[0].x=9;
                    actor_data->units[1].x=snapshot_data->units[0].x=15;
                    actor_data->units[2].x=snapshot_data->units[1].x=23;
                    center[10*32+20]=center[16*32+20]=center[24*32+20]=0;
                    center[9*32+20]=center[15*32+20]=center[23*32+20]=100;use.motion_prepared=0;
                    LONG64 prev_smooth=camera_pan_smooth_moves,prev_shared=camera_pan_shared_moves;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,9,20);
                    MOTION_CHECK(out.active && out.sx==8 && out.progress==.5f && out.movement_id==77);
                    MOTION_CHECK(camera_pan_smooth_moves>prev_smooth && camera_pan_shared_moves>prev_shared);
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,15,20);
                    MOTION_CHECK(!out.active && out.sx==15);
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,23,19);
                    MOTION_CHECK(!out.active && out.progress==1);
                    /* Real moves in opposite directions while panning. */
                    *manager=200;
                    actor_data->units[0].x=10;
                    actor_data->units[1].x=snapshot_data->units[0].x=16;
                    actor_data->units[2].x=snapshot_data->units[1].x=22;
                    center[9*32+20]=center[15*32+20]=center[23*32+20]=0;
                    center[10*32+20]=center[16*32+20]=center[22*32+20]=100;use.motion_prepared=0;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    uint64_t plain_id=out.movement_id;
                    MOTION_CHECK(out.active && out.sx==9 && out.progress==0 && (plain_id&RECOVERED_MOTION_FLAG));
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,16,20);
                    uint64_t pet_id=out.movement_id;
                    MOTION_CHECK(out.active && out.sx==15 && out.progress==0 && pet_id!=plain_id);
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,22,20);
                    MOTION_CHECK(out.active && out.sx==23 && out.movement_id!=pet_id && out.movement_id!=plain_id);
                    *manager=225;
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
                    MOTION_CHECK(out.active && out.inherited && out.sx==9 && out.sy==19 && out.movement_id==plain_id);
                    get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
                    MOTION_CHECK(out.active && !out.inherited && out.sy==19 && out.movement_id==plain_id);
                    designations[10*32+19]=701;
                    get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
                    MOTION_CHECK(out.movement_id==999); /* Terrain order remains independent. */
                    designations[10*32+19]=700;
                    /* Stale or ambiguous occupancy never drives translation. */
                    actor_data->timestamp=GetTickCount64()-SNAPSHOT_TTL_MS-1;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(!out.active);
                    actor_data->timestamp=GetTickCount64();actor_data->units[1].x=10;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(!out.active);
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
                    MOTION_CHECK(!out.active);
                    actor_data->units[1].x=16;
                    /* A stale producer result cannot restart the step on release. */
                    use.camera_pan=0;*manager=250;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(out.active && out.movement_id==plain_id && out.progress==.5f);
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
                    MOTION_CHECK(out.active && out.inherited && out.movement_id==plain_id && out.progress==.5f);
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,16,20);
                    MOTION_CHECK(out.active && out.movement_id==pet_id && out.progress==.5f);
                    *manager=300;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(!out.active && out.progress==1);
                    get_movement_wrapper(manager,&out,render_frame.viewport,4,10,19);
                    MOTION_CHECK(!out.active && out.progress==1);
                    /* A temporary floor row must not trigger a flat step at a
                     * blocked ramp. Keep the event after that row expires. */
                    const char smooth_ramp[]="52 11 20 1 1 3 100 -2 0 950\n";
                    Snapshot *temporary=parse_snapshot(smooth_ramp,sizeof(smooth_ramp)-1);
                    MOTION_CHECK(temporary!=NULL);
                    if(temporary){
                        Snapshot *normal=snapshot_data;snapshot_data=temporary;
                        temporary->floor_view_valid=1;temporary->view_x=1;
                        actor_data->units[0].x=11;use.camera_pan=1;
                        center[11*32+20]=100;use.motion_prepared=0;
                        get_movement_wrapper(manager,&out,render_frame.viewport,1,11,20);
                        MOTION_CHECK(!out.active);
                        center[10*32+20]=0;use.motion_prepared=0;
                        get_movement_wrapper(manager,&out,render_frame.viewport,1,11,20);
                        uint64_t event=out.movement_id;
                        MOTION_CHECK(out.active && out.sx==10 && (event&MOTION_KIND_MASK)==RAMP_MOTION_KIND);
                        snapshot_data=normal;free_snapshot(temporary);
                        actor_data->units[0].x=10;render_frame.key.x=snapshot_data->view_x=2;
                        center[11*32+20]=0;center[10*32+20]=100;use.motion_prepared=0;*manager=350;
                        get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                        MOTION_CHECK(out.active && out.sx==9 && out.progress==.5f && out.movement_id==event);
                        use.camera_pan=0;*manager=375;
                        get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                        MOTION_CHECK(out.active && out.progress>.8f && out.movement_id==event);
                    }
                    /* New occupant at the same coordinate cannot inherit actor 52. */
                    actor_data->units[0].id=53;use.camera_pan=1;
                    get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                    MOTION_CHECK(!out.active && out.sx==10);
                    center[16*32+20]=center[22*32+20]=0;use.motion_prepared=0;
                }
                free_snapshot(snapshot_data);free_snapshot(actor_data);
                snapshot_data=previous_snapshot;actor_data=previous_actors;
            }
            render_frame.key=(FrameKey){0};snapshot_data->view_x=0;
            snapshot_data->floor_view_valid=0;*manager=150;
            memset(motion_tracks,0,sizeof(motion_tracks));
            use.camera_pan=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && out.movement_id==77);
            motion_fixture_active=0;*manager=250;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(!out.active);
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
            const char work_row[]="42 10 20 -3000\n";
            WorkSnapshot *previous_work=work_data;
            work_data=parse_work_snapshot(work_row,sizeof(work_row)-1);
            snapshot_data->floor_view_valid=1;
            center[20*32+20]=100;use.motion_prepared=0;
            get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
            MOTION_CHECK(out.active && out.movement_id==(STATIONARY_POSE_FLAG|42));
            free(work_data);work_data=previous_work;
            snapshot_data->floor_view_valid=0;
            center[20*32+20]=0;use.motion_prepared=0;
#endif /* DRC_ACTIONS */
            get_movement_wrapper(manager,&out,(void *)123,8,10,19);
            MOTION_CHECK(out.active && out.sx==99 && out.movement_id==999);
            get_movement_wrapper(manager,&out,render_frame.viewport,7,10,19);
            MOTION_CHECK(out.active && out.sx==99 && out.movement_id==999);
            foot_status_count=2;foot_status_tiles[0]=500;foot_status_tiles[1]=501;
            MOTION_CHECK(is_foot_status(500) && is_foot_status(501) && !is_foot_status(0) && !is_foot_status(502));
            designations[10*32+20]=500;motion_fixture_active=1;*manager=300;
            memset(motion_tracks,0,sizeof(motion_tracks));
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.progress==.5f && out.movement_id==77 && !out.inherited);
            /* Snapshot moves first; producer still displays the prior cell. */
            actor_data->units[0].x=11;snapshot_data->units[0].x=11;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.movement_id==77);
            actor_data->units[0].x=10;snapshot_data->units[0].x=10;
            /* Prone/noncitizen actors still follow the unmodified center. */
            Snapshot *citizen_snapshot=snapshot_data;snapshot_data=NULL;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.movement_id==77);
            snapshot_data=citizen_snapshot;
            head_status_count=1;head_status_tiles[0]=700;
            designations[10*32+19]=700;snapshot_data=NULL;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==19 && out.movement_id==77 && !out.inherited);
            actor_data->units[0].x=11;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==19 && out.movement_id==77);
            actor_data->units[0].x=10;
            designations[10*32+19]=701;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.sx==99 && out.movement_id==999);
            snapshot_data=citizen_snapshot;
#if DRC_ACTIONS /* profile */
#else /* DRC_ACTIONS */
            /* Terrain designations share layer 8 with status bubbles. A
             * normal walking snapshot must not attach them to the unit below.
             * The previous unknown-glyph check used snapshot_data=NULL and
             * therefore did not exercise the visual-unit fallback. */
#endif /* DRC_ACTIONS */
            const int32_t terrain_glyphs[]={0,701,702};
            LONG64 bubbles_before=bubble_motion_followed;
            for(size_t i=0;i<sizeof(terrain_glyphs)/sizeof(terrain_glyphs[0]);++i){
                designations[10*32+19]=terrain_glyphs[i];
                get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
                MOTION_CHECK(out.active && out.sx==99 && out.sy==99 && out.progress==.2f && out.movement_id==999);
            }
            MOTION_CHECK(bubble_motion_followed==bubbles_before);
            designations[10*32+19]=700;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,19);
            MOTION_CHECK(out.active && out.sx==9 && out.sy==19 && out.movement_id==77);
            head_status_count=0;
            designations[10*32+20]=502;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.sx==99 && out.movement_id==999);
            designations[10*32+20]=501;actor_data->timestamp=GetTickCount64()-SNAPSHOT_TTL_MS-1;
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.sx==99 && out.movement_id==999);
            free(actor_data);actor_data=parse_snapshot(actors,sizeof(actors)-1);
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(out.sx==99 && out.movement_id==999);
            free(actor_data);actor_data=parse_snapshot(one,sizeof(one)-1);
            motion_fixture_active=0;*manager=500;
            memset(motion_tracks,0,sizeof(motion_tracks));
            get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
            MOTION_CHECK(!out.active && out.progress==1);
            const char ramp_row[]="42 10 20 -1 1 0 100 -2 0 123\n";
            free(snapshot_data);snapshot_data=parse_snapshot(ramp_row,sizeof(ramp_row)-1);
            MOTION_CHECK(snapshot_data!=NULL);
            if(snapshot_data){
                snapshot_data->floor_view_valid=1;
                snapshot_data->view_z=1;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active); /* Different floor snapshot. */
                snapshot_data->view_z=0;
                center[9*32+20]=12345;use.motion_prepared=0;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active); /* Occupied main source. */
                center[9*32+20]=0;use.motion_prepared=0;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(out.active && out.sx==9 && out.sy==20 && out.progress==0 && out.movement_id>>62==3);
                uint64_t ramp_id=out.movement_id;
                *manager=550;get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
                MOTION_CHECK(out.active && out.sx==9 && out.progress==.5f && out.movement_id==ramp_id);
                *manager=600;get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active && out.progress==1 && out.movement_id==ramp_id); /* No restart. */
                snapshot_data->units[0].floor_dx=-1;snapshot_data->units[0].floor_serial=124;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(out.active && out.sx==9.5f && out.movement_id!=ramp_id);
            }
            const char stair_row[]="42 10 20 1 1 0 100 0 0 125 1\n";
            free(snapshot_data);snapshot_data=parse_snapshot(stair_row,sizeof(stair_row)-1);
            MOTION_CHECK(snapshot_data && snapshot_data->floor_step_count==1);
            if(snapshot_data){
                snapshot_data->floor_view_valid=1;
                memset(motion_tracks,0,sizeof(motion_tracks));*manager=700;
                LowerFrame old_lower=lower_frames[0];
                int32_t previous_center[32*32]={0};previous_center[10*32+20]=100;
                const int32_t *lower_center=previous_center;
                lower_frames[0]=(LowerFrame){.valid=1,.timestamp=GetTickCount64(),.key=render_frame.key};
                memcpy(lower_frames[0].viewport+0x28+13*sizeof(void *),&lower_center,sizeof(lower_center));
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active); /* The other floor still shows the same sprite. */
                lower_frames[0]=old_lower;
                use.foreground_transition=1;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active); /* A cached view disagrees with the visible foreground. */
                use.foreground_transition=0;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(out.active && near_float(out.sy,20.26f) && out.sx==10 && out.progress==0);
                uint64_t stair_id=out.movement_id;
                MOTION_CHECK((stair_id&MOTION_KIND_MASK)==STAIR_MOTION_KIND);
                *manager=750;get_movement_wrapper(manager,&out,render_frame.viewport,8,10,20);
                MOTION_CHECK(out.active && near_float(out.sy,20.26f) && out.progress==.5f && out.movement_id==stair_id);
                *manager=800;get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(!out.active && out.progress==1 && out.movement_id==stair_id);
                snapshot_data->units[0].stair_direction=-1;snapshot_data->units[0].floor_serial=126;
                get_movement_wrapper(manager,&out,render_frame.viewport,1,10,20);
                MOTION_CHECK(out.active && near_float(out.sy,19.74f) && out.movement_id!=stair_id);
            }
            foot_status_count=0;
#endif
            free(base);
        }
    }
    free(snapshot_data);free(actor_data);snapshot_data=saved_snapshot;actor_data=saved_actors;render_frame=saved_frame;
    current_frame_use=saved_use;smooth_module=saved_module;original_get_movement=saved_get;
    copy_slot=saved_copy;copy_ex_slot=saved_copy_ex;tick_slot=saved_tick;enabled=saved_enabled;
    memset(motion_tracks,0,sizeof(motion_tracks));memset(visible_textures,0,sizeof(visible_textures));
    memset(status_bindings,0,sizeof(status_bindings));
    printf("overlap/bubble continuity: %d checks; failures=%d\n",checks,failures);return failures;
#undef MOTION_CHECK
}
