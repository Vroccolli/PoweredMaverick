/* Host presentation and input share the PSP's 480 x 272 visible area. */
static HWND game_window;
static unsigned limit, last_pad;
static const char *replay;
static LRESULT CALLBACK display_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_CLOSE || (msg==WM_KEYDOWN && wp==VK_ESCAPE)) {
        DestroyWindow(hwnd); return 0;
    }
    if(msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static void open_display(void) {
    WNDCLASSW cls={0};
    cls.hInstance=GetModuleHandleW(NULL);
    cls.lpfnWndProc=display_proc;
    cls.lpszClassName=L"MHXNativeDisplay";
    cls.hCursor=LoadCursor(NULL,IDC_ARROW);
    require(RegisterClassW(&cls)!=0,"display class");
    RECT rect={0,0,960,544};
    DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    AdjustWindowRect(&rect,style,FALSE);
    game_window=CreateWindowW(cls.lpszClassName,L"Maverick Hunter X   |   Native preview",style,
        CW_USEDEFAULT,CW_USEDEFAULT,rect.right-rect.left,rect.bottom-rect.top,
        NULL,NULL,cls.hInstance,NULL);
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
    static unsigned pixels[480*272];
    for(int y=0;y<272;y++) for(int x=0;x<480;x++) {
        unsigned c=fb[y*512+x];
        pixels[y*480+x]=((c&255)<<16)|(c&0xff00)|((c>>16)&255);
    }
    BITMAPINFO b={0};
    b.bmiHeader=(BITMAPINFOHEADER){40,480,-272,1,32,BI_RGB};
    HDC dc=GetDC(game_window);
    StretchDIBits(dc,0,0,960,544,0,0,480,272,pixels,&b,DIB_RGB_COLORS,SRCCOPY);
    ReleaseDC(game_window,dc);
}
static unsigned read_pad(unsigned frame) {
    unsigned pad=0;
    if(game_window && GetForegroundWindow()==game_window) {
        const unsigned keys[]={VK_BACK,0,0,VK_RETURN,VK_UP,VK_RIGHT,VK_DOWN,VK_LEFT,
                               'Q','E',0,0,'S','C','Z','X'};
        for(unsigned i=0;i<16;i++)
            if(keys[i] && (GetAsyncKeyState(keys[i])&0x8000)) pad|=1u<<i;
    }
    for(const char *p=replay;p && *p;) {
        unsigned from,to,bits;
        require(sscanf(p,"%u-%u=%x",&from,&to,&bits)==3,"input range");
        if(frame>=from && frame<=to) pad|=bits;
        p=strchr(p,',');
        if(p) p++;
    }
    if(pad!=last_pad) printf("Pad frame %u buttons %04X\n",frame,pad);
    last_pad=pad;
    return pad;
}
