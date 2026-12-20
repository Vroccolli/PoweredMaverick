/* Desktop probes use RAM. The Switch has isolated system and progress files. */
static unsigned char system_data[262144];
static unsigned system_size;
static unsigned save_state,save_param,save_result;
static int savedata_service(unsigned nid) {
    switch(nid) {
    case 0x50c4cd57: {
        if(save_state || !r_a0 || !psp_mem_ptr(r_a0,152)) return 0;
        unsigned mode=psp_read32(r_a0+48), size=psp_read32(r_a0);
        printf("Savedata mode %u size %u game %.13s slot %.20s file %.13s\n",mode,size,
               (char*)psp_mem_ptr(r_a0+60,13),(char*)psp_mem_ptr(r_a0+76,20),
               (char*)psp_mem_ptr(r_a0+100,13));
        if(size<152 || size>4096 || !psp_mem_ptr(r_a0,size)) return 0;
        unsigned buf=psp_read32(r_a0+116), cap=psp_read32(r_a0+120), len=psp_read32(r_a0+124);
        int system_slot=!memcmp(psp_mem_ptr(r_a0+60,10),"ULUS10068",10) &&
            !memcmp(psp_mem_ptr(r_a0+76,9),"MMMHXSYS",9) && !memcmp(psp_mem_ptr(r_a0+100,11),"SYSTEM.DAT",11);
#ifdef __SWITCH__
        int game=!memcmp(psp_mem_ptr(r_a0+60,10),"ULUS10068",10) &&
                 !memcmp(psp_mem_ptr(r_a0+100,9),"SAVE.DAT",9);
        if(mode==8 && system_slot) system_size=slot_read(SYSTEM_SLOT,NULL)==1?52:0;
        if((mode==4||mode==5) && game) {
            unsigned list=psp_read32(r_a0+96);
            save_result=1;
            fprintf(stderr,"Picker mode %u cap %u len %u slots %d\n",mode,cap,len,
                    open_picker(mode,list)?picker.count:0);
        } else if(mode<=3 && system_slot) {
            save_result=transfer_slot(SYSTEM_SLOT,r_a0,mode&1);
            if(!save_result) system_size=52;
        } else if(mode<=3 && game && slot_id(r_a0+76)>=0) {
            save_result=transfer_slot(slot_id(r_a0+76),r_a0,mode&1);
        } else
#endif
        if(mode==8 && size==1536) {
            unsigned space=psp_read32(r_a0+1488), slot=psp_read32(r_a0+1492), need=psp_read32(r_a0+1496);
            if(space) {
                if(!psp_mem_ptr(space,20)) return 0;
                psp_write32(space,32768); psp_write32(space+4,32768);
                psp_write32(space+8,1048576);
                memcpy(psp_mem_ptr(space+12,8),"1024 MB",8);
            }
            if(slot) {
                if(!psp_mem_ptr(slot,64)) return 0;
                memset(psp_mem_ptr(slot+36,28),0,28);
            }
            if(need) {
                if(!psp_mem_ptr(need,28)) return 0;
                unsigned clusters=1+(psp_read32(r_a0+124)+32767ull)/32768;
                for(unsigned pos=1412;pos<=1460;pos+=16)
                    clusters+=(psp_read32(r_a0+pos+8)+32767ull)/32768;
                memset(psp_mem_ptr(need,28),0,28);
                psp_write32(need,clusters);
                for(unsigned pos=4;pos<=16;pos+=12) {
                    psp_write32(need+pos,clusters*32);
                    snprintf(psp_mem_ptr(need+pos+4,8),8,"%u KB",clusters*32);
                }
            }
            save_result=slot ? 0x801103c7 : 0;
            if(slot && system_slot && system_size) {
                psp_write32(slot+36,8); psp_write32(slot+40,256); psp_write32(slot+52,256);
                save_result=0;
            }
        }
        else if(mode==0 || mode==2) {
            save_result=0x80110307;
            if(system_slot && system_size) {
                if(!buf || cap<system_size || !psp_mem_ptr(buf,system_size)) return 0;
                memcpy(psp_mem_ptr(buf,system_size),system_data,system_size);
                psp_write32(r_a0+124,system_size);
                save_result=0;
            }
        }
        else if((mode==1 || mode==3) && system_slot) {
            if(!buf || !len || len>cap || len>sizeof system_data || !psp_mem_ptr(buf,len)) return 0;
            memcpy(system_data,psp_mem_ptr(buf,len),len);
            system_size=len;
            printf("Volatile SYSTEM.DAT stored %u bytes\n",len);
            save_result=0;
        }
        else {
            fprintf(stderr,"Cancelled unsupported savedata mode %u slot %.20s file %.13s\n",mode,
                    (char*)psp_mem_ptr(r_a0+76,20),(char*)psp_mem_ptr(r_a0+100,13));
            save_result=1;
        }
        save_param=r_a0;
        save_state=1; r_v0=0; return 1;
    }
    case 0x8874dbe0:
        r_v0=save_state;
        if(save_state==1) save_state=2;
        if(save_state==4) save_state=0;
        return 1;
    case 0xd4b95ffb:
        if(save_state!=2) return 0;
#ifdef __SWITCH__
        if(picker.mode) {
            nx_poll();
            u64 buttons=padGetButtons(&controller);
            if(picker_test==1) buttons=presented>=650?HidNpadButton_B:0;
            if(picker_test==4)
                buttons=(presented==590 || presented==618)?HidNpadButton_Down:presented>=650?HidNpadButton_A:0;
            else if(picker_test>=2) {
                if(picker.mode==4) buttons=presented==590?HidNpadButton_R:
                    presented==618?HidNpadButton_L:presented>=650?HidNpadButton_A:0;
                else buttons=presented==1460?HidNpadButton_Down:
                             (presented==1500 || presented==1530)?HidNpadButton_A:0;
            }
            if(!picker_update(save_param,&save_result,buttons)) {
                r_v0=0; return 1;
            }
        }
#endif
        psp_write32(save_param+28,save_result);
        printf("Savedata result %08X\n",save_result);
        save_state=3; r_v0=0; return 1;
    case 0x9790b33c:
        if(save_state!=3) return 0;
        save_state=4; r_v0=0; return 1;
    }
    return 0;
}

#ifdef __SWITCH__
static void test_save_cancel(void) {
    unsigned old_a0=r_a0,old_v0=r_v0;
    unsigned char backup[1536];
    r_a0=0x09f00000;
    void *scratch=psp_mem_ptr(r_a0,sizeof backup);
    memcpy(backup,scratch,sizeof backup);
    memset(scratch,0,sizeof backup);
    psp_write32(r_a0,sizeof backup);
    psp_write32(r_a0+48,5);
    require(savedata_service(0x50c4cd57) && !r_v0 &&
        savedata_service(0x8874dbe0) && r_v0==1 &&
        savedata_service(0x8874dbe0) && r_v0==2 &&
        savedata_service(0xd4b95ffb) && psp_read32(r_a0+28)==1 &&
        savedata_service(0x8874dbe0) && r_v0==3 &&
        savedata_service(0x9790b33c) &&
        savedata_service(0x8874dbe0) && r_v0==4 && !save_state,"save cancel");
    // Use only the isolated self-test directory, even when run on hardware.
    memcpy((char*)scratch+60,"ULUS10068",10);
    memcpy((char*)scratch+100,"SAVE.DAT",9);
    psp_write32(r_a0+96,r_a0+512);
    for(int i=0;i<15;i++) memcpy((char*)scratch+512+20*i,slot_names[i],20);
    psp_write32(r_a0+116,r_a0+1024);
    psp_write32(r_a0+120,36); psp_write32(r_a0+124,36);
    unsigned char *data=(unsigned char*)scratch+1024;
    for(int i=0;i<36;i++) data[i]=(unsigned char)(i*7+1);
    if(slot_read(14,NULL)==1) {
        unsigned char previous[36];
        require(slot_read(14,previous)==1 && !memcmp(previous,data,36),"persistent save");
        fprintf(stderr,"Prior test slot verified after relaunch\n");
    }
    require(savedata_service(0x50c4cd57) && picker.count==15 && picker.mode==5,"list save init");
    unsigned result=1;
    picker.held=0;
    require(!picker_update(r_a0,&result,HidNpadButton_R) && picker.index==8,"page two");
    require(!picker_update(r_a0,&result,HidNpadButton_L) && picker.index==0,"page one");
    require(!picker_update(r_a0,&result,HidNpadButton_Up) && picker.index==14,"select last slot");
    if(picker.status[14]) {
        require(!picker_update(r_a0,&result,HidNpadButton_A) && picker.confirm,"confirm overwrite");
        picker_update(r_a0,&result,0);
    }
    require(picker_update(r_a0,&result,HidNpadButton_A) && !result && slot_id(r_a0+76)==14,"write slot");
    save_state=0;
    memset(data,0,36);
    psp_write32(r_a0+48,4); psp_write32(r_a0+124,0);
    require(savedata_service(0x50c4cd57) && picker.mode==4 && picker.status[14]==1,"list load init");
    picker.index=14; picker.held=0;
    require(picker_update(r_a0,&result,HidNpadButton_A) && !result && psp_read32(r_a0+124)==36,"read slot");
    for(int i=0;i<36;i++) require(data[i]==(unsigned char)(i*7+1),"slot contents");
    save_state=0;
    require(open_picker(5,r_a0+512),"overwrite prompt");
    picker.index=14; picker.held=0;
    require(!picker_update(r_a0,&result,HidNpadButton_A) && picker.confirm,"overwrite guard");
    require(!picker_update(r_a0,&result,HidNpadButton_B) && !picker.confirm,"decline overwrite");
    picker_update(r_a0,&result,0);
    require(picker_update(r_a0,&result,HidNpadButton_B) && result==1,"cancel overwrite");
    fprintf(stderr,"SD slot roundtrip and overwrite guard passed\n");
    memcpy(scratch,backup,sizeof backup);
    r_a0=old_a0; r_v0=old_v0;
    fprintf(stderr,"Save cancellation self-test passed\n");
}
#endif
