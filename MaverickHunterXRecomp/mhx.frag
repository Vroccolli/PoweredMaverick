#version 450
layout(std430,binding=0) readonly buffer Textures { uint data[]; };
layout(location=0) noperspective in vec4 tint;
layout(location=1) noperspective in vec3 uvq;
layout(location=2) flat in uvec4 info;
layout(location=3) flat in uvec4 formatInfo;
layout(location=4) flat in uvec2 paletteInfo;
layout(location=0) out vec4 color;
bool testAlpha(uint op,uint a,uint b){
    return op==1u || (op==2u && a==b) || (op==3u && a!=b) ||
        (op==4u && a<b) || (op==5u && a<=b) || (op==6u && a>b) || (op==7u && a>=b);
}
void main(){
    uint base=info.x, test=info.y;
    vec4 c=tint;
    if(base!=0u){
        ivec2 size=ivec2(info.z,info.w);
        ivec2 p=ivec2(floor(uvq.xy/uvq.z*vec2(size)));
        uint flags=formatInfo.x;
        p.x=(flags&1u)!=0u?clamp(p.x,0,size.x-1):p.x&(size.x-1);
        p.y=(flags&256u)!=0u?clamp(p.y,0,size.y-1):p.y&(size.y-1);
        uint x=uint(p.x),y=uint(p.y),pitch=formatInfo.y,fmt=formatInfo.z;
        uint bits=fmt==4u?4u:fmt==5u?8u:fmt==3u?32u:16u;
        uint bx=x*bits/8u;
        uint off=(flags&2u)!=0u?(y/8u*pitch*8u+(bx/16u)*128u+(y%8u)*16u+bx%16u):y*pitch+bx;
        uint raw=data[base+off/4u]>>((off&3u)*8u);
        if(fmt>=4u){
            uint cm=formatInfo.w,ix=fmt==4u?(raw>>((x&1u)*4u))&15u:raw&255u;
            ix=((ix>>((cm>>2u)&31u))&((cm>>8u)&255u))|((cm>>12u)&240u);
            c=unpackUnorm4x8(data[paletteInfo.x+ix]);
        }else if(fmt==3u)c=unpackUnorm4x8(raw);
        else if(fmt==2u)c=vec4((uvec4(raw)>>uvec4(0,4,8,12))&15u)/15.;
        else if(fmt==1u)c=vec4((uvec4(raw)>>uvec4(0,5,10,15))&uvec4(31,31,31,1))/vec4(31,31,31,1);
        else c=vec4(vec3((uvec3(raw)>>uvec3(0,5,11))&uvec3(31,63,31))/vec3(31,63,31),1.);
        if((paletteInfo.y&256u)==0u)c.a=tint.a;
        if((paletteInfo.y&7u)==0u)c*=tint;
    }
    uint mask=test>>16u;
    if(test!=1u && !testAlpha(test&7u,uint(c.a*255.+.5)&mask,(test>>8u)&mask))discard;
    color=c;
}
