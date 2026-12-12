enum { STRIKE_SLASH, STRIKE_THRUST, STRIKE_IMPACT, STRIKE_LASH,
       STRIKE_PICK, STRIKE_AXE, STRIKE_MALLET, STRIKE_SLEDGE, STRIKE_CRAFT,
       STRIKE_VANILLA_PICK, STRIKE_COUNT };
enum { WORK_GHOST, WORK_FLASH, WORK_VANILLA };
/* Coordinate-relative poses from Dwarf Actions. Both readers and writers
 * use snapshot_lock so occupancy and the published poses can be checked together. */
typedef struct {
    int32_t id,x,y,millidegrees,breath_permille,swing_texpos,swing_frame,swing_facing,swing_direction;
    int32_t hit,hit_x,hit_y,hit_tint;
    int32_t attack_direction,strike_alpha,strike_kind,strike_travel,work_flash,dodge;
#if !DRC_ACTIONS
    int32_t targeted;
#endif
} WorkPose;
typedef struct {
    uint64_t timestamp;
    size_t count,breath_count,hit_count,dodge_count;
    int32_t x,y,z;
    WorkPose poses[];
} WorkSnapshot;
static WorkSnapshot *work_data;

static int work_view_ready(int32_t x,int32_t y,int32_t z,uint64_t now) {
    return work_data && work_data->count && now-work_data->timestamp<=SNAPSHOT_TTL_MS &&
        work_data->x==x && work_data->y==y && work_data->z==z;
}

static int work_id_compare(const void *a,const void *b) {
    int32_t x=((const WorkPose *)a)->id,y=((const WorkPose *)b)->id;
    return (x>y)-(x<y);
}
static WorkSnapshot *parse_work_snapshot(const char *text,size_t length) {
    if (length>1024*1024) return NULL;
    size_t count=0;
    for (size_t i=0;i<length;++i) if (text[i]=='\n') ++count;
    if (length && text[length-1]!='\n') ++count;
    if (count>MAX_SNAPSHOT) return NULL;
    WorkSnapshot *next=calloc(1,sizeof(*next)+count*sizeof(WorkPose));
    if (!next) return NULL;
    const char *p=text,*end=text+length;
    while (p<end) {
        const char *newline=memchr(p,'\n',(size_t)(end-p));
        const char *finish=newline ? newline:end;
        WorkPose pose={0};
        int32_t *fields[]={&pose.id,&pose.x,&pose.y,&pose.millidegrees};
        for (int i=0;i<4;++i) {
            if (i && (p==finish || *p++!=' ')) goto invalid;
            if (!parse_integer(&p,finish,fields[i])) goto invalid;
        }
        if (p<finish && finish-p>=3 && p[0]==' ' && p[1]=='s' && p[2]==' ') {
            if (DRC_ACTIONS) goto invalid;
            p+=3;
            if (!parse_integer(&p,finish,&pose.swing_texpos) || p==finish || *p++!=' ' ||
                !parse_integer(&p,finish,&pose.swing_frame) || p==finish || *p++!=' ' ||
                !parse_integer(&p,finish,&pose.swing_facing) || pose.swing_texpos<=0 ||
                pose.swing_frame<0 || pose.swing_frame>=SWING_FRAME_COUNT ||
                pose.swing_facing< -1 || pose.swing_facing>1) goto invalid;
#if DRC_ACTIONS /* profile */
            if(p<finish && (*p++!=' ' || !parse_integer(&p,finish,&pose.swing_direction) ||
                pose.swing_direction< -4 || pose.swing_direction>4)) goto invalid;
#else /* DRC_ACTIONS */
            if(p<finish) {
                if(*p++!=' ' || !parse_integer(&p,finish,&pose.swing_direction) ||
                    pose.swing_direction< -4 || pose.swing_direction>4) goto invalid;
                pose.targeted=1;
            }
#endif /* DRC_ACTIONS */
        } else if (finish-p>=3 && p[0]==' ' && p[1]=='a' && p[2]==' ') {
            p+=3;
            if(!parse_integer(&p,finish,&pose.attack_direction) || p==finish || *p++!=' ' ||
               !parse_integer(&p,finish,&pose.strike_alpha) || !pose.attack_direction ||
               pose.attack_direction< -4 || pose.attack_direction>4 ||
               pose.strike_alpha<0 || pose.strike_alpha>255)goto invalid;
            if(p<finish){
                if(finish-p<2 || p[0]!=' ' || !pose.strike_alpha)goto invalid;
                char kind=p[1];
                p+=2;
                /* Uppercase work tokens carry a flash frame instead of swing progress. */
                int vanilla=kind=='V';
                if(vanilla){
                    if(p==finish)goto invalid;
                    kind=*p++;
                }
                if(kind=='X' || kind=='M' || kind=='S' || kind=='C'){
                    pose.work_flash=vanilla ? WORK_VANILLA : WORK_FLASH;
                    kind+='a'-'A';
                }else if(vanilla)goto invalid;
                switch(kind){
                case 't':pose.strike_kind=STRIKE_THRUST;break;
                case 'p':pose.strike_kind=STRIKE_PICK;break;
                case 'v':pose.strike_kind=STRIKE_VANILLA_PICK;break;
                case 'x':pose.strike_kind=STRIKE_AXE;break;
                case 'm':pose.strike_kind=STRIKE_MALLET;break;
                case 's':pose.strike_kind=STRIKE_SLEDGE;break;
                case 'c':pose.strike_kind=STRIKE_CRAFT;break;
                case 'b':pose.strike_kind=STRIKE_IMPACT;break;
                case 'l':pose.strike_kind=STRIKE_LASH;break;
                default:goto invalid;
                }
                if(pose.strike_kind==STRIKE_THRUST || pose.strike_kind>=STRIKE_PICK){
                    if(p==finish || *p++!=' ' || !parse_integer(&p,finish,&pose.strike_travel) ||
                       pose.strike_travel<0 || pose.strike_travel>1000)goto invalid;
                    if((pose.work_flash || pose.strike_kind==STRIKE_VANILLA_PICK) && pose.strike_travel>3)goto invalid;
                }
            }
        } else if (finish-p>=3 && p[0]==' ' && p[1]=='h' && p[2]==' ') {
            p+=3;
            int32_t *hit[]={&pose.hit_x,&pose.hit_y,&pose.hit_tint};
            for (int i=0;i<3;++i) {
                if (i && (p==finish || *p++!=' '))goto invalid;
                if (!parse_integer(&p,finish,hit[i]))goto invalid;
            }
            if(pose.hit_x< -160 || pose.hit_x>160 ||
               pose.hit_y< -160 || pose.hit_y>160 || pose.hit_tint<0 || pose.hit_tint>255)goto invalid;
            pose.hit=1;
            ++next->hit_count;
        } else if (finish-p==2 && p[0]==' ' && p[1]=='d') {
            if(pose.millidegrees)goto invalid;
            p+=2;
            pose.dodge=1;
            ++next->dodge_count;
        } else if (p<finish) {
            if (DRC_ACTIONS || *p++!=' ' || !parse_integer(&p,finish,&pose.breath_permille) || pose.millidegrees ||
                pose.breath_permille<1 || pose.breath_permille>50) goto invalid;
            ++next->breath_count;
        }
        if (p!=finish || pose.id<0 || pose.x<0 || pose.x>INT16_MAX ||
            pose.y<0 || pose.y>INT16_MAX || pose.millidegrees< -12000 || pose.millidegrees>12000) goto invalid;
        next->poses[next->count++]=pose;
        p=newline ? newline+1:end;
    }
    qsort(next->poses,next->count,sizeof(WorkPose),work_id_compare);
    for (size_t i=1;i<next->count;++i) if (next->poses[i-1].id==next->poses[i].id) goto invalid;
    next->timestamp=GetTickCount64();
    return next;
invalid:
    free(next);
    return NULL;
}
