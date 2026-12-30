// SPDX-License-Identifier: MPL-2.0
// Output rate includes accepted real and interpolated swapchain presents.
// The display may still discard queued images (e.g. mailbox). A history
// reset can skip interpolation, so never multiply the engine FPS.
struct OutputRate {
    using Clock=std::chrono::steady_clock;
    Clock::time_point last{};
    uint32_t generation{},swapchain{},presents{},fps{};
    void sample(const utvk::Stats& stats,Clock::time_point now){
        if(!stats.generation){generation=fps=0;return;}
        // Match cur FPS cadence. BeginFrame sees the previous game
        // frame's completed queue submissions, including any skipped FG.
        const auto elapsed=now-last;
        const uint32_t count=stats.presents-presents; // wraps with the counter
        fps=0;
        if(generation==stats.generation&&swapchain==stats.swapchainBuilds&&
           elapsed>Clock::duration::zero()&&elapsed<=std::chrono::seconds(1)){
            const double rate=count/std::chrono::duration<double>(elapsed).count();
            if(rate<=UINT32_MAX)fps=uint32_t(rate);
        }
        generation=stats.generation;swapchain=stats.swapchainBuilds;
        presents=stats.presents;last=now;
    }
};

// Included inside urgl. The stock Canvas uses one atlas batch for several
// independent anchors, including the already centred weapon and score bars.
static unsigned centerHud(const utvk::Draw& d,utvk::Vertex* verts,const uint32_t* indices){
    if(!d.ui||d.target||d.x||d.y||!d.h||d.w*9<=d.h*16||d.mesh)return 0;
    const auto& m=d.current.column;
    if(m[1]||m[3]||m[4]||m[7]||m[11]||!m[0]||!m[15])return 0;
    // Geometry.inl expands each Canvas tile to six vertices, or compacts
    // its four corners in first-use order for an indexed list.
    const unsigned stride=d.indexCount?4:6;
    if(d.count%stride||(d.indexCount&&(!indices||d.indexCount!=d.count/4*6)))return 0;
    const int extra=d.w-d.h*16/9;
    const float units=2.f*m[15]/(d.w*m[0]);
    // Stock HudCDeathmatch places the second vehicle-health counter
    // about .36 screen heights from the edge and UDamage at .75 height.
    // Keep the central weapon strip outside these four corner regions.
    const float side=1.f-.8f*d.h/d.w;
    unsigned moved=0;
    for(unsigned i=0;i<d.count;i+=stride){
        if(d.indexCount){
            bool local=true;
            for(unsigned k=0;k<6;++k)local&=indices[i/4*6+k]-i<4;
            if(!local)continue;
        }
        float xmin=1.f,xmax=-1.f,ymin=1.f,ymax=-1.f;
        for(unsigned j=i;j<i+stride;++j){
            const auto& v=verts[j];
            const float x=(v.x*m[0]+v.z*m[8]+m[12])/m[15];
            const float y=(v.y*m[5]+v.z*m[9]+m[13])/m[15];
            xmin=std::min(xmin,x);xmax=std::max(xmax,x);
            ymin=std::min(ymin,y);ymax=std::max(ymax,y);
        }
        if(ymin<.33f&&ymax>-.33f)continue;
        // Move whole corner tiles in integer screen pixels. Leave centre
        // widgets, full-screen effects and world-space labels untouched.
        const int offset=xmax<=-side?extra/2:xmin>=side?extra/2-extra:0;
        if(!offset)continue;
        for(unsigned j=i;j<i+stride;++j)verts[j].x+=offset*units;
        ++moved;
    }
    return moved;
}
