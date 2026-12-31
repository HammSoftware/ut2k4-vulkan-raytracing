// SPDX-License-Identifier: MPL-2.0
#include "ammo.glsl"
// An actor provides a small neutral overhead spotlight. Coloured light
// requires a matching luminous material patch supplied by the mesh.
// No screen-space halo, no scene-colour test, no additive wash on the box.
bool ammoBox(float kind){return kind==150.||(kind>=101.&&kind<=106.);}
vec3 ammoLight(uint index,vec3 point,vec3 albedo){
    vec4 l=pickupSources[index];
    // The radius also encodes the pickup kind. Measure the overhead
    // cone in world units so Bio and ordinary crates get the same spot.
    vec3 delta=point-l.xyz;
    float z=dot(delta,pickupUp.xyz);
    float r2=max(0.,dot(delta,delta)-z*z);
    float width=clamp(34.-.36*z,17.,45.);
    float cone=(1.-smoothstep(0.,width*width,r2))*(1.-smoothstep(27.,48.,abs(z)));
    // Soft fill reaches the darker sides of the case. Keep true blacks
    // and leave the separate coloured panel illumination unchanged.
    vec3 spot=vec3(1.,.945,.84)*(.125*cone*dot(pickupUp.xyz,pickupUp.xyz))*clamp(2.6*albedo,0.,1.);
    vec3 light=vec3(0.);
    vec4 patchCenter=ammoFaces[2u*index];
    uint id=uint(patchCenter.w);
    if(id!=0u){
        vec4 axis=ammoFaces[2u*index+1u];
        vec3 direction=point-patchCenter.xyz;
        float along=dot(direction,axis.xyz);
        if(id==ammoShock){
            // The one vertical window projects outward. Measure from
            // the nearest part of the strip, including its lower edge
            // beside the floor. Keep the recessed frame and rear dark.
            direction-=pickupUp.xyz*clamp(dot(direction,pickupUp.xyz),-axis.w,axis.w);
            float d=length(direction);
            float facing=smoothstep(0.,.8,along/max(.01,d));
            float decay=max(0.,1.-d/(.70*l.w));
            light+=ammoTint(id)*(1.12*decay*decay*facing*smoothstep(1.5,5.,along));
        }else{
            // Link and Flak have opposed banks of indicator windows.
            if(axis.w>0.){
                direction-=axis.xyz*(sign(along)*axis.w);
                along=abs(along)-axis.w;
            }
            float d=length(direction);
            float extent=id==ammoRocket?22.:id==ammoBio?10.:14.;
            // The fluid radiates in all directions. Planar panels radiate
            // outwards only. The housing itself receives no proxy light.
            float facing=id==ammoBio?1.:smoothstep(0.,.55,along/max(.01,d));
            float outsideCase=smoothstep(extent,extent+7.,d);
            float decay=max(0.,1.-d/l.w);
            float energy=(id==ammoBio?.135:.23)*decay*decay*facing*outsideCase;
            light+=ammoTint(id)*energy;
        }
    }
    return spot+light*ammoGain*clamp(albedo*2.,0.,1.);
}
// Positions are in eye space in UE units, including negative z for an
// off-camera emitter submitted by MirrorPoses. A bound only rejects work.
// Each surviving sprite contributes at its own position and intensity.
#ifdef RAY_SET
// Screen depth cannot test off-camera points. Exclude the sprites
// themselves (mask 4), and stop just before the individual light.
bool sparkVisible(vec3 point,vec3 delta,float distanceToLight){
    if(distanceToLight<=.5)return true;
    vec3 origin=rayBasis[3].xyz+mat3(rayBasis)*vec3(point.xy/healthProjection.xy,point.z);
    vec3 dir=mat3(rayBasis)*vec3(delta.xy/healthProjection.xy,delta.z)/distanceToLight;
    rayQueryEXT shadow;
    rayQueryInitializeEXT(shadow,topLevelAS,
        gl_RayFlagsOpaqueEXT|gl_RayFlagsTerminateOnFirstHitEXT,3u,
        origin,.2,dir,distanceToLight-.1);
    while(rayQueryProceedEXT(shadow)){}
    return rayQueryGetIntersectionTypeEXT(shadow,true)==gl_RayQueryCommittedIntersectionNoneEXT;
}

// A tiny billboard may be edge-on to a reflected ray or fall between
// pixels. Integrate the actual point sources against a narrow metal
// lobe. Reject whole orbits outside its cone before testing any sprites.
// All projected centres on one pixel use the same reflection ray and
// the same first solid hit. The primary ray already has this distance.
// At an indirect weapon hit (negative reach), trace at most one more
// ray and only if a sprite actually intersects the lobe.
vec3 fireflyGlints(vec3 point,vec3 worldDirection,float reach){
    vec4 clip=currentVP*vec4(worldDirection,0.);
    vec3 dir=normalize(vec3(clip.xy*healthProjection.xy,clip.w));
    float glint=0.;
    for(uint i=0u;i<64u;i++){
        vec4 bound=fireflyBounds[i];
        if(bound.w==0.)break;
        vec3 offset=bound.xyz-point;
        float radius=bound.w-128.;
        float along=dot(offset,dir);
        if(along+radius<=0.||(reach>=0.&&along-radius>reach))continue;
        vec3 miss=offset-max(0.,along)*dir;
        float cutoff=radius+4.+.056*(along+radius);
        if(dot(miss,miss)>cutoff*cutoff)continue;
        for(uint k=0u;k<15u;k++){
            vec4 spark=fireflySources[i*15u+k];
            if(spark.w==0.)break;
            vec3 delta=spark.xyz-point;
            float t=dot(delta,dir);
            if(t<=0.)continue;
            vec3 edge=delta-t*dir;
            float d2=dot(edge,edge);
            float size2=1.96+.000441*t*t;
            if(d2>=7.*size2)continue;
            if(reach<0.){
                vec3 origin=rayBasis[3].xyz+mat3(rayBasis)*vec3(point.xy/healthProjection.xy,point.z);
                rayQueryEXT ray;
                reach=131072.;
                rayQueryInitializeEXT(ray,topLevelAS,gl_RayFlagsOpaqueEXT,3u,
                    origin,.2,worldDirection,reach);
                while(rayQueryProceedEXT(ray)){}
                if(rayQueryGetIntersectionTypeEXT(ray,true)!=gl_RayQueryCommittedIntersectionNoneEXT)
                    reach=rayQueryGetIntersectionTEXT(ray,true);
            }
            if(t>reach)continue;
            glint+=15.*spark.w*exp2(-d2/size2)/(1.+.00001*t*t);
        }
    }
    return vec3(1.,.72,.23)*(1.-exp2(-.8*glint));
}
#endif

vec3 fireflyLight(vec3 point,uvec2 groups,bool reflected){
    float energy=0.;
    while((groups.x|groups.y)!=0u){
        if(energy>=1.)break;
        uint word=groups.x!=0u?0u:1u;
        uint i=word*32u+uint(findLSB(groups[word]));
        groups[word]&=groups[word]-1u;
        vec4 bound=fireflyBounds[i];
        if(bound.w==0.)break;
        vec3 offset=bound.xyz-point;
        if(dot(offset,offset)>=bound.w*bound.w)continue;
        for(uint k=0u;k<15u;k++){
            vec4 spark=fireflySources[i*15u+k];
            if(spark.w==0.)break;
            vec3 delta=spark.xyz-point;
            float d2=dot(delta,delta);
            if(d2>=128.*128.)continue;
            float distanceToLight=sqrt(d2);
            float spill=1.-distanceToLight/128.;
            float value=spark.w*spill*spill;
#ifdef RAY_SET
            if(reflected&&!sparkVisible(point,delta,distanceToLight))continue;
#endif
#ifndef RAY_SURFACE
            if(!reflected&&spark.z>0.){
                vec2 uv=.5+.5*spark.xy/(spark.z*healthProjection.xy);
                vec2 edge=abs(2.*uv-1.);
                if(max(edge.x,edge.y)<1.){
                    ivec2 size=textureSize(depth,0);
                    ivec2 q=ivec2(clamp(uv*vec2(size),vec2(0.),vec2(size-1)));
                    float z=-healthProjection.w/max(1.e-7,healthProjection.z-texelFetch(depth,q,0).r);
                    value*=1.-smoothstep(3.,16.,spark.z-z)*(1.-smoothstep(.95,1.,max(edge.x,edge.y)));
                }
            }
#endif
            energy+=value;
        }
    }
    // Preserve the reduced 15% strength and the former 0.72 peak even
    // when several orbits occupy the same surface.
    return vec3(1.,.55,.09)*(.15*.72*min(1.,energy));
}
