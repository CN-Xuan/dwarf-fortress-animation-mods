/* Integer camera displacement from unique static 3x3 terrain descriptors.
 * Repeated rooms/uniform floors are excluded rather than guessed. */
typedef struct {uint64_t hash;int16_t x,y;} TerrainAnchor;
typedef struct {void *work;size_t capacity;int valid,dx,dy,inliers,matches,quality_known,has_landmarks;} TerrainShift;
static int terrain_same(void *const *a,void *const *b,size_t n) {
    static const int layers[]={0,2,8,15};
    for(int k=0;k<4;++k){int i=layers[k];if((a[i]==NULL)!=(b[i]==NULL) || (a[i] && memcmp(a[i],b[i],n*4)))return 0;}
    return 1;
}
static int terrain_anchor_cmp(const void *a,const void *b){uint64_t x=((const TerrainAnchor *)a)->hash,y=((const TerrainAnchor *)b)->hash;return x<y?-1:x>y;}
static int terrain_vote_cmp(const void *a,const void *b){uint32_t x=*(const uint32_t *)a,y=*(const uint32_t *)b;return x<y?-1:x>y;}
static size_t terrain_anchors(TerrainAnchor *out,void *const *arrays,int w,int h) {
    static const int layers[]={0,2,8,15};size_t count=0;
    for(int x=1;x<w-1;++x)for(int y=1;y<h-1;++y){
        uint64_t hash=UINT64_C(1469598103934665603);int nonzero=0;
        for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy)for(int k=0;k<4;++k){
            const int32_t *a=arrays[layers[k]];uint32_t value=a?(uint32_t)a[(x+dx)*h+y+dy]:0;
            nonzero|=value!=0;hash=(hash^value)*UINT64_C(1099511628211);
        }
        if(nonzero)out[count++]=(TerrainAnchor){hash,(int16_t)x,(int16_t)y};
    }
    qsort(out,count,sizeof(*out),terrain_anchor_cmp);return count;
}
static void terrain_measure(TerrainShift *s,void *const *before,void *const *after,int w,int h) {
    s->valid=0;s->inliers=s->matches=0;s->quality_known=s->has_landmarks=0;
    if(w<12 || h<12 || w>512 || h>512 || (size_t)w*h>65536)return;
    size_t n=(size_t)w*h,bytes=n*(2*sizeof(TerrainAnchor)+sizeof(uint32_t));
    if(s->capacity<bytes){void *p=realloc(s->work,bytes);if(!p)return;s->work=p;s->capacity=bytes;}
    TerrainAnchor *old=s->work,*cur=old+n;uint32_t *votes=(uint32_t *)(cur+n);
    size_t b=terrain_anchors(cur,after,w,h),i=0,j=0,total=0;int unique=0,lo_x=w,hi_x=0,lo_y=h,hi_y=0;
    for(i=0;i<b;){size_t end=i+1;while(end<b && cur[end].hash==cur[i].hash)++end;
        if(end==i+1){++unique;int x=cur[i].x,y=cur[i].y;if(x<lo_x)lo_x=x;if(x>hi_x)hi_x=x;if(y<lo_y)lo_y=y;if(y>hi_y)hi_y=y;}i=end;}
    s->quality_known=1;s->has_landmarks=unique>=12 && hi_x-lo_x>=8 && hi_y-lo_y>=8;if(!s->has_landmarks)return;
    size_t a=terrain_anchors(old,before,w,h);i=0;
    while(i<a && j<b){
        size_t ie=i+1,je=j+1;while(ie<a && old[ie].hash==old[i].hash)++ie;while(je<b && cur[je].hash==cur[j].hash)++je;
        if(old[i].hash<cur[j].hash)i=ie;
        else if(old[i].hash>cur[j].hash)j=je;
        else{if(ie==i+1 && je==j+1){int dx=old[i].x-cur[j].x,dy=old[i].y-cur[j].y;votes[total++]=(uint32_t)((dx+512)*1024+dy+512);}i=ie;j=je;}
    }
    if(total<12)return;
    qsort(votes,total,sizeof(*votes),terrain_vote_cmp);size_t best=0;uint32_t key=0;
    for(i=0;i<total;){size_t end=i+1;while(end<total && votes[end]==votes[i])++end;if(end-i>best){best=end-i;key=votes[i];}i=end;}
    s->matches=(int)total;s->inliers=(int)best;
    if(best<12 || best*100<total*85)return;
    int dx=(int)(key/1024)-512,dy=(int)(key%1024)-512;
    if(abs(dx)>w/2 || abs(dy)>h/2)return;
    int minx=w,maxx=0,miny=h,maxy=0;i=j=0;
    while(i<a && j<b){size_t ie=i+1,je=j+1;while(ie<a && old[ie].hash==old[i].hash)++ie;while(je<b && cur[je].hash==cur[j].hash)++je;
        if(old[i].hash<cur[j].hash)i=ie;else if(old[i].hash>cur[j].hash)j=je;
        else{if(ie==i+1 && je==j+1 && old[i].x-cur[j].x==dx && old[i].y-cur[j].y==dy){int x=cur[j].x,y=cur[j].y;if(x<minx)minx=x;if(x>maxx)maxx=x;if(y<miny)miny=y;if(y>maxy)maxy=y;}i=ie;j=je;}}
    if(maxx-minx<8 || maxy-miny<8)return;
    s->dx=dx;s->dy=dy;s->valid=1;
}
