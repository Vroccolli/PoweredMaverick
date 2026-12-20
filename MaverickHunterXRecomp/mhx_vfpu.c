#define psp_vtfm toolkit_vtfm
#include "build/toolkit/src/vfpu.c"

// All seven conditional moves in this image are vcmovt with selector CC0.
// A false predicate still consumes the pending prefix, including source negation.
void mhx_vcmovt0(unsigned dst,unsigned src,int lanes) {
    if(psp_cpu.vfpu_cc & 1) psp_vunary(PSP_VU_MOV,dst,src,lanes);
    else end_op();
}

#undef psp_vtfm
// VTFM takes a dot product with each selected vector, like VMMUL.
void psp_vtfm(uint32_t vd,uint32_t vs,uint32_t vt,int size) {
    toolkit_vtfm(vd,vs^32,vt,size);
}
