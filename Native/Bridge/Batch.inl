// SPDX-License-Identifier: MPL-2.0
// Called after motion matching. The bridge appends disjoint vertex/index
// ranges. Only consecutive triangle lists can join, in submission order.
static bool canJoin(const utvk::Draw& a,const utvk::Draw& b){
    if(a.mesh||b.mesh||!a.count||!b.count||a.clearDepth||a.clearColor||a.clearStencil||b.clearDepth||b.clearColor||b.clearStencil||
       a.first+a.count!=b.first||a.texture!=b.texture||a.lightmap!=b.lightmap||
       a.layers!=b.layers||a.ammo!=b.ammo||a.target!=b.target||a.opacity!=b.opacity||a.specular!=b.specular||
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
static void groupDraws(std::vector<utvk::Draw>& draws,std::vector<uint32_t>& indices){
    size_t kept=0;
    for(size_t i=0;i<draws.size();++i){
        const auto& next=draws[i];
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
}
