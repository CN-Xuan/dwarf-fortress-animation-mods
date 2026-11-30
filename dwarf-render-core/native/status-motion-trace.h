/* QA-only raw/output motion probe, compiled out of every installable package. */
typedef struct {uint64_t wall,id;uint32_t tick;int stage,x,y,active;float sx,sy,p;} StatusMotionRow;
#define STATUS_TRACE_ROWS 4096
static StatusMotionRow status_trace_rows[STATUS_TRACE_ROWS];
static size_t status_trace_count;
static uint32_t status_trace_tick[2];
static SRWLOCK status_trace_lock=SRWLOCK_INIT;
typedef struct {uint64_t wall,age;int ready,cached,rejected,transition,reason,key_equal;} StatusFrameRow;
static StatusFrameRow status_frame_rows[2048];
static size_t status_frame_count;
static uint64_t status_frame_last;
static void trace_status_frame(int ready,int cached,const FrameUse *use){
    uint64_t now=GetTickCount64();
    AcquireSRWLockExclusive(&status_trace_lock);
    if(now-status_frame_last>=40 && status_frame_count<2048){
        status_frame_last=now;
        status_frame_rows[status_frame_count++]=(StatusFrameRow){.wall=now,.age=now-render_frame.timestamp,.ready=ready,.cached=cached,
            .rejected=use->visual_rejected,.transition=use->foreground_transition,.reason=frame_capture_rejection,.key_equal=render_frame.valid};
    }
    ReleaseSRWLockExclusive(&status_trace_lock);
}
static void trace_status_motion(const MotionResult *m,void *manager,int stage,int x,int y){
    /* Only the private matrix's third lane. No unit/world memory writes. */
    if(y!=6 || x<3 || x>14)return;
    uint32_t tick=*(uint32_t *)manager;
    AcquireSRWLockExclusive(&status_trace_lock);
    if(status_trace_tick[stage]!=tick && status_trace_count<STATUS_TRACE_ROWS){
        status_trace_tick[stage]=tick;
        status_trace_rows[status_trace_count++]=(StatusMotionRow){.wall=GetTickCount64(),.tick=tick,.stage=stage,.x=x,.y=y,
            .active=m->active,.sx=m->sx,.sy=m->sy,.p=m->progress,.id=m->movement_id};
    }
    ReleaseSRWLockExclusive(&status_trace_lock);
}
