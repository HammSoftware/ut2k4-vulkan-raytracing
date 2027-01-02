#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 color;
layout(location=3) in vec4 light;
#ifdef COVER_INSTANCE
layout(constant_id=0) const bool rigid=false;
layout(location=4) in mat4 instanceCurrent;
// Terrain reads per-instance alpha from X. Rigid meshes use the original
// packed vertex normal, colour, UVs and alpha cutoff.
layout(location=8) in vec4 instanceSurface;
layout(location=10) in mat4 instancePrevious;
layout(location=14) in ivec4 motionOffset;
#else
layout(location=4) in ivec4 motionOffset;
layout(location=5) in vec4 extraA;
layout(location=6) in vec4 extraB;
layout(location=7) in vec3 reflection;
layout(location=8) in vec4 normal;
#endif
layout(location=8) out vec4 worldNormal;
layout(location=4) out vec4 lightUV;
layout(location=5) out vec4 layerA;
layout(location=6) out vec4 layerB;
layout(location=7) out vec3 envDirection;
layout(location=9) flat out vec4 fogData;
layout(location=9) in uvec3 drawStyle;
layout(location=10) flat out uvec3 style;
layout(push_constant) uniform MatrixPair { mat4 cur; mat4 prev; };
layout(location=0) out vec2 texcoord;
layout(location=1) out vec4 tint;
layout(location=2) out vec4 now;
layout(location=3) out vec4 last;
void main(){
#ifdef COVER_INSTANCE
    now=instanceCurrent*vec4(position,1);
    vec3 prior=rigid ? position+vec3(motionOffset.xyz)*(float(motionOffset.w)/1024.0) : position;
    last=instancePrevious*vec4(prior,1);
#else
    now=cur*vec4(position,1);
    vec3 prior=position+vec3(motionOffset.xyz)*(float(motionOffset.w)/1024.0);
    last=prev*vec4(prior,1);
#endif
    fogData=vec4(prev[0].z,prev[1].z,prev[2].z,prev[3].z);
    gl_Position=now;
    texcoord=uv;
    tint=color;
#ifdef COVER_INSTANCE
    worldNormal=rigid ? instanceSurface : vec4(0,0,0,1);
    lightUV=rigid ? light : vec4(light.xyz,instanceSurface.x);
    style=drawStyle;
    layerA=vec4(0);layerB=vec4(0);envDirection=vec3(0);
#else
    worldNormal=normal;
    lightUV=light;
    style=drawStyle;
    if((style.x>>7)!=0u){layerA=extraA;layerB=extraB;envDirection=reflection;}
    else {layerA=vec4(0);layerB=vec4(0);envDirection=vec3(0);}
#endif
}
