// SPDX-License-Identifier: MPL-2.0
// Material IDs are assigned by the bridge only for the matching pickup
// section. Both raster and ray hits test the unlit, original texture.
// UV rectangles below are in 256-square WeaponSkins.AmmoPickups texels.
const uint ammoShock=1u, ammoLink=2u, ammoRocket=3u, ammoFlak=4u, ammoBio=5u;
const float ammoGain=.5;
bool ammoRegion(vec2 p,vec4 rect){
    return all(greaterThanEqual(p,rect.xy))&&all(lessThanEqual(p,rect.zw));
}
vec3 ammoTint(uint id){
    if(id==ammoRocket||id==ammoFlak)return vec3(1.,.075,.026);
    if(id==ammoShock)return vec3(.12,.75,1.);
    if(id==ammoLink)return vec3(1.,.75,.05);
    if(id==ammoBio)return vec3(.17,1.,.055);
    return vec3(0.);
}
vec3 ammoSurface(uint id,vec2 uv,vec3 source,vec3 lit){
    vec2 p=fract(uv)*256.;
    float strength=0.;
    if(id==ammoRocket){
        // Only the two upper panels. Excludes the striped rocket, handle,
        // edge bevel, front lock, printed warning and the red underside.
        if(ammoRegion(p,vec4(155.4,25.6,206.4,155.7)))
            strength=smoothstep(.05,.18,source.r-max(source.g,source.b));
    }else if(id==ammoShock){
        // The bright honeycomb cells approach white. Using saturation
        // alone makes the dark grid glow more than the cells themselves.
        if(!ammoRegion(p,vec4(41.,100.,63.,225.)))return lit;
        float cyan=min(source.g,source.b);
        float mask=smoothstep(.18,.50,cyan)*smoothstep(.02,.13,cyan-source.r);
        vec3 panel=source*vec3(.50,.90,.96)+ammoTint(id)*(.20*ammoGain*source.b);
        return mix(lit,max(lit,min(panel,vec3(1.))),mask);
    }else if(id==ammoLink){
        if(ammoRegion(p,vec4(222.,81.,233.,104.))||ammoRegion(p,vec4(194.,175.,205.,198.)))
            strength=smoothstep(.08,.38,min(source.r,source.g)-source.b);
    }else if(id==ammoFlak){
        vec4 dy=abs(vec4(p.y)-vec4(98.5,110.5,191.5,204.5));
        if(p.x>=49.&&p.x<=70.&&min(min(dy.x,dy.y),min(dy.z,dy.w))<=3.)
            strength=smoothstep(.12,.36,source.r-max(source.g,source.b));
    }else if(id==ammoBio){
        // Only the inner fluid section of BRPickupC, never the metal cage.
        float mask=smoothstep(.015,.12,source.g-max(source.r,source.b));
        vec3 goo=vec3(.62*source.r,.45+.55*sqrt(clamp(source.g,0.,1.)),.44*source.b);
        return mix(lit,goo,ammoGain*.25*mask);
    }
    return lit+max(vec3(0.),1.-lit)*ammoTint(id)*(.56*ammoGain*strength);
}
