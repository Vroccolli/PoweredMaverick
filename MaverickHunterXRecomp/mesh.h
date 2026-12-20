/* Transformed PSP primitives. The GE stores matrix components as float24. */
#include <math.h>
typedef struct { float x,y,z,q,u,v; unsigned color; } Projected;
static float ge_float(unsigned word) {
    float value;
    memcpy(&value,&word,4);
    return value;
}
static float regf(unsigned reg) { return ge_float(ge_state[reg]<<8); }
static void transform(float *p,const unsigned *matrix,int stride) {
    float tmp[4]={0,0,0,1};
    for(int row=0;row<stride;row++) {
        tmp[row]=ge_float(matrix[3*stride+row]);
        for(int col=0;col<3;col++) tmp[row]+=p[col]*ge_float(matrix[col*stride+row]);
    }
    memcpy(p,tmp,sizeof tmp);
}
static unsigned component_bytes(int type) { return type?1u<<(type-1):0; }
static unsigned aligned(unsigned v,unsigned a) { return (v+a-1)&~(a-1); }
static float component(unsigned p,unsigned n,int uv) {
    if(n==4) return ge_float(psp_read32(p));
    if(n==2) return (uv?(int)psp_read16(p):(short)psp_read16(p))/32768.f;
    return (uv?(int)psp_read8(p):(signed char)psp_read8(p))/128.f;
}
static unsigned bones[8][12],bone_cursor;
typedef struct { unsigned uv,fmt,normal,pos,co,no,po,size,weight,nweights,uv_offset; } Layout;
static Layout layout(unsigned type) {
    Layout l={component_bytes(type&3),(type>>2)&7,component_bytes((type>>5)&3),component_bytes((type>>7)&3)};
    l.weight=component_bytes((type>>9)&3);
    l.nweights=((type>>14)&7)+1;
    l.uv_offset=aligned(l.weight*l.nweights,max(1u,l.uv));
    unsigned color=l.fmt==7?4:l.fmt?2:0;
    l.co=aligned(l.uv_offset+2*l.uv,max(1u,color));
    l.no=aligned(l.co+color,max(1u,l.normal));
    l.po=aligned(l.no+3*l.normal,max(1u,l.pos));
    l.size=aligned(l.po+3*l.pos,max(max(l.weight,max(l.uv,l.pos)),max(color,l.normal)));
    return l;
}
static Projected project_vertex(unsigned a,Layout l) {
    float p[4]={0};
    for(int i=0;i<3;i++) p[i]=component(a+l.po+l.pos*i,l.pos,0);
    if(l.weight) {
        float sum[3]={0};
        for(unsigned j=0;j<l.nweights;j++) {
            float weight=component(a+j*l.weight,l.weight,1);
            if(!weight) continue;
            float q[4]={p[0],p[1],p[2],1};
            transform(q,bones[j],3);
            for(unsigned k=0;k<3;k++) sum[k]+=q[k]*weight;
        }
        memcpy(p,sum,sizeof sum);
    }
    transform(p,matrices[0],3);
    transform(p,matrices[1],3);
    transform(p,matrices[2],4);
    Projected v={0};
    if(!(p[3]>0.0001f)) return v;
    v.q=1.f/p[3];
    v.x=p[0]*v.q*regf(0x42)+regf(0x45)-ge_state[0x4c]/16.f;
    v.y=p[1]*v.q*regf(0x43)+regf(0x46)-ge_state[0x4d]/16.f;
    v.z=p[2]*v.q*regf(0x44)+regf(0x47);
    if(l.uv) {
        v.u=(component(a+l.uv_offset,l.uv,1)*regf(0x48)+regf(0x4a))*v.q;
        v.v=(component(a+l.uv_offset+l.uv,l.uv,1)*regf(0x49)+regf(0x4b))*v.q;
    }
    v.color=l.fmt==7?psp_read32(a+l.co):l.fmt?rgba16(psp_read16(a+l.co),l.fmt-4):0xffffffff;
    return v;
}
static int compare_ge(int op,int a,int b) {
    switch(op&7) {
    case 0:return 0; case 1:return 1; case 2:return a==b; case 3:return a!=b;
    case 4:return a<b; case 5:return a<=b; case 6:return a>b; default:return a>=b;
    }
}
static int factor(unsigned f,unsigned src,unsigned dst,int ch,int other,int fix) {
    switch(f) {
    case 0:return other;
    case 1:return 255-other;
    case 2:return src>>24;
    case 3:return 255-(src>>24);
    case 4:return dst>>24;
    case 5:return 255-(dst>>24);
    case 6:return min(255,2*(src>>24));
    case 7:return 255-min(255,2*(src>>24));
    case 8:return min(255,2*(dst>>24));
    case 9:return 255-min(255,2*(dst>>24));
    default:return (ge_state[fix]>>ch)&255;
    }
}
static unsigned blend_mesh(unsigned src,unsigned dst) {
    unsigned mode=ge_state[0xdf],rgb=0,op=(mode>>8)&7;
    if(mode==0x32) return over_pixel(src,dst);
    for(int ch=0;ch<24;ch+=8) {
        int a=(src>>ch)&255,b=(dst>>ch)&255;
        int s=a*factor(mode&15,src,dst,ch,b,0xe0);
        int d=b*factor((mode>>4)&15,src,dst,ch,a,0xe1);
        int value=op==0?(s+d+127)/255:op==1?(s-d)/255:op==2?(d-s)/255:
                  op==3?min(a,b):op==4?max(a,b):abs(a-b);
        rgb|=(unsigned)max(0,min(255,value))<<ch;
    }
    return rgb|(dst&0xff000000);
}
static unsigned stencil_op(unsigned old,unsigned ref,unsigned op) {
    unsigned out=old;
    switch(op&7) {
    case 1:out=0;break;
    case 2:out=ref;break;
    case 3:out=old^255;break;
    case 4:out=min(255u,old+1);break;
    case 5:out=old?old-1:0;break;
    }
    unsigned keep=ge_state[0xe9]&255;
    return (out&~keep)|(old&keep);
}
static void draw_triangle(Texture *t,Projected a,Projected b,Projected c) {
    if(!a.q || !b.q || !c.q) return;
    float area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    if(ge_state[0x1d] && ((area>0)!=(ge_state[0x9b]!=0))) return;
    if(!isfinite(area) || fabsf(area)<0.001f) return;
    float x0=min(a.x,min(b.x,c.x)),x1=max(a.x,max(b.x,c.x));
    float y0=min(a.y,min(b.y,c.y)),y1=max(a.y,max(b.y,c.y));
    if(x1<0 || y1<0 || x0>=480 || y0>=272) return;
#ifdef __SWITCH__
    hd_triangle((HdVertex){a.x,a.y,a.z,a.q,a.u,a.v,a.color,0},
                (HdVertex){b.x,b.y,b.z,b.q,b.u,b.v,b.color,0},
                (HdVertex){c.x,c.y,c.z,c.q,c.u,c.v,c.color,0});
    return;
#endif
    int left=(int)max(0.f,x0), right=(int)min(480.f,x1+1);
    int top=(int)max(0.f,y0), bottom=(int)min(272.f,y1+1);
    unsigned short *zb=psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2);
    float inv=1/area;
    for(int y=top;y<bottom;y++) for(int x=left;x<right;x++) {
        float dx=x+.5f-a.x,dy=y+.5f-a.y;
        float j=(dx*(c.y-a.y)-dy*(c.x-a.x))*inv;
        float k=(dy*(b.x-a.x)-dx*(b.y-a.y))*inv;
        float i=1-j-k;
        if(i<0 || j<0 || k<0) continue;
        int idx=y*512+x;
        float z=i*a.z+j*b.z+k*c.z;
        if(z<0 || z>65535) continue;
        int zpass=!ge_state[0x23] || compare_ge(ge_state[0xde],(int)z,zb[idx]);
        if(!zpass && (!ge_state[0x24] || !(ge_state[0xdd]&0xff00))) continue;
        unsigned col=c.color;
        if(col!=a.color || col!=b.color) {
            col=0;
            for(int bit=0;bit<32;bit+=8)
                col|=(unsigned)(i*((a.color>>bit)&255)+j*((b.color>>bit)&255)+k*((c.color>>bit)&255)+.5f)<<bit;
        }
        if(t->tex) {
            float q=1/(i*a.q+j*b.q+k*c.q);
            int u=(int)floorf((i*a.u+j*b.u+k*c.u)*q*t->w);
            int v=(int)floorf((i*a.v+j*b.v+k*c.v)*q*t->h);
            col=texel(t,u,v,col);
        }
        unsigned test=ge_state[0xdb],mask=test>>16;
        if(ge_state[0x22] && !compare_ge(test,(col>>24)&mask,(test>>8)&mask)) continue;
        unsigned old=t->fb[idx],stencil=old>>24;
        if(ge_state[0x24]) {
            unsigned sc=ge_state[0xdc],sm=sc>>16,ref=(sc>>8)&255;
            int pass=compare_ge(sc,stencil&sm,ref&sm);
            stencil=stencil_op(stencil,ref,ge_state[0xdd]>>(!pass?0:!zpass?8:16));
            if(!pass || !zpass) { t->fb[idx]=(old&0xffffff)|(stencil<<24); continue; }
        }
        if(!ge_state[0xe7]) zb[idx]=(unsigned short)z;
        unsigned rgb=ge_state[0x21]?blend_mesh(col,old):col;
        unsigned keep=ge_state[0xe8];
        t->fb[idx]=(stencil<<24)|(old&keep)|(rgb&~keep&0xffffff);
    }
}
static int draw_mesh(unsigned *addr,unsigned *index,unsigned arg) {
    unsigned type=ge_state[0x12],prim=arg>>16,count=arg&65535;
    if((type&0x800000) || (type&0x1c0000) || prim<3 || prim>5 ||
       ge_state[0x9c]>0x88000 || ge_state[0x9d]!=512 || ge_state[0xd2]!=3) return 0;
    Layout l=layout(type);
    if(!l.pos || (l.fmt && l.fmt<4)) return 0;
    unsigned isize=component_bytes((type>>11)&3);
    if(isize && !psp_mem_ptr(*index,count*isize)) return 0;
    Texture t={0};
    t.fb=psp_mem_ptr(PSP_VRAM_BASE+ge_state[0x9c],512*272*4);
    if(ge_state[0x1e] && !prepare_texture(&t)) return 0;
    if(!rasterize) {
        if(isize) *index+=count*isize;
        else *addr+=count*l.size;
        return 1;
    }
#ifdef __SWITCH__
    hd_material(&t,1);
#endif
    Projected a={0},b={0};
    for(unsigned i=0;i<count;i++) {
        unsigned ix=isize==1?psp_read8(*index):isize==2?psp_read16(*index):isize==4?psp_read32(*index):i;
        *index+=isize;
        if(ix>65535 || !psp_mem_ptr(*addr+ix*l.size,l.size)) return 0;
        Projected c=project_vertex(*addr+ix*l.size,l);
        if(i>=2 && (prim!=3 || i%3==2)) {
            if(prim==4 && (i&1)) draw_triangle(&t,b,a,c);
            else draw_triangle(&t,a,b,c);
        }
        if(prim!=5 || i==0) a=b;
        if(prim==5 && i==1) a=b;
        b=c;
    }
    if(!isize) *addr+=count*l.size;
    return 1;
}
