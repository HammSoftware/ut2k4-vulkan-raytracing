// SPDX-License-Identifier: MPL-2.0
// Called after motion matching. The bridge appends disjoint vertex/index
// ranges. Only consecutive triangle lists can join, in submission order.
static bool canJoin(const utvk::Draw& a,const utvk::Draw& b){
    if(a.mesh||b.mesh||!a.count||!b.count||a.clearDepth||a.clearColor||a.clearStencil||b.clearDepth||b.clearColor||b.clearStencil||
       a.first+a.count!=b.first||a.texture!=b.texture||a.lightmap!=b.lightmap||
       a.layers!=b.layers||a.ammo!=b.ammo||a.finish!=b.finish||a.target!=b.target||a.opacity!=b.opacity||a.specular!=b.specular||
       a.surface!=b.surface||a.fog!=b.fog||
       a.blend!=b.blend||a.cull!=b.cull||a.ui!=b.ui||
       a.zWrite!=b.zWrite||a.zTest!=b.zTest||a.depthBias!=b.depthBias||
       a.environment!=b.environment||a.relight!=b.relight||a.bakedShadow!=b.bakedShadow||
       a.opaqueCoverage!=b.opaqueCoverage||a.staticProjector!=b.staticProjector||
       a.emissive!=b.emissive||a.x!=b.x||a.y!=b.y||a.w!=b.w||a.h!=b.h)return false;
    if(bool(a.indexCount)!=bool(b.indexCount)||(a.indexCount&&a.firstIndex+a.indexCount!=b.firstIndex)||
       ((a.layers&utvk::Draw::LayerMode)&&a.firstLayer+a.count!=b.firstLayer))return false;
    return a.compare==b.compare&&a.failOp==b.failOp&&a.zFailOp==b.zFailOp&&a.passOp==b.passOp&&
           a.stencilRef==b.stencilRef&&a.stencilMask==b.stencilMask&&a.stencilWrite==b.stencilWrite&&
           !std::memcmp(&a.current,&b.current,sizeof(a.current))&&
           !std::memcmp(&a.previous,&b.previous,sizeof(a.previous));
}
// UE2 sometimes submits whole static sections spanning multiple BSP leaves.
// Test each placement in the exact homogeneous clip space of world.vert.
// No depth assumptions (depth clamp and custom projection matrices). The
// tolerance scales with the operands, including cancellation near the eye.
static bool outsideView(const utvk::Draw& draw){
    if(!draw.mesh||!draw.mesh->bounded||draw.ui||draw.target||draw.environment||
       draw.clearColor||draw.clearDepth||draw.clearStencil||draw.staticProjector||
       (draw.surface&utvk::Draw::HotSurface)||(!draw.opaqueCoverage&&!draw.coverInstance))return false;
    const auto& m=draw.current.column;
    const auto& a=*draw.mesh;
    // Include a guard band for the subpixel jitter in a reconstructed
    // viewport. Small or unspecified viewports stay on the normal path.
    if(draw.w<64||draw.h<64)return false;
    for(unsigned axis=0;axis<2;++axis)for(float sign:{-1.f,1.f}){
        const float guard=1.f+8.f/float(axis?draw.h:draw.w);
        float maxPlane=guard*m[15]+sign*m[12+axis];
        float magnitude=1.f+std::abs(m[15])+std::abs(m[12+axis]);
        for(unsigned j=0;j<3;++j){
            const auto x=m[4*j+axis],w=m[4*j+3],coef=guard*w+sign*x;
            maxPlane+=coef*(coef>0?a.high[j]:a.low[j]);
            magnitude+=(std::abs(x)+std::abs(w))*std::max(std::abs(a.low[j]),std::abs(a.high[j]));
        }
        if(maxPlane < -0.00001f*magnitude)return true;
    }
    return false;
}
static size_t groupDraws(std::vector<utvk::Draw>& draws,std::vector<uint32_t>& indices){
    size_t kept=0;
    size_t culled=0;
    for(size_t i=0;i<draws.size();++i){
        const auto& next=draws[i];
        // Keep the first draw so the renderer always sees a complete frame.
        // Motion, lights, ray geometry and off-screen reflections have already
        // been collected. Only the main raster submission can be omitted.
        if(kept&&outsideView(next)){++culled;continue;}
        if(kept&&canJoin(draws[kept-1],next)){
            auto& dst=draws[kept-1];
            for(uint32_t j=0;j<next.indexCount;++j)indices[next.firstIndex+j]+=dst.count;
            dst.count+=next.count;
            dst.indexCount+=next.indexCount;
        }else{
            if(kept!=i)draws[kept]=next;
            ++kept;
        }
    }
    draws.resize(kept);
    return culled;
}
