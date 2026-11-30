/* Disposable-QA only. No counters or extra queries in shipping builds. */
static volatile LONG64 designation_terrain_seen,designation_actor_below,designation_moving_below;
static volatile LONG64 designation_head_below,designation_last_head;
static void trace_designation_tile(void *manager,const void *vp,int x,int y,int32_t texture,int foot,int head){
    if(texture<=0)return;
    if(!foot && !head)InterlockedIncrement64(&designation_terrain_seen);
    int h=*(int32_t *)(render_frame.viewport+8);
    if(y+1>=h || !((int32_t *)render_frame.arrays[13])[x*h+y+1])return;
    if(head){InterlockedIncrement64(&designation_head_below);InterlockedExchange64(&designation_last_head,texture);return;}
    if(foot)return;
    InterlockedIncrement64(&designation_actor_below);
    MotionResult center;
    original_get_movement(manager,&center,vp,1,x,y+1);
    if(center.active)InterlockedIncrement64(&designation_moving_below);
}
