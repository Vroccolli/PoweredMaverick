// Coordinates are in PSP pixels. Hardware rasterization supplies HD coverage.
struct Vertex {
    float4 position : POSITION;
    float2 uv : TEXCOORD;
    float4 color : COLOR;
    uint state : STATE;
};
struct Pixel {
    float4 position : SV_Position;
    float3 uvq : TEXCOORD;
    float4 color : COLOR;
    nointerpolation uint state : STATE;
};
Pixel vs(Vertex v) {
    Pixel p;
    p.position=float4(v.position.xy*float2(2.0/512,-2.0/272)+float2(-1,1),v.position.z/65535,1);
    p.uvq=float3(v.uv*v.position.w,v.position.w);
    p.color=v.color;
    p.state=v.state;
    return p;
}
Buffer<uint> data : register(t0);
float4 unpack(uint c) { return float4(c&255,(c>>8)&255,(c>>16)&255,c>>24); }
bool compare(uint op,uint a,uint b) {
    switch(op&7) {
        case 0:return false; case 1:return true; case 2:return a==b; case 3:return a!=b;
        case 4:return a<b; case 5:return a<=b; case 6:return a>b; default:return a>=b;
    }
}
float4 fetch(int2 p,int2 size,uint flags,uint base) {
    int2 c=clamp(p,0,size-1);
    if(!(flags&1)) c.x=p.x&(size.x-1);
    if(!(flags&256)) c.y=p.y&(size.y-1);
    return unpack(data[base+c.y*size.x+c.x]);
}
float4 ps(Pixel p):SV_Target {
    uint i=p.state;
    uint base=data[i], flags=data[i+3];
    int2 size=int2(data[i+1],data[i+2]);
    float4 c=floor(p.color+.5);
    if(size.x) {
        float2 uv=p.uvq.xy/p.uvq.z;
        if(flags&2) uv-=.5;
        int2 t=int2(floor(uv));
        float4 tex=fetch(t,size,flags,base);
        if(flags&2) {
            float2 f=frac(uv);
            tex=floor(.5+lerp(lerp(tex,fetch(t+int2(1,0),size,flags,base),f.x),
                lerp(fetch(t+int2(0,1),size,flags,base),fetch(t+1,size,flags,base),f.x),f.y));
        }
        if(flags&4) tex.a=256*p.color.a/(p.color.a+1);
        c=floor((p.color+1)*tex/256);
        if(flags&8) c.rgb=floor((p.color.rgb+1)*tex.rgb/128);
        if(flags&4) c.a=p.color.a;
    }
    c=clamp(c,0,255);
    uint alpha=data[i+4], mask=alpha>>16;
    if(!compare(alpha,(uint)c.a&mask,(alpha>>8)&mask)) discard;
    uint rgb=(uint)c.r|((uint)c.g<<8)|((uint)c.b<<16);
    mask=data[i+7];
    if(!compare(data[i+5],rgb&mask,data[i+6]&mask)) discard;
    if(flags&16) c.a=min(255,c.a*2);
    return c/255;
}
