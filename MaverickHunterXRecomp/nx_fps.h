/* One overlay draw in screen pixels, independent of the PSP display list. */
static bool fps_visible=true;
static unsigned fps_tenths;
static bool fps_ready;
static void fps_sample(unsigned total) {
    static u64 start;
    static unsigned first;
    u64 now=armGetSystemTick();
    if(start) {
        u64 ns=armTicksToNs(now-start);
        if(ns<500000000ULL) return;
        fps_tenths=(unsigned)(((total-first)*10000000000ULL+ns/2)/ns);
        fps_ready=true;
    }
    start=now;
    first=total;
}

static void fps_rect(int x,int y,int w,int h,unsigned color) {
    float sx=480.f/1270.f,sy=272.f/720.f;
    hd_quad((HdVertex){(x-5)*sx,y*sy,0,1,0,0,color,0},
            (HdVertex){(x+w-5)*sx,(y+h)*sy,0,1,0,0,color,0});
}

static void fps_overlay(void) {
    static const unsigned char glyph[][5]={
        {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
        {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7},
        {7,4,6,4,4},{7,5,7,4,4},{7,4,7,1,7},{0,0,0,0,2},{0,0,7,0,0},{0}
    };
    if(!fps_visible || gpu.nruns>=8192 || gpu.count+816>HD_VERTS || gpu.used+10>HD_DATA/4) return;
    unsigned mat[10]={0,1};
    gpu.material=hd_copy(mat,sizeof mat);
    gpu.runs[gpu.nruns++]=(HdRun){{.blend=0x1000032},gpu.count};
    fps_rect(1116,14,148,34,0xd0181009);
    unsigned n=fps_tenths>9999?9999:fps_tenths;
    unsigned slots[]={n>=1000?n/1000:15,n>=100?n/100%10:15,n/10%10,13,n%10,10,11,12};
    if(!fps_ready) slots[1]=slots[2]=slots[4]=14;
    for(int i=0;i<8;i++) for(int y=0;y<5;y++) {
        unsigned row=glyph[slots[i]][y];
        for(int x=0;x<3;x++) if(row&(4>>x))
            fps_rect(1124+i*16+(i>=5?8:0)+4*x,21+4*y,4,4,i>=5?0xffabe968:0xffffffff);
    }
}
