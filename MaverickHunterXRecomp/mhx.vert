#version 450
layout(std430,binding=0) readonly buffer Vertices { uint w[]; };
layout(location=0) noperspective out vec4 tint;
layout(location=1) noperspective out vec3 uvq;
layout(std430,binding=1) readonly buffer Materials { uint m[]; };
layout(location=2) flat out uvec4 info;
layout(location=3) flat out uvec4 formatInfo;
layout(location=4) flat out uvec2 paletteInfo;
void main(){
    uint i=uint(gl_VertexID)*8u;
    vec3 pos=uintBitsToFloat(uvec3(w[i],w[i+1],w[i+2]));
    gl_Position=vec4(pos.x/240.-1.,1.-pos.y/136.,pos.z/65535.,1.);
    uvq=uintBitsToFloat(uvec3(w[i+4],w[i+5],w[i+3]));
    tint=unpackUnorm4x8(w[i+6]);
    // A material is constant across the entire triangle, including full-screen sprites.
    uint j=w[i+7];
    info=uvec4(m[j],m[j+1],m[j+2],m[j+3]);
    formatInfo=uvec4(m[j+4],m[j+5],m[j+6],m[j+7]);
    paletteInfo=uvec2(m[j+8],m[j+9]);
}
