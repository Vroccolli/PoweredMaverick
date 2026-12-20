// Firmware module lifecycle only. PRX instructions are never executed.
// Accept only known firmware files in the verified ISO, excluding rockmana.
typedef struct { const Extent *file; int started; } FirmwareModule;
static FirmwareModule modules[7];
static int module_service(unsigned nid) {
    enum { first=0x500 };
    if(nid==0xb7f46618 && r_a0>=0x400 && r_a0<0x420 && !r_a1) {
        DiscFile *h=&handles[r_a0-0x400];
        const char prefix[]="disc0:/PSP_GAME/USRDIR/module/";
        if(!h->file || h->pos || strncmp(h->file->path,prefix,sizeof prefix-1)) return 0;
        unsigned char header[64];
        require(h->file->size>=sizeof header && !fseek(disc,h->file->lba*2048,SEEK_SET) &&
                fread(header,1,sizeof header,disc)==sizeof header && !memcmp(header,"~SCE",4),
                "firmware module header");
        for(unsigned i=0;i<7;i++) if(modules[i].file==h->file) return 0;
        for(unsigned i=0;i<7;i++) if(!modules[i].file) {
            modules[i].file=h->file;
            r_v0=first+i;
            return 1;
        }
    }
    if(r_a0<first || r_a0>=first+7) return 0;
    FirmwareModule *m=&modules[r_a0-first];
    if(!m->file) return 0;
    if(nid==0x2e0911aa && !m->started) {
        m->file=NULL; r_v0=0; return 1;
    }
    if((nid==0x50f0c1ec || nid==0xd1ff982a) && !r_a1 && !r_a2 && !r_t0) {
        int start=nid==0x50f0c1ec;
        if(start==m->started || (r_a3 && !psp_mem_ptr(r_a3,4))) return 0;
        if(r_a3) psp_write32(r_a3,0);
        m->started=start;
        printf("HLE module %s %s\n",start?"start":"stop",m->file->path);
        r_v0=start?r_a0:0;
        return 1;
    }
    return 0;
}
