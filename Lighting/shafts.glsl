// SPDX-License-Identifier: MPL-2.0
// Local single scattering. Integrate inside the visible part of each
// spotlight sphere, then test its weighted centroid against the same
// solid level and moving occluders as direct light. No random jitter.
vec3 lightShafts(ivec2 p,float z){
    if((rayFlags&16u)==0u)return vec3(0.);
    uint mask=beamTiles[receiverTile(p)];
    if(mask==0u)return vec3(0.);
    vec3 eye=screenRays[3].xyz;
    float clipW;
    vec3 segment=receiver(p,z,clipW)-eye;
    float stop=length(segment);
    if(!(stop>.01))return vec3(0.);
    vec3 ray=segment/stop;
    vec3 scatter=vec3(0.);
    uint traced=0u;
    while(mask!=0u&&traced<2u){
        uint index=beamIndex[findLSB(mask)];
        mask&=mask-1u;
        Light lamp=lights[index];
        float radius=min(lamp.sphere.w,768.);
        vec3 axis=lamp.cone.xyz;
        float cutoff=lamp.cone.w>2.?lamp.cone.w-2.:lamp.cone.w;
        vec3 toLight=lamp.sphere.xyz-eye;
        float along=dot(toLight,ray);
        vec3 side=toLight-along*ray;
        float chord2=radius*radius-dot(side,side);
        if(chord2<=0.)continue;
        float halfChord=sqrt(chord2);
        float lo=max(.5,along-halfChord),hi=min(stop,along+halfChord);
        if(hi<=lo)continue;
        // Tighten the integration interval using the closest point on
        // the cone axis. A narrow, side-on spot can occupy only a small
        // fraction of the sphere chord. Clip against the apex plane too.
        float a=dot(ray,axis),b=dot(toLight,axis);
        if(a>.0001)lo=max(lo,b/a);
        else if(a<-.0001)hi=min(hi,b/a);
        else if(b>0.)continue;
        if(hi<=lo)continue;
        float perp2=1.-a*a;
        if(perp2>.001){
            float center=(along-a*b)/perp2;
            float reach=radius*sqrt((1.-cutoff*cutoff)/perp2);
            lo=max(lo,center-reach);
            hi=min(hi,center+reach);
        }
        if(hi<=lo)continue;
        float strength=0.,center=0.;
        float width=(hi-lo)/8.;
        for(int i=0;i<8;++i){
            float t=lo+(float(i)+.5)*width;
            vec3 diff=ray*t-toLight;
            float r=sqrt(max(.01,dot(diff,diff)));
            float angular=smoothstep(cutoff,mix(cutoff,1.,.78),dot(diff,axis)/r);
            float fade=max(0.,1.-r/radius);
            float amount=angular*fade*fade*smoothstep(1.,8.,r);
            strength+=amount;
            center+=amount*t;
        }
        float power=strength*width*min(1.25,lamp.radiance.w);
        if(power<.25)continue;
        vec3 delta=ray*(center/strength)-toLight;
        float distanceToLight=length(delta);
        if(distanceToLight<=.25)continue;
        ++traced;
        rayQueryEXT shadow;
        rayQueryInitializeEXT(shadow,topLevelAS,gl_RayFlagsOpaqueEXT|gl_RayFlagsTerminateOnFirstHitEXT,
                              3u,lamp.sphere.xyz,.1,delta/distanceToLight,distanceToLight-.05);
        while(rayQueryProceedEXT(shadow)){}
        if(rayQueryGetIntersectionTypeEXT(shadow,true)==gl_RayQueryCommittedIntersectionNoneEXT){
            float phase=.65+.35*max(0.,-a);
            scatter+=lamp.radiance.rgb*phase*power*.0019;
        }
    }
    return .105*(1.-exp(-scatter/.105));
}
