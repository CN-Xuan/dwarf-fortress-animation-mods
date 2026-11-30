static int pan_tests(void) {
    int checks=0,failures=0;
#define PAN_CHECK(c) do{++checks;if(!(c)){++failures;printf("pan fixture line %d failed\n",__LINE__);}}while(0)
    enum{W=40,H=32,N=W*H};int32_t oldbg[N],newbg[N],oldbuilding[N]={0},newbuilding[N]={0};
    void *old[FRAME_ARRAYS]={0},*cur[FRAME_ARRAYS]={0};old[0]=oldbg;cur[0]=newbg;old[8]=oldbuilding;cur[8]=newbuilding;
    for(int i=0;i<N;++i)oldbg[i]=newbg[i]=1;
    for(int x=5;x<W-4;x+=5)for(int y=5;y<H-4;y+=5)oldbuilding[x*H+y]=x*100+y+5;
    TerrainShift t={0};int shifts[][2]={{0,0},{4,-3},{-5,2},{8,4},{-7,-5}};
    for(size_t n=0;n<sizeof(shifts)/sizeof(*shifts);++n){
        int dx=shifts[n][0],dy=shifts[n][1];memset(newbuilding,0,sizeof(newbuilding));
        for(int x=0;x<W;++x)for(int y=0;y<H;++y){int sx=x+dx,sy=y+dy;if(sx>=0 && sy>=0 && sx<W && sy<H)newbuilding[x*H+y]=oldbuilding[sx*H+sy];}
        terrain_measure(&t,old,cur,W,H);PAN_CHECK(t.valid && t.dx==dx && t.dy==dy && t.inliers>=12);
    }
    memset(oldbuilding,0,sizeof(oldbuilding));memset(newbuilding,0,sizeof(newbuilding));terrain_measure(&t,old,cur,W,H);PAN_CHECK(!t.valid);
    terrain_measure(&t,old,cur,2,2);PAN_CHECK(!t.valid);
    for(int x=5;x<W-4;x+=5)for(int y=5;y<H-4;y+=5){oldbuilding[x*H+y]=x*100+y+5;newbuilding[x*H+y]=x*100+y+10005;}
    terrain_measure(&t,old,cur,W,H);PAN_CHECK(!t.valid);
    /* Repeating rooms and a single local object cannot establish a view shift. */
    memset(oldbuilding,0,sizeof(oldbuilding));memset(newbuilding,0,sizeof(newbuilding));
    for(int x=5;x<W-4;x+=5)for(int y=5;y<H-4;y+=5)oldbuilding[x*H+y]=newbuilding[x*H+y]=7;
    terrain_measure(&t,old,cur,W,H);PAN_CHECK(!t.valid);
    memset(oldbuilding,0,sizeof(oldbuilding));memset(newbuilding,0,sizeof(newbuilding));oldbuilding[12*H+12]=newbuilding[12*H+12]=99;
    terrain_measure(&t,old,cur,W,H);PAN_CHECK(!t.valid);
    terrain_measure(&t,old,cur,513,H);PAN_CHECK(!t.valid);
    _Alignas(8) uint8_t state[152]={0},before[152],moves[96]={0};int16_t px=78,py=79;
    int16_t pending[4]={2,0,-2,0};uintptr_t mb=(uintptr_t)moves,me=mb+sizeof(moves),mc=me,pb=(uintptr_t)pending,pe=pb+sizeof(pending),pc=pe;
    memcpy(state+82,&px,2);memcpy(state+84,&py,2);memcpy(state+32,&mb,8);memcpy(state+40,&me,8);memcpy(state+48,&mc,8);
    memcpy(state+88,&pb,8);memcpy(state+96,&pe,8);memcpy(state+104,&pc,8);memset(state+112,1,12);memcpy(before,state,152);
    PanInput input={.w=W,.h=H,.px=100,.py=100},out={0};PAN_CHECK(pan_prepare_input(state,&input,3,-4,&out));
    PAN_CHECK(out.px==81 && out.py==75 && input.px==100 && input.py==100);
    PAN_CHECK(!memcmp(state+32,&mb,8) && !memcmp(state+40,&mb,8) && !memcmp(state+48,&mc,8));
    PAN_CHECK(!memcmp(state+88,&pb,8) && !memcmp(state+96,&pb,8) && !memcmp(state+104,&pc,8));
    PAN_CHECK(!memcmp(before,state,32) && !memcmp(before+48,state+48,40) && !memcmp(before+124,state+124,28));
    memcpy(before,state,152);PAN_CHECK(pan_prepare_input(state,&input,0,0,&out) && !memcmp(before,state,152));
    PAN_CHECK(!pan_prepare_input(state,&input,40000,0,&out));PAN_CHECK(!pan_prepare_input(NULL,&input,0,0,&out));
    uintptr_t bad=mb-1;memcpy(state+40,&bad,8);PAN_CHECK(!pan_prepare_input(state,&input,0,0,&out));memcpy(state+40,&mb,8);
    PanScope scope={&input,3,-4,NULL};current_pan_scope=&scope;
    PAN_CHECK(shift_ratio_wrapper(&input,3,-4)==1.0 && shift_ratio_wrapper(&input,0,0)==0.0);current_pan_scope=NULL;
    /* Scope selection must reject foreign managers, duplicate identities,
     * stale views and incomplete contexts before touching tracking vectors. */
    uint8_t *base=calloc(1,0x57100);_Alignas(8) uint8_t states[304]={0};HMODULE saved_module=smooth_module;
    if(!base){free(t.work);return 1;}smooth_module=(HMODULE)base;
    PanInput scoped={.viewport=(void *)321,.w=W,.h=H,.revision=9};
    memcpy(states,&scoped.viewport,8);memcpy(states+8,&scoped.w,4);memcpy(states+16,&scoped.revision,8);states[24]=states[86]=1;
    uintptr_t start=(uintptr_t)states,end=start+152,capacity=start+304;memcpy(base+VIEWPORTS_RVA,&start,8);memcpy(base+VIEWPORTS_RVA+8,&end,8);memcpy(base+VIEWPORTS_RVA+16,&capacity,8);
    PAN_CHECK(pan_find_state(base+0x57050,&scoped)==states);
    PAN_CHECK(!pan_find_state(base+0x57051,&scoped));
    states[144]=1;PAN_CHECK(!pan_find_state(base+0x57050,&scoped));states[144]=0;
    states[86]=0;PAN_CHECK(!pan_find_state(base+0x57050,&scoped));states[86]=1;
    scoped.revision++;PAN_CHECK(!pan_find_state(base+0x57050,&scoped));scoped.revision--;
    memcpy(states+152,states,152);end=start+304;memcpy(base+VIEWPORTS_RVA+8,&end,8);PAN_CHECK(!pan_find_state(base+0x57050,&scoped));
    smooth_module=saved_module;free(base);
    free(t.work);printf("terrain/pan fixture: %d checks; failures=%d\n",checks,failures);return failures;
#undef PAN_CHECK
}
