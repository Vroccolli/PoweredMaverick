/* Known US saves only. Guest strings never become filesystem paths. */
#include <errno.h>
enum { PICKER_ROWS=8, SLOT_COUNT=15, SYSTEM_SLOT=15 };
static unsigned slot_bytes(int i) { return i==SYSTEM_SLOT?52:36; }
static char slot_names[16][20];
static void storage_names(void) {
    for(int i=0;i<SLOT_COUNT;i++) snprintf(slot_names[i],20,"MMMHX%04d",i);
    strcpy(slot_names[SYSTEM_SLOT],"MMMHXSYS");
}
static int slot_id(unsigned addr) {
    const char *s=psp_mem_ptr(addr,20);
    if(s) for(int i=0;i<SLOT_COUNT;i++) if(!strncmp(s,slot_names[i],20)) return i;
    return -1;
}
static const char *save_root(void) { return self_test?NX_ROOT "/test-save":NX_ROOT "/save"; }
static void save_path(int i,char *path,const char *suffix) {
    snprintf(path,160,"%s/ULUS10068%s/%s.DAT%s",save_root(),slot_names[i],
             i==SYSTEM_SLOT?"SYSTEM":"SAVE",suffix);
}
static int file_state(const char *path,unsigned bytes) {
    struct stat st;
    if(stat(path,&st)) return errno==ENOENT?0:-1;
    return S_ISREG(st.st_mode) && st.st_size==bytes?1:-1;
}
static int slot_read(int i,void *out) {
    char path[160];
    unsigned bytes=slot_bytes(i);
    save_path(i,path,"");
    if(!file_state(path,bytes)) save_path(i,path,".bak");
    int status=file_state(path,bytes);
    if(status!=1 || !out) return status;
    FILE *f=fopen(path,"rb");
    if(!f) return -1;
    unsigned char tmp[52];
    int ok=fread(tmp,1,bytes,f)==bytes && fgetc(f)==EOF && !ferror(f);
    if(fclose(f)||!ok) return -1;
    memcpy(out,tmp,bytes);
    return 1;
}
static int slot_write(int i,const void *data,unsigned len) {
    if(len!=slot_bytes(i) || !data) return 0;
    char dir[160],path[160],bak[160],tmp[160];
    snprintf(dir,sizeof dir,"%s/ULUS10068%s",save_root(),slot_names[i]);
    if(mkdir(save_root(),0777) && errno!=EEXIST) return 0;
    if(mkdir(dir,0777) && errno!=EEXIST) return 0;
    save_path(i,path,""); save_path(i,bak,".bak"); save_path(i,tmp,".tmp");
    int prior=file_state(path,len),backup=file_state(bak,len);
    if(prior<0 || backup<0) return 0;
    FILE *f=fopen(tmp,"wb");
    if(!f) return 0;
    int ok=fwrite(data,1,len,f)==len && !fflush(f);
    if(fclose(f)||!ok||file_state(tmp,len)!=1) return 0;
    if(prior) {
        if(backup && remove(bak)) return 0;
        if(rename(path,bak)) return 0;
    }
    if(rename(tmp,path)) {
        if(prior) rename(bak,path);
        return 0;
    }
    unsigned char check[52];
    return slot_read(i,check)==1 && !memcmp(data,check,len);
}
static struct {
    int mode,index,count,confirm,error;
    int ids[SLOT_COUNT],status[SLOT_COUNT];
    unsigned char character[SLOT_COUNT],difficulty[SLOT_COUNT];
    u64 held;
} picker;
static int open_picker(unsigned mode,unsigned list) {
    memset(&picker,0,sizeof picker);
    for(int j=0;list && j<SLOT_COUNT;j++) {
        int i=slot_id(list+20*j);
        if(i<0) break;
        picker.ids[j]=i;
        // Cache the first two fields of the 36-byte US profile once per menu.
        unsigned char profile[36];
        picker.status[j]=slot_read(i,profile);
        if(picker.status[j]==1) {
            picker.character[j]=profile[0];
            picker.difficulty[j]=profile[1];
        }
        picker.count++;
    }
    if(!picker.count) return 0;
    if(mode==4) for(int j=0;j<picker.count;j++) {
        if(picker.status[j]==1) { picker.index=j; break; }
    }
    picker.held=padGetButtons(&controller);
    picker.mode=mode;
    return 1;
}
static unsigned transfer_slot(int i,unsigned param,int writing) {
    unsigned addr=psp_read32(param+116), cap=psp_read32(param+120), len=psp_read32(param+124);
    unsigned bytes=slot_bytes(i);
    void *data=addr && cap>=bytes?psp_mem_ptr(addr,bytes):NULL;
    unsigned result=writing?0x80110385:0x80110307;
    if(data && writing && slot_write(i,data,len)) result=0;
    if(data && !writing && slot_read(i,data)==1) {
        psp_write32(param+124,bytes);
        result=0;
    }
    if(!result) memcpy(psp_mem_ptr(param+76,20),slot_names[i],20);
    fprintf(stderr,"%s %s cap %u len %u result %08X\n",writing?"Write":"Read",slot_names[i],cap,len,result);
    return result;
}
static int picker_update(unsigned param,unsigned *result,u64 held) {
    u64 down=held&~picker.held;
    picker.held=held;
    if(down&HidNpadButton_B) {
        if(picker.confirm) {picker.confirm=0;return 0;}
        *result=1; picker.mode=0; return 1;
    }
    if(!picker.confirm) {
        int step=(down&HidNpadButton_AnyDown)?1:(down&HidNpadButton_AnyUp)?-1:0;
        int turn=(down&(HidNpadButton_R|HidNpadButton_AnyRight))?1:
                 (down&(HidNpadButton_L|HidNpadButton_AnyLeft))?-1:0;
        if(step || turn) {
            if(step) picker.index=(picker.index+step+picker.count)%picker.count;
            else {
                int pages=(picker.count+PICKER_ROWS-1)/PICKER_ROWS;
                int page=(picker.index/PICKER_ROWS+turn+pages)%pages;
                int target=page*PICKER_ROWS+picker.index%PICKER_ROWS;
                picker.index=target<picker.count?target:picker.count-1;
            }
            picker.error=0;
            return 0;
        }
    }
    if(!(down&HidNpadButton_A)) return 0;
    int j=picker.index,writing=picker.mode==5;
    if(picker.status[j]<0 || (!writing && !picker.status[j])) return 0;
    if(writing && picker.status[j] && !picker.confirm) {picker.confirm=1;return 0;}
    *result=transfer_slot(picker.ids[j],param,writing);
    if(*result) {picker.error=1; picker.confirm=0;return 0;}
    picker.mode=0;return 1;
}
