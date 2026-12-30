// SPDX-License-Identifier: MPL-2.0
// Shared by the screen-space and ray-query lighting passes. The optional
// general bloom also works on maps without tagged emitters.
bool molten(vec4 s){
    return hasHeat()&&abs(s.a-1./255.)<.5/255.&&s.r>max(s.b,s.g)*1.3;
}
vec3 hot(vec4 s){
    if(molten(s))return s.rgb*smoothstep(.12,.85,s.r);
    if((options&4u)==0u)return vec3(0.);
    return s.rgb*smoothstep(.64,1.,max(max(s.r,s.g),s.b));
}
void glow(ivec2 p,inout vec4 raw,inout vec3 base){
    vec3 sum=hot(raw)*.12;
    float px=max(1.,float(dims.y)/540.);
    // The spiral is fixed. Evaluate all twelve directions at shader
    // compile time, leaving the pixel-radius rounding resolution dependent.
#define GLOW_DIR(k) vec2(cos((k)*2.39996),sin((k)*2.39996))
    const vec2 direction[12]=vec2[](
        GLOW_DIR(0),GLOW_DIR(1),GLOW_DIR(2),GLOW_DIR(3),
        GLOW_DIR(4),GLOW_DIR(5),GLOW_DIR(6),GLOW_DIR(7),
        GLOW_DIR(8),GLOW_DIR(9),GLOW_DIR(10),GLOW_DIR(11));
#undef GLOW_DIR
    for(int i=0;i<12;i++){
        ivec2 offset=ivec2(round(direction[i]*px*(1.+.64*i)));
        sum+=hot(texelFetch(scene,crop(p+offset),0))*(.11-.007*i);
    }
    if(molten(raw)){
        base=max(base,raw.rgb);
        raw.a=1.;
    }
    base+=sum*(1.-base)*.36;
}

float healthDepth(ivec2 p){
    return -healthProjection.w/max(1.e-7,healthProjection.z-texelFetch(depth,p,0).r);
}
// A clamped texel at the border belongs to another object. Fade the
// centre-depth test as its sample leaves the screen, keeping the spill.
float centreWeight(vec2 ndc){
    return 1.-smoothstep(.95,1.,max(abs(ndc.x),abs(ndc.y)));
}
// A Link beam can span more than a thousand units. Measure the distance
// to its finite segment, independent of how UE subdivided the strip.
float linkLight(vec4 a,vec4 b,vec2 ray,float z){
    vec2 start=a.xy*healthProjection.xy,end=b.xy*healthProjection.xy;
    vec3 origin=vec3(start,1.)*a.z;
    vec3 axis=vec3(end,1.)*b.z-origin;
    vec3 from=vec3(ray,1.)*z-origin;
    float t=clamp(dot(axis,from)/max(.001,dot(axis,axis)),0.,1.);
    vec3 edge=from-t*axis;
    float d2=dot(edge,edge);
    // The thin corona follows the projected beam even when the nearest
    // opaque surface lies far beyond it. Interpolate reciprocal depth.
    vec2 span=end-start;
    float u=clamp(dot(ray-start,span)/max(1.e-8,dot(span,span)),0.,1.);
    float beamZ=1./mix(1./a.z,1./b.z,u);
    vec2 delta=(ray-start-u*span)*max(beamZ,175.);
    float s2=dot(delta,delta);
    if(d2>=112.*112.&&s2>=24.*24.)return 0.;
    vec3 nearest=origin+t*axis;
    vec2 uv=nearest.xy/(nearest.z*healthProjection.xy)*.5+.5;
    float blocker=nearest.z-healthDepth(crop(ivec2(uv*vec2(dims))));
    float spill=max(0.,1.-sqrt(d2)/112.);
    float visible=1.-smoothstep(5.,20.,blocker)*centreWeight(2.*uv-1.);
    float haze=exp2(-s2/88.)*(1.-smoothstep(1.,8.,beamZ-z));
    return .74*spill*spill*visible+.25*haze;
}
// Additive particles and the first-person model are not in scene depth.
// Use their submitted positions for spill onto the actual depth receivers.
void illuminatePickups(ivec2 p,inout vec3 base,bool reflected){
    ivec2 tile=(2*p+1)*8/dims; // sample at the pixel centre, also on odd extents
    int cell=tile.x+16*tile.y;
    uvec2 groups=reflected?uvec2(0u):uvec2(fireflyTiles[cell],fireflyTiles[256+cell]);
    uvec4 items=uvec4(pickupTiles[cell],pickupTiles[256+cell],pickupTiles[512+cell],pickupTiles[768+cell]);
    uint activeItems=items.x|items.y|items.z|items.w;
    uvec2 beams=uvec2(lampTiles[cell],lampTiles[256+cell]);
    if(healthSources[0].w==0.&&(groups.x|groups.y|activeItems|beams.x|beams.y)==0u)return;
    vec2 ndc=2.*(vec2(p)+.5)/vec2(dims)-1.;
    float z=healthDepth(p);
    vec2 ray=ndc*healthProjection.xy;
    // Non-RTGI fallback. Reconstruct the receiver at scene depth, even
    // when the car is behind the camera. RTGI shades these cones itself.
    while((beams.x|beams.y)!=0u){
        uint word=beams.x!=0u?0u:1u;
        uint i=2u*(word*32u+uint(findLSB(beams[word])));
        beams[word]&=beams[word]-1u;
        vec4 lamp=lampSources[i],axis=lampSources[i+1u];
        vec3 delta=vec3(ray,1.)*z-lamp.xyz;
        float dist=length(delta);
        // Positive cutoffs are headlights. Negative tags distinguish the
        // two display halves (-1/-2) and the two fan colours (-3/-4).
        float cut=axis.w<0. ? .12 : axis.w;
        vec3 tint=axis.w>=0. ? vec3(.29,.28,.25) :
                  axis.w== -1. ? vec3(.14,.074,.20) :
                  axis.w== -2. ? vec3(.22,.057,.174) :
                  axis.w== -3. ? vec3(.054,.202,.32) : vec3(.244,.07,.32);
        // The four moving stage lamps use -5..-8, with half the live
        // brightness in the fractional part of the code.
        if(axis.w<=-5.){
            int slot=int(-axis.w)-5;
            cut=.981;
            tint=slot==0?vec3(1.,.055,.365):slot==1?vec3(1.,.445,.065):
                 slot==2?vec3(.409,.091,1.):vec3(.059,.699,1.);
            tint*=2.6*fract(-axis.w);
        }
        float f=max(0.,1.-dist/lamp.w)*smoothstep(cut,1.,dot(delta,axis.xyz)/max(.01,dist));
        base+=(1.-base)*tint*f*f;
    }
    if((groups.x|groups.y)!=0u)base+=(1.-base)*fireflyLight(vec3(ray,1.)*z,groups,false);
    if(healthSources[0].w==0.&&activeItems==0u)return;
    // The closest point on the camera ray satisfies
    // d² >= s² / (1 + dot(ray,ray)). Reject distant pickups before
    // reconstructing their 3D deltas, with a roundoff margin.
    float limit=1.001+dot(ray,ray);
    float energy=0.,green=0.,arcs=0.,halfGreen=0.,trans=0.,purple=0.;
    vec3 ammo=vec3(0.);
    float gold=0.,adrenaline=0.;
    while((items.x|items.y|items.z|items.w)!=0u){
        uint word=items.x!=0u?0u:items.y!=0u?1u:items.z!=0u?2u:3u;
        uint index=word*32u+uint(findLSB(items[word]));
        vec4 l=pickupSources[index];
        items[word]&=items[word]-1u;
        vec3 delta=(vec3(ray,1.)*z-l.xyz)/l.w;
        vec2 screen=(ray*l.z-l.xy)/l.w;
        float s2=dot(screen,screen),d2=dot(delta,delta);
        if(d2>=1.&&(s2>=.16||l.z<=0.))continue;
        // Off-screen centres have no corresponding depth sample.
        // Fade only the depth test, keeping the real 3D radius intact.
        float visible=1.;
        if(l.z>0.){
            vec2 where=l.xy/(l.z*healthProjection.xy);
            float weight=centreWeight(where);
            if(weight>0.){
                ivec2 centre=crop(ivec2((where*.5+.5)*vec2(dims)));
                float blocked=(l.z-healthDepth(centre))/l.w;
                visible-=smoothstep(.13,.25,blocked)*weight;
            }
        }
        if(ammoBox(l.w)){
            if(d2<1.)ammo+=visible*ammoLight(index,vec3(ray,1.)*z,base);
            continue;
        }
        float light=max(0.,1.-sqrt(d2));
        float spill=visible*light*light;
        float halo=visible*exp2(-61.*s2)*(1.-smoothstep(.08,.2,-delta.z))*smoothstep(0.,.25,l.z/l.w);
        // The radius also identifies the pickup family in MirrorPoses.
        if(l.w==99.)gold+=.2*(.09*spill+.035*halo);
        else if(l.w==120.)halfGreen+=.54*spill+.24*halo*smoothstep(.55,1.8,l.z/l.w);
        else if(l.w==190.)purple+=.82*spill+.28*halo;
        else if(l.w==160.||l.w==196.)gold+=.41*spill+.25*halo;
        else if(l.w==100.)gold+=.09*spill+.035*halo;
        else if(l.w==90.)adrenaline+=.21*spill+.10*halo;
        else energy+=.40*spill+.32*halo;
    }
    for(int i=0;i<7;++i){
        vec4 l=healthSources[i];
        if(l.w==0.)break;
        if(l.w==-112.&&i<6){
            vec4 endpoint=healthSources[++i];
            float value=linkLight(l,endpoint,ray,z);
            if(endpoint.w==-112.)green+=value;
            else {
                vec3 tint=endpoint.w==-116.?vec3(.46,.61,1.):endpoint.w==-113.?vec3(1.,.09,.04):
                          endpoint.w==-114.?vec3(.06,.3,1.):vec3(1.,.78,.07);
                if(endpoint.w==-116.)value*=1.24;
                base+=(1.-base)*tint*min(.84,value);
            }
            continue;
        }
        bool halfPower=l.w==-119.5;
        bool translocator=l.w==421.;
        float radius=halfPower?120.:translocator?420.:abs(l.w);
        vec2 screen=(ndc-l.xy)*healthProjection.xy*l.z/radius;
        float s2=dot(screen,screen);
        if(s2>limit)continue;
        float dz=(z-l.z)/radius;
        vec3 delta=vec3(screen+ray*dz,dz);
        float d2=dot(delta,delta);
        if(d2>=1.&&s2>=.16)continue;
        // A foreground blocker can hide the pickup's centre. Leave
        // enough depth tolerance for its own rotating glass shell.
        ivec2 centre=crop(ivec2((l.xy*.5+.5)*vec2(dims)));
        float blocked=(l.z-healthDepth(centre))/radius;
        if(l.w==420.||translocator){
            // A projected halo behind a foreground wall leaks through
            // even when the real world light casts a correct shadow.
            if(d2>=1.)continue;
#ifdef ARC_VISIBILITY_QUERY
            if(!arcVisible(ndc,z,l))continue;
#else
            // Without a ray scene, reject occluded centres conservatively.
            if(blocked>(translocator?30./420.:.04)||dz<-.04)continue;
#endif
            float distanceFraction=sqrt(d2);
            float spill=max(0.,1.-distanceFraction);
            float haze=exp2(-9.*s2)*(1.-smoothstep(.015,.06,-dz));
            // Keep the red casing visible inside its own blue core.
            // Restore the full spill by the stand, 50 UU below the pivot.
            float coating=translocator?mix(.09,1.,smoothstep(27.,46.,distanceFraction*radius)):1.;
            float pulse=coating*(1.15*spill*spill+.28*haze);
            if(translocator)trans+=pulse;
            else arcs+=pulse;
            continue;
        }
        float light=max(0.,1.-sqrt(d2));
        float halo=exp2(-61.*s2)*(1.-smoothstep(.08,.2,-dz));
        float visible=1.-smoothstep(.13,.25,blocked)*centreWeight(l.xy);
        // A projected halo around a held weapon would cover most of the
        // screen. Keep the 3D pool and fade the halo out near the eye.
        if(l.w<0.){
            float value=visible*(.54*light*light+.24*halo*smoothstep(.55,1.8,l.z/radius));
            if(halfPower)halfGreen+=value;
            else green+=value;
        }
        else if(l.w==190.)purple+=visible*(.82*light*light+.28*halo);
        else energy+=visible*(.40*light*light+.32*halo);
    }
    // Scale each contribution after limiting, including overlapping sources.
    base+=(1.-base)*vec3(.11,.52,1.)*mix(min(.85,energy),min(.85,energy+arcs+.2*min(.85,trans)),.5);
    float weapons=mix(min(.84,green),min(.84,green+halfGreen),.5);
    base+=(1.-base)*min(vec3(.74),ammo);
    base+=(1.-base)*vec3(.17,1.,.055)*weapons;
    base+=(1.-base)*vec3(.71,.09,1.)*min(.84,purple);
    base+=(1.-base)*vec3(1.,.68,.14)*min(.72,gold);
    base+=(1.-base)*vec3(1.,.33,.1)*min(.60,adrenaline);
}
