// SPDX-License-Identifier: MPL-2.0
// One query pool for a group of ordered submissions. Read only once the
// existing frame fences have signaled, never wait on an individual query.
struct FrameTimes {
    enum Phase : unsigned {
        start,upload,targets,acceleration,world,indirect,lighting,decals,
        dlss,interpolation,exposure,hud,output,presentation,count
    };
    static constexpr unsigned capacity=64;
    VkQueryPool pool{};
    unsigned bits{},used{},samples{};
    float period{},lastGpu{};
    double sum[count]{};
    Phase labels[capacity]{};
    bool unavailable=false;

    template<class D> void begin(D& d,VkCommandBuffer cmd,bool enabled){
        used=0;
        if(!enabled||unavailable||!bits||period<=0)return;
        if(!pool){
            VkQueryPoolCreateInfo ci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            ci.queryType=VK_QUERY_TYPE_TIMESTAMP;ci.queryCount=capacity;
            if(d.CreateQueryPool(d.id,&ci,nullptr,&pool)!=VK_SUCCESS){
                unavailable=true;log("GPU timestamps unavailable");return;
            }
        }
        d.CmdResetQueryPool(cmd,pool,0,capacity);
        d.CmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,pool,used++);
    }
    template<class D> void mark(D& d,VkCommandBuffer cmd,Phase phase){
        if(!used||used>=capacity)return;
        labels[used]=phase;
        d.CmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,used++);
    }
    template<class D> void collect(D& d,bool profile){
        const unsigned n=std::exchange(used,0u);
        if(n<2)return;
        uint64_t ticks[capacity]{};
        if(d.GetQueryPoolResults(d.id,pool,0,n,sizeof(ticks),ticks,sizeof(*ticks),
                                 VK_QUERY_RESULT_64_BIT)!=VK_SUCCESS)return;
        const uint64_t mask=bits>=64?~uint64_t{}:(uint64_t(1)<<bits)-1;
        double total=0;
        for(unsigned i=1;i<n;++i){
            // A generated frame can wait for presentation between submits.
            if(labels[i]==start)continue;
            const double ms=double((ticks[i]-ticks[i-1])&mask)*period*1e-6;
            total+=ms;sum[labels[i]]+=ms;
        }
        lastGpu=float(total);
        sum[start]+=total;
        if(++samples==24){
            if(profile){
                static constexpr const char* names[]={
                    "total","upload","targets","accel","world","indirect","lighting",
                    "decals","SR","FG","exposure","HUD","output","presentCopy"};
                static_assert(std::size(names)==count);
                char line[512]{};size_t pos=0;
                for(unsigned i=0;i<count;++i)
                    pos+=size_t(std::snprintf(line+pos,sizeof(line)-pos," %s %.3f",names[i],sum[i]/samples));
                log("GPU timestamps (24 frames) ms:%s",line);
            }
            samples=0;std::fill_n(sum,count,0.);
        }
    }
};
