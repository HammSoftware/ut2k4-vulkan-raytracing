namespace sr {
// One NGX feature per render device. The opaque pass writes the three
// input attachments directly. No image-space motion estimation is used.
struct State {
    Providers other;
    Info data;
    NVSDK_NGX_Parameter* params{};
    NVSDK_NGX_Handle* feature{};
    bool initialized{},history{},resetFrame{};
    Surface output;
    VkExtent3D full{},low{};
    unsigned completed{},sequence{};
    std::chrono::steady_clock::time_point prev{};
    bool ok(NVSDK_NGX_Result r,const char* op){
        if(!NVSDK_NGX_FAILED(r))return true;
        log("NVIDIA DLSS %s failed: 0x%08x",op,r);return false;
    }
    void clear(Device& d){
        other.clearSR();
        std::lock_guard<std::mutex> guard(apiLock);
        if(feature)log("NVIDIA DLSS evaluations %u",completed);
        if(feature)NVSDK_NGX_VULKAN_ReleaseFeature(feature);
        if(output.view)d.DestroyImageView(d.id,output.view,nullptr);
        if(output.img)d.DestroyImage(d.id,output.img,nullptr);
        if(output.mem)d.FreeMemory(d.id,output.mem,nullptr);
        output={};feature=nullptr;history=false;sequence=0;completed=0;x=y=0;
    }
    void release(Device& d){
        std::lock_guard<std::mutex> guard(apiLock);
        if(params)NVSDK_NGX_VULKAN_DestroyParameters(params);
        if(initialized)NVSDK_NGX_VULKAN_Shutdown1(d.id);
    }
    unsigned discover(Device& d){
        StartupTimer startup;
        std::lock_guard<std::mutex> guard(apiLock);
        full={d.width,d.height,1};low=full;
        if(other.intel||other.amd)return other.discover(d,full);
        if(!ok(NVSDK_NGX_VULKAN_Init_with_ProjectID(project,NVSDK_NGX_ENGINE_TYPE_CUSTOM,engine,data.path,
            d.instance,d.gpu,d.id,d.gi,d.get,&data.common),"init"))return false;
        initialized=true;
        startup.step("NGX init");
        if(!ok(NVSDK_NGX_VULKAN_GetCapabilityParameters(&params),"capabilities")||!params)return false;
        startup.step("NGX capabilities");
        int available=0,update=0;
        params->Get(NVSDK_NGX_Parameter_SuperSampling_Available,&available);
        params->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver,&update);
        if(!available||update){log("NVIDIA DLSS available=%d driver update=%d",available,update);return false;}
        unsigned supported=0;
        auto test=[&](NVSDK_NGX_PerfQuality_Value quality,unsigned bit){
            unsigned w=0,h=0,mx=0,my=0,nx=0,ny=0;float sharp=0;
            auto result=NGX_DLSS_GET_OPTIMAL_SETTINGS(params,full.width,full.height,quality,
                &w,&h,&mx,&my,&nx,&ny,&sharp);
            if(!NVSDK_NGX_FAILED(result)&&w&&h&&w<=full.width&&h<=full.height)
                supported|=bit;
        };
        test(NVSDK_NGX_PerfQuality_Value_MaxQuality,menu::Quality);
        test(NVSDK_NGX_PerfQuality_Value_Balanced,menu::Balanced);
        test(NVSDK_NGX_PerfQuality_Value_MaxPerf,menu::Performance);
        test(NVSDK_NGX_PerfQuality_Value_DLAA,menu::DLAA);
        return supported;
    }
    bool setup(Device& d,VkCommandBuffer cmd){
        std::lock_guard<std::mutex> guard(apiLock);
        low=full;
        const auto mode=d.opt.resolution;
        if(other.amd||other.intel){
            low=other.sizes[unsigned(mode)];
            if(!low.width||!low.height||!other.createSR(d,full,mode))return false;
            log("%s: %ux%u -> %ux%u",other.intel?"Intel XeSS":"AMD FSR",low.width,low.height,full.width,full.height);
            return surface(d,output,full,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_STORAGE_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
        }
        const auto quality=mode==Quality::DLAA?NVSDK_NGX_PerfQuality_Value_DLAA:
            mode==Quality::Performance?NVSDK_NGX_PerfQuality_Value_MaxPerf:
            mode==Quality::Balanced?NVSDK_NGX_PerfQuality_Value_Balanced:NVSDK_NGX_PerfQuality_Value_MaxQuality;
        unsigned mx,my,nx,ny;float sharp=0;
        if(quality!=NVSDK_NGX_PerfQuality_Value_DLAA &&
            !ok(NGX_DLSS_GET_OPTIMAL_SETTINGS(params,full.width,full.height,quality,
                &low.width,&low.height,&mx,&my,&nx,&ny,&sharp),"resolution"))return false;
        if(!low.width||!low.height||low.width>full.width||low.height>full.height)return false;
        if(!surface(d,output,full,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_STORAGE_BIT,VK_IMAGE_ASPECT_COLOR_BIT))return false;
        NVSDK_NGX_DLSS_Create_Params cp{};
        cp.Feature={low.width,low.height,full.width,full.height,quality};
        cp.InFeatureCreateFlags=NVSDK_NGX_DLSS_Feature_Flags_MVLowRes|NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
        if(!ok(NGX_VULKAN_CREATE_DLSS_EXT1(d.id,cmd,1,1,&feature,params,&cp),"create")||!feature)return false;
        log("DLSS with native motion vectors: %ux%u -> %ux%u",low.width,low.height,full.width,full.height);
        return true;
    }
    static float halton(unsigned i,unsigned base){
        float f=1,v=0;while(i){f/=base;v+=f*(i%base);i/=base;}return v-.5f;
    }
    float x{},y{};
    void begin(){
        const unsigned phases=std::max(8u,8u*full.width*full.width/(low.width*low.width));
        unsigned i=(sequence++%phases)+1;
        x=halton(i,2);y=halton(i,3);
    }
    bool evaluate(Device& d,VkCommandBuffer cmd,Surface& color,Surface& z,Surface& velocity,bool cut,const RayScene* scene){
        auto now=std::chrono::steady_clock::now();
        float ms=std::chrono::duration<float,std::milli>(now-prev).count();
        bool reset=cut||!history||ms>180.f;
        resetFrame=reset;
        prev=now;
        if(other.amd||other.intel){
            other.delta=reset?16.f:ms;
            if(!other.resolve(cmd,color,z,velocity,output,full,low,x,y,scene,reset))return false;
            history=true;++completed;return true;
        }
        constexpr auto c=VK_IMAGE_ASPECT_COLOR_BIT;
        auto resource=[](Surface& a,VkFormat format,VkExtent3D size,VkImageAspectFlags mask,bool write){
            return NVSDK_NGX_Create_ImageView_Resource_VK(a.view,a.img,{mask,0,1,0,1},format,size.width,size.height,write);
        };
        auto in=resource(color,VK_FORMAT_R8G8B8A8_UNORM,low,c,false),out=resource(output,VK_FORMAT_R8G8B8A8_UNORM,full,c,true);
        auto zb=resource(z,VK_FORMAT_D32_SFLOAT_S8_UINT,low,VK_IMAGE_ASPECT_DEPTH_BIT,false),mv=resource(velocity,VK_FORMAT_R16G16_SFLOAT,low,c,false);
        NVSDK_NGX_VK_DLSS_Eval_Params eval{};
        eval.Feature.pInColor=&in;eval.Feature.pInOutput=&out;
        eval.pInDepth=&zb;eval.pInMotionVectors=&mv;
        eval.InMVScaleX=eval.InMVScaleY=1.f;eval.InRenderSubrectDimensions={low.width,low.height};
        // The viewport itself is translated by (+x,+y) render pixels.
        // Motion vectors exclude that translation. Report the same sign to NGX.
        eval.InJitterOffsetX=x;eval.InJitterOffsetY=y;
        eval.InReset=reset;eval.InFrameTimeDeltaInMsec=reset?16.f:ms;
        std::lock_guard<std::mutex> guard(apiLock);
        if(!ok(NGX_VULKAN_EVALUATE_DLSS_EXT(cmd,feature,params,&eval),"evaluate"))return false;
        history=true;
        ++completed;
        return true;
    }
};
}
