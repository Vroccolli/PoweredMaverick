#version 450
// Stage Select uses affine, wrapping sprites with pre-expanded RGBA colors.
layout(std430,binding=0) readonly buffer Textures { uint data[]; };
layout(location=0) noperspective in vec4 tint;
layout(location=1) noperspective in vec3 uvq;
layout(location=2) flat in uvec4 info;
layout(location=0) out vec4 color;
void main() {
    color=tint;
    if(info.x!=0u) {
        ivec2 size=ivec2(info.zw);
        ivec2 p=ivec2(floor(uvq.xy*vec2(size))) & (size-1);
        color*=unpackUnorm4x8(data[info.x+uint(p.y)*info.z+uint(p.x)]);
    }
}
