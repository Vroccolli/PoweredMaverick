"""Adapt the Windows software renderer in the staging tree, leaving PSP addresses intact."""
from pathlib import Path


def apply(stage):
    def edit(file, patches):
        path = stage/file
        code = path.read_text()
        for before, after in patches:
            if before not in code:
                raise ValueError(f"{file}: expected {before!r}")
            code = code.replace(before, after)
        path.write_text(code)

    display = stage/'display.h'
    input_code = display.read_text().split('static unsigned read_pad(', 1)[1]
    display.write_text(Path(__file__).with_name('pc_display.h').read_text() +
                       '\nstatic unsigned read_pad(' + input_code)
    edit('host.c', [('    load_disc_module();','    load_disc_module();\n    pc_init();')])
    common = [
        ('psp_mem_ptr(PSP_VRAM_BASE+ge_state[0x9c],512*272*4)', 'pc_target(ge_state[0x9c])'),
        ('y*512+x', 'y*pc_stride+x'),
    ]
    edit('ge.h', [
        ('psp_mem_ptr(PSP_VRAM_BASE+offset,512*272*4)', 'pc_target(offset)'),
        ('psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2)', 'pc_depth'),
        ('for(unsigned y=0;y<272;y++)', 'for(int y=0;y<pc_height;y++)'),
        ('memset(fb+y*512,0,480*4)', 'memset(fb+y*pc_stride,0,pc_width*4)'),
        ('for(unsigned x=0;x<480;x++) zb[y*512+x]', 'for(int x=0;x<pc_width;x++) zb[y*pc_stride+x]'),
    ])
    edit('mesh.h', common + [
        ('Projected c=project_vertex(*addr+ix*l.size,l);',
         'Projected c=project_vertex(*addr+ix*l.size,l);\n        c.x*=pc_scale; c.y*=pc_scale;'),
        ('x0>=480 || y0>=272', 'x0>=pc_width || y0>=pc_height'),
        ('min(480.f,x1+1)', 'min((float)pc_width,x1+1)'),
        ('min(272.f,y1+1)', 'min((float)pc_height,y1+1)'),
        ('psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2)', 'pc_depth'),
    ])
    # Scale screen positions before interpolation. Keep UVs and depth in their original units.
    edit('raster.h', common + [
        ('(short)psp_read16(addr+','pc_scale*(short)psp_read16(addr+'),
        ('(short)psp_read16(a+', 'pc_scale*(short)psp_read16(a+'),
        ('min(480,max(', 'min(pc_width,max('),
        ('min(272,max(', 'min(pc_height,max('),
    ])
    raster = stage/'raster.h'
    code = raster.read_text().split('static void capture_frame(', 1)[0]
    # Cache only within one rectangle. At 1x the texture may alias guest VRAM.
    code = code.replace("    for(unsigned shift=0;shift<24;shift+=8) {", """
    if(!alpha) return dst;
    if(alpha==255) return (src&0xffffff)|(dst&0xff000000);
    for(unsigned shift=0;shift<24;shift+=8) {""",1)
    start = code.index('    for(int y=',code.index('static int textured_rect('))
    code = code[:start] + """
    int left=max(0,min(a.x,b.x)), right=min(pc_width,max(a.x,b.x));
    int top=max(0,min(a.y,b.y)), bottom=min(pc_height,max(a.y,b.y));
    if(left>=right || top>=bottom) return 1;
    int coord[480*4];
    unsigned row[480*4];
    for(int x=left;x<right;x++)
        coord[x]=(int)(a.u+(x+0.5-a.x)*(b.u-a.u)/(b.x-a.x));
    int last=0;
    for(int y=top;y<bottom;y++){
        int v=(int)(a.v+(y+0.5-a.y)*(b.v-a.v)/(b.y-a.y));
        if(pc_scale==1){
            for(int x=left;x<right;x++) sample_pixel(&t,x,y,coord[x],v,b.color);
            continue;
        }
        if(y==top || v!=last){
            unsigned pixel=0;
            for(int x=left;x<right;x++){
                if(x==left || coord[x]!=coord[x-1]) pixel=texel(&t,coord[x],v,b.color);
                row[x]=pixel;
            }
            last=v;
        }
        unsigned *dst=t.fb+y*pc_stride;
        if(!ge_state[0x21]) memcpy(dst+left,row+left,(right-left)*sizeof(unsigned));
        else for(int x=left;x<right;x++) dst[x]=over_pixel(row[x],dst[x]);
    }
""" + code[code.index('    return 1;\n}',start):]
    raster.write_text(code + """
static void capture_frame(unsigned offset) {
    if(game_window || ge_done!=limit || !getenv("MHX_TEST_FRAME")) return;
    FILE *f=fopen("probe.rgba","wb");
    require(f!=NULL,"test output");
    unsigned *pixels=pc_target(offset);
    for(int y=0;y<pc_height;y++)
        require(fwrite(pixels+y*pc_stride,4,pc_width,f)==(unsigned)pc_width,"test frame");
    fclose(f);
}
""")
