/* Linked display lists. Stop on unsupported primitives instead of skipping draws. */
static unsigned ge_state[256], ge_done, rasterize;
static unsigned matrices[3][16], cursor[3];
#include "raster.h"
#include "mesh.h"
static int ge_list(unsigned pc) {
#ifdef __SWITCH__
    // A GE clear can reset the draw buffer again within the same list.
    if(gpu.warning_lists) gpu.warning_lists--;
    hd_reset(0);
#endif
    unsigned sprites=0,index=0;
    rasterize=(ge_done+1)%sample_step==0 || ge_done+1==limit;
    unsigned base=0, offset_addr=0, stack[8], saved_offset[8], depth=0, vertex=0, finish=0;
    for(unsigned i=0;i<65536;i++) {
        if((pc&3) || !psp_mem_ptr(pc,4)) break;
        unsigned word=psp_read32(pc),op=word>>24,arg=word&0xffffff;
        pc+=4;
        if(op==0x10) base=(word<<8)&0x0f000000;
        if(op==0x13) offset_addr=arg<<8;
        if(op==0x14) offset_addr=pc-4;
        if(op==1) vertex=((base|arg)+offset_addr)&0x0fffffff;
        if(op==2) index=((base|arg)+offset_addr)&0x0fffffff;
        if(op==10) {
            if(depth==8) break;
            saved_offset[depth]=offset_addr;
            stack[depth++]=pc;
        }
        if(op==8 || op==10) { pc=((base|(arg&0xfffffc))+offset_addr)&0x0fffffff; continue; }
        if(op==11) {
            if(!depth) break;
            pc=stack[--depth]; offset_addr=saved_offset[depth]; continue;
        }
        if(op==15) { finish=1; continue; }
        if(op==12 && finish && !depth) {
            r_v0=++ge_done;
#ifdef __SWITCH__
            hd_submit(ge_done);
            if(self_test && (ge_done%120==0 || ge_done==420 || ge_done==1510)) {
                fprintf(stderr,"List %u stage %u camera %d faults %llu\n",ge_done,
                    psp_read8(0x22384c),(int)ge_float(matrices[1][9]),(unsigned long long)psp_mem_bad_access);
            }
#endif
            if(ge_done%30==0) {
                printf("Stage %u part %u view %.2f %.2f %.2f\n",psp_read8(0x22384c),psp_read8(0x22384d),
                       ge_float(matrices[1][9]),ge_float(matrices[1][10]),ge_float(matrices[1][11]));
                fflush(stdout);
            }
            if(rasterize && sprites && (ge_done==limit || ge_done==18 || ge_done==52 || ge_done==76 ||
               (ge_done%30==0 && (ge_done<=9000 || (!game_window && ge_done<=limit)))))
                capture_frame(ge_state[0x9c]);
            printf("GE list %u completed (%u commands)\n",ge_done,i+1);
            return 1;
        }
        if(op==4 && arg==0x60002 && ge_state[0xd3]==0x701 &&
           ge_state[0x12]==0x800118 && ge_state[0xd2]==3 && ge_state[0x9d]==512 &&
           ge_state[0x9f]==512 && psp_mem_ptr(vertex,16) && !psp_read32(vertex) &&
           psp_read32(vertex+8)==0x01e00000 && psp_read16(vertex+12)==272) {
            unsigned offset=ge_state[0x9c];
            if(offset!=0 && offset!=0x88000) break;
            if(ge_state[0x9e]!=0x110000) break;
            uint32_t *fb=psp_mem_ptr(PSP_VRAM_BASE+offset,512*272*4);
            uint16_t *zb=psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2);
            uint16_t depth_value=psp_read16(vertex+14);
#ifdef __SWITCH__
            hd_reset(depth_value);
#endif
            for(unsigned y=0;y<272;y++) {
                memset(fb+y*512,0,480*4);
                for(unsigned x=0;x<480;x++) zb[y*512+x]=depth_value;
            }
            printf("GE cleared buffer %08X\n",offset);
            vertex+=16; continue;
        }
        if(op==4 && arg==0x60002 && ge_state[0x12]==0x800114 && shade_rect(vertex)) {
            vertex+=16; continue;
        }
        if(op==4 && arg==0x60002 && ge_state[0x12]==0x80011c && solid_rect(vertex)) {
            vertex+=24; continue;
        }
        if(op==0xc4 && !load_palette(arg&63)) break;
        if(op==4 && arg==0x60002 && ge_state[0x12]==0x80011e && textured_rect(vertex)) {
            vertex+=32; sprites++; continue;
        }
        if(op==4 && (arg>>16)==4 && ge_state[0x12]==0x80011e && textured_strip(vertex,arg&65535)) {
            vertex+=16*(arg&65535); sprites++; continue;
        }
        if(op==4 && draw_mesh(&vertex,&index,arg)) { sprites++; continue; }
        if(op>=4 && op<16) {
            capture_frame(ge_state[0x9c]);
            printf("Base %08X offset %08X texture stride %08X CLUT %X\n",base,offset_addr,ge_state[0xa8],ge_state[0xc5]);
            for(unsigned k=0;k<3;k++) {
                printf("Matrix %u:",k);
                for(unsigned j=0;j<(k==2?16u:12u);j++) printf(" %08X",matrices[k][j]);
                puts("");
            }
            printf("Texture %X base %08X format %X size %X blend %X fb %X\n",ge_state[0x1e],ge_state[0xa0],ge_state[0xc3],ge_state[0xb8],ge_state[0xdf],ge_state[0x9c]);
            if(psp_mem_ptr(vertex,48)) for(int k=0;k<12;k++) printf("%08X%c",psp_read32(vertex+k*4),k==11?'\n':' ');
            printf("GE unsupported command %08X at %08X type %08X vertex %08X\n",word,pc-4,ge_state[0x12],vertex);
            break;
        }
        if(op==0x2a) bone_cursor=arg&127;
        if(op==0x2b && bone_cursor<96) {
            bones[bone_cursor/12][bone_cursor%12]=arg<<8;
            bone_cursor++;
        }
        if(op>=0x3a && op<=0x3f) {
            unsigned m=(op-0x3a)/2;
            if(!(op&1)) cursor[m]=arg&15;
            else matrices[m][cursor[m]++&15]=arg<<8;
        }
        ge_state[op]=arg;
    }
    return 0;
}

