    // The UE2 precache step provides textures but no final depth/stencil or
    // blend state. Build common world and ray variants while the map
    // loads, sharing the device's internally synchronized Vulkan cache.
    struct WarmJob {
        Draw draw{};
        unsigned material{};
        bool canvas{},nativeMark{},rigid{};
        uint64_t key{};
        std::atomic<bool> requested{};
        std::atomic<VkPipeline> ready{};
    };
    WarmJob warm[88]{};
    std::future<void> compilers[2];
    std::atomic<bool> stopping{};
    unsigned warmCount{},warmHits{},syncPipelines{};
    double pipelineTime{},peakPipeline{};
    bool profilePipelines=std::getenv("UTVK_PROFILE")!=nullptr;

    void startWarmup(){
        const auto active=settings();
        auto add=[&](unsigned blend,unsigned mat,bool early=false,bool simple=false,
                     bool canvas=false,bool nativeMark=false,bool cover=false,bool rigid=false){
            Draw b{};
            b.blend=blend;b.opaqueCoverage=early;b.coverInstance=cover;
            if(!simple)b.layers=Draw::TextureAlpha;
            auto& w=warm[warmCount++];
            w.draw=b;w.material=mat;w.canvas=canvas;w.nativeMark=nativeMark;
            w.rigid=rigid;
            w.key=pipelineKey(b,mat,canvas,nativeMark,rigid);
        };
        // Same programs for every level. Dynamic surface parameters and
        // depth/stencil state keep the list independent of UE2 materials.
        add(2,0,false,false,true);
        add(0,0,false,true);
        add(0,0);
        add(2,0);
        const bool rays=rayFrag&&(active.reflections||active.rtgi);
        if(rays){
            add(0,2,true,true);
            add(0,1,true);
            add(0,1);
            add(2,1);
        }
        add(1,0,false,false,false,true);
        for(unsigned b:{4u,3u,1u,9u,7u})add(b,0);
        add(6,0);
        add(5,0);
        add(6,0,false,false,true);
        if(rays){
            for(unsigned b:{1u,3u,4u,5u,6u,9u})add(b,1);
        }
        add(2,0,false,false,false,false,true);
        if(rays)add(2,2,false,false,false,false,true);
        add(0,0,false,true,false,false,false,true);
        if(rays)add(0,2,true,true,false,false,false,true);
        if(!warmCount)return;
        for(unsigned k=0;k<std::size(compilers);++k){
            try{
                compilers[k]=std::async(std::launch::async,[this,k]{
                    for(unsigned i=k;i<warmCount&&!stopping;i+=std::size(compilers)){
                        auto& w=warm[i];
                        if(!w.requested)w.ready=createGraphics(w.draw,w.material,w.canvas,w.nativeMark,w.rigid);
                    }
                });
            }catch(const std::exception&){break;} // synchronous fallback remains available
        }
    }
    VkPipeline takeWarmPipeline(uint64_t key){
        // Only on a miss. Never block a frame waiting for a worker and never
        // mutate the render thread's pipeline map from a compiler thread.
        for(unsigned i=0;i<warmCount;i++)if(warm[i].key==key){
            warm[i].requested=true;
            auto result=warm[i].ready.exchange(VK_NULL_HANDLE);
            if(result)++warmHits;
            return result;
        }
        return VK_NULL_HANDLE;
    }
    void stopWarmup(){
        stopping=true;
        for(auto& worker:compilers)if(worker.valid()){
            try{worker.get();}
            catch(const std::exception& e){log("Pipeline warmup stopped: %s",e.what());}
        }
        for(auto& w:warm)if(auto p=w.ready.load())d.DestroyPipeline(d.id,p,nullptr);
        if(profilePipelines)log("Graphics pipelines: %u prebuilt hits, %u synchronous, %.2f ms total synchronous, %.2f ms max",
                               warmHits,syncPipelines,pipelineTime,peakPipeline);
    }
