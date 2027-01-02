// SPDX-License-Identifier: MPL-2.0
struct Vertex { vec3 pos; uint rgba; };
layout(std430,set=RAY_SET,binding=3) readonly buffer Surface { Vertex vertices[]; };
layout(set=RAY_SET,binding=4) uniform accelerationStructureEXT topLevelAS;
struct Panel { vec4 plane; vec4 lo; vec4 hi; };
struct Light { vec4 sphere; vec4 radiance; vec4 cone; };
layout(std430,set=RAY_SET,binding=5) readonly buffer PanelMaterials {
    mat4 currentVP,priorVP,rayBasis;
    uint panelCount,uvCount,texelCount,lightCount;
    uint liveFirst,liveCoords,skinCount,effectFirst;
    uint bounceLimit,rayFlags;
    vec2 previousJitter;
    Panel panels[16]; // Match panelCapacity in query.inl.
    ivec4 lightOrigin;
    uint flameLights[68];
    vec4 healthProjection;
    vec4 healthSources[7];
    uint fireflyTiles[512];
    vec4 fireflyBounds[64];
    vec4 fireflySources[960];
    uint pickupTiles[1024];
    vec4 pickupSources[128];
    uint lampTiles[512];
    vec4 lampSources[128];
    vec4 ammoFaces[256];
    vec4 pickupUp;
    uvec4 pickupBins[192];
    uint mirrorTiles[576],beamTiles[576],beamIndex[32];
    mat4 skyRotation;
    Light lights[2112];
    uint lightBins[67584]; // 1024 cells, at most 66 words per cell
    uint skyCube[98304]; // Six 128x128 faces, +X -X +Y -Y +Z -Z.
    uint data[];
};
#include "../Lighting/fireflies.glsl"
// UE2 BSP surfaces repeat at integer UVs. Coordinates come from the hit
// triangle, so the far side of the room does not have to be rasterized.
vec4 texel(uint start,ivec2 size,ivec2 p){
    return unpackUnorm4x8(data[4u*uvCount+start+uint(p.y*size.x+p.x)]);
}
vec2 uvAt(uint i){
    return uintBitsToFloat(uvec2(data[i],data[i+1u]));
}
// Estimate the illumination on off-camera BSP surfaces from map lights.
// Reserve a directional slot. Crossing a lamp's radius must never toggle
// sunlight. Keep a third local slot to blend across two equally bright
// pools of light, and taper weak sources near the visibility cutoff.
// cf_Grid's bright centres are at texels 126 and 129. The BSP origin
// is 8 UU outside the shaft with +4 U and -4 V texels per world unit.
vec3 toLaser(vec3 delta,vec3 grid){
    vec2 local=clamp(-delta.xy,-grid.xy,grid.xy);
    vec2 first=vec2(23.5,23.75)-grid.xy;
    vec2 line=round((local-first)/grid.z)*grid.z+first;
    line=clamp(line,first,first+2.*grid.xy-grid.z);
    // At the walls sample the beam entering that wall, slightly along
    // its length. Sampling the intersection itself is tangent to the
    // surface and gives zero irradiance at every visible beam endpoint.
    const float inset=10.;
    vec2 edge=grid.xy-abs(local);
    vec2 d=abs(local-line);
    bool alongY=min(edge.x,edge.y)<inset?edge.y<edge.x:d.x<d.y;
    local=clamp(local,inset-grid.xy,grid.xy-inset);
    if(alongY)local.x=line.x;
    else local.y=line.y;
    return delta+vec3(local,0.);
}
vec3 lighting(vec3 point,vec3 n,bool blendSuns,uint finish,vec3 viewDir,out vec3 highlight){
    highlight=vec3(0.);
    vec4 rank=vec4(0.),power=vec4(0.);
    uvec4 source=uvec4(0u);
    vec2 otherSun=vec2(0.);
    uint otherIndex=0u;
    float cutoff=0.;
    // Intersect the three conservative axis ranges before fetching any
    // lamp data. Keep increasing light order for ties and sun selection.
    ivec3 tile=clamp(ivec3(floor(point/128.))-lightOrigin.xyz,ivec3(0),ivec3(319));
    uint words=(lightCount+31u)>>5u;
    uvec3 row=(uvec3(tile)+uvec3(0,320,640))*words;
    for(uint word=0u;word<words;++word){
      uint mask=lightBins[row.x+word]&lightBins[row.y+word]&lightBins[row.z+word];
      while(mask!=0u){
        uint j=word*32u+uint(findLSB(mask));
        mask&=mask-1u;
        vec4 lamp=lights[j].sphere;
        vec3 delta=lamp.w==0.?lamp.xyz:lamp.xyz-point;
        vec4 cone=lights[j].cone;
        if(cone.w==-3.)delta=toLaser(delta,cone.xyz);
        float side=dot(n,delta),d2=dot(delta,delta);
        // A cylinder's radial falloff is independent of its height.
        // Keep the 3D delta for incidence and for the visibility segment.
        bool cylinder=cone.w==-2.;
        float radial2=cylinder?dot(delta.xy,delta.xy):d2;
        if((lamp.w>0.&&radial2>=lamp.w*lamp.w)||d2<.1)continue;
        float invDist=inversesqrt(d2);
        float incidence=cone.w==-1.?1.:side*invDist;
        // A broad source softens the transition across the sides of
        // rotating weapons. Preserve the map's own spotlight falloff.
        if(cone.w>2.){
            cone.w-=2.;
            incidence=incidence*.68+.32;
        }
        if(incidence<=0.)continue;
        float falloff=lamp.w==0.?1.:1.-sqrt(radial2)/lamp.w;
        // Distant emitters above the roof should not evict a lamp next
        // to the receiver merely because it lies on the cylinder axis.
        if(cylinder)falloff*=max(0.,1.-abs(delta.z)/lamp.w);
        // Evaluate the cone before ranking so a nearby spotlight facing
        // away cannot displace an actual source illuminating the receiver.
        if(cone.w>0.){
            float angle=-dot(delta,cone.xyz)*invDist;
            if(angle<=cone.w)continue;
            falloff*=clamp((angle-cone.w)/max(.001,1.-cone.w),0.,1.);
        }
        float gain=lights[j].radiance.w*falloff*falloff*incidence;
        // Separate the 64 UU beam contacts on the shaft walls. Keep
        // a softer halo between them and the full wash under the pad.
        if(cone.w==-3.)gain*=1.-.65*(1.-abs(n.z))*smoothstep(12.*12.,27.*27.,d2);
        vec3 rgb=lights[j].radiance.rgb;
        float score=gain*max(rgb.r,max(rgb.g,rgb.b));
        if(lamp.w==0.){
            if(score>rank.z){
                if(blendSuns){otherSun=vec2(rank.z,power.z);otherIndex=source.z;}
                rank.z=score;power.z=gain;source.z=j;
            }else if(blendSuns&&score>otherSun.x){
                otherSun=vec2(score,gain);otherIndex=j;
            }
        }else if(score>rank.x){
            cutoff=rank.w;
            rank.xyw=vec3(score,rank.xy);
            power.xyw=vec3(gain,power.xy);source.xyw=uvec3(j,source.xy);
        }else if(score>rank.y){
            cutoff=rank.w;
            rank.yw=vec2(score,rank.y);
            power.yw=vec2(gain,power.y);source.yw=uvec2(j,source.y);
        }else if(score>rank.w){
            cutoff=rank.w;
            rank.w=score;power.w=gain;source.w=j;
        }else cutoff=max(cutoff,score);
      }
    }
    if(blendSuns){
        // Face3's sand slopes face four different directional lights. The
        // brightest two can trade places across one triangle, with one
        // blocked by the tower and the other unobstructed. Crossfade their
        // contributions, reserving the last slot to stay within four rays.
        float weight=.5*smoothstep(.15,1.,otherSun.x/max(rank.z,.0005));
        cutoff=max(cutoff,rank.w);
        rank.w=otherSun.x;
        source.w=otherIndex;
        power.w=otherSun.y*weight;
        power.z*=1.-weight;
    }
    vec3 result=vec3(.31,.345,.405)+max(n.z,0.)*.08;
    for(int j=0;j<4;++j){
        if(rank[j]<=.0005)continue;
        if(j!=2&&!(blendSuns&&j==3)){
            power[j]*=smoothstep(cutoff,cutoff+max(.005,.24*cutoff),rank[j]);
            if(j==3)power[j]*=smoothstep(.38,.93,rank.w/max(rank.y,.0005));
        }
        if(power[j]<=.0001)continue;
        uint index=source[j];
        Light lamp=lights[index];
        vec3 start=point+n*.12;
        vec3 delta=lamp.sphere.w==0.?lamp.sphere.xyz*65536.:lamp.sphere.xyz-start;
        if(lamp.cone.w==-3.)delta=toLaser(delta,lamp.cone.xyz);
        float dist=length(delta);
        if(dist<.25)continue;
        // A torch's point light can sit directly against its metal cup.
        // Stop at the flame envelope so the cup cannot shadow half the
        // bridge. Keep the pole and every blocker outside it in the ray.
        bool flame=(flameLights[index>>5u]&(1u<<(index&31u)))!=0u;
        // TranslocatorCENTER's rotating housing extends 28.52 UU from
        // the pickup pivot at DrawScale .2. End just outside the shell,
        // preserving shadows from the stand and nearby geometry.
        float endBias=lamp.cone.w==-4.?min(30.,dist-.02):flame?min(32.,dist*.5):.1;
        uint flags=gl_RayFlagsOpaqueEXT|(flame?0u:gl_RayFlagsTerminateOnFirstHitEXT);
        rayQueryEXT shadow;
        rayQueryInitializeEXT(shadow,topLevelAS,flags,3u,start,.01,delta/dist,dist-endBias);
        while(rayQueryProceedEXT(shadow)) { }
        if(rayQueryGetIntersectionTypeEXT(shadow,true)!=gl_RayQueryCommittedIntersectionNoneEXT){
            if(!flame)continue;
            // Fade only at the rim of the flame envelope. Use the hit
            // nearest the receiver so another wall still blocks the light.
            float gap=dist-rayQueryGetIntersectionTEXT(shadow,true);
            power[j]*=1.-smoothstep(endBias,2.*endBias,gap);
        }
        vec3 tint=lamp.radiance.rgb;
        if(lamp.cone.w>2.&&delta.z>112.){
            // Project a cool, soft-edged annulus around the warm centre.
            // It follows the same occlusion ray as the rest of the beam.
            float radius=length(delta.xy);
            float ring=1.-smoothstep(.6,3.8,abs(radius-43.));
            tint=mix(tint,vec3(.16,1.22,2.1),ring);
        }
        result+=tint*power[j]*(lamp.sphere.w==0.?3.7:3.85);
        // Reuse visibility, incidence and cone attenuation. Curves are
        // intentionally broad enough to remain stable on one-pixel trim.
        // The rough wood lobe is low and wide. The glaze is much tighter.
        if(finish!=0u){
            vec3 h=viewDir+delta/dist;
            float alignment=clamp(dot(n,h)*inversesqrt(max(1.e-6,dot(h,h))),0.,1.);
            vec2 lobe=finish==1u?vec2(16.,.13):finish==2u?vec2(80.,.42):
                      finish==3u?vec2(44.,.58):vec2(128.,.45);
            float grazing=1.-clamp(dot(n,viewDir),0.,1.);
            highlight+=tint*power[j]*pow(alignment,lobe.x)*lobe.y*(1.+2.*grazing*grazing);
        }
    }
    return min(result,vec3(1.6));
}
vec3 lighting(vec3 point,vec3 n,bool blendSuns){
    vec3 unused;
    return lighting(point,n,blendSuns,0u,vec3(0.),unused);
}
vec4 textureAt(uint j,uint start,ivec2 size,vec3 w){
    vec2 uv=w.x*uvAt(j)+w.y*uvAt(j+4u)+w.z*uvAt(j+8u);
    if(any(isnan(uv))||any(isinf(uv)))return vec4(0.);
    vec2 st=fract(uv)*vec2(size)-.5;
    ivec2 cell=ivec2(floor(st));
    // fract confines the four taps to [-1,size]. Wrap each axis once
    // with comparisons, including on single-texel and NPOT surfaces.
    ivec2 lo=mix(cell,size-1,lessThan(cell,ivec2(0)));
    ivec2 hi=mix(cell+1,ivec2(0),greaterThanEqual(cell+1,size));
    vec2 f=fract(st);
    return mix(mix(texel(start,size,lo),texel(start,size,ivec2(hi.x,lo.y)),f.x),
               mix(texel(start,size,ivec2(lo.x,hi.y)),texel(start,size,hi),f.x),f.y);
}
// Slots 8 and 9 are the Bio-Rifle glass and metal respectively.
const float weaponReflection[10]=float[10](1.,.25,.25*.67,.5*.2,.5*.67,.25*.67,.5,.25,.125,.125);
vec3 reflectedMaterial(uint i,vec3 w,vec3 dir,out bool glossy,out uint weaponProfile){
    weaponProfile=0u;
    glossy=false;
    Vertex a=vertices[i],b=vertices[i+1u],c=vertices[i+2u];
    vec3 rgb=w.x*unpackUnorm4x8(a.rgba).rgb+w.y*unpackUnorm4x8(b.rgba).rgb+
             w.z*unpackUnorm4x8(c.rgba).rgb;
    bool dynamicHit=i>=liveFirst;
    uint j=i*4u;
    if(dynamicHit){
        if(i-liveFirst+2u>=liveCoords)return rgb;
        j=4u*uvCount+texelCount+skinCount+(i-liveFirst)*4u;
    }else if(i+2u>=uvCount)return rgb;
    uint flags=data[j+2u],shape=data[j+3u];
    // A matched USX triangle uses its normal level position for ray hits.
    // Its last two UV pairs carry three packed colours in unused words.
    if(!dynamicHit&&(shape&0x20000000u)!=0u){
        shape&=~0x20000000u;
        dynamicHit=true;
        rgb=w.x*unpackUnorm4x8(data[j+6u]).rgb+w.y*unpackUnorm4x8(data[j+7u]).rgb+
            w.z*unpackUnorm4x8(data[j+10u]).rgb;
    }
    // Moving doors have live positions but retain their map UVs and
    // materials. The high bit is unused by valid (<=1024) tile heights.
    if(dynamicHit&&(shape&0x80000000u)!=0u){
        shape&=0x7fffffffu;
        dynamicHit=false;
    }
    uint start=flags&0xffffffu;
    glossy=dynamicHit&&(flags&0x40000000u)!=0u;
    if(glossy)weaponProfile=((flags>>24)&7u)|((shape>>27)&8u);
    uint ammoId=dynamicHit?(shape>>12u)&15u:0u;
    if(dynamicHit)shape&=0xbfff07ffu;
    uint available=dynamicHit?skinCount:texelCount;
    ivec2 size=ivec2(shape&65535u,shape>>16);
    if(all(greaterThan(size,ivec2(0)))&&all(lessThanEqual(size,ivec2(1024)))&&
       start<=available&&uint(size.x*size.y)<=available-start){
        if(dynamicHit)start+=texelCount;
        vec3 diffuse=textureAt(j,start,size,w).rgb;
        if(ammoId!=0u){
            vec2 uv=w.x*uvAt(j)+w.y*uvAt(j+4u)+w.z*uvAt(j+8u);
            vec3 lit=diffuse*rgb*((flags&0x80000000u)!=0u?2.:1.);
            if((rayFlags&2u)!=0u&&(flags&0x10000000u)!=0u){
                vec3 n=normalize(cross(b.pos-a.pos,c.pos-a.pos));
                lit=diffuse*lighting(w.x*a.pos+w.y*b.pos+w.z*c.pos,dot(n,dir)>0.?-n:n,false);
            }
            return ammoSurface(ammoId,uv,diffuse,lit);
        }
        // Posed vertices already contain UE2's light contribution and tint.
        if(dynamicHit&&((rayFlags&2u)==0u||(flags&0x10000000u)==0u))return diffuse*rgb*((flags&0x80000000u)!=0u?2.:1.);
        rgb=diffuse;
    }else if(dynamicHit&&shape==0u&&(flags&0x08000000u)!=0u){
        vec3 albedo=unpackUnorm4x8(start).rgb;
        if((rayFlags&2u)==0u||(flags&0x10000000u)==0u)
            return albedo*rgb*((flags&0x80000000u)!=0u?2.:1.);
        rgb=albedo;
    }
    if(dynamicHit){
        if((rayFlags&2u)==0u||(flags&0x10000000u)==0u)return rgb;
    }else if((shape==0u&&(flags&0x10000000u)==0u)||(flags&0x80000000u)!=0u)return rgb;
    vec3 n=normalize(cross(b.pos-a.pos,c.pos-a.pos));
    if(dot(n,dir)>0.)n=-n;
    return rgb*lighting(w.x*a.pos+w.y*b.pos+w.z*c.pos,n,false);
}
// Static and live triangles can overlap (e.g. unlit BSP submitted by UE2).
// Prefer the textured static hit on ties, preserving nearer dynamic objects.
bool nearest(vec3 origin,vec3 dir,uint mask,inout float reach,inout uint i,inout vec3 weights,bool skipOwner){
    rayQueryEXT query;
    // Only the primary sight ray needs candidate filtering. Reflections
    // and shadows must still contain the owner, even in the sight itself.
    uint flags=skipOwner?gl_RayFlagsNoOpaqueEXT:gl_RayFlagsOpaqueEXT;
    rayQueryInitializeEXT(query,topLevelAS,flags,mask,origin,.005,dir,reach);
    while(rayQueryProceedEXT(query)){
        if(skipOwner&&rayQueryGetIntersectionTypeEXT(query,false)==gl_RayQueryCandidateIntersectionTriangleEXT){
            uint tri=3u*(rayQueryGetIntersectionInstanceCustomIndexEXT(query,false)+
                         uint(rayQueryGetIntersectionPrimitiveIndexEXT(query,false)));
            uint slot=mask==4u?liveCoords+tri-effectFirst:tri-liveFirst;
            uint j=4u*(uvCount+slot)+texelCount+skinCount;
            if((mask!=4u&&slot>=liveCoords)||(data[j+3u]&0x800u)==0u)
                rayQueryConfirmIntersectionEXT(query);
        }
    }
    if(rayQueryGetIntersectionTypeEXT(query,true)!=gl_RayQueryCommittedIntersectionTriangleEXT)
        return false;
    i=3u*(rayQueryGetIntersectionInstanceCustomIndexEXT(query,true)+
          uint(rayQueryGetIntersectionPrimitiveIndexEXT(query,true)));
    vec2 b=rayQueryGetIntersectionBarycentricsEXT(query,true);
    weights=vec3(1.-b.x-b.y,b);
    reach=rayQueryGetIntersectionTEXT(query,true);
    return true;
}
// Combine a bounded number of translucent hits with the nearest opaque
// surface. Mask 4 is excluded from GI, shadow and solid reflection tests.
vec3 particleLayers(vec3 origin,vec3 dir,float stop,out vec3 transmission,bool skipOwner){
    vec3 sum=vec3(0.),through=vec3(1.);
    for(int layer=0;layer<6&&stop>.005;++layer){
        uint i; vec3 w;
        float reach=stop;
        if(!nearest(origin,dir,4u,reach,i,w,skipOwner))break;
        uint j=4u*(uvCount+liveCoords+i-effectFirst)+texelCount+skinCount;
        uint flags=data[j+2u],shape=data[j+3u]&~0x800u;
        uint start=flags&0xffffffu,blend=(flags>>24)&15u;
        ivec2 size=ivec2(shape&65535u,shape>>16);
        vec4 c=unpackUnorm4x8(vertices[i].rgba)*w.x+
               unpackUnorm4x8(vertices[i+1u].rgba)*w.y+
               unpackUnorm4x8(vertices[i+2u].rgba)*w.z;
        if(shape!=0u&&all(greaterThan(size,ivec2(0)))&&all(lessThanEqual(size,ivec2(512)))&&
           start<=skinCount&&uint(size.x*size.y)<=skinCount-start)
            c*=textureAt(j,start+texelCount,size,w);
        if((flags&0x80000000u)!=0u)c.rgb*=2.;
        uint shell=(flags>>28)&3u;
        if(shell!=0u&&blend==6u&&shape==0u){
            // Reconstruct edge glints on pickup glass from the hit normal.
            // A missing cube otherwise draws white over the entire core.
            vec3 e=vertices[i+1u].pos-vertices[i].pos;
            vec3 f=vertices[i+2u].pos-vertices[i].pos;
            float edge=1.-abs(dot(normalize(cross(e,f)),dir));
            vec3 tint=shell==1u?vec3(.11,.47,1.):shell==2u?vec3(.65,.23,1.):vec3(1.,.72,.16);
            c=vec4(tint,.08+.29*edge*edge);
        }else if(shell==1u&&blend==3u){
            c.rgb=vec3(.12,.48,1.)*(.46+.40*min(1.,max(c.r,max(c.g,c.b))));
        }else if(shell==2u&&blend==2u){
            c.rgb=c.rgb*vec3(.76,.64,.98)+vec3(.16,.035,.28);
        }
        if(blend==1u)through*=2.*c.rgb;
        else if(blend==5u)through*=1.-c.rgb;
        else{
            if(blend==2u||blend==6u)c.rgb*=c.a;
            sum+=through*c.rgb;
            if(blend==4u)through*=1.-clamp(c.rgb,0.,1.);
            else if(blend==2u||blend==3u||blend==8u)through*=1.-c.a;
        }
        stop-=reach;
        origin+=dir*reach;
    }
    transmission=through;
    return sum;
}

vec3 ripple(vec3 n,vec3 point){
    float t=pickupUp.w;
    vec2 slope=sin(point.xy*.036+point.yx*.024+vec2(.73,-.91)*t)
              +.32*sin(point.xy*.095+vec2(-1.16,.87)*t);
    return normalize(n+vec3(slope*.006,0.));
}
vec3 reflectedPickups(vec3 eye,vec3 albedo){
    ivec3 cell=ivec3(clamp(eye/128.+32.,vec3(0.),vec3(63.)));
    uvec4 mask=pickupBins[cell.x]&pickupBins[64+cell.y]&pickupBins[128+cell.z];
    vec3 sum=vec3(0.);
    for(int k=0;k<4;++k)while(mask[k]!=0u){
        uint index=uint(k*32+findLSB(mask[k]));
        vec4 l=pickupSources[index];
        mask[k]&=mask[k]-1u;
        vec3 delta=(l.xyz-eye)/l.w;
        float d2=dot(delta,delta);
        if(d2>=1.)continue;
        float d=sqrt(d2),dist=d*l.w;
        // Leave room for the pedestal and the luminous object's own shell.
        if(dist>22.&&!sparkVisible(eye,delta*((dist-20.)/d),dist-20.))continue;
        float spill=(1.-d)*(1.-d);
        if(ammoBox(l.w))sum+=ammoLight(index,eye,albedo);
        else if(l.w==90.)sum+=vec3(1.,.33,.1)*(.21*spill);
        else if(l.w==190.)sum+=vec3(.71,.09,1.)*(.82*spill);
        else if(l.w==120.)sum+=vec3(.17,1.,.055)*(.27*spill);
        else if(l.w==160.||l.w==196.||l.w==100.||l.w==99.)
            sum+=vec3(1.,.68,.14)*((l.w==99.?.018:l.w==100.?.09:.41)*spill);
        else sum+=vec3(.11,.52,1.)*(.40*spill);
    }
    return min(sum,vec3(.85));
}
// Matched opaque poses store previous minus current world positions in
// the duplicate per-triangle material fields of corners one and two.
#ifdef MIRROR_MOTION
vec3 unpackTravel(uint packed){
    return vec3(bitfieldExtract(int(packed),0,10),bitfieldExtract(int(packed),10,10),
                bitfieldExtract(int(packed),20,10))*.125;
}
vec3 previousHit(uint i,vec3 w){
    if((rayFlags&64u)==0u||i<liveFirst||i-liveFirst+2u>=liveCoords)return vec3(0.);
    uint j=4u*(uvCount+i-liveFirst)+texelCount+skinCount;
    if(data[j+11u]!=0x4d565254u)return vec3(0.);
    return w.x*unpackTravel(data[j+6u])+w.y*unpackTravel(data[j+7u])+w.z*unpackTravel(data[j+10u]);
}
#endif

vec3 skyRadiance(vec3 dir){
    if((rayFlags&32u)==0u)return vec3(.09,.12,.17);
    dir=mat3(skyRotation)*dir;
    vec3 strength=abs(dir);
    uint axis=strength.x>=max(strength.y,strength.z)?0u:strength.y>=strength.z?1u:2u;
    vec2 uv=axis==0u?dir.yz:axis==1u?dir.zx:dir.xy;
    vec2 st=clamp(uv*(64./max(strength[axis],1.e-6))+63.5,vec2(0.),vec2(127.));
    uvec2 lo=uvec2(st),hi=min(lo+1u,uvec2(127u));
    uint offset=(2u*axis+(dir[axis]<0.?1u:0u))*16384u;
    vec2 w=fract(st);
    vec4 a=mix(unpackUnorm4x8(skyCube[offset+128u*lo.y+lo.x]),
               unpackUnorm4x8(skyCube[offset+128u*lo.y+hi.x]),w.x);
    vec4 b=mix(unpackUnorm4x8(skyCube[offset+128u*hi.y+lo.x]),
               unpackUnorm4x8(skyCube[offset+128u*hi.y+hi.x]),w.x);
    vec4 color=mix(a,b,w.y);
    return color.rgb+vec3(.09,.12,.17)*(1.-color.a);
}
// Iterative specular path. Test the finite glass and water planes as well
// as opaque triangles, since a translucent sheet may have no depth draw.
vec3 traceSpecular(vec3 origin,vec3 dir,out float distanceHit,out bool hit,bool sight,out vec3 travel){
    vec3 result=vec3(0.),weight=vec3(1.);
    travel=vec3(0.);
    hit=false;distanceHit=0.;
    for(uint bounce=0u;bounce<min(4u,bounceLimit);++bounce){
        float reach=131072.;
        uint i=0u;
        vec3 w=vec3(0);
        bool skipOwner=sight&&bounce==0u;
        bool live=nearest(origin,dir,2u,reach,i,w,skipOwner);
        float liveDist=reach;
        uint liveIndex=i;
        vec3 liveWeights=w;
        reach+=.025;
        bool level=nearest(origin,dir,1u,reach,i,w,false);
        // Prefer live environment layers when a mesh also occurs in the
        // static level. Otherwise preserve detailed UVs on coincident BSP.
        if(!level)reach=liveDist;
        else if(live&&liveDist<=reach+.025&&liveIndex>=liveFirst&&liveIndex-liveFirst<liveCoords){
            uint j=4u*(uvCount+liveIndex-liveFirst)+texelCount+skinCount;
            bool missingLevelUV=i+2u>=uvCount||data[4u*i+3u]==0u;
            if((data[j+2u]&0x40000000u)!=0u||(missingLevelUV&&data[j+3u]!=0u)){
                i=liveIndex;w=liveWeights;reach=liveDist;
            }
        }
        int surface=-1;
        vec3 normal=vec3(0.);
        for(uint k=0u;k<panelCount;++k){
            Panel panel=panels[k];
            float facing=-dot(dir,panel.plane.xyz);
            if(facing<=.00001)continue;
            float t=dot(panel.plane,vec4(origin,1.))/facing;
            if(t<=.01||t>reach+.04)continue;
            vec3 q=origin+dir*t;
            if(any(lessThan(q,panel.lo.xyz-.01))||any(greaterThan(q,panel.hi.xyz+.01)))continue;
            reach=t;surface=int(panel.lo.w);normal=panel.plane.xyz;
        }
        if(bounce==0u){distanceHit=reach;hit=level||live||surface>=0;}
#ifdef MIRROR_MOTION
        if(bounce==0u&&surface<0&&live)travel=previousHit(i,w);
#endif
        if(effectFirst>0u){
            vec3 through;
            result+=weight*particleLayers(origin,dir,reach,through,skipOwner);
            weight*=through;
        }
        vec3 point=origin+dir*reach;
        bool gloss=false;
        uint weaponProfile=0u;
        if(surface<0&&!level&&!live){
            result+=weight*skyRadiance(dir);
            break;
        }
        vec3 diffuse=vec3(0.);
        if(surface<0&&(level||live)){
            diffuse=reflectedMaterial(i,w,dir,gloss,weaponProfile);
            if(pickupSources[0].w>0.){
                vec4 clip=currentVP*vec4(point,1.);
                vec3 eye=vec3(clip.xy*healthProjection.xy,clip.w);
                diffuse+=max(1.-diffuse,vec3(0.))*reflectedPickups(eye,diffuse);
            }
            if(fireflyBounds[0].w>0.){
                vec4 clip=currentVP*vec4(point,1.);
                vec3 eye=vec3(clip.xy*healthProjection.xy,clip.w);
                diffuse+=(1.-diffuse)*fireflyLight(eye,uvec2(0xffffffffu),true);
                if(weaponProfile>=3u&&weaponProfile!=8u){
                    vec3 n=normalize(cross(vertices[i+1u].pos-vertices[i].pos,vertices[i+2u].pos-vertices[i].pos));
                    float amount=2.*weaponReflection[weaponProfile];
                    result+=weight*max(vec3(0.),1.-diffuse)*amount*fireflyGlints(eye,reflect(dir,n),-1.);
                }
            }
        }
        if(surface<0&&!gloss){result+=weight*diffuse;break;}
        if(gloss){
            normal=normalize(cross(vertices[i+1u].pos-vertices[i].pos,vertices[i+2u].pos-vertices[i].pos));
            if(dot(normal,dir)>0.)normal=-normal;
        }
        float grazing=1.-clamp(-dot(normal,dir),0.,1.);
        if(surface==0)weight*=vec3(.945,.965,.985);
        else if(surface==1){
            float f=.6+.36*pow(grazing,4.);
            result+=weight*(1.-f)*vec3(.055,.108,.14);
            weight*=f*vec3(.77,.94,1.);
        }else{
            float f=.43+.47*pow(grazing,3.);
            f*=weaponReflection[weaponProfile];
            result+=weight*(1.-f)*(gloss?diffuse:vec3(.075,.115,.145));
            weight*=f;
        }
        if(bounce+1u>=bounceLimit||max(weight.x,max(weight.y,weight.z))<.015)break;
        origin=point+normal*.05;
        dir=reflect(dir,surface==1?ripple(normal,point):normal);
    }
    return result;
}
