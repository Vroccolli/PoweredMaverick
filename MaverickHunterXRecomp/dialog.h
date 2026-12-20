/* Diagnostic profile only. Permit creation of the isolated, volatile system slot. */
static unsigned message_addr,message_state,message_button;
static int dialog_service(unsigned nid) {
    switch(nid) {
    case 0x2ad8e239:
        if(message_state || !r_a0 || !psp_mem_ptr(r_a0,580) ||
           psp_read32(r_a0)<580 || psp_read32(r_a0+52)!=1) return 0;
        printf("Dialog options %08X: %.512s\n",psp_read32(r_a0+572),(char *)psp_mem_ptr(r_a0+60,512));
        message_button=1;
        if(psp_read32(r_a0+572)&0x10) {
            if(strncmp(psp_mem_ptr(r_a0+60,512),"No System Data found.",21)) message_button=2;
            else puts("Diagnostic choice: create system data in RAM only");
        }
        message_addr=r_a0; message_state=1; r_v0=0; return 1;
    case 0x9a1c91d7:
        r_v0=message_state;
        if(message_state==1) message_state=2;
        if(message_state==4) message_state=0;
        return 1;
    case 0x95fc253b:
        if(message_state!=2) return 0;
        psp_write32(message_addr+28,0);
        psp_write32(message_addr+48,0);
        psp_write32(message_addr+576,message_button);
        message_state=3; r_v0=0; return 1;
    case 0x67af3428:
        if(message_state!=3) return 0;
        message_state=4; r_v0=0; return 1;
    }
    return 0;
}
