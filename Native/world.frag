#version 460
#extension GL_GOOGLE_include_directive : require
#ifdef RAY_SURFACE
#extension GL_EXT_ray_query : require
#define RAY_SET 4
#include "../RayTracing/reflections.glsl"
#ifdef EARLY_OPAQUE
layout(early_fragment_tests) in;
#endif
#else
#include "../Lighting/ammo.glsl"
#endif
// One flat instance per draw keeps changing surface, fog and weapon flags
// out of the pipeline cache key. Only the hot default path is specialized.
layout(location=10) flat in uvec3 style;
layout(constant_id=5) const bool simple=false;
#define surface (simple?0u:style.y)
#define layers (simple?0u:style.x)
#ifdef RAY_SURFACE
#define material (simple?2u:style.z)
#else
const uint material=0;
#endif
layout(location=9) flat in vec4 fogData;
layout(set=0,binding=0) uniform sampler2D atlas;
layout(set=1,binding=0) uniform sampler2D lightMap;
layout(set=2,binding=0) uniform sampler2D opacityMap;
layout(set=3,binding=0) uniform sampler2D specularMap;
layout(constant_id=3) const uint canvas=0;
layout(constant_id=4) const uint nativeMark=0;
layout(location=4) in vec4 lightUV;
layout(location=5) in vec4 layerA;
layout(location=6) in vec4 layerB;
layout(location=7) in vec3 envDirection;
layout(location=8) in vec4 worldNormal;
layout(location=0) in vec2 texcoord;
layout(location=1) in vec4 tint;
layout(location=2) in vec4 now;
layout(location=3) in vec4 last;
layout(location=0) out vec4 albedo;
layout(location=1) out vec2 motion;
// TexEnvMap atlas face order is +X,-X,+Y,-Y,+Z,-Z. Clamp sampling
// to texel centres so a filter tap never leaks into an adjacent face.
vec4 envSample(sampler2D image, vec3 ray){
    vec3 a=abs(ray);
    vec2 uv;
    int face;
    if(a.x>=max(a.y,a.z)){
        face=ray.x>=0?0:1;
        uv=vec2(ray.x>=0?-ray.z:ray.z,-ray.y);
    }else if(a.y>=a.z){
        face=ray.y>=0?2:3;
        uv=vec2(ray.x,ray.y>=0?ray.z:-ray.z);
    }else{
        face=ray.z>=0?4:5;
        uv=vec2(ray.z>=0?ray.x:-ray.x,-ray.y);
    }
    float width=textureSize(image,0).x/3.0;
    uv=uv/max(max(a.x,a.y),max(a.z,1e-10))*.5+.5;
    uv=clamp(uv,vec2(.5/width),vec2(1.-.5/width));
    return texture(image,(vec2(face%3,face/3)+uv)/vec2(3.,2.));
}
// Sample Canvas sprites at mip zero. A single bilinear lookup can fall between
// both edges of a one-texel crosshair when shrinking it to half size.
// Integrate four subpixel samples in premultiplied space, then return
// straight alpha for the existing blend state. Keep 1:1 glyphs sharp.
vec4 canvasSample(vec2 uv){
    vec2 dx=dFdx(uv),dy=dFdy(uv);
    vec2 size=vec2(textureSize(atlas,0));
    if(max(length(dx*size),length(dy*size))<=1.001)
        return textureLod(atlas,uv,0.);
    vec2 a=(dx+dy)*.25,b=(dx-dy)*.25;
    vec4 p=textureLod(atlas,uv-a,0.),q=textureLod(atlas,uv+a,0.);
    vec4 r=textureLod(atlas,uv-b,0.),s=textureLod(atlas,uv+b,0.);
    float alpha=p.a+q.a+r.a+s.a;
    vec3 rgb=p.rgb*p.a+q.rgb*q.a+r.rgb*r.a+s.rgb*s.a;
    // Recover some contrast on isolated strokes while leaving constant
    // translucent fills, unscaled glyphs and solid interiors unchanged.
    float coverage=alpha*.25;
    float peak=max(max(p.a,q.a),max(r.a,s.a));
    return vec4(rgb/max(alpha,1e-6),mix(coverage,peak,.17));
}
// 'last' maps this point to the jittered real scene even on FG frames.
// Compare the projected plane at the depth sample, not the output pixel.
bool impactVisible(){
    vec3 p=last.xyz/max(last.w,1.e-7);
    vec3 plane=cross(dFdx(p),dFdy(p));
    ivec2 extent=textureSize(lightMap,0);
    if(last.w<=0.||abs(plane.z)<1.e-8||any(lessThan(p.xy,vec2(-.5)))||
       any(greaterThan(p.xy,vec2(extent)+.5)))return false;
    ivec2 texel=clamp(ivec2(floor(p.xy)),ivec2(0),extent-1);
    vec2 slope=-plane.xy/plane.z;
    float z=p.z+dot(vec2(texel)+.5-p.xy,slope);
    float bias=min(0.,gl_FragCoord.z-now.z/now.w);
    float receiver=texelFetch(lightMap,texel,0).r;
    if(z+bias<=receiver+1.e-6)return true;
    // A single near-coplanar depth outlier can blank several output
    // pixels as jitter advances. Recover only isolated samples surrounded
    // by the very same receiver plane. Keep continuous blockers intact.
    if(z-receiver>min(.00025,.01*(1.-z)))return false;
    const ivec2 offsets[4]=ivec2[](ivec2(-1,0),ivec2(1,0),ivec2(0,-1),ivec2(0,1));
    int matches=0;
    for(int i=0;i<4;i++){
        ivec2 t=texel+offsets[i];
        if(any(lessThan(t,ivec2(0)))||any(greaterThanEqual(t,extent)))continue;
        float expected=z+dot(vec2(offsets[i]),slope);
        if(abs(texelFetch(lightMap,t,0).r-expected)<=1.e-6)++matches;
    }
    return matches>=3;
}
vec4 impactTap(vec2 uv,vec2 inset){
    bool modulate=(layers&32u)!=0u;
    if(any(lessThan(uv,vec2(0)))||any(greaterThan(uv,vec2(1))))
        return modulate?vec4(.5):vec4(0.);
    vec4 c=textureLod(atlas,clamp(uv,inset,1.-inset),0.);
    if(!modulate)c.rgb*=c.a;
    return c;
}
// A minified bullet texture can have a core narrower than one output
// pixel. Integrate its footprint at mip zero without sampling a repeat.
vec4 impactSample(vec2 uv,vec2 dx,vec2 dy){
    vec2 size=vec2(textureSize(atlas,0)),inset=.5/size;
    vec2 span=vec2(length(dx*size),length(dy*size));
    float spread=max(span.x,span.y);
    vec4 c;
    if(spread>4.){
        // A grazing receiver can compress the entire dark core between
        // the old quarter-pixel taps. Space bilinear taps at most two
        // texels apart through 8:1, concentrating them on the short axis.
        ivec2 n=ivec2(clamp(ceil(.5*span),vec2(1.),vec2(4.)));
        c=vec4(0.);
        for(int y=0;y<n.y;++y)for(int x=0;x<n.x;++x){
            vec2 offset=(vec2(x,y)+.5)/vec2(n)-.5;
            c+=impactTap(uv+dx*offset.x+dy*offset.y,inset);
        }
        c/=float(n.x*n.y);
    }else{
        c=impactTap(uv,inset);
        if(spread>1.){
            vec2 a=(dx+dy)*.25,b=(dx-dy)*.25;
            vec4 taps=impactTap(uv-a,inset)+impactTap(uv+a,inset)+
                      impactTap(uv-b,inset)+impactTap(uv+b,inset);
            c=mix(c,taps*.25,.8*min(spread-1.,1.));
        }
    }
    if((layers&32u)==0u)c.rgb/=max(1.e-6,c.a);
    return c;
}
void main(){
    bool decal=(layers&16u)!=0u;
    bool replaceEnv=(material&1u)!=0u;
    bool lightningDisplay=(surface&(67108864u|256u|32u|33554432u))==67108864u;
    bool sewer=(surface&134217728u)!=0u;
    bool icy=(surface&0x40000000u)!=0u;
    bool continuous=(sewer||icy)&&(surface&262144u)!=0u;
    bool water=(replaceEnv||continuous)&&(surface&262144u)!=0u;
    bool motionPool=water&&(surface&16777216u)!=0u&&layers==6u;
    bool solidIce=icy&&!water;
    bool river=water&&(surface&524288u)!=0u;
    bool caustics=(replaceEnv||sewer)&&(surface&2097152u)!=0u;
    vec2 sampleUV=texcoord;
    vec4 projected=vec4(1.);
    float edgeFade=1.;
    if(decal){
        // The projector stream or world matrix supplies a homogeneous Q.
        float q=lightUV.z;
        sampleUV/=max(q,1.e-6);
        vec2 dx=dFdx(sampleUV),dy=dFdy(sampleUV);
        if(nativeMark!=0u&&!impactVisible())discard;
        if(!(q>1.e-6)||isinf(q))discard;
        // Use the unwrapped footprint before any invocation leaves the quad.
        // Fade into neutral modulation at the frustum edge. This prevents
        // a repeated border texel from outlining a distant projector.
        vec2 edge=min(sampleUV,1.-sampleUV);
        vec2 footprint=max(abs(dx)+abs(dy),vec2(1.e-6));
        vec2 margin=edge/min(vec2(.085),footprint);
        edgeFade=smoothstep(0.,1.,min(margin.x,margin.y));
        if(any(lessThan(edge,vec2(0))))discard;
        // The four wide Lostfaith frusta cover most of each pool. Keep
        // fine light ripples instead of a single, stretched white grid.
        projected=caustics?textureGrad(atlas,fract(3.*sampleUV),3.*dx,3.*dy):
                  nativeMark!=0u?impactSample(sampleUV,dx,dy):textureLod(atlas,sampleUV,0.);
    }
    uint mode=layers>>7;
    if(mode==10u){
        float q=envDirection.z;
        sampleUV=envDirection.xy/((abs(q)>1.e-6&&!isinf(q))?q:1.);
    }
    vec3 incoming=vec3(0.);
    vec3 direct=vec3(1.);
    bool hasLamps=false;
    // Apply each finish to both the traced environment and spark glints.
    // The Shock Rifle already had half the standard weapon sheen.
    float finish=(surface&33554432u)!=0u?.5:1.;
    uint sheen=(surface>>28)&3u;
    finish*=sheen==3u?.5:sheen==2u?.2:sheen==1u?.67:1.;
    float reflectionWeight=(surface&1u)!=0u?.5*finish:finish;
    float paneReflectance=.08;
    bool sharedMask=mode==1u||mode==6u||mode==8u;
    // Sample masks before diverging into ray queries. A zero-weight
    // reflection needs neither a traversal nor shading at its hit.
    vec4 source=canvas!=0u?canvasSample(sampleUV):decal?projected:
                mode==3u?(replaceEnv?vec4(1.):envSample(atlas,envDirection)):texture(atlas,sampleUV);
    float envMask=((layers&8u)!=0u)?1.-source.a:source.a;
    float gloss=mode==9u||mode==11u?texture(lightMap,layerA.zw).a:1.;
    // IceTomb's icebrg02a is a solid floor. Its diffuse alpha is
    // almost opaque even where the separate gloss bitmap is matte.
    if(solidIce)gloss=texture(specularMap,sampleUV).a;
    if(mode==16u){
        // DespTech's BC2 specularity maps use alpha nibbles 3 and 4
        // for polished plating, 0 for matte paint. Avoid matte rays.
        gloss=smoothstep(0.,.24,texture(specularMap,layerB.xy).a);
    }
    if(mode==21u){
        // Rankin packs a 10-by-5 grid into shaiWindow1b2. The panes
        // cluster near 90/255 alpha, the bars at 255, the holes at 0.
        gloss=smoothstep(.03,.16,source.a)*(1.-smoothstep(.54,.76,source.a));
    }
    bool pulsePanel=mode==15u&&(layers&8u)!=0u;
    vec3 lava=vec3(0.);
    if(mode==17u){
        // The team emblem is part of the self-lit display. The separate
        // curved pane still draws its own static noise and reflection.
        source.rgb=min(vec3(1.),source.rgb+texture(opacityMap,layerA.xy).rgb);
    }else if(mode==18u||mode==19u){
        // CTF-Smote: the UE2 FadeColor arrives in the spare cube vector.
        // The wet lava and the moving rock have different pan speeds.
        vec3 wet=texture(opacityMap,layerA.xy).rgb;
        vec3 rock=mode==19u?texture(atlas,layerA.zw).rgb:source.rgb;
        lava=min(vec3(1.),4.*rock*min(vec3(1.),4.*wet*envDirection));
        if(mode==19u)lava=mix(lava,rock,texture(specularMap,layerB.xy).a);
        else source=vec4(lava,1.);
    }else if(mode==22u){
        source.rgb=mix(source.rgb,texture(opacityMap,layerA.xy).rgb,source.a);
    }else if(mode==23u){
        // RockTest modulates its panning base by the rotating sky cube
        // before the sky zone applies its orange distance fog.
        source.rgb*=2.*envSample(specularMap,envDirection).rgb;
    }else if(mode==20u){
        // cf_ShinyGrid: only the bright lines admit the scrolling sparks.
        vec4 sparks=texture(opacityMap,layerA.xy);
        source.rgb=mix(source.rgb,sparks.rgb,source.a);
        source.a*=sparks.a;
    }else if(pulsePanel){
        // Hall06CS uses the same combiner for diffuse and masked emission.
        // Its second input is the stationary panel, including the light mask.
        vec4 panel=texture(opacityMap,layerA.xy);
        source=vec4(min(vec3(1.),panel.rgb+source.rgb*panel.a),panel.a);
    }else if(mode==12u){
        // The CRT artwork pans behind a fixed vignette. Its alpha masks
        // highlights independently of the noise in the moving bitmap.
        vec4 fade=texture(opacityMap,layerA.xy);
        source.rgb*=fade.rgb;
        gloss=fade.a;
    }
    vec3 glint=vec3(0.);
    if(mode==9u||mode==24u||(!replaceEnv&&(mode==6u||mode==8u||mode==12u)))glint=envSample(specularMap,envDirection).rgb;
#ifdef RAY_SURFACE
    // Clip W is already perspective-correct. Inverting normalized depth
    // here lost whole world units and cast shadows on the receiver itself.
    vec3 relative=mat3(rayBasis)*now.xyw;
    vec3 point=rayBasis[3].xyz+relative;
    vec3 incident=normalize(relative);
    vec3 N=normalize(cross(dFdx(relative),dFdy(relative)));
    if(dot(N,incident)>0.)N=-N;
    vec3 surfaceN=N;
    vec3 weaponGlints=vec3(0.);
    // Grass cards turn to face the camera. Use an upward normal for their
    // diffuse response while tracing shadows at each actual blade position.
    if(worldNormal.w>.5)N=vec3(0.,0.,1.);
    else if(dot(worldNormal.xyz,worldNormal.xyz)>.1){
        vec3 normal=normalize(worldNormal.xyz);
        if(dot(normal,N)<0.)normal=-normal;
        if(layers==8u)N=normalize(mix(N,normal,smoothstep(.45,.7,dot(normal,N))));
        else if(dot(normal,N)>.5)N=normal;
    }
    // The alpha of these sheets masks the polished finish. The base
    // metal also reflects, including its heavily brushed portions.
    bool brushed=layers==8u;
    vec3 sheetN=N;
    if(brushed){
        // The large, slightly buckled panels in the industrial sets
        // have alternating triangle slopes up to 18 degrees either side
        // of a common axis. Reflect about the broad face and retain some
        // of the fine normal. Leave diagonal ribs and bevels alone.
        vec3 axis=sign(surfaceN)*smoothstep(vec3(.86),vec3(.95),abs(surfaceN));
        float weight=max(max(abs(axis.x),abs(axis.y)),abs(axis.z));
        sheetN=normalize(N*(1.-.91*weight)+.91*axis);
        N=normalize(mix(N,sheetN,.55));
        float grazing=1.-clamp(-dot(incident,sheetN),0.,1.);
        reflectionWeight*=.15+.22*sqrt(clamp(source.a,0.,1.))+.23*grazing*grazing;
    }
    // Only the first-person Classic Sniper lens combines the display
    // and metal flags. Neither the scope housing nor a mirror pose does.
    bool lightningSight=lightningDisplay&&replaceEnv;
    bool scope=lightningSight||(surface&(67108864u|256u))==(67108864u|256u);
    bool magnifier=(surface&(67108864u|32u))==(67108864u|32u);
    vec4 sight=vec4(0.);
    bool visibleGloss=(mode!=5u||envMask!=0.)&&gloss!=0.&&
                      (mode!=9u||any(notEqual(glint,vec3(0.))));
    if(caustics){
        // Corrugation and Lostfaith project well beyond the waterline.
        float depth=(sewer?-685.:195.)-point.z;
        if(depth<=0.)discard;
        edgeFade*=smoothstep(0.,18.,depth);
    }
    if(replaceEnv&&!caustics&&(visibleGloss||(surface&32u)!=0u||water||scope)){
        float reach;bool found;
        if(water){
            // The broad UE2 wave triangles carry much finer vertex
            // ripples. Limit steep normals at clamped shoreline vertices.
            vec3 up=vec3(0.,0.,incident.z<=0.?1.:-1.);
            N=ripple(normalize(mix(up,N,.46)),point);
            surfaceN=up;
        }
        vec3 dir=reflect(incident,brushed?sheetN:N);
        if(dot(dir,surfaceN)<0.)dir=reflect(incident,surfaceN);
        vec3 origin=point+surfaceN*.08;
        if(magnifier){
            // Recover the world offset from the optical centre of this
            // planar disc using its UV chart. This also follows rotated
            // and moved benches without depending on room coordinates.
            mat2 chart=mat2(dFdx(sampleUV),dFdy(sampleUV));
            vec2 uv=sampleUV-.5;
            if(abs(determinant(chart))>1.e-12){
                vec2 pixel=inverse(chart)*uv;
                vec3 offset=dFdx(relative)*pixel.x+dFdy(relative)*pixel.y;
                float incidence=abs(dot(N,incident));
                // Converging thin lens, 39 UU focal length. The circuit
                // board lies inside the focus, so the image stays upright.
                dir=normalize(incident-offset*(incidence/39.));
                origin=point-N*.12;
                sight.a=(1.-smoothstep(.45,.505,length(uv)))*smoothstep(.08,.30,incidence);
            }
        }else if(scope){
            // Both stock reticles are offset in their UV charts. The
            // Lightning Gun uses its whole screen, including the area
            // outside the ring. Only the Classic has a glass alpha mask.
            vec2 uv=lightningSight?(sampleUV*512.-vec2(257.,350.5))/136.:
                                   (sampleUV*256.-vec2(120.5,129.5))/96.;
            sight.a=lightningSight?1.:(1.-smoothstep(.88,.995,length(uv)))*smoothstep(.72,.91,source.a);
            // Follow weapon handedness while keeping the sight aligned
            // with the player's actual aim, independent of weapon FOV.
            vec2 axes=sign(vec2(dFdx(sampleUV.x),dFdy(sampleUV.y)));
            if(sight.a>0.){
                // Double the angular field, halving the lens magnification.
                vec2 field=uv*axes*.05;
                dir=normalize(rayBasis[2].xyz+field.x*normalize(rayBasis[0].xyz)
                                             +field.y*normalize(rayBasis[1].xyz));
                // The first ray filters the owner's pose and held weapon.
                // Keep close walls and other players in view.
                origin=rayBasis[3].xyz+dir;
            }
        }
        // The lens redirects the existing reflection ray, once per pixel.
        vec3 unusedTravel;
        incoming=traceSpecular(origin,dir,reach,found,scope&&sight.a>0.,unusedTravel);
        if(magnifier){
            sight.rgb=clamp(incoming,0.,1.)*vec3(.97,.995,1.)+vec3(.012,.023,.027);
        }else if(lightningSight){
            // SniperScreen1 is BC1 without alpha. Key out just the blue
            // background, retaining dark ticks, bright text and the
            // reticle even in filtered mip levels. The panning layer
            // modulates the backlight, never the direction of the ray.
            vec3 delta=abs(source.rgb-vec3(59.,126.,189.)/255.);
            float ink=smoothstep(.018,.155,max(delta.r,max(delta.g,delta.b)));
            vec3 view=clamp(incoming,0.,1.);
            float luma=dot(view,vec3(.2126,.7152,.0722));
            vec3 glass=vec3(.035,.14,.245)+mix(view,vec3(luma),.55)*vec3(.66,.93,1.08);
            sight.rgb=mix(glass,source.rgb,ink);
        }else if(scope&&sight.a>0.){
            // Pale markings are painted into the red glass. Recover the
            // original fine ticks and rings before the material blend.
            float ink=smoothstep(.04,.19,min(source.g,source.b)-.56*source.r);
            vec3 glass=vec3(.11,.015,.022)+clamp(incoming,0.,1.)*vec3(.84,.59,.60);
            sight.rgb=mix(glass,vec3(1.,.90,.89),ink);
            // A miss (including open sky) still draws the tinted lens and
            // etched reticle using the environment colour from traceSpecular.
        }
        if(brushed){
            // Share a little of the neighbouring reflected radiance in
            // each pixel quad. No second query or frame-to-frame noise.
            vec2 side=vec2(1.)-2.*vec2(ivec2(gl_FragCoord.xy)&1);
            incoming+=(.18-.10*clamp(source.a,0.,1.))*
                      (side.x*dFdxFine(incoming)+side.y*dFdyFine(incoming));
        }
        if((surface&256u)!=0u&&fireflyBounds[0].w>0.){
            vec3 eye=vec3(now.xy*healthProjection.xy,now.w);
            float amount=finish;
            if(brushed)amount*=source.a;
            weaponGlints=amount*fireflyGlints(eye,dir,reach);
        }
        if(water){
            float grazing=1.-clamp(-dot(incident,N),0.,1.);
            float fresnel=grazing*grazing*grazing;
            paneReflectance=sewer?.14+.43*fresnel:icy?(river?.22:.16)+.52*fresnel:river?.07+.30*fresnel:.26+.58*fresnel;
            // Maps without a usable sky retain the subdued fallback.
            if(!found&&(rayFlags&32u)==0u)paneReflectance*=.25;
        }else if(mode==21u){
            float grazing=1.-clamp(-dot(incident,N),0.,1.);
            paneReflectance=.18+.82*grazing*grazing*grazing*grazing*grazing;
        }else if(mode==12u){
            // The dark front of the CRT must leave room for the reflected
            // scene even under bright static or an animated test pattern.
            float grazing=1.-clamp(-dot(incident,N),0.,1.);
            paneReflectance=.64+.32*grazing*grazing;
        }else if((surface&32u)!=0u){
            // Two glass/air interfaces reflect about 8% head-on. A
            // grazing ray sees more of the room above the tabletop.
            float grazing=1.-clamp(-dot(incident,N),0.,1.);
            paneReflectance+=.92*grazing*grazing*grazing*grazing*grazing;
            // Boost only Paydor's house windows, once per pane before
            // splitting the reflection between the two transparent faces.
            if((surface&131072u)!=0u)paneReflectance=min(1.,1.33*paneReflectance);
        }
        // Keep the colour of translucent energy fields as a constant
        // material coefficient. Only actual ray hits supply the image.
        if(!water&&layerB.w>0.){
            vec3 tintRGB=unpackUnorm4x8(uint(layerB.w+.25)).rgb;
            incoming=tintRGB*(.55+1.35*min(incoming,vec3(1.)));
        }
    }
    hasLamps=lightCount>0u;
#endif
    if(mode==3u&&replaceEnv&&canvas==0u&&!decal)source.rgb=incoming;
    if(mode==3u)source.rgb*=reflectionWeight;
    if(mode==10u&&replaceEnv){
        // Keep the rotating FlameGradient as emission. Its broad colour
        // tints the reflected scene even across the gradient's dark folds.
        vec3 hue=textureLod(atlas,vec2(.5),float(textureQueryLevels(atlas)-1)).rgb;
        hue=sqrt(hue/max(max(hue.r,hue.g),max(hue.b,.01)));
        source.rgb=.6*source.rgb+mix(vec3(1.),hue,.9)*(.10+.9*incoming);
    }
    if(sharedMask&&!water){
        float mask=texture(atlas,layerA.zw).a;
        if((layers&8u)!=0u)mask=1.-mask;
        source.rgb=mix(source.rgb,texture(atlas,layerA.xy).rgb,mask);
    }else if(mode==5u){
        source.rgb+=(replaceEnv?incoming:envSample(opacityMap,envDirection).rgb)*envMask*reflectionWeight;
    }
    vec4 c=source*tint;
    vec4 auxiliary=nativeMark!=0u?vec4(1.):decal?textureLod(lightMap,lightUV.xy,0.):texture(lightMap,lightUV.xy);
    vec3 diffuse=(surface&16384u)!=0u?source.rgb*tint.rgb:source.rgb;
    if(mode==9u){
        diffuse=min(vec3(1.),diffuse+texture(opacityMap,layerA.xy).rgb);
        c.rgb=diffuse*tint.rgb*lightUV.z;
    }else if(mode==14u){
        // FinalDamShader uses the same purple Dam_Env for opacity and
        // specular. Only Panskin scrolls. A second unmasked white pass
        // would wash out the colour of the U through its glass shell.
        float q=envDirection.z;
        vec4 shine=texture(opacityMap,envDirection.xy/(abs(q)>1.e-6?q:1.));
        c.a=shine.a*tint.a;
        c.rgb=c.rgb*c.a+shine.rgb*tint.a;
    }else if(mode==16u){
        float mask=texture(opacityMap,layerA.zw).a;
        if((layers&8u)!=0u)mask=1.-mask;
        diffuse=mix(texture(lightMap,layerA.xy).rgb,source.rgb,mask);
        c.rgb=diffuse*tint.rgb*lightUV.z;
    }else if(mode==13u){
        // The baked lightmap is the first leaf of Face3's combiner.
        // RTGI replaces only that factor, preserving the sand/dirt blend.
        diffuse=texture(lightMap,layerA.xy).rgb;
        if((layers&4u)!=0u){
            float mask=texture(specularMap,layerB.xy).a;
            if((layers&8u)!=0u)mask=1.-mask;
            diffuse=mix(texture(opacityMap,layerA.zw).rgb,diffuse,mask);
        }
        c.rgb=diffuse*source.rgb*tint.rgb*lightUV.z;
    }else if(mode==2u){
        vec4 overlay=texture(lightMap,layerA.xy);
        float mask=((layers&8u)!=0u)?1.-overlay.a:overlay.a;
        c.rgb=mix(source.rgb,overlay.rgb*texture(opacityMap,layerA.zw).rgb,mask)*tint.rgb;
    }else if(mode==11u){
        vec4 bubbles=texture(opacityMap,layerA.xy);
        float mask=((layers&8u)!=0u)?1.-bubbles.a:bubbles.a;
        vec3 liquid=mix(source.rgb,bubbles.rgb,mask);
        vec3 shine=replaceEnv?incoming:envSample(specularMap,envDirection).rgb;
        c.rgb=(liquid+.4*gloss*shine)*tint.rgb;
    }else if(mode==4u||mode==7u){
        // The rotating core is emissive. On a specular layer the moving
        // highlight takes its colour from the authored environment map
        // instead of accumulating an untinted white band on both faces.
        vec3 highlight=source.rgb;
        if(mode==7u)highlight=(source.rgb+source.a)*texture(specularMap,layerA.xy).rgb;
        c.rgb=(highlight+reflectionWeight*(replaceEnv?incoming:envSample(lightMap,envDirection).rgb)+layerB.rgb)*tint.rgb;
        if((surface&8388608u)!=0u){
            // Only the narrow +25 cross. Tame the grey reflection in
            // the core, retaining the panner and the outer glass.
            c.rgb=mix(c.rgb,vec3(.07,.55,1.)*min(1.,.4+.8*c.b),.52);
        }
    }else if(decal){
        float fade=clamp(tint.a*auxiliary.a,0.0,1.0)*edgeFade;
        // An additive light on a transparent receiver is visible only
        // through its covered area. The terrain has its own projection.
        if(mode==25u)fade*=texture(opacityMap,layerA.xy).a;
        if(caustics){
            // A modulated projector has neutral grey at 0.5. Black
            // between caustic lines must not darken the pool floor.
            float line=dot(source.rgb,vec3(.21,.72,.07));
            c.rgb=vec3(.5)+(sewer?vec3(.048,.067,.042):vec3(.055,.108,.13))*line;
        }
        // Both XEffects.xbiosplat stamps have a neutral grey border.
        // Brighten only the green ink before applying projector fade.
        if((surface&4096u)!=0u){
            float ink=smoothstep(.025,.35,source.g-max(source.r,source.b));
            c.rgb=mix(c.rgb,vec3(.18,.98,.08),.86*ink);
        }
        // Modulation uses dst*src + src*dst, so neutral is half grey.
        if((layers&32u)!=0u)c=vec4(mix(vec3(.5),c.rgb,fade),1);
        else if((layers&64u)!=0u)c=vec4(c.rgb*fade,1);
        else c.a=source.a*fade;
    }else if((layers&4u)!=0u){
        // The mask weights Material1. E.g. on LavaLake the inverted
        // zero-alpha vertices select UV1, where UV0 collapses to a line.
        float mask=(surface&2u)!=0u?tint.a:source.a;
        if((layers&8u)!=0u)mask=1.-mask;
        // A self-lit trim uses the first texture as both its emission
        // and opacity. Light the rock below it, then apply the trim once.
        diffuse=(surface&8u)!=0u?auxiliary.rgb:mix(auxiliary.rgb,source.rgb,mask);
        c.rgb=diffuse*tint.rgb*lightUV.z;
        if((surface&2u)!=0u)c.a=source.a;
    }else if(lightUV.z<0.0){
        c.a=auxiliary.a;
        c.rgb*=-lightUV.z;
    }else c.rgb*=auxiliary.rgb*lightUV.z;
    if((layers&1u)!=0u)c.a=tint.a;
    float textureAlpha=1.;
    if((layers&2u)!=0u){
        textureAlpha=texture(opacityMap,sharedMask?layerB.xy:texcoord).a;
        c.a=textureAlpha*tint.a;
    }
    if((material&2u)!=0u&&hasLamps){
#ifdef RAY_SURFACE
        // All implicit texture derivatives are complete. Skip shadow
        // queries on rejected cutouts, keeping the later glass opacity.
        if(!motionPool&&!(replaceEnv&&(surface&32u)!=0u)&&!(c.a>lightUV.w))discard;
        vec3 highlight=vec3(0.);
        uint coating=(style.z>>8u)&7u;
        if(mode!=3u)direct=lighting(point,N,mode==13u&&(layers&4u)!=0u,coating,-incident,highlight);
#endif
        // Replace the baked irradiance (vertex RGB or lightmap) only on
        // diffuse receivers. Terrain weights and alpha still come from UE2.
        if(mode==3u)c.rgb=source.rgb;
        else c.rgb=diffuse*direct;
#ifdef RAY_SURFACE
        if(coating!=0u){
            // Conductors inherit their albedo tint. Dielectric highlights
            // remain neutral, with less gloss on dark seams and tile grout.
            vec3 spec=coating==3u?mix(vec3(.32),diffuse,.68):
                      vec3(.38+.62*smoothstep(.03,.46,dot(diffuse,vec3(.27,.63,.1))));
            c.rgb+=max(vec3(0.),1.-c.rgb)*spec*min(highlight,vec3(.5));
        }
#endif
    }
    if(mode==8u)c.rgb*=c.a;
    if(lightningDisplay&&!replaceEnv){
        // Keep the scope markings and lower readout visible when the
        // weapon faces away from the light. The reticle's panning mask
        // gently modulates the backlight, never the metal housing.
        float scan=(layers&4u)!=0u?.72+.28*auxiliary.a:1.;
        float glow=scan*smoothstep(.10,.74,source.b);
        c.rgb=source.rgb+(1.-source.rgb)*vec3(.23,.56,.83)*glow;
    }
    if(mode==19u){
        // Static rock has vertex alpha 1. The zero-alpha riverbed and
        // its separate crest remain luminous even in full shadow.
        c.rgb=mix(lava,c.rgb,tint.a);
    }else if(pulsePanel){
        c.rgb=mix(c.rgb,source.rgb,source.a);
    }else if(mode==15u){
        // The BSP under Compressed's grates can be entirely unlit.
        // Both the moving glow and the 2D environment highlight are
        // independent of diffuse lighting, including when RTGI is active.
        float q=envDirection.z;
        vec3 shine=texture(opacityMap,envDirection.xy/(abs(q)>1.e-6?q:1.)).rgb;
        vec3 glow=texture(opacityMap,layerA.xy).rgb;
        // The fluid sheet modulates a second copy of this material on
        // the tank floor. Preserve its low-frequency green emission as
        // the two masked layers minify under the grate.
        float coverage=clamp(source.a,0.,1.);
        c.rgb=mix(c.rgb+shine*coverage,glow,coverage);
        float slime=max(source.g,glow.g);
        float strength=smoothstep(.04,.40,slime);
        c.g=max(c.g,strength*(.32+.36*slime));
    }else if(mode==12u){
        // Keep the original cubemap path intact. Adding rays on top of
        // full-white phosphor clipped the reflected image to white.
        if(replaceEnv)c.rgb=mix(c.rgb,incoming,gloss*paneReflectance);
        else c.rgb+=gloss*glint;
    }else if(mode==6u||mode==8u||mode==9u){
        // Cloth uses a mostly black shine cube. Preserve its directional
        // highlight instead of reflecting a bright room over the team logo.
        if(replaceEnv)glint=mode==9u?glint*(.8+.4*min(incoming,vec3(1.))):incoming;
        c.rgb+=gloss*reflectionWeight*glint;
    }
    // A translated UE2 graph can contain a cube outside the fixed-function
    // patterns above. Preserve the diffuse bitmap and use its gloss alpha.
    if(water){
        // One interface, straight alpha. The framebuffer already contains
        // the submerged tiles. Avaris stores a cube as its diffuse input:
        // only its separate opacity texture belongs in the transmittance.
        float mask=clamp((layers&2u)!=0u?c.a:source.a,0.,1.);
        vec3 pigment=vec3(.08,.22,.26);
        float opacity=.045+.055*mask;
        if(motionPool){
            // SC_Wave_a00 is a 7 Hz animated blend mask. Its zeroes
            // must not punch holes through the smooth fluid reflection.
            // Let the simulated surface and ripple normals drive motion.
            opacity=.055;
        }else if(continuous){
            // These sheets have constant transmission. The coverage of
            // the scrolling moss/ice detail is independent of the water.
            if(!replaceEnv)paneReflectance=0.;
            if(sewer){
                float moss=mode==3u?0.:smoothstep(.06,.9,source.a);
                pigment=mix(vec3(.094,.165,.154),source.rgb,.29*moss);
                opacity=.67+.10*moss+.09*smoothstep(.14,.57,paneReflectance);
            }else if(river){
                // Glacier's two scrolling grey waterfall layers sit over
                // a red void. The deep channel has virtually no transmission.
                float current=dot(source.rgb,vec3(.21,.72,.07));
                pigment=vec3(.043,.115,.175)+vec3(.29,.34,.38)*current;
                opacity=1.;
            }else{
                // cp_wateropacitymap1 contributes only its BC2 alpha
                // (136/255), independent of the wave vertices' alpha.
                // Add cp_dkwateraqua12 after attenuating the diffuse
                // cp_dkwateraqua13. Only use the cube's average if the
                // translator could not supply a directional sample.
                opacity=(layers&2u)!=0u?textureAlpha:136./255.;
                vec3 spec=mode==24u?glint:vec3(.067,.086,.078);
                pigment=source.rgb+spec/max(opacity,1./255.);
            }
        }else if(sharedMask){
            // Face3's authored pool fades from 70/255 at its centre to
            // zero on the sloped sand. Fade reflections with it so the
            // edge of the rectangular fluid mesh cannot show on the bank.
            float coverage=smoothstep(0.,70./255.,mask);
            paneReflectance*=coverage;
            opacity*=coverage;
            pigment=mix(pigment,source.rgb,.22);
        }else if((surface&16777216u)!=0u&&mode==3u){
            // Grendelkeep's shallow sheets only have a reflection cube
            // and a 109/255 opacity channel. Keep that mask on the
            // replacement reflection and leave the paving visible.
            paneReflectance*=mask;
            opacity=0.;
        }else if(river&&mode==3u){
            // Avaris stores only a cube and an opacity mask. Sampling
            // the substituted white source as pigment washes out the bed.
            pigment=vec3(.20,.19,.12);
            opacity=.14+.16*mask;
        }else if(river){
            pigment=mix(vec3(.11,.18,.16),source.rgb,.46);
            opacity=.29+.18*mask;
        }else if((surface&1048576u)!=0u){
            // AbsoluteZero has an open void below the deep channel.
            // Attenuate its skybox, keeping the panning foam visible.
            pigment=mix(vec3(.08,.20,.27),source.rgb,.45);
            opacity=.48+.27*dot(source.rgb,vec3(.21,.72,.07));
        }else if(mode!=3u)pigment=mix(pigment,source.rgb,.22);
        c.a=paneReflectance+(1.-paneReflectance)*opacity;
        c.rgb=mix(pigment,incoming,paneReflectance/max(c.a,1.e-6));
    }else if(replaceEnv&&mode==21u){
        // Preserve the painted grid and the original transmitted scene.
        // Only the reflected fraction replaces either contribution.
        float reflection=gloss*paneReflectance;
        c.a+=reflection*(1.-c.a);
        c.rgb=mix(c.rgb,incoming,reflection/max(c.a,1.e-6));
    }else if((surface&0x80000000u)!=0u){
        float streak=smoothstep(.35,.91,source.r);
        float reflection=replaceEnv?min(.74,.11+.75*paneReflectance):0.;
        float alpha=reflection+(.12+.22*streak)*(1.-reflection);
        vec3 fluid=vec3(.03,.38,.38)+streak*vec3(.21,.56,.47);
        c.rgb=mix(fluid,incoming,reflection/alpha);
        c.a=1.-sqrt(1.-alpha);
    }else if(replaceEnv&&(surface&32u)!=0u){
        // The window's constant 107/255 opacity includes a painted sheen.
        // Retain a light tint under the traced reflection, preserving the
        // higher alpha of the table's polished edge. Closed panes share
        // one Fresnel reflection across both faces in either draw order.
        float authored=clamp(c.a,0.,1.);
        float opacity=authored*mix(.16,1.,smoothstep(.42,.68,authored));
        bool shell=(surface&64u)!=0u;
        float coverage=shell?opacity*(2.-opacity):opacity;
        float alpha=paneReflectance+(1.-paneReflectance)*coverage;
        // A slightly denser green edge at grazing angles. Preserve the
        // authored transmission, the reflection and all silhouette alpha.
        float path=smoothstep(.10,.82,paneReflectance);
        c.rgb*=mix(vec3(1.),vec3(.886,.991,.964),path);
        c.rgb=mix(c.rgb,incoming,paneReflectance/alpha);
        c.a=shell?1.-sqrt(1.-paneReflectance)*(1.-opacity):alpha;
    }else if(replaceEnv&&solidIce){
        c.rgb=mix(c.rgb,incoming,gloss*(.22+.48*source.a));
    }else if(replaceEnv&&mode==16u){
        c.rgb=mix(c.rgb,incoming,.5*gloss*(.22+.48*source.a));
    }else if(replaceEnv&&layers==8u){
        c.rgb=mix(c.rgb,incoming*(.78+.22*source.rgb),reflectionWeight);
    }else if(replaceEnv&&!caustics&&mode<3u)c.rgb=mix(c.rgb,incoming,reflectionWeight*(.22+.48*source.a));
    // Keep detail in the brightest molten texels instead of clipping
    // most of the red channel before the glow filter.
    if((surface&4u)!=0u)c.rgb=diffuse+diffuse*(1.-diffuse)*.35;
    // Only the two coloured insert tiles on the concert hardware atlas.
    if((surface&(67108864u|33554432u))==(67108864u|33554432u)&&
       sampleUV.x>.5&&sampleUV.y>.5&&sampleUV.y<.75)
        c.rgb=max(c.rgb,source.rgb*1.12);
    if((surface&8u)!=0u)c.rgb=mix(c.rgb,source.rgb*1.35,source.a);
    if((surface&128u)!=0u)c.rgb=source.rgb+source.rgb*(1.-source.rgb)*.65;
    if((surface&512u)!=0u){
        // Link power scrolls through two offset texture layers. Retain
        // dark eddies without leaving black voids in the luminous tube.
        vec3 pulse=source.rgb+auxiliary.rgb;
        vec3 plasma=vec3(.015,.39,.01)+min(vec3(.985,.61,.99),pulse*vec3(1.25,.62,1.25));
        c.rgb=mix(c.rgb,plasma,.5);
    }
    uint ammoId=simple?0u:(style.z>>2u)&15u;
    if(ammoId!=0u)c.rgb=ammoSurface(ammoId,sampleUV,source.rgb,c.rgb);
    if((surface&1024u)!=0u&&ammoId==0u){
        float intensity=sqrt(clamp(source.g,0.,1.));
        vec3 goo=vec3(.62*source.r,.45+.55*intensity,.44*source.b);
        // The charging piston uses BRInnerGoo. Boost only the green
        // texels, leaving the glass, piston housing and world untouched.
        float gain=(surface&65536u)!=0u?
                   smoothstep(.015,.12,source.g-max(source.r,source.b)):1.;
        c.rgb=mix(c.rgb,goo,gain);
    }
    if((surface&2048u)!=0u){
        // Respect particle tint and distance fade. Black additive texels
        // must remain black to avoid a visible billboard rectangle.
        c.g+=max(0.,1.-c.g)*smoothstep(0.,.52,c.g)*.85;
    }
    if((surface&32768u)!=0u){
        // Boost the corona without illuminating the black part of
        // the bolt texture. Keep the emitter's fade and alpha intact.
        vec3 bright=1.-pow(1.-clamp(c.rgb,0.,1.),vec3(2.1,2.7,3.8));
        c.rgb=mix(c.rgb,bright,.5);
    }
    if((surface&8192u)!=0u){
        // The blue strips share SuperkegSkin with neutral metal fittings.
        float strip=smoothstep(.08,.31,source.b-max(source.r,source.g));
        c.rgb+=(1.-c.rgb)*vec3(.11,.52,.94)*strip;
    }
#ifdef RAY_SURFACE
    // Independent points reflected by first-person, dropped and carried
    // weapons. Preserve the authored roughness and any dark gloss mask.
    if((surface&256u)!=0u)c.rgb+=max(vec3(0.),1.-c.rgb)*weaponGlints;
    if(lightningSight&&(layers&4u)!=0u)sight.rgb*=.92+.08*auxiliary.a;
    if(scope||magnifier)c.rgb=mix(c.rgb,sight.rgb,sight.a);
#endif
    // UE2 uses GREATER. A transparent texel with AlphaRef=0 must not write
    // depth or hide the terrain behind a nominally invisible shadow sheet.
    if(!continuous&&!motionPool&&!((water?source.a:c.a)>lightUV.w))discard;
    if((surface&16u)!=0u){
        float amount=clamp((abs(now.w)-fogData.x)*fogData.y,0.,1.);
        vec3 haze=unpackUnorm4x8(uint(fogData.z)).rgb;
        uint blend=water?2u:(floatBitsToUint(fogData.w)>>26)-1u;
        if(blend==4u||blend==5u||blend==6u||blend==9u)haze=vec3(0.);
        else if(blend==1u)haze=vec3(.5);
        else if(blend==3u||blend==8u)haze*=c.a;
        c.rgb=mix(clamp(c.rgb,0.,1.),haze,amount);
    }
    // Opaque molten rock reserves a low alpha value for the lighting
    // pass. It never affects coverage or transparent colour blending.
    if((surface&4u)!=0u)c.a=1./255.;
    albedo=c;
    // Raster jitter is applied via viewport only. DLSS expects unjittered
    // displacements from the current pixel to the previous frame, in pixels.
    // A previous point behind the eye or beyond the screen has no history.
    // Avoid feeding huge displacements (including FP16 overflow) to NGX.
    motion=vec2(0);
    // See Renderer::Impl::record. The scale follows the input resolution
    // across DLSS changes without specializing a full shader per size.
    uint dimensions=floatBitsToUint(fogData.w);
    vec2 motionScale=vec2(dimensions&8191u,(dimensions>>13)&8191u)+1.;
    if(nativeMark==0u && last.w>0.0001 && now.w>0.0001 && all(lessThanEqual(abs(last.xy),vec2(last.w))))
        motion=(last.xy/last.w-now.xy/now.w)*0.5*motionScale;
}
