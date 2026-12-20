#version 450
layout(std430,binding=0) readonly buffer Planes { uint data[]; };
layout(location=1) noperspective in vec3 uvq;
layout(location=2) flat in uvec4 info;
layout(location=0) out vec4 color;
float sampleByte(uint start,ivec2 p,int width){
    uint i=uint(p.x+p.y*width);
    return float((data[start+i/4u]>>((i&3u)*8u))&255u);
}
float plane(uint start,vec2 uv,ivec2 size){
    vec2 pos=clamp(uv*vec2(size)-0.5,vec2(0),vec2(size-1));
    ivec2 a=ivec2(pos), b=min(a+1,size-1);
    vec2 f=fract(pos);
    return mix(mix(sampleByte(start,a,size.x),sampleByte(start,ivec2(b.x,a.y),size.x),f.x),
               mix(sampleByte(start,ivec2(a.x,b.y),size.x),sampleByte(start,b,size.x),f.x),f.y);
}
void main(){
    float y=plane(info.x,uvq.xy,ivec2(480,272));
    float cb=plane(info.x+32640u,uvq.xy,ivec2(240,136))-128.;
    float cr=plane(info.x+40800u,uvq.xy,ivec2(240,136))-128.;
    if(info.y==0u){ y=(y-16.)*255./219.; cb*=255./224.; cr*=255./224.; }
    color=vec4((y+vec3(1.402*cr,-0.344136*cb-0.714136*cr,1.772*cb))/255.,1.);
}
