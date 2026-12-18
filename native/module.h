/* US ULUS10068 BOOT.BIN. mount_disc validates the entire disc before reading. */
static void load_disc_module(void) {
    mount_disc();
    unsigned char *elf = malloc(2293524);
    require(elf && !fseek(disc,44400640,SEEK_SET) &&
            fread(elf,1,2293524,disc)==2293524,"BOOT.BIN");
    require(!psp_mem_init() && !psp_mem_map_module(0,2300176),"module memory");
    unsigned char *image = psp_mem_ptr(0,2300176);
    memset(image,0,2300176);
    uint32_t *segments = (uint32_t *)(elf+52);
    for(int i=0;i<2;i++){
        uint32_t *s=segments+8*i;
        require(s[2]<=2300176 && s[4]<=2300176-s[2] &&
                s[1]<=2293524 && s[4]<=2293524-s[1],"segment bounds");
        memcpy(image+s[2],elf+s[1],s[4]);
    }
    unsigned count=0;
    uint32_t *section=(uint32_t *)(elf+((uint32_t*)elf)[8]);
    for(int i=0;i<49;i++,section+=10){
        if(section[1]!=0x700000a0) continue;
        uint32_t *pairs=(uint32_t *)(elf+section[4]);
        unsigned pending=0;
        for(unsigned j=0;j<section[5]/8;j++){
            uint32_t info=pairs[2*j+1], type=info&255;
            unsigned char *at=image+segments[8*((info>>8)&255)+2]+pairs[2*j];
            uint32_t base=segments[8*(info>>16)+2];
            count++;
            if(type==2) *(uint32_t*)at+=base;
            else if(type==4 && !base) continue;
            else if(type==5) {
                /* Reuse consumed relocation slots for pending HI16 offsets. */
                pairs[pending++]=(uint32_t)(at-image);
            } else if(type==6) {
                int lo=*(int16_t*)at;
                while(pending) *(uint16_t*)(image+pairs[--pending])+=(lo+base+32768)>>16;
                *(uint16_t*)at=(uint16_t)(lo+base);
            } else require(0,"unexpected relocation");
        }
        require(!pending,"unpaired HI16");
    }
    require(count==50374,"relocation count");
    free(elf);
    unsigned char hash[32];
    char hex[65];
    require(!BCryptHash(BCRYPT_SHA256_ALG_HANDLE,NULL,0,image,2300176,hash,32),"module hash");
    for(int i=0;i<32;i++) sprintf(hex+2*i,"%02x",hash[i]);
    require(!strcmp(hex,"87184667564725fac94113f8b70c9460ccf528258c163d08d78658d9827bffbf"),
            "relocated module identity");
}
