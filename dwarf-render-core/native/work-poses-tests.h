static int test_swing_copies,test_swing_error;
static int test_swing_copy(void *renderer,void *texture,const void *src,const FRect *dest,double angle,const FPoint *pivot,int mirror) {
    ++test_swing_copies;
    return test_swing_error;
}
static TextureVertex test_swing_vertices[4];
static int test_swing_geometry(void *renderer,void *texture,const TextureVertex *vertices,int count,
                               const int *indices,int index_count) {
    if(count!=4 || index_count!=6)return -1;
    memcpy(test_swing_vertices,vertices,sizeof(test_swing_vertices));
    return test_swing_error;
}
static int work_pose_tests(void) {
    int checks=0,failures=0;
#define WORK_CHECK(test) do { ++checks; if (!(test)) { ++failures; printf("Work pose line %d\n",__LINE__); } } while(0)
    const char *rows="9 3 4 -3000\n42 10 20 -6000\n";
    work_data=parse_work_snapshot(rows,strlen(rows));
    const char *duplicate="42 10 20 -6000\n42 11 20 0 28\n";
    const char *bad_angle="42 10 20 12001\n";
    const char *bad_coordinate="42 -1 20 1200\n";
    const char *mixed="42 10 20 -6000 28\n";
    const char *too_tall="42 10 20 0 51\n";
    WORK_CHECK(!parse_work_snapshot(duplicate,strlen(duplicate)));
    WORK_CHECK(!parse_work_snapshot(bad_angle,strlen(bad_angle)));
    WORK_CHECK(!parse_work_snapshot(bad_coordinate,strlen(bad_coordinate)));
    WORK_CHECK(!parse_work_snapshot(mixed,strlen(mixed)));
    WORK_CHECK(!parse_work_snapshot(too_tall,strlen(too_tall)));
    const char *valid_swing="42 10 20 -6000 s 300 17 -1\n";
    WorkSnapshot *swing=parse_work_snapshot(valid_swing,strlen(valid_swing));
    WORK_CHECK(swing && swing->count==1 && swing->poses[0].swing_texpos==300 &&
        swing->poses[0].swing_frame==17 && swing->poses[0].swing_facing==-1 && !swing->breath_count);
    free(swing);
#if DRC_ACTIONS /* profile */
    const char *targeted="42 10 20 0 s 300 12 0 -2\n";
    swing=parse_work_snapshot(targeted,strlen(targeted));
    WORK_CHECK(swing && swing->poses[0].swing_direction==-2 && !swing->poses[0].swing_facing);
#else /* DRC_ACTIONS */
    const char *directed="42 10 20 0 s 300 17 1 3\n43 10 21 0 s 301 0 0 0\n";
    swing=parse_work_snapshot(directed,strlen(directed));
    WORK_CHECK(swing && swing->count==2 && swing->poses[0].targeted &&
        swing->poses[0].swing_direction==3 && swing->poses[1].targeted && swing->poses[1].swing_direction==0);
#endif /* DRC_ACTIONS */
    free(swing);
#if DRC_ACTIONS /* profile */
    WORK_CHECK(swing_bank(-1,0)==1 && swing_bank(-1,1)==0);
    WORK_CHECK(swing_bank(1,0)==0 && swing_bank(1,1)==1);
    WORK_CHECK(swing_bank(2,0)==2 && swing_bank(2,1)==2 && swing_bank(-2,0)==3 && swing_bank(-2,1)==3);
    WORK_CHECK(swing_bank(3,0)==4 && swing_bank(3,1)==5 && swing_bank(-3,0)==5 && swing_bank(-3,1)==4);
    WORK_CHECK(swing_bank(4,0)==6 && swing_bank(4,1)==7 && swing_bank(-4,0)==7 && swing_bank(-4,1)==6);
    const char *bad_direction="42 10 20 0 s 300 12 0 5\n";
    WORK_CHECK(!parse_work_snapshot(bad_direction,strlen(bad_direction)));
#else /* DRC_ACTIONS */
    WORK_CHECK(swing_bank(3,1)==5 && swing_bank(-3,0)==5 && swing_bank(-2,1)==3);
    const char *invalid_direction="42 10 20 0 s 300 17 1 5\n";
    WORK_CHECK(!parse_work_snapshot(invalid_direction,strlen(invalid_direction)));
#endif /* DRC_ACTIONS */
    const char *invalid_swing="42 10 20 0 s 300 24 0\n";
    WORK_CHECK(!parse_work_snapshot(invalid_swing,strlen(invalid_swing)));
    {
        Draw draws[2]={{.swing_texture=(void *)1,.swing_anchor=1},
            {.swing_texture=(void *)1,.swing_anchor=1,.swing_center=1,.swing_bounds={0,0,96,80}}};
        Context stage={.renderer=(void *)2,.draws=draws,.count=2};
        CopyExFn saved_copy=original_copy_ex;
        original_copy_ex=test_swing_copy;
        test_swing_copies=0;test_swing_error=-1;
        WORK_CHECK(!try_swing_fragment(&stage,&draws[0]) && !try_swing_fragment(&stage,&draws[1]) && test_swing_copies==1);
        draws[1].swing_result=0;test_swing_copies=test_swing_error=0;
        WORK_CHECK(try_swing_fragment(&stage,&draws[0]) && try_swing_fragment(&stage,&draws[1]) && test_swing_copies==1);
        draws[1].swing_blocked=1;draws[1].swing_result=0;test_swing_copies=0;
        WORK_CHECK(!try_swing_fragment(&stage,&draws[0]) && !try_swing_fragment(&stage,&draws[1]) && test_swing_copies==0);
        original_copy_ex=saved_copy;

        Draw clipped={.swing_texture=(void *)1,.swing_center=1,.swing_clipped=1,.swing_visible=SWING_HOME,
            .swing_bounds={30,28,38,38},.rect={50,70,64,64},.swing_frame=2,.swing_bank=3,.swing_banks=8};
        TextureGeometryFn saved_geometry=render_texture_geometry;
        render_texture_geometry=test_swing_geometry;
        for(int mirror=0;mirror<=1;++mirror) {
            clipped.swing_mirror=mirror;
            WORK_CHECK(try_swing((void *)2,&clipped));
            WORK_CHECK(test_swing_vertices[0].position.x==50 && test_swing_vertices[0].position.y==70 &&
                test_swing_vertices[3].position.x==114 && test_swing_vertices[3].position.y==134);
            float u0=(2*38+(mirror ? 34:2))/(24.0f*38);
            float u1=(2*38+(mirror ? 2:34))/(24.0f*38);
            WORK_CHECK(fabsf(test_swing_vertices[0].uv.x-u0)<1e-5f &&
                fabsf(test_swing_vertices[3].uv.x-u1)<1e-5f &&
                fabsf(test_swing_vertices[0].uv.y-(3*38+4)/(8.0f*38))<1e-5f);
        }
        test_swing_error=-1;
        WORK_CHECK(!try_swing((void *)2,&clipped));
        render_texture_geometry=saved_geometry;
    }

    const char *single="42 10 20 1\n";
    const char *collision="42 10 20 1\n43 10 20 1\n";
    snapshot_data=parse_snapshot(single,strlen(single));
    actor_data=parse_snapshot(single,strlen(single));
    FrameUse use={0};
    FrameKey previous_view=render_frame.key;
    render_frame.key=(FrameKey){.x=100,.y=150,.z=9};
    current_frame_use=&use;
    WORK_CHECK(work_data && snapshot_data && actor_data);
    if (!work_data || !snapshot_data || !actor_data) goto cleanup;
    work_data->x=100;work_data->y=150;work_data->z=9;
    snapshot_data->floor_view_valid=1;
    snapshot_data->view_x=100;snapshot_data->view_y=150;snapshot_data->view_z=9;

    const WorkPose *found=matching_stationary_pose(42,10,20);
    WORK_CHECK(found && found->millidegrees==-6000 && !found->breath_permille);
    WORK_CHECK(!matching_stationary_pose(43,10,20));
    WORK_CHECK(!matching_stationary_pose(42,11,20));
    const char *neighbor="42 10 20 1\n43 11 20 1\n";
    free(actor_data);
    actor_data=parse_snapshot(neighbor,strlen(neighbor));
    uint16_t left=1<<3,right=1<<5;
    WORK_CHECK(mirror_swing_coverage(left|SWING_HOME)==(right|SWING_HOME));
    WORK_CHECK(swing_visible_tiles(42,10,20,left|SWING_HOME)==(left|SWING_HOME));
    WORK_CHECK(swing_visible_tiles(42,10,20,right|SWING_HOME)==SWING_HOME);
    Unit citizen={.id=42,.gait=DWARF_GAIT};
    MotionResult motion={.active=1,.sx=9,.sy=20,.progress=.5f,.movement_id=7};
    apply_stationary_pose(&motion,&citizen,10,20);
    WORK_CHECK(motion.movement_id==7 && motion.progress==.5f);
    motion.active=0;
    apply_stationary_pose(&motion,&citizen,10,20);
    WORK_CHECK(motion.movement_id==(STATIONARY_POSE_FLAG|42) && motion.active &&
        motion.sx==10 && motion.sy==20 && motion.progress==1);

    Proxy proxies[]={
        {.layer=1,.sx=10,.sy=20,.tx=10,.ty=20,.texpos=1,.progress=1,
            .texture=(void *)1,.movement_id=STATIONARY_POSE_FLAG|42},
        {.layer=0,.sx=11,.sy=20,.tx=11,.ty=20,.progress=1,
            .texture=(void *)2,.movement_id=STATIONARY_POSE_FLAG|42},
    };
    Context context={0};
    WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
        context.draws[0].work && context.draws[1].work &&
        context.draws[0].angle==-6 && context.draws[1].angle==-6);
    free_draws(&context);

    ++render_frame.key.z;
    WORK_CHECK(!matching_stationary_pose(42,10,20));
    --render_frame.key.z;
    ++snapshot_data->view_x;
    WORK_CHECK(!matching_stationary_pose(42,10,20));
    --snapshot_data->view_x;
    work_data->timestamp=GetTickCount64()-SNAPSHOT_TTL_MS-1;
    WORK_CHECK(!matching_stationary_pose(42,10,20));
    work_data->timestamp=GetTickCount64();
    free(work_data);
    const char *breath="42 10 20 0 50\n";
    work_data=parse_work_snapshot(breath,strlen(breath));
    WORK_CHECK(work_data && work_data->breath_count==1);
    if (!work_data) goto cleanup;
    work_data->x=100;work_data->y=150;work_data->z=9;
    proxies[1].layer=4;proxies[1].sx=proxies[1].tx=10;
    proxies[1].sy=proxies[1].ty=19;
    int prepared=prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10);
    WORK_CHECK(prepared && draw_transformed(context.draws) && !draw_transformed(context.draws+1));
    if (prepared && draw_transformed(context.draws)) {
        const Draw *body=context.draws,*upper=context.draws+1;
        WORK_CHECK(body->breath_permille==50 && !body->work && body->angle==0 && body->lift==0);
        WORK_CHECK(upper->breath_permille==0 && near_float(upper->rect.y+upper->rect.h,body->rect.y));
        TextureVertex vertices[BREATHING_VERTICES];
        int indices[BREATHING_INDICES],index_count;
        VertexColor color={15,70,125,200};
        int count=breathing_mesh(body,color,1,vertices,indices,&index_count);
        WORK_CHECK(count==12 && index_count==30);
        WORK_CHECK(near_float(vertices[0].position.y,body->rect.y));
        WORK_CHECK(near_float(vertices[count-1].position.y,body->rect.y+body->rect.h));
        WORK_CHECK(vertices[0].uv.x==1 && vertices[1].uv.x==0 && vertices[3].color.a==200);
        float peak=0;
        for (int i=0;i<count;i+=2) {
            float unmodified=body->rect.y+vertices[i].uv.y*body->rect.h;
            peak=fmaxf(peak,unmodified-vertices[i].position.y);
            if (i) WORK_CHECK(vertices[i].position.y>vertices[i-2].position.y);
        }
        WORK_CHECK(near_float(peak,1.6f));
    }
    free_draws(&context);
    free_snapshot(actor_data);
    actor_data=parse_snapshot(collision,strlen(collision));
    WORK_CHECK(actor_data && !matching_stationary_pose(42,10,20));
    WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
        !context.draws[0].eligible && !context.draws[1].eligible);
    free_draws(&context);
cleanup:
    current_frame_use=NULL;
    render_frame.key=previous_view;
    free_snapshot(snapshot_data);snapshot_data=NULL;
    free_snapshot(actor_data);actor_data=NULL;
    free(work_data);work_data=NULL;
    printf("Shared stationary pose fixture: %d checks; failures=%d\n",checks,failures);
#undef WORK_CHECK
    return failures;
}
