#include "walk-body.h"

/* Builds one two-step cycle from the same color-resolved layers as work poses. */
enum { WALK_PIXELS_HIGH=72 };
enum { WALK_STATIC, WALK_RIGHT_LEG, WALK_LEFT_LEG, WALK_RIGHT_ARM, WALK_LEFT_ARM, WALK_TORSO, WALK_WAIST, WALK_PARTS };

static int walk_layer(const char *token) {
    if(strstr(token,"RIGHT_LEG") || strstr(token,"RIGHT_FOOT") ||
       strstr(token,"CLOTHING_RL_") || strstr(token,"CLOTHING_RF_")) return WALK_RIGHT_LEG;
    if(strstr(token,"LEFT_LEG") || strstr(token,"LEFT_FOOT") ||
       strstr(token,"CLOTHING_LL_") || strstr(token,"CLOTHING_LF_")) return WALK_LEFT_LEG;
    if(strstr(token,"RIGHT_SHOULDER") || strstr(token,"RIGHT_HAND") ||
       strstr(token,"CLOTHING_RA_") || strstr(token,"CLOTHING_RH_")) return WALK_RIGHT_ARM;
    if(strstr(token,"LEFT_SHOULDER") || strstr(token,"LEFT_HAND") ||
       strstr(token,"CLOTHING_LA_") || strstr(token,"CLOTHING_LH_")) return WALK_LEFT_ARM;
    if(strstr(token,"CLOTHING_TORSO_") || strstr(token,"_BODY")) return WALK_TORSO;
    if(strstr(token,"CLOTHING_WAIST_")) return WALK_WAIST;
    return WALK_STATIC;
}

static Matrix walk_leg(double phase) {
    const double hip=54,leg=8,stride=4.5;
    double dx=-stride+4*stride*phase,dy=0;
    if(phase>=.5) {
        double recovery=2*phase-1;
        double lift=sin(3.14159265358979323846*recovery);
        dx=eased(stride,-stride,recovery);
        dy=-4.0*lift*lift;
    }
    return (Matrix){1,0,dx/leg,1+dy/leg,-dx*hip/leg,-dy*hip/leg};
}

static int build_walk(lua_State *s) {
    size_t length=0;
    const char *path=L.tolstring(s,1,&length);
    const char *error="No complete, reproducible walking appearance";
    int ok=0,ax=-1,ay=-1,parts=0;
    int valid_mask=0;
    double mask=L.number(s,2,&valid_mask);
    unsigned has=0,held=valid_mask && mask>=0 && mask<=WALK_BOTH_HELD ? (unsigned)mask : 0,shoulders=0;
    double x[2]={0},y[2]={0};
    int roles[LIMIT];
    uint8_t *atlas=NULL,*frame=NULL;
    if(!path || !length || length>32760 || strlen(path)!=length || InterlockedCompareExchange(&active,0,0)) goto done;
    for(size_t i=0;i<count;++i) if(records[i].event==2) {
        const Record *r=records+i;
        if(++parts>256) goto done;
        if(ax<0 && strstr(r->token,"RIGHT_FOOT")) {ax=r->tile_x;ay=r->tile_y;}
        roles[i]=walk_layer(r->token);
        has|=1u<<roles[i];
        if(is_tool(r->token) && (roles[i]==WALK_RIGHT_ARM || roles[i]==WALK_LEFT_ARM))
            held|=1u<<(roles[i]-WALK_RIGHT_ARM);
    }
    unsigned limbs=(1u<<(WALK_LEFT_ARM+1))-1;
    if(ax<0 || (has&limbs)!=limbs || !validate_layers()) goto done;
    for(size_t i=0;i<count;++i) if(records[i].event==2 && strstr(records[i].token,"_SHOULDER") &&
                                  (roles[i]==WALK_RIGHT_ARM || roles[i]==WALK_LEFT_ARM)) {
        int side=roles[i]-WALK_RIGHT_ARM;
        if(!(shoulders&(1u<<side)) && shoulder_pivot(records+i,ax,ay,x+side,y+side)) shoulders|=1u<<side;
    }
    if(shoulders!=3) goto done;
    atlas=calloc(2304*WALK_PIXELS_HIGH,4);
    frame=calloc(96*WALK_PIXELS_HIGH,4);
    error="Cannot allocate walking atlas";
    if(!atlas || !frame) goto done;
    double pelvis_x=(x[0]+x[1])*.5,pelvis_y=54;
    for(int f=0;f<24;++f) {
        double right=f/24.0,left=((f+12)%24)/24.0;
        double stride=cos(6.28318530717958647692*right);
        double body=walk_body_drive(stride,held);
        Matrix torso=rotation(pelvis_x,pelvis_y,-body*walk_lean_radians);
        torso.e-=32*walk_weight_shift*body;
        Matrix waist=rotation(pelvis_x,pelvis_y,body*walk_lean_radians*.25);
        waist.e+=32*walk_weight_shift*.22*body;
        Matrix poses[WALK_PARTS]={{1,0,0,1,0,0},walk_leg(right),walk_leg(left),
            [WALK_TORSO]=torso,[WALK_WAIST]=waist};
        for(int side=0;side<2;++side) {
            double angle=(side ? stride:-stride)*walk_arm_scale(held,1u<<side)*18*0.017453292519943295;
            poses[WALK_RIGHT_ARM+side]=product(torso,rotation(x[side],y[side],angle));
        }
        memset(frame,0,96*WALK_PIXELS_HIGH*4);
        for(size_t i=0;i<count;++i) if(records[i].event==2)
            render_part(frame,records+i,poses[roles[i]],ax,ay,WALK_PIXELS_HIGH);
        for(int row=0;row<WALK_PIXELS_HIGH;++row)
            memcpy(atlas+((size_t)row*2304+f*96)*4,frame+(size_t)row*96*4,96*4);
    }
    error="Cannot write walking atlas";
    ok=save_tga(path,atlas,WALK_PIXELS_HIGH);
done:
    free(atlas);free(frame);
    L.table(s,0,6);boolfield(s,"ok",ok);
    if(ok) {
        intfield(s,"anchor_x",ax);intfield(s,"anchor_y",ay);intfield(s,"parts",parts);
        boolfield(s,"exact_rest_match",1);
        intfield(s,"held_arms",held);
    } else strfield(s,"error",error);
    return 1;
}
