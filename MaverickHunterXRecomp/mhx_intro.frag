#version 450
layout(std430,binding=0) readonly buffer Textures { uint data[]; };
layout(location=0) noperspective in vec4 tint;
layout(location=1) noperspective in vec3 uvq;
layout(location=2) flat in uvec4 info;
layout(location=3) flat in uvec4 formatInfo;
// Intro textures are already unpacked into linear RGBA.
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
        c*=unpackUnorm4x8(data[base+uint(p.y)*info.z+uint(p.x)]);
    }
    uint mask=test>>16u;
    if(test!=1u && !testAlpha(test&7u,uint(c.a*255.+.5)&mask,(test>>8u)&mask))discard;
    color=c;
}
