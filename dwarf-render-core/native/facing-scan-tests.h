static int facing_fixture_fallbacks;
static void *facing_fixture_original(void *out,void *renderer,const void *vp,uint8_t move){
    (void)renderer;(void)vp;(void)move;++facing_fixture_fallbacks;
    memset(out,0x42,24);return out;
}
static int facing_scan_tests(void){
    int checks=0,failures=0;
#define FACE_CHECK(c) do{++checks;if(!(c)){++failures;printf("facing scan line%d failed\n",__LINE__);}}while(0)
    uint8_t *base=calloc(1,0x58000);_Alignas(8) uint8_t vp[28]={0},states[2*VIEWPORT_STATE_STRIDE]={0};
    if(!base)return 1;
    int32_t w=240,h=135;memcpy(vp+4,&w,4);memcpy(vp+8,&h,4);
    const void *key=vp;memcpy(states,&key,8);int16_t dims[2]={240,135};memcpy(states+8,dims,4);states[24]=1;
    uintptr_t vector[3]={(uintptr_t)states,(uintptr_t)states+VIEWPORT_STATE_STRIDE,(uintptr_t)states+sizeof(states)};
    memcpy(base+VIEWPORTS_RVA,vector,24);
    FACE_CHECK(lower_has_no_mirrors(base,vp));
    FACE_CHECK(!lower_has_no_mirrors(base,NULL));
    FACE_CHECK(!lower_has_no_mirrors(base,(void *)UINTPTR_MAX));
    for(int value=1;value<256;++value){states[0x50]=(uint8_t)value;FACE_CHECK(!lower_has_no_mirrors(base,vp));}states[0x50]=0;
    states[24]=0;FACE_CHECK(!lower_has_no_mirrors(base,vp));states[24]=1;
    dims[0]=239;memcpy(states+8,dims,4);FACE_CHECK(!lower_has_no_mirrors(base,vp));dims[0]=240;memcpy(states+8,dims,4);
    for(int value=-1;value<3;++value){int32_t width=value;memcpy(vp+4,&width,4);FACE_CHECK(lower_has_no_mirrors(base,vp)==(value==240));}memcpy(vp+4,&w,4);
    memcpy(states+VIEWPORT_STATE_STRIDE,states,VIEWPORT_STATE_STRIDE);vector[1]=(uintptr_t)states+sizeof(states);memcpy(base+VIEWPORTS_RVA,vector,24);
    FACE_CHECK(!lower_has_no_mirrors(base,vp));
    vector[1]=(uintptr_t)states+VIEWPORT_STATE_STRIDE;vector[2]=vector[1]-1;memcpy(base+VIEWPORTS_RVA,vector,24);FACE_CHECK(!lower_has_no_mirrors(base,vp));
    vector[2]=vector[1];vector[1]--;memcpy(base+VIEWPORTS_RVA,vector,24);FACE_CHECK(!lower_has_no_mirrors(base,vp));
    vector[1]=(uintptr_t)states+VIEWPORT_STATE_STRIDE;vector[2]=vector[1];memcpy(base+VIEWPORTS_RVA,vector,24);
    HMODULE saved_module=smooth_module;FrameUse *saved_use=current_frame_use;LONG saved_enabled=enabled,saved_opt=facing_scan_optimization;
    CollectProxiesFn saved_original=original_collect_proxies;FrameUse use={0};uintptr_t out[3];
    smooth_module=(HMODULE)base;current_frame_use=&use;enabled=1;facing_scan_optimization=1;original_collect_proxies=facing_fixture_original;facing_fixture_fallbacks=0;
    uint8_t unchanged[sizeof(states)];memcpy(unchanged,states,sizeof(states));
    memset(out,0x66,24);FACE_CHECK(collect_proxies_wrapper(out,NULL,vp,0)==out);
    FACE_CHECK(!out[0] && !out[1] && !out[2] && !facing_fixture_fallbacks);
    FACE_CHECK(!memcmp(unchanged,states,sizeof(states)));
    collect_proxies_wrapper(out,NULL,vp,1);FACE_CHECK(facing_fixture_fallbacks==1 && out[0]);
    current_frame_use=NULL;collect_proxies_wrapper(out,NULL,vp,0);FACE_CHECK(facing_fixture_fallbacks==2);current_frame_use=&use;
    enabled=0;collect_proxies_wrapper(out,NULL,vp,0);FACE_CHECK(facing_fixture_fallbacks==3);enabled=1;
    facing_scan_optimization=0;collect_proxies_wrapper(out,NULL,vp,0);FACE_CHECK(facing_fixture_fallbacks==4);facing_scan_optimization=1;
    states[0x50]=1;collect_proxies_wrapper(out,NULL,vp,0);FACE_CHECK(facing_fixture_fallbacks==5);
    collect_proxies_wrapper(out,NULL,render_frame.viewport,0);FACE_CHECK(facing_fixture_fallbacks==6);
    smooth_module=saved_module;current_frame_use=saved_use;enabled=saved_enabled;facing_scan_optimization=saved_opt;original_collect_proxies=saved_original;
    free(base);printf("facing scan contracts: %d checks; failures=%d\n",checks,failures);return failures;
#undef FACE_CHECK
}
