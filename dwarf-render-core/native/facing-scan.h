/* Verified MSVC return-buffer ABI for collect_proxies at pinned RVA186e0.
 * RCX=24-byte vector result, RDX=renderer, R8=viewport, R9B=movement_enabled.
 * When movements are disabled and the matching upstream state has_mirrored is
 * false, BOTH collection paths are empty. Return the same zero vector without
 * allocating MSVC containers or touching terrain, coverage, facing or history.
 * Never apply this shortcut to the main/movement-enabled path: our continuity
 * layer may recover movement that the upstream movement vector cannot see. */
#define COLLECT_PROXIES_RVA 0x186e0
typedef void *(*CollectProxiesFn)(void *,void *,const void *,uint8_t);
static CollectProxiesFn original_collect_proxies;
static void *collect_proxies_address;
static volatile LONG facing_scan_optimization=1;
static volatile LONG64 lower_facing_scans_skipped;
static int lower_has_no_mirrors(const uint8_t *base,const void *vp){
    if(!vp || !readable(vp,28) || !readable(base+VIEWPORTS_RVA,24))return 0;
    uintptr_t vector[3];memcpy(vector,base+VIEWPORTS_RVA,sizeof(vector));
    uintptr_t begin=vector[0],end=vector[1],capacity=vector[2];
    if(!begin || end<begin || capacity<end || (end-begin)%VIEWPORT_STATE_STRIDE ||
        end-begin>64*VIEWPORT_STATE_STRIDE || !readable((void *)begin,end-begin))return 0;
    int32_t w,h;memcpy(&w,(const uint8_t *)vp+4,4);memcpy(&h,(const uint8_t *)vp+8,4);
    if(w<1 || h<1 || w>512 || h>512)return 0;
    const uint8_t *found=NULL;
    for(uintptr_t p=begin;p<end;p+=VIEWPORT_STATE_STRIDE){
        const void *key;memcpy(&key,(const void *)p,8);
        if(key==vp){if(found)return 0;found=(const uint8_t *)p;}
    }
    if(!found || found[24]!=1 || found[0x50]!=0)return 0;
    int16_t dims[2];memcpy(dims,found+8,sizeof(dims));
    return dims[0]==w && dims[1]==h;
}
static void *collect_proxies_wrapper(void *out,void *renderer,const void *vp,uint8_t movement){
    if(!movement && current_frame_use && current_frame_use->lower_mask && vp!=render_frame.viewport &&
       InterlockedCompareExchange(&enabled,0,0) && render_bindings_ready()){
        AcquireSRWLockShared(&snapshot_lock);
        const Snapshot *s=lower_view_snapshot(snapshot_data,vp);
        if(s){
            const Snapshot *previous=lower_collect_snapshot;const void *previous_view=lower_collect_viewport;
            lower_collect_snapshot=s;lower_collect_viewport=vp;
            void *result=original_collect_proxies(out,renderer,vp,1);
            lower_collect_snapshot=previous;lower_collect_viewport=previous_view;
            ReleaseSRWLockShared(&snapshot_lock);
            return result;
        }
        ReleaseSRWLockShared(&snapshot_lock);
    }
    if(!movement && current_frame_use && InterlockedCompareExchange(&enabled,0,0) &&
        __atomic_load_n(&facing_scan_optimization,__ATOMIC_ACQUIRE) &&
        vp!=render_frame.viewport && smooth_module && lower_has_no_mirrors((const uint8_t *)smooth_module,vp)){
        memset(out,0,24);InterlockedIncrement64(&lower_facing_scans_skipped);return out;
    }
    return original_collect_proxies(out,renderer,vp,movement);
}
