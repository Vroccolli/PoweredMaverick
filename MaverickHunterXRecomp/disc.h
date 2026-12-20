#include "build/disc_config.h"
#ifndef __SWITCH__
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#endif
static FILE *disc;
static void mount_disc(void) {
    if (disc) return;
    static unsigned char buf[1048576];
    unsigned char digest[32];
    size_t n;
#ifdef __SWITCH__
    disc=fopen(NX_ROOT "/MaverickHunterX.iso","rb");
    require(disc!=NULL,"Missing " NX_ROOT "/MaverickHunterX.iso");
    fprintf(stderr,"Checking ISO\n");
    Sha256Context sha;
    sha256ContextCreate(&sha);
    while ((n=fread(buf,1,sizeof buf,disc))) {
        sha256ContextUpdate(&sha,buf,n);
        nx_poll();
    }
    require(!ferror(disc) && ftell(disc)==470515712,"disc size or read error");
    sha256ContextGetHash(&sha,digest);
#else
    disc=_wfopen(DISC_PATH,L"rb");
    require(disc!=NULL,"Maverick Hunter X ISO unavailable");
    BCRYPT_ALG_HANDLE alg;
    BCRYPT_HASH_HANDLE hash;
    require(!BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0) &&
            !BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0),"SHA-256 initialization");
    while ((n=fread(buf,1,sizeof buf,disc))) require(!BCryptHashData(hash,buf,(ULONG)n,0),"disc hash");
    require(!ferror(disc) && ftell(disc)==470515712 && !BCryptFinishHash(hash,digest,32,0),"disc size or read error");
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
#endif
    char hex[65];
    for(int i=0;i<32;i++) sprintf(hex+2*i,"%02x",digest[i]);
    require(!strcmp(hex,DISC_SHA256),"disc identity");
#ifdef __SWITCH__
    fprintf(stderr,"Disc SHA-256 verified\n");
#endif
    rewind(disc);
    puts("Verified ULUS10068 disc, read only.");
}
typedef struct { const char *path; unsigned lba,size,dir; } Extent;
static const Extent files[]={
#include "build/files.inc"
};
static const Extent *lookup_disc(unsigned addr) {
    char name[256];
    for(unsigned i=0;i<sizeof name;i++) {
        name[i]=psp_read8(addr+i);
        if(!name[i]) {
            printf("Disc path %s\n",name);
            for(unsigned k=0;k<sizeof files/sizeof files[0];k++)
                if(!_stricmp(files[k].path,name)) return &files[k];
            break;
        }
    }
    return NULL;
}
static void disc_stat(void) {
    const Extent *f=lookup_disc(r_a0);
    if(!f) { r_v0=0x80010002; return; }
    require(r_a1 && psp_mem_ptr(r_a1,88),"disc stat");
    memset(psp_mem_ptr(r_a1,88),0,88);
    psp_write32(r_a1,(f->dir?0x1000:0x2000)|0555);
    psp_write32(r_a1+4,f->dir?16:32);
    psp_write32(r_a1+8,f->size);
    psp_write32(r_a1+12,0);
    memset(psp_mem_ptr(r_a1+16,48),0,48);
    for(unsigned at=16;at<=48;at+=16) psp_write32(r_a1+at,65536+1900);
    psp_write32(r_a1+64,f->lba);
    r_v0=0;
}
typedef struct { const Extent *file; unsigned pos, result; int ready, closing; } DiscFile;
static DiscFile handles[32];
static unsigned bytes_read;
static int activated;
static int disc_io(unsigned nid) {
    if(nid==0x46ebb729) { mount_disc(); r_v0=1; return 1; }
    if(!disc) return 0;
    unsigned status=activated ? 0x32 : 0x12; // present, ready, readable when active
    switch(nid) {
    case 0xc6183d47: // sceUmdActivate
    case 0xe83742ba: {
        const char *name=psp_mem_ptr(r_a1,7);
        if(r_a0!=1 || !name || memcmp(name,"disc0:",7)) return 0;
        activated=nid==0xc6183d47;
        puts(activated ? "disc0: active" : "disc0: inactive");
        r_v0=0; return 1;
    }
    case 0x6b4a146c: r_v0=status; return 1;
    case 0x8ef08fce: // synchronous waits only
        if(!(r_a0 & status)) return 0;
        r_v0=0; return 1;
    case 0x20628e6f: // no drive errors
    case 0x87533940: // immutable disc, no replacement
        r_v0=0; return 1;
    }
    if(!activated) return 0;
    if(nid==0xace946e8) { disc_stat(); return 1; }
    // Execute immediately but keep each result until the guest polls it.
    if(nid==0x89aa9906) {
        if(!disc_io(0x109f50bc)) return 0;
        if(r_v0>=0x400 && r_v0<0x420) {
            DiscFile *opened=&handles[r_v0-0x400];
            opened->result=r_v0;
            opened->ready=1;
        }
        return 1;
    }
    if(nid==0x109f50bc && disc && r_a1==1 && !r_a2) {
        const Extent *f=lookup_disc(r_a0);
        if(!f || f->dir) { r_v0=0x80010002; return 1; }
        for(unsigned i=0;i<32;i++) if(!handles[i].file) {
            handles[i].file=f;
            handles[i].pos=0;
            r_v0=0x400+i; return 1;
        }
    }
    if(nid==0x810c4bc3 && !r_a0) { r_v0=0x80010009; return 1; }
    if(r_a0<0x400 || r_a0>=0x420) return 0;
    DiscFile *h=&handles[r_a0-0x400];
    if(!h->file) return 0;
    if(nid==0x3251ea56) {
        if(!h->ready || !r_a1 || !psp_mem_ptr(r_a1,8)) return 0;
        psp_write32(r_a1,h->result);
        psp_write32(r_a1+4,0);
        h->ready=0;
        if(h->closing) memset(h,0,sizeof *h);
        r_v0=0; return 1;
    }
    if(h->ready) return 0;
    if(nid==0xff5940b6 || nid==0xa0b5a7c2 || nid==0x71b19e77) {
        if(nid==0xff5940b6) { h->closing=1; h->result=0; }
        else {
            if(!disc_io(nid==0xa0b5a7c2 ? 0x6a638d83 : 0x27eb27b8)) return 0;
            h->result=r_v0;
        }
        h->ready=1;
        r_v0=0; return 1;
    }
    if(nid==0x810c4bc3) { h->file=NULL; r_v0=0; return 1; }
    if(nid==0x27eb27b8 && r_t0<=2) {
        int64_t delta=(int64_t)(((uint64_t)r_a3<<32)|r_a2);
        int64_t base=r_t0==0?0:r_t0==1?h->pos:h->file->size;
        require(delta>=-base && delta<=h->file->size-base,"seek outside file");
        r_v0=h->pos=(unsigned)(base+delta); r_v1=0; return 1;
    }
    if(nid==0x6a638d83 && r_a1) {
        unsigned n=h->file->size-h->pos;
        if(n>r_a2) n=r_a2;
        if(!n) { r_v0=0; return 1; }
        require(n<=0x2000000 && psp_mem_ptr(r_a1,n) &&
            !fseek(disc,h->file->lba*2048+h->pos,SEEK_SET) &&
            fread(psp_mem_ptr(r_a1,n),1,n,disc)==n,"ISO read");
        if(h->file->lba==29696 && !h->pos && n==sizeof expected_index) {
            require(!memcmp(psp_mem_ptr(r_a1,n),expected_index,n),"archive index mismatch");
            printf("Verified archive index in guest memory at %08X (%u bytes)\n",r_a1,n);
        }
        h->pos+=n;
        bytes_read+=n;
        printf("Disc read %u bytes (%u total)\n",n,bytes_read);
        r_v0=n; return 1;
    }
    return 0;
}


// Exercise the same import handlers independently of game startup.
static int check_disc(void) {
    enum { path=0x09000000, statbuf=path+256, dst=statbuf+128 };
    const char name[]="disc0:/PSP_GAME/USRDIR/rockx_pack.loc";
    memcpy(psp_mem_ptr(path,sizeof name),name,sizeof name);
    require(disc_io(0x46ebb729) && r_v0==1,"medium check");
    r_a0=1; r_a1=0x1a4914;
    require(disc_io(0xc6183d47) && !r_v0,"activation");
    r_a0=path; r_a1=statbuf;
    require(disc_io(0xace946e8) && !r_v0 && psp_read32(statbuf+8)==sizeof expected_index
            && psp_read32(statbuf+64)==29696,"index stat");
    r_a0=path; r_a1=1; r_a2=0;
    require(disc_io(0x109f50bc) && r_v0==0x400,"index open");
    unsigned fd=r_v0;
    r_a0=fd; r_a1=dst; r_a2=1024;
    psp_write8(dst+sizeof expected_index,0x55);
    require(disc_io(0x6a638d83) && r_v0==sizeof expected_index &&
            !memcmp(psp_mem_ptr(dst,r_v0),expected_index,r_v0) &&
            psp_read8(dst+sizeof expected_index)==0x55,"index contents and bounds");
    require(disc_io(0x6a638d83) && !r_v0,"EOF");
    r_a2=(unsigned)-16; r_a3=~0u; r_t0=2;
    require(disc_io(0x27eb27b8) && r_v0==sizeof expected_index-16 && !r_v1,"seek from end");
    r_a2=16;
    require(disc_io(0x6a638d83) && r_v0==16 &&
            !memcmp(psp_mem_ptr(dst,16),expected_index+sizeof expected_index-16,16),"tail");
    require(disc_io(0x810c4bc3) && !r_v0 && !psp_mem_bad_access,"close");
    puts("Disc check passed: 552 archive index bytes matched, EOF, seek and bounds verified.");
    return 0;
}

