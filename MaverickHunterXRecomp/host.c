#ifndef __SWITCH__
#include <windows.h>
#endif
#include "mhx_funcs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned stage, probe, stage_test, sample_step=1;
static const char arg[] = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN";
enum { uid=276, stack_base=0x09fbfc00, k0=0x09fffb00, args=k0-48 };
static void require(int ok, const char *why) {
    if (!ok) { fflush(stdout); fprintf(stderr,"FAIL %s\n",why); exit(1); }
}


#ifdef __SWITCH__
#include "nx_platform.h"
#else
#include "display.h"
#endif
#include "disc.h"
#ifdef __SWITCH__
#include "nx_movie.h"
#endif
#include "modules.h"
#include "dialog.h"
#include "savedata.h"
#include "startup.h"
static void missing(uint32_t addr) { fflush(stdout); fprintf(stderr,"Missing dispatch %08X ra=%08x sp=%08x a0=%08x a1=%08x a2=%08x frame=%u\n",addr,r_ra,r_sp,r_a0,r_a1,r_a2,ge_done); exit(1); }
void psp_syscall(uint32_t id) { fprintf(stderr,"Syscall %08X\n",id); exit(1); }
void psp_unimplemented(uint32_t addr,const char *what) {
    fflush(stdout);
    fprintf(stderr,"Unsupported %s at %08X\n",what,addr); exit(1);
}
void psp_hle_call(uint32_t nid) {
    if(!probe || stage<4) printf("Import %08X  ra=%08X  a0=%08X  a1=%08X\n",nid,r_ra,r_a0,r_a1);
    switch (stage) {
    case 0:
        require(nid==0x7591c7db && r_a0==0x02050010 && r_ra==0x17cf58 && r_sp==0x09fffef0,"SDK version");
        break;
    case 1:
        require(nid==0xf77d77cb && r_a0==0x30303,"compiler version");
        break;
    case 2:
        require(nid==0x446d8de6 && r_a0==0x1a5b00 && !memcmp(psp_mem_ptr(r_a0,10),"user_main",10)
                && r_a1==0x17cff0 && psp_lookup(r_a1) && r_a2==32 && r_a3==0x40000
                && r_t0==0x80000000 && !r_t1,"thread creation");
        r_v0=uid;
        stage++;
        return;
    case 3:
        require(nid==0xf475845d && r_a0==uid && r_a1==sizeof arg && r_a2==0x09fffed0,"thread start");
        memset(psp_mem_ptr(stack_base,0x40000),255,0x40000);
        memset(psp_mem_ptr(k0,256),0,256);
        psp_write32(stack_base,uid);
        psp_write32(k0+0xc0,uid);
        psp_write32(k0+0xc8,stack_base);
        psp_write32(k0+0xf8,~0u);
        psp_write32(k0+0xfc,~0u);
        memcpy(psp_mem_ptr(args,sizeof arg),psp_mem_ptr(r_a2,sizeof arg),sizeof arg);
        break;
    default:
        if(disc_io(nid) || module_service(nid) || dialog_service(nid) || savedata_service(nid) || startup_service(nid)) return;
        // On failed init the guest releases its uninitialised handles anyway.
        if(probe && ((nid==0x606a4649 && r_ra==0x11077c) ||
                     (nid==0x13407f13 && r_ra==0x110784) ||
                     (nid==0x874624d6 && r_ra==0x11078c))) {
            r_v0=~0u; return;
        }
#ifdef __SWITCH__
        if(atrac_service(nid)) return;
#endif
        if(probe && nid==0x7a20e7af) {
            puts("Probe: ATRAC unavailable, returning failure to guest.");
            r_v0=~0u; return;
        }
        if(probe && nid==0x682a619b) {
#ifdef __SWITCH__
            // ULUS10068 keeps the selected u16 movie table entry in s2.
            // Play synchronously, then use the guest's existing cleanup path.
            if(!self_test && r_ra==0x110004 && r_s2>=0x1b1638 && r_s2<=0x1b1644 && !(r_s2&1))
                nx_movie(psp_read16(r_s2));
#else
            puts("Probe: MPEG decoder unavailable, returning failure to guest.");
#endif
            r_v0=~0u; return;
        }
        if(nid==0x1f6752ad) { r_v0=PSP_VRAM_SIZE; return; } // sceGeEdramGetSize
        if(nid==0xe47e40e4) { r_v0=PSP_VRAM_BASE; return; } // sceGeEdramGetAddr
        printf("Guest memory faults: %llu\n",(unsigned long long)psp_mem_bad_access);
        fflush(stdout);
        fprintf(stderr,"Stopped at unhandled firmware import %08X, return %08X\n",nid,r_ra);
        exit(2);
    }
    stage++;
    r_v0=0;
}
int main(int argc,char **argv) {
#ifdef __SWITCH__
    mkdir(NX_ROOT,0777);
    if(!freopen(NX_ROOT "/boot.log","w",stderr)) return 1;
    setvbuf(stderr,NULL,_IONBF,0);
    fprintf(stderr,"MHX Switch 0.4.5 | ULUS10068\n");
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&controller);
    atexit(nx_finish);
    require(R_SUCCEEDED(romfsInit()),"RomFS");
    FILE *image=fopen("romfs:/image.bin","rb");
    require(image && !psp_mem_init() && !psp_mem_map_module(0,2300176),"module memory");
    require(fread(psp_mem_ptr(0,2300176),1,2300176,image)==2300176 && fgetc(image)==EOF,"module read");
    fclose(image);
    romfsExit();
#else
    static char logbuf[65536];
    setvbuf(stdout,logbuf,_IOFBF,sizeof logbuf);
    HRSRC res=FindResourceA(NULL,MAKEINTRESOURCEA(101),RT_RCDATA);
    require(res && SizeofResource(NULL,res)==2300176,"module image");
    const void *data=LockResource(LoadResource(NULL,res));
    require(data && !psp_mem_init() && !psp_mem_map_module(0,2300176),"memory");
    memcpy(psp_mem_ptr(0,2300176),data,2300176);
#endif
    psp_set_miss_handler(missing);
    psp_recomp_register();
    #include "build/imports.inc"
    printf("Maverick Hunter X | ULUS10068 | native x64 startup\nDispatch entries %u\n",psp_dispatch_count());

    memset(&psp_cpu,0,sizeof psp_cpu);
    r_sp=0x09ffff00;
    r_a0=sizeof arg;
    r_a1=0x09fffed0;
    memcpy(psp_mem_ptr(r_a1,sizeof arg),arg,sizeof arg);
    psp_func_0017CF34();
    require(stage==4 && !r_v0 && r_sp==0x09ffff00 && !psp_mem_bad_access &&
            !memcmp(psp_mem_ptr(args,sizeof arg),arg,sizeof arg),"module handoff");
    puts("Module returned 0, user_main ready, 33 argument bytes verified.");
    memset(&psp_cpu,0,sizeof psp_cpu);
    r_a0=sizeof arg;
    r_a1=args;
    psp_cpu.r[26]=k0;
    psp_cpu.r[30]=r_ra=r_sp=args-64;
    for(unsigned i=0;i<230;i++)
        require(psp_lookup(psp_read32(0x1cb398+i*8))!=NULL,"missing constructor");
    puts("230 constructor targets registered.");
#ifdef __SWITCH__
    fprintf(stderr,"Handoff passed, 230 constructors, %u dispatch entries\n",psp_dispatch_count());
    mount_disc();
    probe=1;
    storage_names();
    FILE *marker=fopen(NX_ROOT "/selftest.txt","rb");
    if(marker) {
        self_test=1;
        int kind=fgetc(marker);
        picker_test=kind=='P'?1:kind=='L'?2:kind=='I'?3:kind=='V'?4:0;
        limit=picker_test==4?3420:picker_test==3?1900:picker_test==2?1800:picker_test?720:2520;
        fclose(marker);
        test_save_cancel();
    }
    open_display();
    fprintf(stderr,"Display ready, self-test %d\n",self_test);
#else
    if(argc==1 || !strcmp(argv[1],"--check")) return 0;
    if(!strcmp(argv[1],"--check-disc")) return check_disc();
    int window=!strcmp(argv[1],"--preview");
    probe=window || !strcmp(argv[1],"--probe");
    if(probe && argc>=3) limit=(unsigned)strtoul(argv[2],NULL,10);
    if(probe && argc>=4) replay=argv[3];
    if(probe && argc>=5) {
        stage_test=(unsigned)strtoul(argv[4],NULL,10);
        require(stage_test<=8,"stage test ID");
    }
    if(!window && probe && argc>=6) {
        sample_step=(unsigned)strtoul(argv[5],NULL,10);
        require(sample_step && sample_step<=120,"sample interval");
        printf("Diagnostic raster interval %u lists\n",sample_step);
    }
    if(window) open_display();
    if(!probe && strcmp(argv[1],"--boot")) return 1;
#endif
    psp_func_0017CFF0();
    return 3;
}








