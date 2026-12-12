static int test_swing_copies,test_swing_error;
static FRect test_swing_dest;
static FPoint test_swing_pivot;
static int test_swing_mirror;
static void *test_swing_texture;
static int test_swing_copy(void *renderer,void *texture,const void *src,const FRect *dest,double angle,const FPoint *pivot,int mirror) {
    ++test_swing_copies;
    test_swing_dest=*dest;
    if(pivot)test_swing_pivot=*pivot;
    test_swing_mirror=mirror;
    test_swing_texture=texture;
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
    const char *hit_row="42 10 20 9300 h 140 -80 207\n";
    const char *bad_hit="42 10 20 9300 h 161 -80 207\n";
    const char *strike_row="42 10 20 -6000 a -3 220\n";
    const char *bad_strike="42 10 20 0 a 0 220\n";
    const char *thrust_row="42 10 20 11000 a 4 246 t 850\n";
    const char *bad_thrust="42 10 20 11000 a 4 246 t 1001\n";
    const char *dodge_row="42 10 20 0 d\n";
    const char *bad_dodge="42 10 20 -6000 d\n";
    WORK_CHECK(!parse_work_snapshot(duplicate,strlen(duplicate)));
    WORK_CHECK(!parse_work_snapshot(bad_angle,strlen(bad_angle)));
    WORK_CHECK(!parse_work_snapshot(bad_coordinate,strlen(bad_coordinate)));
    WORK_CHECK(!parse_work_snapshot(mixed,strlen(mixed)));
    WORK_CHECK(!parse_work_snapshot(too_tall,strlen(too_tall)));
    WORK_CHECK(!parse_work_snapshot(bad_hit,strlen(bad_hit)));
    WorkSnapshot *hit=parse_work_snapshot(hit_row,strlen(hit_row));
    WORK_CHECK(hit && hit->hit_count==1 && hit->poses[0].hit &&
        hit->poses[0].hit_x==140 && hit->poses[0].hit_tint==207);
    free(hit);
    WorkSnapshot *strike=parse_work_snapshot(strike_row,strlen(strike_row));
    WORK_CHECK(strike && strike->poses[0].strike_alpha==220 && strike->poses[0].attack_direction==-3 &&
        strike->poses[0].swing_texpos==0 && !strike->poses[0].strike_kind);
    free(strike);
    strike=parse_work_snapshot(thrust_row,strlen(thrust_row));
    WORK_CHECK(strike && strike->poses[0].strike_kind && strike->poses[0].strike_travel==850 &&
        strike->poses[0].attack_direction==4);
    free(strike);
    const char *impact_row="42 10 20 0 a 4 255 b\n";
    const char *lash_row="42 10 20 0 a -4 240 l\n";
    strike=parse_work_snapshot(impact_row,strlen(impact_row));
    WORK_CHECK(strike && strike->poses[0].strike_kind==STRIKE_IMPACT);
    free(strike);
    strike=parse_work_snapshot(lash_row,strlen(lash_row));
    WORK_CHECK(strike && strike->poses[0].strike_kind==STRIKE_LASH);
    free(strike);
    WORK_CHECK(!parse_work_snapshot(bad_thrust,strlen(bad_thrust)));
    const char *pick_row="42 10 20 -11300 a -1 185 p 1000\n";
    strike=parse_work_snapshot(pick_row,strlen(pick_row));
    WORK_CHECK(strike && strike->poses[0].strike_kind==STRIKE_PICK &&
        strike->poses[0].strike_travel==1000 && strike->poses[0].attack_direction==-1);
    free(strike);
    const char *bad_pick="42 10 20 0 a -1 185 p -1\n";
    WORK_CHECK(!parse_work_snapshot(bad_pick,strlen(bad_pick)));
    const char *flash_row="42 10 20 0 a -1 255 X 3\n";
    strike=parse_work_snapshot(flash_row,strlen(flash_row));
    WORK_CHECK(strike && strike->poses[0].work_flash && strike->poses[0].strike_kind==STRIKE_AXE);
    free(strike);
    const char *bad_flash="42 10 20 0 a -1 255 S 4\n";
    WORK_CHECK(!parse_work_snapshot(bad_flash,strlen(bad_flash)));
    const char *native_row="42 10 20 0 a -4 255 VS 3\n";
    strike=parse_work_snapshot(native_row,strlen(native_row));
    WORK_CHECK(strike && strike->poses[0].work_flash==WORK_VANILLA &&
        strike->poses[0].strike_kind==STRIKE_SLEDGE && strike->poses[0].strike_travel==3);
    free(strike);
    const char *invalid_work[]={"42 10 20 0 a -1 255 V\n","42 10 20 0 a 1 255 VX 4\n",
        "42 10 20 0 a 1 255 Vt 1\n","42 10 20 0 a 1 255 Vc 2\n"};
    for(int i=0;i<4;++i)WORK_CHECK(!parse_work_snapshot(invalid_work[i],strlen(invalid_work[i])));
    WORK_CHECK(!parse_work_snapshot(bad_strike,strlen(bad_strike)));
    WORK_CHECK(!parse_work_snapshot(bad_dodge,strlen(bad_dodge)));
    for(int direction=-4;direction<=4;++direction){
        if(!direction)continue;
        Draw draw={.rect={100,100,48,48},.strike_alpha=240,.strike_direction=direction};
        const FPoint center=strike_center(&draw);
        TextureVertex points[72];
        draw.strike_kind=STRIKE_PICK;
        WORK_CHECK(work_tool_mesh(&draw,points)==36);
        const FPoint raised=points[1].position;
        WORK_CHECK(raised.y<draw.rect.y);
        draw.strike_travel=1000;
        WORK_CHECK(work_tool_mesh(&draw,points)==36);
        FPoint lowered=points[1].position;
        FPoint toward=strike_axis(direction);
        WORK_CHECK((lowered.x-124)*toward.x+(lowered.y-124)*toward.y>0);
        for(int kind=STRIKE_AXE;kind<=STRIKE_CRAFT;++kind){
            draw.strike_kind=kind;
            draw.strike_travel=1000;
            WORK_CHECK(work_tool_mesh(&draw,points)==24);
            for(int i=0;i<24;++i)
                WORK_CHECK(isfinite(points[i].position.x) && isfinite(points[i].position.y) &&
                    points[i].color.a==draw.strike_alpha);
            draw.work_flash=1;
            for(int frame=0;frame<4;++frame){
                draw.strike_travel=frame;
                int count=work_tool_mesh(&draw,points);
                WORK_CHECK(frame==0 ? count==24 : count>24 && count<=72);
                WORK_CHECK(frame==0 ? points[0].color.a==255 : points[0].color.a<150);
                if(kind==STRIKE_MALLET || kind==STRIKE_CRAFT){
                    /* The last quad uses triangle indices 0,1,2,1,3,2. */
                    FPoint a=points[20].position,b=points[22].position;
                    WORK_CHECK(fabsf((a.x+b.x)*.5f-(124+48*.74f*toward.x))<.001f);
                    WORK_CHECK(fabsf((a.y+b.y)*.5f-(100+48*(.53f+.68f*toward.y)))<.001f);
                    WORK_CHECK(count==(frame==0 ? 24 : kind==STRIKE_CRAFT ? 48 : 60));
                }
            }
            draw.work_flash=0;
        }
        int octant=work_octant(direction);
        /* Actual handle directions by row: S SW W NW N NE E SE. */
        const int handles[]={2,-3,-1,-4,-2,4,1,3};
        int row=work_sheet_row(SHEET_MINING,octant);
        WORK_CHECK(row>=0 && row<8);
        FPoint handle=strike_axis(handles[row]);
        WORK_CHECK(handle.x*toward.x+handle.y*toward.y<-.99f);
        /* NW/W/SW must be horizontal reflections of NE/E/SE respectively. */
        const int swish_rows[]={7,1,6,0,-1,0,2,1,7};
        for(int frame=0;frame<4;++frame){
            int flip;
            SwingRect src=work_source(SHEET_SWISH,octant,frame,&flip);
            WORK_CHECK(src.y==32*swish_rows[direction+4] && src.x==32*frame);
            WORK_CHECK(flip==(toward.x<0));
            for(int sheet=0;sheet<SHEET_COUNT;++sheet){
                if(sheet==SHEET_SWISH)continue;
                src=work_source(sheet,octant,frame,&flip);
                WORK_CHECK(!flip && src.y==32*work_sheet_row(sheet,octant) && src.x==32*frame);
            }
        }
        WORK_CHECK(work_sheet_row(SHEET_SPARKS,octant)==(row+2)%8);
        WORK_CHECK(work_sheet_row(SHEET_RAM,octant)*2+(octant&1)==row);
        draw.strike_travel=0;
        draw.strike_kind=STRIKE_SLASH;
        sweep_mesh(&draw,points,0);
        for(int i=0;i<48;++i){
            WORK_CHECK(fabsf(points[i].position.x-center.x)<=48*.55f &&
                fabsf(points[i].position.y-center.y)<=48*.55f &&
                points[i].color.a<=240);
        }
        draw.strike_kind=STRIKE_THRUST;
        const FPoint axis=strike_axis(direction);
        thrust_mesh(&draw,points);
        const FPoint initial_tip=points[4].position;
        draw.strike_travel=1000;
        thrust_mesh(&draw,points);
        const FPoint full_center=strike_center(&draw);
        const FPoint final_tip=points[4].position;
        WORK_CHECK((final_tip.x-initial_tip.x)*axis.x+(final_tip.y-initial_tip.y)*axis.y>48*.30f);
        for(int i=0;i<24;++i){
            float dx=points[i].position.x-full_center.x,dy=points[i].position.y-full_center.y;
            WORK_CHECK(fabsf(axis.x*dy-axis.y*dx)<48*.135f &&
                fabsf(dx)<=48*.55f && fabsf(dy)<=48*.55f && points[i].color.a<=240);
        }
    }
    const char *valid_swing="42 10 20 -6000 s 300 17 -1\n";
    WorkSnapshot *swing=parse_work_snapshot(valid_swing,strlen(valid_swing));
#if DRC_ACTIONS
    WORK_CHECK(!swing);
#else
    WORK_CHECK(swing && swing->count==1 && swing->poses[0].swing_texpos==300 &&
        swing->poses[0].swing_frame==17 && swing->poses[0].swing_facing==-1 && !swing->breath_count);
#endif
    free(swing);
#if DRC_ACTIONS /* profile */
    const char *targeted="42 10 20 0 s 300 12 0 -2\n";
    swing=parse_work_snapshot(targeted,strlen(targeted));
    WORK_CHECK(!swing);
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

    {
        WorkSnapshot *saved_work=work_data;
        const char *attack="42 10 20 10000 a 1 0\n";
        work_data=parse_work_snapshot(attack,strlen(attack));
        WORK_CHECK(work_data && work_data->poses[0].attack_direction==1 && !work_data->poses[0].strike_alpha);
        if(work_data){
            work_data->x=100;work_data->y=150;work_data->z=9;
            WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10));
            if(context.count==2){
                const Draw *body=context.draws,*part=body+1;
                WORK_CHECK(body->attack_turn && part->attack_turn && body->angle==10 && part->angle==10);
                WORK_CHECK(near_float(posed_rect(body).x,320) && near_float(posed_rect(part).x,288));
                WORK_CHECK(near_float(posed_rect(part).x+posed_pivot(part).x,336));
                CopyExFn saved_copy=original_copy_ex;
                original_copy_ex=test_swing_copy;
                test_swing_error=0;
                WORK_CHECK(!draw_combat_attack(&context,part->texture,part,0) &&
                    test_swing_texture==part->texture && test_swing_mirror==1 &&
                    near_float(test_swing_dest.x,288) && near_float(test_swing_pivot.x,48));
                original_copy_ex=saved_copy;
            }
            free_draws(&context);
            work_data->poses[0].attack_direction=-1;
            proxies[0].mirrored=proxies[1].mirrored=1;
            WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
                context.draws[0].attack_turn && context.draws[1].attack_turn);
            free_draws(&context);
            work_data->poses[0].attack_direction=1;
            WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
                !context.draws[0].attack_turn && !context.draws[1].attack_turn);
            free_draws(&context);
            work_data->poses[0].attack_direction=2;
            WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
                !context.draws[0].attack_turn && context.draws[0].angle==0 && context.draws[0].attack_y>0);
            free_draws(&context);
            work_data->poses[0].attack_direction=1;
            proxies[0].mirrored=proxies[1].mirrored=0;
            const Proxy ambiguous[]={proxies[0],proxies[1],proxies[1]};
            WORK_CHECK(prepare_draws(&context,ambiguous,3,0,0,32,snapshot_data,10) &&
                !draw_transformed(context.draws) && !draw_transformed(context.draws+1));
            free_draws(&context);
        }
        free(work_data);work_data=saved_work;
    }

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
#if DRC_ACTIONS
    WORK_CHECK(!work_data);
#else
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
#endif
    free(work_data);
    work_data=parse_work_snapshot(dodge_row,strlen(dodge_row));
    WORK_CHECK(work_data && work_data->dodge_count==1);
    if (!work_data) goto cleanup;
    work_data->x=100;work_data->y=150;work_data->z=9;
    WORK_CHECK(matching_dodge(10,20) && !matching_dodge(11,20));
    WORK_CHECK(prepare_draws(&context,proxies,2,0,0,32,snapshot_data,10) &&
        !draw_transformed(context.draws) && !draw_transformed(context.draws+1));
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
