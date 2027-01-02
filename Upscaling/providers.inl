// SPDX-License-Identifier: MPL-2.0
// Temporal providers for the selected physical device. No import-library
// dependency: a missing runtime must not prevent the game from starting.
namespace sr {
struct Library {
    HMODULE handle{};
    Library()=default;
    Library(const Library&)=delete;
    ~Library(){if(handle)FreeLibrary(handle);}
    bool open(const wchar_t* name){
        wchar_t path[32768];
        HMODULE owner{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&logLock),&owner))return false;
        DWORD n=GetModuleFileNameW(owner,path,_countof(path));
        if(!n||n>=_countof(path))return false;
        std::wstring file(path,n);
        file.resize(file.find_last_of(L"\\/")+1);
        handle=LoadLibraryExW((file+name).c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!handle)log("Cannot load %ls (%lu)",name,GetLastError());
        return !!handle;
    }
    template<class T>bool symbol(T& ptr,const char* name){
        ptr=reinterpret_cast<T>(GetProcAddress(handle,name));
        return !!ptr;
    }
};
struct Providers {
    Library xe,ffx;
    bool intel{},amd{},xeReady{},ffxReady{};
    ffxContext upscale{},generation{};
    xess_context_handle_t context{};
    uint64_t frame{};
    VkExtent3D sizes[5]{};
    float delta=16;
    std::vector<const char*> instanceNames,deviceNames;
#define ENTRY(name) decltype(&::name) name{};
    ENTRY(ffxCreateContext) ENTRY(ffxDestroyContext) ENTRY(ffxQuery) ENTRY(ffxConfigure) ENTRY(ffxDispatch)
    ENTRY(xessVKGetRequiredInstanceExtensions) ENTRY(xessVKGetRequiredDeviceExtensions)
    ENTRY(xessVKGetRequiredDeviceFeatures) ENTRY(xessVKCreateContext) ENTRY(xessGetInputResolution)
    ENTRY(xessVKInit) ENTRY(xessVKExecute) ENTRY(xessDestroyContext)
#undef ENTRY
    static bool ok(int status,const char* what){
        if(status==0)return true;
        log("%s failed (%d)",what,status);return false;
    }
    template<class Info>
    static void extend(Info& info,std::vector<const char*>& all,const char* const* list,uint32_t count){
        for(uint32_t i=0;i<info.enabledExtensionCount;++i)all.push_back(info.ppEnabledExtensionNames[i]);
        for(uint32_t i=0;i<count;++i)
            if(std::none_of(all.begin(),all.end(),[&](const char* n){return !strcmp(n,list[i]);}))all.push_back(list[i]);
        info.enabledExtensionCount=uint32_t(all.size());info.ppEnabledExtensionNames=all.data();
    }
    // Before there is an instance there is no selected physical device.
    // Ask XeSS only for instance requirements. Never let it veto Vulkan.
    bool instance(VkInstanceCreateInfo& ci){
#define XE(name) xe.symbol(name,#name)
        if(!xe.open(L"libxess.dll")||!(XE(xessVKGetRequiredInstanceExtensions)&&XE(xessVKGetRequiredDeviceExtensions)
          &&XE(xessVKGetRequiredDeviceFeatures)&&XE(xessVKCreateContext)&&XE(xessGetInputResolution)
          &&XE(xessVKInit)&&XE(xessVKExecute)&&XE(xessDestroyContext)))return false;
#undef XE
        uint32_t count=0,minVersion=0;const char*const* list=nullptr;
        if(!ok(xessVKGetRequiredInstanceExtensions(&count,&list,&minVersion),"XeSS instance requirements")
            ||minVersion>ci.pApplicationInfo->apiVersion)return false;
        extend(ci,instanceNames,list,count);
        return xeReady=true;
    }
    void select(uint32_t vendor,VkPhysicalDeviceFeatures2& caps,VkPhysicalDeviceVulkan12Features& v12){
        amd=vendor==menu::amdVendor;intel=vendor==menu::intelVendor;
        if(!amd&&!intel)return;
        // The FSR Vulkan backend uses extended storage formats and dynamic
        // descriptor indexing. All supported core features are enabled by the renderer.
        if(!caps.features.shaderStorageImageExtendedFormats||!v12.descriptorIndexing)return;
#define FFX(name) ffx.symbol(name,#name)
        ffxReady=ffx.open(L"amd_fidelityfx_vk.dll")&&FFX(ffxCreateContext)&&FFX(ffxDestroyContext)
              &&FFX(ffxConfigure)&&FFX(ffxDispatch)&&FFX(ffxQuery);
#undef FFX
    }
    bool device(Device& d,VkDeviceCreateInfo& ci){
        uint32_t count=0;const char*const* list=nullptr;
        if(!ok(xessVKGetRequiredDeviceExtensions(d.instance,d.gpu,&count,&list),"XeSS device extensions"))return false;
        void* features=const_cast<void*>(ci.pNext);
        if(!ok(xessVKGetRequiredDeviceFeatures(d.instance,d.gpu,&features),"XeSS device features"))return false;
        ci.pNext=features;
        extend(ci,deviceNames,list,count);
        return true;
    }
    static xess_quality_settings_t quality(Quality q){
        return q==Quality::DLAA?XESS_QUALITY_SETTING_AA:q==Quality::Balanced?XESS_QUALITY_SETTING_BALANCED:
               q==Quality::Performance?XESS_QUALITY_SETTING_PERFORMANCE:XESS_QUALITY_SETTING_QUALITY;
    }
    static ffxCreateBackendVKDesc backend(Device& d){
        return {{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK},d.id,d.gpu,d.get};
    }
    bool createSR(Device& d,VkExtent3D full,Quality mode){
        if(intel){
            if(!context&&!ok(xessVKCreateContext(d.instance,d.gpu,d.id,&context),"XeSS context"))return false;
            xess_vk_init_params_t init{};
            init.outputResolution={full.width,full.height};init.qualitySetting=quality(mode);
            init.initFlags=XESS_INIT_FLAG_LDR_INPUT_COLOR;
            return ok(xessVKInit(context,&init),"XeSS initialization");
        }
        auto vk=backend(d);
        ffxCreateContextDescUpscale desc{{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE,&vk.header}};
        desc.maxRenderSize=desc.maxUpscaleSize={full.width,full.height};
        desc.flags=FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
        return ok(ffxCreateContext(&upscale,&desc.header,nullptr),"FSR context");
    }
    void clearSR(){
        if(context){xessDestroyContext(context);context=nullptr;}
        if(upscale){ffxDestroyContext(&upscale,nullptr);upscale=nullptr;}
    }
    bool createFG(Device& d,VkExtent3D full,VkExtent3D low){
        auto vk=backend(d);
        ffxCreateContextDescFrameGeneration desc{{FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION,&vk.header}};
        desc.displaySize={full.width,full.height};desc.maxRenderSize={low.width,low.height};
        desc.backBufferFormat=FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
        frame=0;
        return ok(ffxCreateContext(&generation,&desc.header,nullptr),"FSR frame generation context");
    }
    void clearFG(){
        if(generation){ffxDestroyContext(&generation,nullptr);generation=nullptr;}
    }
    unsigned discover(Device& d,VkExtent3D full){
        if((intel&&!xeReady)||(amd&&!ffxReady))return 0;
        if(intel){
            if(!ok(xessVKCreateContext(d.instance,d.gpu,d.id,&context),"XeSS device check")){clearSR();return 0;}
        }else if(!createSR(d,full,Quality::Quality)){clearSR();return 0;}
        unsigned modes=0;
        auto check=[&](Quality q,unsigned bit,unsigned preset){
            VkExtent3D low{0,0,1};
            if(intel){
                xess_2d_t in{},out{full.width,full.height};
                if(!ok(xessGetInputResolution(context,&out,quality(q),&in),"XeSS resolution"))return;
                low.width=in.x;low.height=in.y;
            }else if(q==Quality::DLAA)low=full;
            else{
                ffxQueryDescUpscaleGetRenderResolutionFromQualityMode query{
                    {FFX_API_QUERY_DESC_TYPE_UPSCALE_GETRENDERRESOLUTIONFROMQUALITYMODE},
                    full.width,full.height,preset,&low.width,&low.height};
                if(!ok(ffxQuery(&upscale,&query.header),"FSR resolution"))return;
            }
            if(!low.width||!low.height||low.width>full.width||low.height>full.height)return;
            if(q==Quality::DLAA&&(low.width!=full.width||low.height!=full.height))return;
            sizes[unsigned(q)]=low;modes|=bit;
        };
        check(Quality::Quality,menu::Quality,FFX_UPSCALE_QUALITY_MODE_QUALITY);
        check(Quality::Balanced,menu::Balanced,FFX_UPSCALE_QUALITY_MODE_BALANCED);
        check(Quality::Performance,menu::Performance,FFX_UPSCALE_QUALITY_MODE_PERFORMANCE);
        check(Quality::DLAA,menu::DLAA,0);
        clearSR();
        if(modes&&ffxReady){
            if(createFG(d,full,full))modes|=menu::Frame2x;
            clearFG();
        }
        log("%s Vulkan capability mask %u",intel?"Intel XeSS":"AMD FSR",modes);
        return modes;
    }
    static FfxApiResource resource(Surface& surface,VkExtent3D size,VkFormat format,bool output=false){
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType=VK_IMAGE_TYPE_2D;ci.extent=size;ci.format=format;
        ci.mipLevels=ci.arrayLayers=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.usage=output?VK_IMAGE_USAGE_STORAGE_BIT:VK_IMAGE_USAGE_SAMPLED_BIT;
        auto desc=ffxApiGetImageResourceDescriptionVK(surface.img,ci,0);
        return ffxApiGetResourceVK(surface.img,desc,output?FFX_API_RESOURCE_STATE_UNORDERED_ACCESS:
                                                           FFX_API_RESOURCE_STATE_COMPUTE_READ);
    }
    template<class T>
    void inputs(T& args,VkCommandBuffer cmd,Surface& z,Surface& motion,VkExtent3D low,float x,float y,const RayScene* scene){
        args.commandList=cmd;
        args.depth=resource(z,low,VK_FORMAT_D32_SFLOAT_S8_UINT);
        args.motionVectors=resource(motion,low,VK_FORMAT_R16G16_SFLOAT);
        args.motionVectorScale={1.f,1.f};args.jitterOffset={x,y};
        args.renderSize={low.width,low.height};args.frameTimeDelta=delta;
        args.cameraNear=1.f;args.cameraFar=1000000.f;args.viewSpaceToMetersFactor=0.02f;
        args.cameraFovAngleVertical=2*std::atan(float(low.height)/low.width);
        if(scene){
            const auto& m=scene->projection.column;
            if(m[11]&&m[5]&&m[10]&&m[14]){
                args.cameraNear=std::abs(m[14]/m[10]);
                if(m[10]>1.f)args.cameraFar=std::abs(m[14]/(m[10]-1.f));
                args.cameraFovAngleVertical=2*std::atan(1.f/std::abs(m[5]));
            }
        }
    }
    bool resolve(VkCommandBuffer cmd,Surface& color,Surface& z,Surface& motion,Surface& out,
                 VkExtent3D full,VkExtent3D low,float x,float y,const RayScene* scene,bool reset){
        if(intel){
            auto view=[](Surface& a,VkExtent3D size,VkFormat format,VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT){
                return xess_vk_image_view_info{a.view,a.img,{aspect,0,1,0,1},format,size.width,size.height};
            };
            xess_vk_execute_params_t p{};
            p.colorTexture=view(color,low,VK_FORMAT_R8G8B8A8_UNORM);
            p.velocityTexture=view(motion,low,VK_FORMAT_R16G16_SFLOAT);
            p.depthTexture=view(z,low,VK_FORMAT_D32_SFLOAT_S8_UINT,VK_IMAGE_ASPECT_DEPTH_BIT);
            p.outputTexture=view(out,full,VK_FORMAT_R8G8B8A8_UNORM);
            p.inputWidth=low.width;p.inputHeight=low.height;
            // XeSS expresses positive jitter in Y up, our Vulkan viewport in Y down.
            p.jitterOffsetX=x;p.jitterOffsetY=-y;p.exposureScale=1.f;p.resetHistory=reset;
            return ok(xessVKExecute(context,cmd,&p),"XeSS execute");
        }
        ffxDispatchDescUpscale p{{FFX_API_DISPATCH_DESC_TYPE_UPSCALE}};
        inputs(p,cmd,z,motion,low,x,y,scene);
        p.color=resource(color,low,VK_FORMAT_R8G8B8A8_UNORM);
        p.output=resource(out,full,VK_FORMAT_R8G8B8A8_UNORM,true);
        p.upscaleSize={full.width,full.height};p.reset=reset;p.preExposure=1.f;
        p.flags=FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
        return ok(ffxDispatch(&upscale,&p.header),"FSR upscale");
    }
    // Use the existing presentation loop and submit just one intermediate
    // image. The HUD, graph and weapon are composited separately afterwards.
    bool interpolate(VkCommandBuffer cmd,Surface& color,Surface& z,Surface& motion,Surface& out,
                     VkExtent3D full,VkExtent3D low,float x,float y,const RayScene& scene,bool reset){
        ffxConfigureDescFrameGeneration cfg{{FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION}};
        cfg.frameGenerationEnabled=true;
        cfg.flags=FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
        cfg.generationRect.width=full.width;cfg.generationRect.height=full.height;
        cfg.frameID=++frame;
        if(!ok(ffxConfigure(&generation,&cfg.header),"FSR FG configure"))return false;
        ffxDispatchDescFrameGenerationPrepare prep{{FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE}};
        inputs(prep,cmd,z,motion,low,x,y,&scene);prep.frameID=frame;
        if(!ok(ffxDispatch(&generation,&prep.header),"FSR FG prepare"))return false;
        ffxDispatchDescFrameGeneration p{{FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION}};
        p.commandList=cmd;p.frameID=frame;p.numGeneratedFrames=1;p.reset=reset;
        p.presentColor=resource(color,full,VK_FORMAT_R8G8B8A8_UNORM);
        p.outputs[0]=resource(out,full,VK_FORMAT_R8G8B8A8_UNORM,true);
        p.generationRect=cfg.generationRect;
        p.backbufferTransferFunction=FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        p.minMaxLuminance[1]=80.f;
        return ok(ffxDispatch(&generation,&p.header),"FSR FG dispatch");
    }
};
}
