/* Independent const-container and geometry contracts; no DLL/game execution. */
static int dirty_black_height(DirtyNode *node,DirtyNode *head,int *valid){
    if(node==head)return 1;
    if(!node->color && ((!node->left->nil && !node->left->color) || (!node->right->nil && !node->right->color)))*valid=0;
    if(node->left!=head && node->left->parent!=node)*valid=0;
    if(node->right!=head && node->right->parent!=node)*valid=0;
    int a=dirty_black_height(node->left,head,valid),b=dirty_black_height(node->right,head,valid);
    if(a!=b)*valid=0;return a+node->color;
}
static int redraw_guard_tests(void){
    int checks=0,failures=0;
#define DIRTY_CHECK(v) do{++checks;if(!(v)){++failures;printf("redraw guard line %d failed\n",__LINE__);}}while(0)
    /* Same clip semantics for every exact owned header and unrelated memory;
     * arbitrary/null/inaccessible pointers must retain the old rejection. */
    {
        uint8_t foreign[VIEWPORT_BYTES]={0};
        uint8_t *headers[10]={render_frame.viewport,foreign};
        for(int i=0;i<8;++i)headers[i+2]=lower_frames[i].viewport;
        int32_t clip[4]={2,17,3,12};
        for(int mode=0;mode<2;++mode){
#ifdef DS_CLIP_DIAGNOSTIC
        InterlockedExchange(&owned_clip_fastpath,mode);
#endif
        for(int i=0;i<10;++i){
            uint8_t saved[16];memcpy(saved,headers[i]+12,sizeof(saved));
            memcpy(headers[i]+12,clip,sizeof(clip));
            for(int x=-1;x<=19;++x)for(int y=-1;y<=14;++y)
                DIRTY_CHECK(dirty_inside(headers[i],x,y)==(x>=2 && x<=17 && y>=3 && y<=12));
            memcpy(headers[i]+12,saved,sizeof(saved));
        }
        DIRTY_CHECK(!dirty_inside(NULL,0,0));
        DIRTY_CHECK(!dirty_inside((const void *)UINTPTR_MAX,0,0));
        void *page=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_NOACCESS);
        DIRTY_CHECK(page!=NULL);
        if(page){DIRTY_CHECK(!dirty_inside(page,0,0));VirtualFree(page,0,MEM_RELEASE);}
        }
#ifdef DS_CLIP_DIAGNOSTIC
        InterlockedExchange(&owned_clip_fastpath,1);
#endif
    }
    for(int w=1;w<=35;++w)for(int h=1;h<=19;++h){
        size_t n=(size_t)w*h;uint8_t *a=calloc(1,n),*b=calloc(1,n);OwnedDirtySet set={0};
        DIRTY_CHECK(a && b);if(!a || !b){free(a);free(b);continue;}
        for(size_t i=0;i<n;++i)a[i]=(uint8_t)((i*19+w+h)%7<3);
        DIRTY_CHECK(dirty_build_set(&set,a,w,h));
        if(set.storage){
            DIRTY_CHECK(dirty_read_set(&set.set,b,w,h));DIRTY_CHECK(!memcmp(a,b,n));
            int valid=1;dirty_black_height(set.set.head->parent,set.set.head,&valid);
            DIRTY_CHECK(valid && set.set.head->parent->color);
            DirtySet bad=set.set;bad.count=n+1;DIRTY_CHECK(!dirty_read_set(&bad,b,w,h));
            free(set.storage);
        }free(a);free(b);
    }
    const int tiles[]={8,16,32,64};const double angles[]={-14,-10,-0.5,0.5,10,14};
    for(int t=0;t<4;++t)for(int a=0;a<6;++a)for(int part=0;part<6;++part)for(int p=1;p<10;++p){
        int tile=tiles[t],ax,ay;anchor_offsets((uint8_t)part,&ax,&ay);
        double progress=p/10.0;Draw d={.eligible=1,.angle=angles[a],.rect={(float)((10-ax+progress)*tile),(float)((10-ay)*tile),(float)tile,(float)tile}};
        d.pivot=(FPoint){(float)((10+progress)*tile+tile*.5-d.rect.x),(float)(11*tile-d.rect.y)};
        uint8_t bits[32*32]={0};dirty_mark_draw(bits,32,32,&d,0,0,tile);
        double cs=cos(d.angle*3.14159265358979323846/180),sn=sin(d.angle*3.14159265358979323846/180);
        for(int corner=0;corner<4;++corner){
            double x=(corner&1?d.rect.w:0)-d.pivot.x,y=(corner&2?d.rect.h:0)-d.pivot.y;
            int tx=(int)floor((d.rect.x+d.pivot.x+x*cs-y*sn)/tile),ty=(int)floor((d.rect.y+d.pivot.y+x*sn+y*cs)/tile);
            DIRTY_CHECK(tx>=0 && tx<32 && ty>=0 && ty<32 && bits[tx*32+ty]);
        }
    }
    {uint8_t bits[64]={0};Draw d={.rect={16,16,8,8},.pivot={4,8},.angle=10};dirty_mark_draw(bits,8,8,&d,0,0,8);int count=0;for(int i=0;i<64;++i)count+=bits[i];DIRTY_CHECK(!count);
     d.eligible=1;d.angle=0;dirty_mark_draw(bits,8,8,&d,0,0,8);for(int i=0;i<64;++i)count+=bits[i];DIRTY_CHECK(!count);}
    {
        uint8_t bits[64]={0};
        Draw hop={.rect={69,68,32,32},.eligible=1,.lift=5.76f};
        dirty_mark_draw(bits,8,8,&hop,0,0,32);
        DIRTY_CHECK(bits[2*8+1] && bits[2*8+2]);
        DIRTY_CHECK(hop.rect.y==68 && posed_rect(&hop).y<64);
    }
    printf("expanded redraw fixture: %d checks; failures=%d\n",checks,failures);return failures;
#undef DIRTY_CHECK
}
