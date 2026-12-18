/* Windows presentation. Guest commands and texture sizes stay in PSP units. */
static int pc_scale=3,pc_width,pc_height,pc_stride;
static unsigned *pc_planes[2];
static unsigned short *pc_depth;

static void pc_init(void) {
    const char *s=getenv("MHX_RENDER_SCALE");
    if(s && s[0]>='1' && s[0]<='4' && !s[1]) pc_scale=s[0]-'0';
    pc_width=480*pc_scale;
    pc_height=272*pc_scale;
    pc_stride=512*pc_scale;
    if(pc_scale==1) {
        pc_planes[0]=psp_mem_ptr(PSP_VRAM_BASE,512*272*4);
        pc_planes[1]=psp_mem_ptr(PSP_VRAM_BASE+0x88000,512*272*4);
        pc_depth=psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2);
    } else {
        size_t count=(size_t)pc_stride*pc_height;
        pc_planes[0]=calloc(count,4);
        pc_planes[1]=calloc(count,4);
        pc_depth=calloc(count,2);
    }
    require(pc_planes[0] && pc_planes[1] && pc_depth,"render targets");
    printf("Internal resolution %d x %d (%dx)\n",pc_width,pc_height,pc_scale);
}
static unsigned *pc_target(unsigned offset) {
    require(offset==0 || offset==0x88000,"unexpected display page");
    return pc_planes[offset!=0];
}

static HWND game_window;
static unsigned limit,last_pad;
static const char *replay;
static const unsigned *visible;
static void pc_paint(HWND window,HDC dc) {
    RECT area;
    GetClientRect(window,&area);
    int w=area.right,h=area.bottom;
    if(!w || !h) return;
    if(w*272>h*480) w=h*480/272; else h=w*272/480;
    int x=(area.right-w)/2,y=(area.bottom-h)/2;
    if(!visible) { PatBlt(dc,0,0,area.right,area.bottom,BLACKNESS); return; }
    if(x || w!=area.right) {
        PatBlt(dc,0,0,x,h,BLACKNESS);
        PatBlt(dc,x+w,0,area.right-x-w,h,BLACKNESS);
    }
    if(y || h!=area.bottom) {
        PatBlt(dc,0,0,w,y,BLACKNESS);
        PatBlt(dc,0,y+h,w,area.bottom-y-h,BLACKNESS);
    }
    // Describe the ABGR surface directly, including its non-visible row padding.
    struct { BITMAPINFOHEADER header; DWORD masks[3]; } dib={
        {40,pc_stride,-pc_height,1,32,BI_BITFIELDS},{0xff,0xff00,0xff0000}
    };
    StretchDIBits(dc,x,y,w,h,0,0,pc_width,pc_height,visible,
                  (BITMAPINFO*)&dib,DIB_RGB_COLORS,SRCCOPY);
}
static LRESULT CALLBACK display_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_CLOSE || (msg==WM_KEYDOWN && wp==VK_ESCAPE)) {
        DestroyWindow(hwnd); return 0;
    }
    if(msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(hwnd,&ps);
        pc_paint(hwnd,dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static void open_display(void) {
    SetProcessDPIAware();
    WNDCLASSW cls={0};
    cls.hInstance=GetModuleHandleW(NULL);
    cls.lpfnWndProc=display_proc;
    cls.lpszClassName=L"MHXNativeDisplay";
    cls.hCursor=LoadCursor(NULL,IDC_ARROW);
    require(RegisterClassW(&cls)!=0,"display class");
    RECT area;
    SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int width=min(max(pc_width,960),min((area.right-area.left)*9/10,(area.bottom-area.top)*9/10*480/272));
    RECT rect={0,0,width,width*272/480};
    DWORD style=WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&rect,style,FALSE);
    wchar_t title[100];
    swprintf(title,100,L"Maverick Hunter X   |   %dx   (%d x %d)",pc_scale,pc_width,pc_height);
    game_window=CreateWindowW(cls.lpszClassName,title,style,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,NULL,NULL,cls.hInstance,NULL);
    require(game_window!=NULL,"display window");
    ShowWindow(game_window,SW_SHOW);
}
static void present(const unsigned *fb) {
    if(!game_window) return;
    MSG m;
    while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)) {
        if(m.message==WM_QUIT) exit(0);
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    visible=pc_target((unsigned)((const unsigned char*)fb-
                      (const unsigned char*)psp_mem_ptr(PSP_VRAM_BASE,4)));
    HDC dc=GetDC(game_window);
    pc_paint(game_window,dc);
    ReleaseDC(game_window,dc);
}
