/* Track main-view motion by actor ID. A unique visible texture may also carry
 * a verified binding across a brief visual-slot collision. Shared art alone
 * must never identify an actor. */
#define MOTION_SLOTS 8192
#ifdef DS_DESIGNATION_TRACE
#include "designation-trace.h"
#endif
#ifdef DS_STATUS_MOTION_TRACE
#include "status-motion-trace.h"
#endif
typedef struct {int32_t texpos,count,x,y;} VisibleTexture;
typedef struct {
    int side;
    uint32_t duration;
    float initial_lean;
} WalkingStep;
typedef struct {
    int32_t texpos,id,tx,ty,floor_serial,pan;
    uint64_t seen;
    uint32_t start;
    FrameKey key;
    MotionResult motion;
    WalkingStep walking;
} MotionTrack;
static VisibleTexture visible_textures[MOTION_SLOTS];
static MotionTrack motion_tracks[MOTION_SLOTS];
static MotionTrack *texture_bindings[MOTION_SLOTS];
static uint64_t recovered_motion_serial;
static volatile LONG64 overlap_motion_recoveries,bubble_motion_followed,ambiguous_texture_skips;
static volatile LONG64 camera_pan_actors_followed,camera_pan_unit_rebases;
static volatile LONG64 camera_pan_smooth_moves,camera_pan_shared_moves;
static volatile LONG64 walking_handoffs;
static volatile LONG64 ramp_motion_starts,stair_motion_starts;
static __thread const Snapshot *lower_collect_snapshot;
static __thread const void *lower_collect_viewport;
typedef struct {
    FrameKey view;
    uint64_t seen;
    uint32_t start;
    int32_t id,texture,x,y;
    unsigned depth;
    int32_t serial;
    MotionResult motion;
} LowerMotion;
static LowerMotion lower_motions[MOTION_SLOTS];
static volatile LONG64 lower_pan_steps;
static volatile LONG64 lower_step_starts,lower_creature_steps,lower_pet_steps,lower_smooth_steps,creature_floor_steps;
/* Texture IDs are resolved by the official graphics API after map load. Never
 * guess that an arbitrary designation is a creature's foot status. */
#define FOOT_STATUS_LIMIT 8
static int32_t foot_status_tiles[FOOT_STATUS_LIMIT];
static size_t foot_status_count;
static volatile LONG64 foot_status_followed;
#define HEAD_STATUS_LIMIT 74
static int32_t head_status_tiles[HEAD_STATUS_LIMIT];
static size_t head_status_count;
typedef struct {int32_t texture,id,x,y;uint64_t seen;FrameKey key;} StatusBinding;
static StatusBinding status_bindings[MOTION_SLOTS];
/* Caller holds snapshot_lock. */
static int is_foot_status(int32_t texture){
    if(texture<=0)return 0;
    for(size_t i=0;i<foot_status_count;++i)if(foot_status_tiles[i]==texture)return 1;
    return 0;
}
static int foot_actor_valid(const Snapshot *actors,int x,int y);
static int is_head_status(int32_t texture){
    if(texture<=0)return 0;
    for(size_t i=0;i<head_status_count;++i)if(head_status_tiles[i]==texture)return 1;
    return 0;
}
static size_t motion_hash(int32_t texture){return ((uint32_t)texture*UINT32_C(2654435761))&(MOTION_SLOTS-1);}
static VisibleTexture *visible_texture(int32_t texture){
    if(!texture)return NULL;
    for(size_t j=0,i=motion_hash(texture);j<MOTION_SLOTS;++j,i=(i+1)&(MOTION_SLOTS-1)){
        VisibleTexture *v=visible_textures+i;if(v->texpos==texture)return v;if(!v->texpos)return NULL;
    }return NULL;
}
static int prepare_motion_textures(void){
    FrameUse *use=current_frame_use;if(!use)return 0;
    if(use->motion_prepared)return use->motion_prepared==1;
    use->motion_prepared=-1;memset(visible_textures,0,sizeof(visible_textures));
    int w=*(int32_t *)(render_frame.viewport+4),h=*(int32_t *)(render_frame.viewport+8);
    const int32_t *center=render_frame.arrays[13];
    if(!center || w<1 || h<1 || (size_t)w*h>65536)return 0;
    size_t count=0;
    for(int x=0;x<w;++x)for(int y=0;y<h;++y){int32_t tex=center[(size_t)x*h+y];if(!tex)continue;
        if(++count>MAX_PROXIES)return 0;
        for(size_t j=0,i=motion_hash(tex);j<MOTION_SLOTS;++j,i=(i+1)&(MOTION_SLOTS-1)){
            VisibleTexture *v=visible_textures+i;
            if(!v->texpos || v->texpos==tex){v->texpos=tex;++v->count;v->x=x;v->y=y;break;}
        }
    }
    use->motion_prepared=1;return 1;
}
static MotionTrack *motion_track(int32_t id,int32_t texture,int create){
    MotionTrack *reuse=NULL;uint64_t now=GetTickCount64();
    for(size_t j=0,i=motion_hash(id);j<MOTION_SLOTS;++j,i=(i+1)&(MOTION_SLOTS-1)){
        MotionTrack *t=motion_tracks+i;
        if(!t->texpos){if(!reuse)reuse=t;break;}
        if(t->id==id){
            if(t->texpos==texture)return t;
            reuse=t;break;
        }
        if(!reuse && now>=t->seen && now-t->seen>5000)reuse=t;
    }
    if(create && reuse){
        MotionTrack **old=texture_bindings+motion_hash(reuse->texpos);
        if(*old==reuse)*old=NULL;
        *reuse=(MotionTrack){.texpos=texture,.id=id};return reuse;
    }
    return NULL;
}
/* A hash collision can only drop the optional overlap fallback. It cannot
 * redirect a live track or associate a different texture with this actor. */
static MotionTrack *bound_motion(int32_t texture){
    MotionTrack *t=texture_bindings[motion_hash(texture)];
    return t && t->texpos==texture?t:NULL;
}
static MotionTrack *bind_motion(int32_t id,const VisibleTexture *v){
    MotionTrack *t=motion_track(id,v->texpos,1);
    MotionTrack **binding=texture_bindings+motion_hash(v->texpos);
    if(v->count==1)*binding=t;
    else if(*binding && (*binding)->texpos==v->texpos)*binding=NULL;
    return t;
}
static int actor_cell(const Snapshot *actors,int x,int y,const Unit **first){
    if(!actors)return -1;
    Unit key={.x=x,.y=y};size_t lo=0,hi=actors->count;
    while(lo<hi){size_t m=lo+(hi-lo)/2;if(unit_position_compare(actors->units+m,&key)<0)lo=m+1;else hi=m;}
    if(lo==actors->count || unit_position_compare(actors->units+lo,&key))return 0;
    *first=actors->units+lo;
    return lo+1<actors->count && !unit_position_compare(actors->units+lo+1,&key)?2:1;
}
static int actor_occupancy(const Snapshot *actors,int x,int y,int32_t *id){
    const Unit *first;
    int count=actor_cell(actors,x,y,&first);
    if(count>0)*id=first->id;
    return count;
}
/* Require an exact, singly occupied cell for work. Walking can still use its
 * previous texture association when the moving actor crosses a crowded cell. */
static const WorkPose *matching_stationary_pose(int32_t id,int x,int y) {
    const WorkSnapshot *work=work_data;
    const FrameKey *view=&render_frame.key;
    const Snapshot *walking=snapshot_data;
    if (!work || !current_frame_use || current_frame_use->foreground_transition ||
        !walking || !walking->floor_view_valid ||
        walking->view_x!=view->x || walking->view_y!=view->y || walking->view_z!=view->z) return NULL;
    uint64_t now=GetTickCount64();
    int32_t occupant;
    if (!work_view_ready(view->x,view->y,view->z,now) || !actor_data || now-actor_data->timestamp>SNAPSHOT_TTL_MS ||
        actor_occupancy(actor_data,x,y,&occupant)!=1 || occupant!=id) return NULL;
    WorkPose key={.id=id};
    const WorkPose *pose=bsearch(&key,work->poses,work->count,sizeof(WorkPose),work_id_compare);
    return pose && pose->x==x && pose->y==y ? pose:NULL;
}
static const WorkPose *matching_combat_pose(int32_t texture,int x,int y) {
    if(!work_data || texture<=0)return NULL;
    int32_t id;
    if(actor_occupancy(actor_data,x,y,&id)!=1)return NULL;
    const WorkPose *pose=matching_stationary_pose(id,x,y);
    return pose && (pose->hit || pose->attack_direction) ? pose:NULL;
}
static int matching_dodge(int x,int y) {
    if(!work_data || !work_data->dodge_count)return 0;
    int32_t id;
    if(actor_occupancy(actor_data,x,y,&id)!=1)return 0;
    const WorkPose *pose=matching_stationary_pose(id,x,y);
    return pose && pose->dodge;
}
static uint16_t swing_visible_tiles(int32_t id,int x,int y,uint16_t coverage) {
    /* The worker's own cell was verified by matching_stationary_pose. */
    for (int dy=0;dy<SWING_GRID;++dy) for (int dx=0;dx<SWING_GRID;++dx) {
        uint16_t tile=1<<(dy*SWING_GRID+dx);
        if (!(coverage&tile) || tile==SWING_HOME) continue;
        int32_t occupant=-1;
        int count=actor_occupancy(actor_data,x+dx-1,y+dy-1,&occupant);
        if (count>1 || (count==1 && occupant!=id)) coverage&=~tile;
    }
    return coverage;
}
static void apply_stationary_pose(MotionResult *motion,const Unit *unit,int x,int y) {
    if ((motion->active && motion->progress<1) || unit->gait!=DWARF_GAIT ||
        !matching_stationary_pose(unit->id,x,y)) return;
    *motion=(MotionResult){.active=1,.sx=(float)x,.sy=(float)y,.progress=1,
        .movement_id=STATIONARY_POSE_FLAG|(uint32_t)unit->id};
}
static int foot_actor_valid(const Snapshot *actors,int x,int y){
    uint64_t now=GetTickCount64();int32_t id;
    return actors && now>=actors->timestamp && now-actors->timestamp<=SNAPSHOT_TTL_MS &&
        actor_occupancy(actors,x,y,&id)==1;
}
static int tracked_unit(const Snapshot *s,const MotionTrack *t,int x,int y,Unit *out){
    if(!s || !t || memcmp(&t->key,&render_frame.key,sizeof(FrameKey)))return 0;
    uint64_t now=GetTickCount64();if(now<t->seen || now-t->seen>FRAME_TTL_MS)return 0;
    for(size_t i=0;i<s->count;++i)if(s->units[i].id==t->id && abs(s->units[i].x-x)<=1 && abs(s->units[i].y-y)<=1){*out=s->units[i];return 1;}
    return 0;
}
/* Caller holds snapshot_lock. Legacy/non-render callers preserve strict
 * positional behavior; render callers may use a prior proven texture binding. */
static int resolve_visual_unit(const Snapshot *s,int32_t texture,int x,int y,Unit *out){
    if((s && s->depth) || !current_frame_use || !actor_data)return find_unit(s,x,y,out);
    if(!s || (s->floor_view_valid && (s->view_x!=render_frame.key.x || s->view_y!=render_frame.key.y ||
        s->view_z!=render_frame.key.z)))return 0;
    uint64_t now=GetTickCount64();
    if(now<actor_data->timestamp || now-actor_data->timestamp>SNAPSHOT_TTL_MS)return 0;
    int32_t only=-1;int occupancy=actor_occupancy(actor_data,x,y,&only);
    Unit exact;
    if(occupancy==1 && find_unit(s,x,y,&exact) && exact.id==only){*out=exact;return 1;}
    if(!prepare_motion_textures())return 0;
    VisibleTexture *v=visible_texture(texture);
    if(!v || v->count!=1){InterlockedIncrement64(&ambiguous_texture_skips);return 0;}
    return tracked_unit(s,bound_motion(texture),x,y,out);
}
/* An ordinary creature can have occupancy but no gait row. Synthesize only
 * translation, and only from a single actor in the matching main viewport.
 * Never feed this fallback into the pose, facing or rotation lookup. */
static int resolve_motion_unit(int32_t texture,int x,int y,uint64_t now,Unit *out){
    const Snapshot *s=snapshot_data;
    if(!s || !actor_data || s->viewport_slot!=current_frame_use->authorized_slot ||
       actor_data->viewport_slot!=s->viewport_slot || now<s->timestamp || now-s->timestamp>SNAPSHOT_TTL_MS ||
       now<actor_data->timestamp || now-actor_data->timestamp>SNAPSHOT_TTL_MS)return 0;
    if(!s->floor_view_valid)return !current_frame_use->camera_pan && resolve_visual_unit(s,texture,x,y,out);
    if(s->view_x!=render_frame.key.x || s->view_y!=render_frame.key.y || s->view_z!=render_frame.key.z)return 0;
    int32_t id;
    if(actor_occupancy(actor_data,x,y,&id)!=1)
        return !current_frame_use->camera_pan && resolve_visual_unit(s,texture,x,y,out);
    const Unit *exact;
    int count=actor_cell(s,x,y,&exact);
    if(count==1 && exact->id==id){*out=*exact;return 1;}
    if(count)return 0;
    *out=(Unit){.id=id,.x=x,.y=y,.gait=SMOOTH_GAIT,.retarget_ok=1};
    return 1;
}
/* A status glyph also belongs to prone/noncitizen actors. Keep a separate
 * identity binding so their original center motion is not replaced or leaned. */
static int resolve_status_actor(int32_t texture,int x,int y){
    if(!actor_data)return 0;
    uint64_t now=GetTickCount64();
    if(now<actor_data->timestamp || now-actor_data->timestamp>SNAPSHOT_TTL_MS)return 0;
    int32_t only=-1;int occupancy=actor_occupancy(actor_data,x,y,&only);
    if(occupancy==2)return 0;
    if(!prepare_motion_textures())return 0;
    VisibleTexture *v=visible_texture(texture);
    if(!v || v->count!=1)return occupancy==1;
    StatusBinding *binding=NULL;
    for(size_t j=0,i=motion_hash(texture);j<MOTION_SLOTS;++j,i=(i+1)&(MOTION_SLOTS-1)){
        StatusBinding *b=status_bindings+i;
        if(b->texture==texture || !b->texture || (now>=b->seen && now-b->seen>5000)){binding=b;break;}
    }
    if(occupancy==1){
        if(binding)*binding=(StatusBinding){.texture=texture,.id=only,.x=x,.y=y,.seen=now,.key=render_frame.key};
        return 1;
    }
    if(binding && binding->texture==texture && now>=binding->seen && now-binding->seen<=FRAME_TTL_MS &&
        !memcmp(&binding->key,&render_frame.key,sizeof(FrameKey)) && abs(binding->x-x)<=1 && abs(binding->y-y)<=1){
        for(size_t i=0;i<actor_data->count;++i){const Unit *u=actor_data->units+i;
            if(u->id==binding->id && abs(u->x-x)<=1 && abs(u->y-y)<=1 &&
                actor_occupancy(actor_data,u->x,u->y,&only)==1 && only==u->id)return 1;
        }
    }
    Unit unit;
    return occupancy==0 && resolve_visual_unit(snapshot_data,texture,x,y,&unit) &&
        foot_actor_valid(actor_data,unit.x,unit.y) &&
        actor_occupancy(actor_data,unit.x,unit.y,&only)==1 && only==unit.id;
}
static float motion_progress(uint32_t now,uint32_t start){float p=(uint32_t)(now-start)/100.0f;if(p>1)p=1;return (3-2*p)*p*p;}
static uint32_t motion_start(uint32_t now,float eased){
    float lo=0,hi=1;for(int i=0;i<16;++i){float m=(lo+hi)*.5f;if(m*m*(3-2*m)<eased)lo=m;else hi=m;}
    return now-(uint32_t)lroundf((lo+hi)*50);
}
static float tracked_progress(const MotionTrack *track,uint32_t tick){
    if(!track->walking.duration)return motion_progress(tick,track->start);
    float t=(uint32_t)(tick-track->start)/(float)track->walking.duration;
    if(t>=1)return 1;
    /* Keep moving as the next step starts, then settle at its destination. */
    return t+t*t*(1-t);
}
static double tracked_lean(const WalkingStep *step,float progress){
    double lean=step_angle(progress,step->side,1);
    if(!step->duration || progress>=0.38f)return lean;
    double t=progress/0.38;
    double blend=t*t*(3-2*t);
    return step->initial_lean*(1-blend)+lean*blend;
}
static double walking_angle(const Snapshot *s,const Proxy *center,const Unit *unit,double amount,int *side){
    if(current_frame_use && !s->depth && !(center->movement_id&(RAMP_MOTION_FLAG|STAIR_MOTION_FLAG))){
        const MotionTrack *track=motion_track(unit->id,center->texpos,0);
        uint64_t now=GetTickCount64();
        if(track && track->walking.side && track->id==unit->id && track->tx==center->tx && track->ty==center->ty &&
           track->motion.movement_id==center->movement_id && now>=track->seen && now-track->seen<=FRAME_TTL_MS &&
           !memcmp(&track->key,&render_frame.key,sizeof(track->key))){
            *side=track->walking.side;
            return tracked_lean(&track->walking,center->progress)*amount;
        }
    }
    return step_angle(center->progress,*side,amount);
}
static int start_walking_handoff(MotionTrack *track,const Unit *unit,int x,int y,uint32_t tick){
    if(!track->walking.side || !track->motion.active || unit->gait==QUADRUPED_GAIT || unit->gait==SMOOTH_GAIT ||
       abs(track->tx-x)>1 || abs(track->ty-y)>1 || (track->tx==x && track->ty==y))return 0;
    uint32_t elapsed=tick-track->start;
    float p=tracked_progress(track,tick);
    if(p>=1 && (!track->walking.duration || elapsed>track->walking.duration+8))return 0;
    float sx=track->motion.sx+(track->tx-track->motion.sx)*p;
    float sy=track->motion.sy+(track->ty-track->motion.sy)*p;
    float limit=unit->retarget_ok?1.75f:1.01f;
    if(!(fabsf(x-sx)<=limit && fabsf(y-sy)<=limit) || (near_float(x,sx) && near_float(y,sy)))return 0;
    /* Follow the observed cadence with a little room for frame variation.
     * A gap between steps returns the actor to the normal duration. */
    uint32_t duration=elapsed+6;
    if(duration<44)duration=44;
    if(duration>100)duration=100;
    track->walking=(WalkingStep){.side=-track->walking.side,.duration=duration,
        .initial_lean=(float)tracked_lean(&track->walking,p)};
    track->tx=x;track->ty=y;track->start=tick;
    track->motion=(MotionResult){.active=1,.sx=sx,.sy=sy,
        .movement_id=RECOVERED_MOTION_FLAG|++recovered_motion_serial};
    InterlockedIncrement64(&walking_handoffs);
    return 1;
}
/* Start only from a destination sprite in the coherent main frame. The
 * upstream proxy pass handles coverage, fragments and status glyphs. */
static int start_floor_motion(MotionTrack *track,MotionResult *out,const Unit *unit,
                              const Snapshot *s,int x,int y,int w,int h,uint32_t tick,uint64_t now){
    if(!unit->floor_serial || (track->id==unit->id && track->floor_serial==unit->floor_serial) ||
       current_frame_use->foreground_transition)return 0;
    if(x!=unit->x || y!=unit->y || !foot_actor_valid(actor_data,x,y) ||
       !s->floor_view_valid || s->view_x!=render_frame.key.x || s->view_y!=render_frame.key.y ||
       s->view_z!=render_frame.key.z)return 0;
    int stair=unit->stair_direction;
    int sx=x+(unit->floor_dx>0)-(unit->floor_dx<0),sy=y+(unit->floor_dy>0)-(unit->floor_dy<0);
    int footprint_y=sy+stair;
    if(sx<0 || sx>=w || footprint_y<0 || footprint_y>=h)return 0;
    const int32_t *main_center=render_frame.arrays[13];
    if(main_center[(size_t)sx*h+footprint_y])return 0;
    size_t source=(size_t)sx*h+sy;
    for(int i=0;i<8;++i){
        const LowerFrame *lower=lower_frames+i;
        if(!lower_frame_valid(lower,&render_frame.key,now))continue;
        const int32_t *lower_center;
        memcpy(&lower_center,lower->viewport+0x28+13*sizeof(void *),sizeof(lower_center));
        if(lower_center && lower_center[source]==track->texpos)return 0;
    }
    track->id=unit->id;track->tx=x;track->ty=y;track->start=tick;track->seen=now;
    track->key=render_frame.key;track->floor_serial=unit->floor_serial;
    track->walking=(WalkingStep){0};
    /* The logical stair position has unchanged X/Y. Use only a short
     * displacement at the destination to suggest planting a foot. */
    track->motion=(MotionResult){.active=1,.sx=x+unit->floor_dx*0.5f,
        .sy=y+unit->floor_dy*0.5f+stair*0.26f,
        .movement_id=(stair?STAIR_MOTION_KIND:RAMP_MOTION_KIND)|++recovered_motion_serial};
    *out=track->motion;
    InterlockedIncrement64(stair?&stair_motion_starts:&ramp_motion_starts);
    if(unit->gait!=DWARF_GAIT)InterlockedIncrement64(&creature_floor_steps);
    return 1;
}
static int recover_center_motion(MotionTrack *track,const MotionResult *raw,int x,int y,const Unit *unit,uint32_t now,MotionResult *out){
    MotionTrack prior=*track;uint64_t real=GetTickCount64();
    int same=track->texpos && track->id==unit->id && real>=track->seen && real-track->seen<=FRAME_TTL_MS && !memcmp(&track->key,&render_frame.key,sizeof(FrameKey));
    if(same && (track->motion.movement_id>>63) && track->tx==x && track->ty==y){
        *out=track->motion;out->progress=tracked_progress(track,now);out->active=out->progress<1;track->seen=real;
        return !track->walking.duration;
    }
    if(same && start_walking_handoff(track,unit,x,y,now)){
        track->seen=real;*out=track->motion;return !raw->active;
    }
    int side=unit->gait==QUADRUPED_GAIT || unit->gait==SMOOTH_GAIT?0:unit->side;
    if(same && side && track->walking.side && (track->tx!=x || track->ty!=y) &&
       abs(track->tx-x)<=1 && abs(track->ty-y)<=1 && (uint32_t)(now-track->start)<=140)side=-track->walking.side;
    if(same && (track->motion.movement_id>>63) && (track->tx!=x || track->ty!=y) &&
       (!track->walking.duration || !(fabsf(raw->sx-track->tx)<=1.01f && fabsf(raw->sy-track->ty)<=1.01f)))
        raw=&(MotionResult){.progress=1};
    if(raw->active){
        if(!same || raw->movement_id!=track->motion.movement_id || track->tx!=x || track->ty!=y){
            track->start=motion_start(now,raw->progress);
            track->walking=(WalkingStep){.side=side};
        }
#if DRC_ACTIONS /* profile */
        track->id=unit->id;track->tx=x;track->ty=y;track->key=render_frame.key;track->motion=*raw;track->seen=real;*out=*raw;return 0;
#else /* DRC_ACTIONS */
        track->id=unit->id;track->tx=x;track->ty=y;track->key=render_frame.key;track->motion=*raw;track->seen=GetTickCount64();*out=*raw;return 0;
#endif /* DRC_ACTIONS */
    }
#if DRC_ACTIONS /* profile */
    if(!same){track->id=unit->id;track->tx=x;track->ty=y;track->key=render_frame.key;track->motion=(MotionResult){.sx=(float)x,.sy=(float)y,.progress=1};track->walking=(WalkingStep){0};track->seen=real;return 0;}
#else /* DRC_ACTIONS */
    if(!same){track->id=unit->id;track->tx=x;track->ty=y;track->key=render_frame.key;track->motion=(MotionResult){.sx=(float)x,.sy=(float)y,.progress=1};track->walking=(WalkingStep){0};track->seen=GetTickCount64();return 0;}
#endif /* DRC_ACTIONS */
    float p=track->motion.active?tracked_progress(track,now):1;
    if(track->tx==x && track->ty==y){
#if DRC_ACTIONS /* profile */
        track->seen=real;
#else /* DRC_ACTIONS */
        track->seen=GetTickCount64();
#endif /* DRC_ACTIONS */
        if(!track->motion.active || p>=1)return 0;
        *out=track->motion;out->progress=p;return 1;
    }
    float sx=track->motion.sx+(track->tx-track->motion.sx)*p,sy=track->motion.sy+(track->ty-track->motion.sy)*p;
    float limit=unit->retarget_ok?4.01f:1.01f;
    if(fabsf(x-sx)>limit || fabsf(y-sy)>limit){*track=(MotionTrack){.texpos=prior.texpos,.id=unit->id,.floor_serial=prior.floor_serial};return 0;}
#if DRC_ACTIONS /* profile */
    track->tx=x;track->ty=y;track->start=now;track->seen=real;
#else /* DRC_ACTIONS */
    track->tx=x;track->ty=y;track->start=now;track->seen=GetTickCount64();
#endif /* DRC_ACTIONS */
    track->walking=(WalkingStep){.side=side};
    track->motion=(MotionResult){.active=1,.sx=sx,.sy=sy,.progress=0,.movement_id=UINT64_C(0x8000000000000000)|++recovered_motion_serial};
    *out=track->motion;return 1;
}
/* Lower planes have no reliable producer trajectory when zlevel is off.
 * Lua supplies the observed step once, then repeats its serial for fragments
 * and later frames. Keep the origin relative to the destination so neither
 * a tile pan nor a fractional camera offset can become a second move. */
static LowerMotion *lower_motion_slot(int32_t id,unsigned depth,uint64_t now){
    size_t i=motion_hash((uint32_t)id+depth*257u);
    LowerMotion *reuse=NULL;
    for(int j=0;j<16;++j,i=(i+1)&(MOTION_SLOTS-1)){
        LowerMotion *t=lower_motions+i;
        if(t->id==id && t->depth==depth)return t;
        if(!t->depth)return reuse?reuse:t;
        if(!reuse && now>=t->seen && now-t->seen>FRAME_TTL_MS)reuse=t;
    }
    return reuse;
}
static void lower_center_motion(MotionResult *out,const Unit *u,int texture,unsigned depth,uint32_t tick){
    *out=(MotionResult){.progress=1};
    if(!u->floor_serial || !depth || depth>8 || !texture)return;
    uint64_t now=GetTickCount64();
    const FrameKey *key=&render_frame.key;
    LowerMotion *t=lower_motion_slot(u->id,depth,now);
    if(!t)return;
    int bound=t->depth==depth && t->id==u->id && t->view.epoch==key->epoch;
    int same=bound && t->texture==texture && now>=t->seen && now-t->seen<=FRAME_TTL_MS &&
        t->view.z==key->z && t->view.zoom==key->zoom && t->view.sw==key->sw && t->view.sh==key->sh &&
        !memcmp(t->view.view,key->view,sizeof(key->view));
    int64_t dx=(int64_t)t->view.x+t->x-key->x-u->x,dy=(int64_t)t->view.y+t->y-key->y-u->y;
    if(bound && t->serial==u->floor_serial){
        if(!same || dx || dy)return;
    }else{
        float sx=u->floor_dx,sy=u->floor_dy;
        if(same && dx==u->floor_dx && dy==u->floor_dy){
            float left=1-motion_progress(tick,t->start);
            float x=sx+t->motion.sx*left,y=sy+t->motion.sy*left;
            float limit=u->retarget_ok?4.01f:1.01f;
            if(fabsf(x)<=limit && fabsf(y)<=limit){sx=x;sy=y;}
        }
        *t=(LowerMotion){.start=tick,.id=u->id,.texture=texture,.depth=depth,.serial=u->floor_serial,
            .motion={.sx=sx,.sy=sy,.movement_id=RECOVERED_MOTION_FLAG|++recovered_motion_serial}};
        InterlockedIncrement64(&lower_step_starts);
        if(u->gait!=DWARF_GAIT)InterlockedIncrement64(&lower_creature_steps);
        if(u->gait==QUADRUPED_GAIT)InterlockedIncrement64(&lower_pet_steps);
        if(u->gait==SMOOTH_GAIT)InterlockedIncrement64(&lower_smooth_steps);
    }
    t->view=*key;t->seen=now;t->x=u->x;t->y=u->y;
    float p=motion_progress(tick,t->start);
    if(p>=1)return;
    *out=t->motion;out->sx+=u->x;out->sy+=u->y;
    out->progress=p;out->active=1;
    if(current_frame_use && current_frame_use->camera_pan)InterlockedIncrement64(&lower_pan_steps);
}
/* The lower collector borrows its depth's snapshot under snapshot_lock. */
static MotionResult *lower_movement(void *manager,MotionResult *out,const void *vp,uint8_t layer,int x,int y){
    int32_t w,h;memcpy(&w,(const uint8_t *)vp+4,4);memcpy(&h,(const uint8_t *)vp+8,4);
    const int32_t *centers,*designations;
    memcpy(&centers,(const uint8_t *)vp+0x28+13*sizeof(void *),sizeof(centers));
    if(!centers || x<0 || y<0 || x>=w || y>=h)goto skip;
    int ax=0,ay=0,foot=0;
    if(layer==8){
        memcpy(&designations,(const uint8_t *)vp+0x28+23*sizeof(void *),sizeof(designations));
        if(!designations)goto skip;
        int32_t texture=designations[(size_t)x*h+y];
        foot=is_foot_status(texture);
        if(!foot && (!is_head_status(texture) || centers[(size_t)x*h+y]))goto skip;
        ay=foot?0:1;
    }else if(!anchor_offsets(layer,&ax,&ay))goto skip;
    int cx=x+ax,cy=y+ay;Unit unit;
    if(cx<0 || cy<0 || cx>=w || cy>=h || !centers[(size_t)cx*h+cy] ||
       !find_unit(lower_collect_snapshot,cx,cy,&unit))goto skip;
    int sx=cx+unit.floor_dx,sy=cy+unit.floor_dy;
    if(sx<0 || sy<0 || sx>=w || sy>=h)goto skip;
    lower_center_motion(out,&unit,centers[(size_t)cx*h+cy],lower_collect_snapshot->depth,*(uint32_t *)manager);
    if(layer!=1 && out->active){out->sx-=ax;out->sy-=ay;out->inherited=layer==8?0:1;}
    return out;
skip:
    *out=(MotionResult){.progress=1};return out;
}
/* Use independently identified unit positions to retain a trajectory in world
 * coordinates while the camera moves. Never inherit a producer camera delta. */
static void pan_unit_motion(MotionTrack *track,const Unit *unit,int x,int y,uint32_t tick,uint64_t now,MotionResult *out){
    const FrameKey *key=&render_frame.key;
    int same=track && track->id==unit->id && now>=track->seen && now-track->seen<=FRAME_TTL_MS &&
        track->key.epoch==key->epoch && track->key.z==key->z && track->key.zoom==key->zoom &&
        track->key.sw==key->sw && track->key.sh==key->sh && !memcmp(track->key.view,key->view,sizeof(key->view));
    int64_t dx=same?(int64_t)track->key.x-key->x:0,dy=same?(int64_t)track->key.y-key->y:0;
    if(same && ((unit->floor_serial && track->floor_serial!=unit->floor_serial) ||
       llabs(dx)>512 || llabs(dy)>512 ||
       llabs((int64_t)track->tx+dx-x)>1 || llabs((int64_t)track->ty+dy-y)>1))same=0;
    *out=(MotionResult){.sx=(float)x,.sy=(float)y,.progress=1};
    if(!track)return;
    if(!same){
        *track=(MotionTrack){.texpos=track->texpos,.id=unit->id,.tx=x,.ty=y,.seen=now,.key=*key,
            .motion=*out,.floor_serial=track->floor_serial,.pan=1};
        return;
    }
    if(memcmp(&track->key,key,sizeof(*key))){
        track->tx+=(int32_t)dx;track->ty+=(int32_t)dy;
        track->motion.sx+=(float)dx;track->motion.sy+=(float)dy;
        track->key=*key;InterlockedIncrement64(&camera_pan_unit_rebases);
    }
    MotionResult empty={.progress=1};
    recover_center_motion(track,&empty,x,y,unit,tick,out);
    track->pan=1;
    InterlockedIncrement64(&camera_pan_actors_followed);
}
/* DFHack owns ordinary movement outside pans. Remember the source and tick
 * without replacing its result, so a drag can start half-way through a step.
 * Discard out-of-range producer offsets as a future pan source. */
static void remember_smooth_motion(MotionTrack *t,const MotionResult *raw,int x,int y,uint32_t tick,uint64_t now){
    int moving=raw->active && raw->progress>=0 && raw->progress<1 &&
        fabsf(raw->sx-x)<=1.75f && fabsf(raw->sy-y)<=1.75f;
    if(moving && (!t->motion.active || t->motion.movement_id!=raw->movement_id || t->tx!=x || t->ty!=y ||
        now<t->seen || now-t->seen>FRAME_TTL_MS || memcmp(&t->key,&render_frame.key,sizeof(FrameKey))))
        t->start=motion_start(tick,raw->progress);
    t->motion=moving?*raw:(MotionResult){.sx=(float)x,.sy=(float)y,.progress=1};
    t->walking=(WalkingStep){0};t->tx=x;t->ty=y;t->seen=now;t->key=render_frame.key;
}
/* After release the producer can report the camera delta for the current
 * destination. Finish this exact step, including a floor event whose gait
 * row disappeared, then let the next real destination use the producer. */
static int finishing_main_motion(const MotionTrack *t){
    return t && (t->pan || (t->motion.movement_id&(STAIR_MOTION_FLAG|RAMP_MOTION_FLAG)));
}
static int finish_main_motion(MotionTrack *t,int x,int y,uint32_t tick,uint64_t now,MotionResult *out){
    if(!finishing_main_motion(t))return 0;
    if(t->tx!=x || t->ty!=y || now<t->seen || now-t->seen>FRAME_TTL_MS ||
       memcmp(&t->key,&render_frame.key,sizeof(FrameKey))){t->pan=0;return 0;}
    *out=t->motion;
    if(out->active){out->progress=tracked_progress(t,tick);out->active=out->progress<1;}
    t->seen=now;
    return 1;
}
static MotionResult *get_walking_movement(void *manager,MotionResult *out,const void *vp,uint8_t layer,int x,int y){
    if(lower_collect_snapshot && vp==lower_collect_viewport)return lower_movement(manager,out,vp,layer,x,y);
    original_get_movement(manager,out,vp,layer,x,y);
    if(!current_frame_use || vp!=render_frame.viewport || manager!=(uint8_t *)smooth_module+0x57050 || !InterlockedCompareExchange(&enabled,0,0) || !render_bindings_ready())return out;
    if(current_frame_use->camera_pan && current_frame_use->foreground_transition){
        if(out->active)InterlockedIncrement64(&camera_pan_moves_suppressed);
        *out=(MotionResult){.progress=1};
        return out;
    }
    if(x<0 || y<0 || x>=*(int32_t *)(render_frame.viewport+4) || y>=*(int32_t *)(render_frame.viewport+8))return out;
    if(layer==1){
#ifdef DS_STATUS_MOTION_TRACE
        trace_status_motion(out,manager,0,x,y);
#endif
        if(!prepare_motion_textures()){
            if(current_frame_use->camera_pan)*out=(MotionResult){.progress=1};
            return out;
        }
        int w=*(int32_t *)(render_frame.viewport+4),h=*(int32_t *)(render_frame.viewport+8);
        if(x<0 || y<0 || x>=w || y>=h)return out;
        int32_t tex=((int32_t *)render_frame.arrays[13])[x*h+y];VisibleTexture *v=visible_texture(tex);
        if(!v)return out;
        AcquireSRWLockShared(&snapshot_lock);Unit unit;uint64_t now=GetTickCount64();
        if(matching_dodge(x,y)){
            InterlockedIncrement64(&dodge_passthrough);
            ReleaseSRWLockShared(&snapshot_lock);
            return out;
        }
        int valid=resolve_motion_unit(tex,x,y,now,&unit);
        uint32_t tick=*(uint32_t *)manager;
        if(current_frame_use->camera_pan){
            MotionTrack *t=valid?bind_motion(unit.id,v):NULL;
            if(t){
                if(!start_floor_motion(t,out,&unit,snapshot_data,x,y,w,h,tick,now))
                    pan_unit_motion(t,&unit,x,y,tick,now,out);
                if(out->active && unit.gait==SMOOTH_GAIT)InterlockedIncrement64(&camera_pan_smooth_moves);
                if(out->active && v->count>1)InterlockedIncrement64(&camera_pan_shared_moves);
            }
            else{if(out->active)InterlockedIncrement64(&camera_pan_moves_suppressed);*out=(MotionResult){.progress=1};}
            ReleaseSRWLockShared(&snapshot_lock);
            return out;
        }
        if(!out->active || out->progress>=1){
            const WorkPose *pose=matching_combat_pose(tex,x,y);
            if(pose){
                *out=(MotionResult){.active=1,.sx=(float)x,.sy=(float)y,.progress=1,
                    .movement_id=STATIONARY_POSE_FLAG|(uint32_t)pose->id};
                ReleaseSRWLockShared(&snapshot_lock);
                return out;
            }
        }
        if(valid){MotionTrack *t=bind_motion(unit.id,v);
            if(t && !start_floor_motion(t,out,&unit,snapshot_data,x,y,w,h,tick,now) &&
               !finish_main_motion(t,x,y,tick,now,out)){
                if(unit.gait==SMOOTH_GAIT)remember_smooth_motion(t,out,x,y,tick,now);
                else if(recover_center_motion(t,out,x,y,&unit,tick,out))InterlockedIncrement64(&overlap_motion_recoveries);
            }
            apply_stationary_pose(out,&unit,x,y);
        }
        ReleaseSRWLockShared(&snapshot_lock);
#ifdef DS_STATUS_MOTION_TRACE
        trace_status_motion(out,manager,1,x,y);
#endif
        return out;
    }
    int ax=0,ay=0,foot=0,head=0;
    if(layer==8){
        const int32_t *designations=render_frame.arrays[23];
        int height=*(int32_t *)(render_frame.viewport+8);
        AcquireSRWLockShared(&snapshot_lock);
        foot=designations && is_foot_status(designations[x*height+y]);
        head=designations && is_head_status(designations[x*height+y]);
        ReleaseSRWLockShared(&snapshot_lock);
        /* Layer 8 also contains map orders (dig/smooth/etc.). Only registered
         * unit status glyphs may inherit a unit's interpolation. */
#ifdef DS_DESIGNATION_TRACE
        if(designations)trace_designation_tile(manager,vp,x,y,designations[x*height+y],foot,head);
#endif
        if(!foot && !head){
            return out;
        }
        ay=foot?0:1;
    }else if(!anchor_offsets(layer,&ax,&ay))return out;
    int cx=x+ax,cy=y+ay,w=*(int32_t *)(render_frame.viewport+4),h=*(int32_t *)(render_frame.viewport+8);
    if(cx<0 || cy<0 || cx>=w || cy>=h)return out;
    int32_t tex=((int32_t *)render_frame.arrays[13])[cx*h+cy];
    if(!tex || (layer==8 && !foot && ((int32_t *)render_frame.arrays[13])[x*h+y]))return out;
    AcquireSRWLockShared(&snapshot_lock);Unit unit;
    if(matching_dodge(cx,cy)){
        ReleaseSRWLockShared(&snapshot_lock);
        return out;
    }
    int valid,follow=current_frame_use->camera_pan;
    if(foot || head)valid=resolve_status_actor(tex,cx,cy);
    else if(matching_combat_pose(tex,cx,cy))valid=1;
    else{
        valid=resolve_motion_unit(tex,cx,cy,GetTickCount64(),&unit);
        if(valid && !follow){
            follow=unit.floor_serial || finishing_main_motion(motion_track(unit.id,tex,0));
            if(unit.gait==SMOOTH_GAIT && !follow)valid=0; /* Preserve ordinary producer fragments. */
        }
    }
    ReleaseSRWLockShared(&snapshot_lock);
    if(!valid){
        if(current_frame_use->camera_pan)*out=(MotionResult){.progress=1};
        return out;
    }
    MotionResult center;get_walking_movement(manager,&center,vp,1,cx,cy);
    if(center.active && (layer!=8 || !(center.movement_id&STATIONARY_POSE_FLAG))){
        *out=center;out->sx-=ax;out->sy-=ay;out->inherited=layer==8?0:1;
        if(layer==8)InterlockedIncrement64(foot?&foot_status_followed:&bubble_motion_followed);
    }
    else if(layer==8 || follow)*out=(MotionResult){.progress=1};
    return out;
}

static MotionResult *get_movement_wrapper(void *manager,MotionResult *out,const void *vp,uint8_t layer,int x,int y) {
    if (!DRC_ACTIONS) return get_walking_movement(manager,out,vp,layer,x,y);

    original_get_movement(manager,out,vp,layer,x,y);
    if (!current_frame_use || vp!=render_frame.viewport || manager!=(uint8_t *)smooth_module+0x57050 ||
        !InterlockedCompareExchange(&enabled,0,0) || !render_bindings_ready()) return out;

    int ax,ay;
    if (!anchor_offsets(layer,&ax,&ay)) return out;
    int cx=x+ax,cy=y+ay;
    int w=*(int32_t *)(render_frame.viewport+4),h=*(int32_t *)(render_frame.viewport+8);
    const int32_t *textures=render_frame.arrays[13];
    if (cx<0 || cx>=w || cy<0 || cy>=h || !textures || !textures[cx*h+cy]) return out;

    int32_t id=-1,occupant;
    AcquireSRWLockShared(&snapshot_lock);
    if (work_data && actor_occupancy(actor_data,cx,cy,&occupant)==1) {
        const WorkPose *pose=matching_stationary_pose(occupant,cx,cy);
        if (pose && pose->dodge) {
            if (layer==1) InterlockedIncrement64(&dodge_passthrough);
        } else if (pose && (!out->active || out->progress>=1)) {
            Unit unit;
            if (pose->hit || pose->attack_direction || (find_unit(snapshot_data,cx,cy,&unit) && unit.id==occupant && unit.gait==DWARF_GAIT))
                id=occupant;
        }
    }
    ReleaseSRWLockShared(&snapshot_lock);

    if (id<0) return out;
    if (layer!=1) {
        MotionResult center;
        original_get_movement(manager,&center,vp,1,cx,cy);
        if (center.active && center.progress<1) return out;
    }
    /* Only stationary overlays need synthetic proxies. Walking keeps the
     * producer's source, destination, progress and movement ID. */
    *out=(MotionResult){.active=1,.sx=(float)x,.sy=(float)y,.progress=1,
        .movement_id=STATIONARY_POSE_FLAG|(uint32_t)id,.inherited=layer!=1};
    return out;
}
