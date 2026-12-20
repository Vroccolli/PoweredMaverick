#version 450
layout(std430,binding=0) readonly buffer Textures { uint data[]; };
layout(location=0) noperspective in vec4 tint;
layout(location=1) noperspective in vec3 uvq;
layout(location=2) flat in uvec4 info;
layout(location=0) out vec4 color;
void main(){
    ivec2 size=ivec2(info.zw);
    ivec2 p=ivec2(floor(uvq.xy/uvq.z*vec2(size)));
    p=clamp(p,ivec2(0),size-1);
    color=tint*unpackUnorm4x8(data[info.x+uint(p.y)*info.z+uint(p.x)]);
    // Rounded alpha > 0. With source-alpha blending and no depth or
    // stencil writes a rejected fragment contributes zero without discard.
    if(color.a*255.+.5 < 1.) color.a=0.;
}
