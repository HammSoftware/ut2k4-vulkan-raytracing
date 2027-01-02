    // Queue all presentations of one simulation tick on the same queue.
    // Barriers order image reuse between parts. Only the next CPU write,
    // pool reset or readback needs to wait for the whole group.
    unsigned pendingSubmissions=0;
    void finishFrame(){
        if(!pendingSubmissions)return;
        auto start=profiling?Tick::now():Tick::time_point{};
        VK_CHECK(d.WaitForFences(d.id,pendingSubmissions,fences,VK_TRUE,15'000'000'000ull));
        if(profiling)fenceTime+=Tick::now()-start;
        d.times.collect(d,profiling);
        pendingSubmissions=0;
    }
    void begin(){
        finishFrame();
        beginPart();
    }
    void beginPart(){
        require(pendingSubmissions<maxPresents,"Too many presentations in one frame");
        if(!pendingSubmissions)VK_CHECK(d.ResetCommandPool(d.id,pool,0));
        cmd=commands[pendingSubmissions];
        VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        info.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(d.BeginCommandBuffer(cmd,&info));
    }
    void submit(VkSemaphore wait={},VkSemaphore signal={},bool intermediate=false){
        VK_CHECK(d.EndCommandBuffer(cmd));
        const auto fence=fences[pendingSubmissions];
        VK_CHECK(d.ResetFences(d.id,1,&fence));
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};info.commandBufferCount=1;info.pCommandBuffers=&cmd;
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_TRANSFER_BIT;
        if(wait){info.waitSemaphoreCount=1;info.pWaitSemaphores=&wait;info.pWaitDstStageMask=&stage;}
        if(signal){info.signalSemaphoreCount=1;info.pSignalSemaphores=&signal;}
        VK_CHECK(d.QueueSubmit(queue,1,&info,fence));
        ++pendingSubmissions;
        if(!signal&&!intermediate)finishFrame();
    }
    static constexpr VkImageUsageFlags depthUsage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|
        VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    void prepare(decltype(handle) hwnd,bool early){
        StartupTimer startup;
        useSR=d.opt.resolution!=Quality::Off;
#ifdef _WIN32
        loader=LoadLibraryExW(L"vulkan-1.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        require(loader!=nullptr,"System Vulkan loader missing");
        d.gi=reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(loader,"vkGetInstanceProcAddr"));
#else
#ifndef __APPLE__
        if(hwnd)d.gi=reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        else
#endif
        {
#ifdef __APPLE__
            loader=dlopen("@loader_path/libMoltenVK.dylib",RTLD_NOW|RTLD_LOCAL);
#else
            loader=dlopen("libvulkan.so.1",RTLD_NOW|RTLD_LOCAL);
#endif
            if(!loader)throw std::runtime_error(dlerror());
            d.gi=reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader,"vkGetInstanceProcAddr"));
        }
#endif
        require(d.gi!=nullptr,"Missing Vulkan instance loader");
#define INST(name) reinterpret_cast<PFN_vk##name>(d.gi(d.instance,"vk"#name))
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="UT2K4 Vulkan";app.apiVersion=VK_API_VERSION_1_3;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
#ifdef _WIN32
        const char* platform[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
                                VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME};
        if(hwnd||early){
            uint32_t count=0;
            auto enumerate=INST(EnumerateInstanceExtensionProperties);
            if(enumerate&&enumerate(nullptr,&count,nullptr)==VK_SUCCESS&&count){
                std::vector<VkExtensionProperties> exts(count);
                if(enumerate(nullptr,&count,exts.data())==VK_SUCCESS)
                    for(auto& ext:exts)if(!strcmp(ext.extensionName,platform[2]))colorSpaces=true;
            }
            ci.enabledExtensionCount=colorSpaces?3:2;ci.ppEnabledExtensionNames=platform;
        }
        sr::Extensions instanceExt,deviceExt;
        startup.step("system loader");
        discover=(useSR||GetFileAttributesW(L"nvngx_dlss.dll")!=INVALID_FILE_ATTRIBUTES)
            &&instanceExt.instance(ci,d.gi);
        startup.step("SR instance requirements");

        sr::Extensions fgInstance,fgDevice;
        fgAvailable=discover&&GetFileAttributesW(L"nvngx_dlssg.dll")!=INVALID_FILE_ATTRIBUTES
            &&fgInstance.instance(ci,d.gi,true);
        startup.step("FG instance requirements");
        auto original=ci;
        if(!sr.other.instance(ci)||INST(CreateInstance)(&ci,nullptr,&d.instance)!=VK_SUCCESS){
            sr.other.xeReady=false;
            VK_CHECK(INST(CreateInstance)(&original,nullptr,&d.instance));
        }
#else
        std::vector<const char*> platform;
        if(hwnd){
#ifdef __APPLE__
            platform={VK_KHR_SURFACE_EXTENSION_NAME,VK_EXT_METAL_SURFACE_EXTENSION_NAME};
#else
            uint32_t count=0;
            const auto extensions=SDL_Vulkan_GetInstanceExtensions(&count);
            if(!extensions||!count)throw std::runtime_error(SDL_GetError());
            platform.assign(extensions,extensions+count);
#endif
        }
        auto enumerate=INST(EnumerateInstanceExtensionProperties);
        uint32_t count=0;
        VK_CHECK(enumerate(nullptr,&count,nullptr));
        std::vector<VkExtensionProperties> exts(count);
        VK_CHECK(enumerate(nullptr,&count,exts.data()));
        for(const auto& ext:exts){
            if(!strcmp(ext.extensionName,VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)){
                ci.flags|=VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
                platform.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
            }else if(hwnd&&!strcmp(ext.extensionName,VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)){
                colorSpaces=true;
                platform.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
            }
        }
        std::sort(platform.begin(),platform.end(),[](auto a,auto b){return strcmp(a,b)<0;});
        platform.erase(std::unique(platform.begin(),platform.end(),[](auto a,auto b){return !strcmp(a,b);}),platform.end());
        ci.enabledExtensionCount=uint32_t(platform.size());ci.ppEnabledExtensionNames=platform.data();
        VK_CHECK(INST(CreateInstance)(&ci,nullptr,&d.instance));
#endif
        destroyInstance=INST(DestroyInstance);
        d.get=INST(GetDeviceProcAddr);
        if(hwnd)createWindowSurface(hwnd);
        uint32_t n=0,family=0;
        VK_CHECK(INST(EnumeratePhysicalDevices)(d.instance,&n,nullptr));
        std::vector<VkPhysicalDevice> adapters(n);
        VK_CHECK(INST(EnumeratePhysicalDevices)(d.instance,&n,adapters.data()));
        int best=-1;
        for(auto gpu:adapters){
            VkPhysicalDeviceProperties props{};INST(GetPhysicalDeviceProperties)(gpu,&props);
            if(props.apiVersion<VK_API_VERSION_1_3)continue;
#ifndef _WIN32
            // Mesa V3DV on Raspberry Pi 5 exposes packed D24S8 only. Check
            // the complete image usage, including sampling for lighting.
            VkFormat depth=VK_FORMAT_UNDEFINED;
            for(auto format:{VK_FORMAT_D32_SFLOAT_S8_UINT,VK_FORMAT_D24_UNORM_S8_UINT}){
#ifdef UTVK_PROBE_D24S8
                // Exercise the fallback with the standalone Unix probe on Mesa.
                if(format==VK_FORMAT_D32_SFLOAT_S8_UINT)continue;
#endif
                VkImageFormatProperties image{};
                auto result=INST(GetPhysicalDeviceImageFormatProperties)(gpu,format,VK_IMAGE_TYPE_2D,
                    VK_IMAGE_TILING_OPTIMAL,depthUsage,0,&image);
                if(result==VK_SUCCESS&&(image.sampleCounts&VK_SAMPLE_COUNT_1_BIT)){
                    depth=format;
                    break;
                }
            }
            if(depth==VK_FORMAT_UNDEFINED){
                log("Skipping %s: no sampleable D32S8 or D24S8 depth attachment",props.deviceName);
                continue;
            }
#endif
            uint32_t count=0;INST(GetPhysicalDeviceQueueFamilyProperties)(gpu,&count,nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            INST(GetPhysicalDeviceQueueFamilyProperties)(gpu,&count,families.data());
            constexpr auto mask=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;
            int rank=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?2:1;
            for(uint32_t f=0;f<count;++f)if((families[f].queueFlags&mask)==mask&&rank>best){
                VkBool32 supported=VK_FALSE;
#ifdef _WIN32
                if(early&&!INST(GetPhysicalDeviceWin32PresentationSupportKHR)(gpu,f))continue;
#endif
                if(window && (INST(GetPhysicalDeviceSurfaceSupportKHR)(gpu,f,window,&supported)!=VK_SUCCESS||!supported))continue;
                best=rank;d.gpu=gpu;family=f;
#ifndef _WIN32
                depthFormat=depth;
#endif
                d.times.bits=families[f].timestampValidBits;
                d.times.period=props.limits.timestampPeriod;
            }
        }
        require(d.gpu!=VK_NULL_HANDLE,"No compatible Vulkan 1.3 adapter");
        VkPhysicalDeviceProperties props{};INST(GetPhysicalDeviceProperties)(d.gpu,&props);
        log("Vulkan adapter: %s",props.deviceName);
#ifndef _WIN32
        log("Depth/stencil: %s",depthFormat==VK_FORMAT_D24_UNORM_S8_UINT?"D24S8":"D32S8");
#endif
        INST(GetPhysicalDeviceMemoryProperties)(d.gpu,&d.mem);
        float priority=1;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;
        VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,&v12};
        VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&v13};
        INST(GetPhysicalDeviceFeatures2)(d.gpu,&caps);
        d.compressed=caps.features.textureCompressionBC!=0;
        if(caps.features.samplerAnisotropy)d.anisotropy=std::min(4.f,props.limits.maxSamplerAnisotropy);
        require(v13.dynamicRendering,"Dynamic rendering is not supported");
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&caps};
        dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
        const char* presentExt=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        if(window||early){dc.enabledExtensionCount=1;dc.ppEnabledExtensionNames=&presentExt;}
        // VK_VENDOR_ID_* includes non-PCI IDs (e.g. Mesa 0x10005).
        // VKM3 only carries 16 bits. Reserve 0xffff for generic adapters.
        capsMenu.vendor=props.vendorID&&props.vendorID<65535?props.vendorID:65535;
#ifdef UTVK_PROVIDER_PROBE
        // Only in the standalone offscreen test executable.
        if(const char* test=std::getenv("UTVK_PROVIDER_PROBE")){
            if(!strcmp(test,"FSR"))capsMenu.vendor=menu::amdVendor;
            if(!strcmp(test,"XeSS"))capsMenu.vendor=menu::intelVendor;
        }
#endif
#ifdef _WIN32
        sr.other.select(capsMenu.vendor,caps,v12);
        startup.step("instance and adapter");
        discover=discover&&capsMenu.vendor==menu::nvidiaVendor;
        background=discover&&early&&deviceExt.reserve(dc,d.instance,d.gpu,d.gi);
        discover=discover&&(background||deviceExt.device(dc,d.instance,d.gpu,d.gi));
        startup.step("SR device requirements");

        fgAvailable=discover&&fgAvailable&&(background||fgDevice.device(dc,d.instance,d.gpu,d.gi,true));
        startup.step("FG device requirements");
#else
        std::vector<const char*> nativeExtensions;
        if(window)nativeExtensions.push_back(presentExt);
        auto list=INST(EnumerateDeviceExtensionProperties);
        uint32_t extCount=0;
        VK_CHECK(list(d.gpu,nullptr,&extCount,nullptr));
        std::vector<VkExtensionProperties> deviceProperties(extCount);
        VK_CHECK(list(d.gpu,nullptr,&extCount,deviceProperties.data()));
        for(const auto& ext:deviceProperties)
            if(!strcmp(ext.extensionName,"VK_KHR_portability_subset"))
                nativeExtensions.push_back("VK_KHR_portability_subset");
        dc.enabledExtensionCount=uint32_t(nativeExtensions.size());
        dc.ppEnabledExtensionNames=nativeExtensions.data();
#endif
        rt::Features features;
        if(features.request(d.instance,d.gi,d.gpu,dc)){
            d.rayMaterials=props.limits.maxBoundDescriptorSets>=5;
            d.rtAlign=features.alignment;capsMenu.features|=menu::RTGI|menu::RTAO|menu::Reflections;
            VkFormatProperties formatProps{};
            INST(GetPhysicalDeviceFormatProperties)(d.gpu,motionFormat,&formatProps);
            d.motionStorage=caps.features.shaderStorageImageExtendedFormats&&
                (formatProps.optimalTilingFeatures&VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
        }else if(d.opt.rt()){
            log("Ray queries unavailable. Using screen space lighting.");d.opt.fallback();
        }
#ifdef _WIN32
        // Preserve the original feature chain for devices lacking XeSS requirements.
        std::vector<const char*> fsrNames;
        if(sr.other.ffxReady){
            // FidelityFX 1.1.4 explicitly resolves the KHR alias, even with core Vulkan 1.3.
            uint32_t count=0;
            auto list=INST(EnumerateDeviceExtensionProperties);
            sr.other.ffxReady=list(d.gpu,nullptr,&count,nullptr)==VK_SUCCESS;
            std::vector<VkExtensionProperties> exts(count);
            const char* needed=VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME;
            sr.other.ffxReady=sr.other.ffxReady&&list(d.gpu,nullptr,&count,exts.data())==VK_SUCCESS
                &&std::any_of(exts.begin(),exts.end(),[&](const auto& ext){return !strcmp(needed,ext.extensionName);});
            if(sr.other.ffxReady)sr::Providers::extend(dc,fsrNames,&needed,1);
        }
        bool created=false;
        if(sr.other.intel&&sr.other.xeReady){
            auto info=dc;
            const auto saved12=v12;const auto saved13=v13;const auto savedCaps=caps;
            const auto savedAS=features.as;const auto savedQuery=features.query;
            created=sr.other.device(d,info)&&INST(CreateDevice)(d.gpu,&info,nullptr,&d.id)==VK_SUCCESS;
            if(!created){
                sr.other.xeReady=false;
                caps=savedCaps;v12=saved12;v13=saved13;features.as=savedAS;features.query=savedQuery;
                log("XeSS device requirements unavailable, retaining native Vulkan");
            }
        }
        if(!created)VK_CHECK(INST(CreateDevice)(d.gpu,&dc,nullptr,&d.id));
        if(sr.other.ffxReady&&!d.get(d.id,"vkGetBufferMemoryRequirements2KHR"))sr.other.ffxReady=false;
        discover=discover||sr.other.amd||sr.other.intel;
#else
        VK_CHECK(INST(CreateDevice)(d.gpu,&dc,nullptr,&d.id));
#endif
#define LOAD(name) d.name=reinterpret_cast<PFN_vk##name>(d.get(d.id,"vk"#name));
        DEVICE_PROCS(LOAD)
#undef LOAD
        VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        if(d.CreatePipelineCache(d.id,&cache,nullptr,&d.pipelineCache)!=VK_SUCCESS)d.pipelineCache=nullptr;
        d.GetDeviceQueue(d.id,family,0,&queue);
        presentFamily=family;
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=family;
        VK_CHECK(d.CreateCommandPool(d.id,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ac.commandPool=pool;ac.commandBufferCount=maxPresents;
        VK_CHECK(d.AllocateCommandBuffers(d.id,&ac,commands));
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for(auto& fence:fences)VK_CHECK(d.CreateFence(d.id,&fc,nullptr,&fence));
        startup.step("logical device");
    }
    void createWindowSurface(decltype(handle) hwnd){
#ifdef _WIN32
        VkWin32SurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        surfaceInfo.hwnd=hwnd;surfaceInfo.hinstance=GetModuleHandleW(nullptr);
        destroyWindow=INST(DestroySurfaceKHR);
        VK_CHECK(INST(CreateWin32SurfaceKHR)(d.instance,&surfaceInfo,nullptr,&window));
#else
        destroyWindow=INST(DestroySurfaceKHR);
#ifdef __APPLE__
        // OldUnreal ships Cocoa SDL3 with Metal support but without
        // dynamic Vulkan loading. Reuse its view, including on resize.
        if(!metalView)metalView=SDL_Metal_CreateView(hwnd);
        if(!metalView)throw std::runtime_error(SDL_GetError());
        VkMetalSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT};
        ci.pLayer=static_cast<const CAMetalLayer*>(SDL_Metal_GetLayer(metalView));
        auto create=INST(CreateMetalSurfaceEXT);
        require(create&&ci.pLayer,"Metal presentation layer unavailable");
        VK_CHECK(create(d.instance,&ci,nullptr,&window));
#else
        if(!SDL_Vulkan_CreateSurface(hwnd,d.instance,nullptr,&window))throw std::runtime_error(SDL_GetError());
#endif
#endif
        handle=hwnd;
    }
    bool attachWindow(decltype(handle) hwnd){
        createWindowSurface(hwnd);
        VkBool32 supported=VK_FALSE;
        VK_CHECK(INST(GetPhysicalDeviceSurfaceSupportKHR)(d.gpu,presentFamily,window,&supported));
        return supported!=VK_FALSE;
    }
#ifndef _WIN32
    bool blueFirst{};
    void showStartup(splash::Stage stage){
        if(!swap||rebuild||lost)return;
        // Use the swapchain before pipeline warmup. No SDL renderer, OS
        // overlay, extra window or artificial delay on the game thread.
        auto pixels=splash::render(imageExtent.width,imageExtent.height,gameLanguage(),stage);
        if(pixels.empty())return;
        constexpr auto usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(hdrActive){
            staging.ensure(d,pixels.size()*8,usage);
            splash::writeScRGB(pixels,static_cast<uint16_t*>(staging.mapped));
        }else{
            if(blueFirst)for(auto& p:pixels)
                p=(p&0xff00ff00u)|((p&255u)<<16)|((p>>16)&255u);
            staging.write(d,pixels.data(),pixels.size()*4,usage);
        }
        uint32_t index{};
        auto result=d.AcquireNextImageKHR(d.id,swap,100'000'000ull,acquired[0],VK_NULL_HANDLE,&index);
        if(result==VK_TIMEOUT||result==VK_NOT_READY)return;
        if(result!=VK_SUCCESS&&result!=VK_SUBOPTIMAL_KHR){invalidateSwapchain(result);return;}
        begin();
        Surface back{};back.img=backbuffers.at(index);
        transition(back,discard,upload);
        VkBufferImageCopy copy{};
        copy.imageSubresource={colorAspect,0,0,1};
        copy.imageExtent={imageExtent.width,imageExtent.height,1};
        d.CmdCopyBufferToImage(cmd,staging.id,back.img,upload,1,&copy);
        transition(back,upload,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        submit(acquired[0],ready.at(index));
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount=1;info.pWaitSemaphores=&ready[index];
        info.swapchainCount=1;info.pSwapchains=&swap;info.pImageIndices=&index;
        result=d.QueuePresentKHR(queue,&info);
        finishFrame();
        if(result==VK_SUBOPTIMAL_KHR)rebuild=true;
        else if(result!=VK_SUCCESS)invalidateSwapchain(result);
        else log("Initialization screen presented (stage %u)",unsigned(stage)+1);
    }
#endif
    void setupOutput(Extent target,const char* profile){
        StartupTimer startup;
        require(valid(target),"Invalid render size");
        d.width=target.width;d.height=target.height;
        // A feature query can take several seconds on a cold driver. Start
        // it alongside WSI and graphics setup, never from a game frame. The
        // worker only reads the adapter, device and final viewport dimensions.
        std::future<unsigned> discovery;
        if(background){
            try{
                discovery=std::async(std::launch::async,[this]{return discoverFeatures(fgAvailable,true);});
            }catch(const std::exception& e){log("NGX worker unavailable: %s",e.what());}
        }
        if(window)prepareSwapchain();
#ifndef _WIN32
        showStartup(splash::Stage::Game);
#endif
        startup.step("swapchain");
        std::u16string saved;
        if(profile)saved.assign(profile,profile+std::strlen(profile));
        // Preserve the supported native lighting subset even when the
        // installed runtime cannot restore the requested SR/FG combination.
        const auto preset=menu::preference(saved,capsMenu);
        if(preset.action==menu::Action::apply){
            d.opt.rtgi=preset.settings.rtgi&&(capsMenu.features&menu::RTGI);
            d.opt.rtao=preset.settings.rtao&&(capsMenu.features&menu::RTAO);
            d.opt.reflections=preset.settings.reflections&&(capsMenu.features&menu::Reflections);
            d.opt.bounces=preset.settings.bounces;
        }
        if(discover&&!discovery.valid())capsMenu.features|=discoverFeatures(fgAvailable,background);
#ifndef _WIN32
        showStartup(splash::Stage::Vulkan);
#endif
        configure(d.opt);
        if(profile||window)startWarmup();
        startup.step("render targets");
        if(discovery.valid()){
            try{capsMenu.features|=discovery.get();}
            catch(const std::exception& e){log("NGX discovery unavailable: %s",e.what());}
        }
        if(!saved.empty()){
            if(menu::parse(std::u16string_view(saved),capsMenu).action==menu::Action::apply)
                log("Startup restored %s",control(saved,true).c_str());
            else if(preset.action==menu::Action::apply){
                auto reduced=preset;
                reduced.settings=settings();
                reduced.settings.sr=preset.settings.sr;
                if(menu::supported(capsMenu,reduced.settings))
                    log("Startup restored compatible modes %s",applyRequest(reduced,true).c_str());
                else log("Saved scaling unavailable on current device, using native resolution");
            }else log("Saved Vulkan options unavailable on current device");
        }
        // Keep all common pipelines and NGX creation on the loading side
        // of the boundary. The first submitted world uses its final targets.
        for(auto& worker:compilers)if(worker.valid())worker.wait();
#ifndef _WIN32
        showStartup(splash::Stage::Scene);
#endif
        startup.step("profile and pipelines ready");
    }
    unsigned discoverFeatures(bool fgAvailable,bool verify=false){
#ifdef _WIN32
        unsigned features=sr.discover(d);
        if(features&&verify){
            StartupTimer timer;
            sr::Extensions check;
            VkDeviceCreateInfo unused{};
            if(!check.device(unused,d.instance,d.gpu,d.gi,false,true))return 0u;
            fgAvailable=fgAvailable&&check.device(unused,d.instance,d.gpu,d.gi,true,true);
            timer.step("background device requirements");
        }
        if(fgAvailable&&sr.params&&(features&31u)){
            std::lock_guard<std::mutex> guard(sr::apiLock);
            int fg=0,reason=0,update=0;
            unsigned maxFrames=1;
            sr.params->Get(NVSDK_NGX_Parameter_FrameGeneration_Available,&fg);
            sr.params->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult,&reason);
            sr.params->Get(NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver,&update);
            sr.params->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax,&maxFrames);
            log("NGX Frame Generation: available %d, status %x, update %d, max generated %u",fg,reason,update,maxFrames);
            if(fg&&!update)features|=menu::Frame2x|(maxFrames>=3?menu::Frame4x:0);
        }
        return features;
#else
        return 0;
#endif
    }
    // The logical UE2 viewport can stay the same while Windows changes the
    // presentation surface. Keep resources, NGX, descriptors and settings alive.
    void releaseSwapchain(){
        for(auto& semaphore:acquired){
            if(semaphore)d.DestroySemaphore(d.id,semaphore,nullptr);
            semaphore=nullptr;
        }
        for(auto semaphore:ready)if(semaphore)d.DestroySemaphore(d.id,semaphore,nullptr);
        if(swap)d.DestroySwapchainKHR(d.id,swap,nullptr);
        ready.clear();backbuffers.clear();swap=nullptr;
    }
    bool prepareSwapchain(){
#ifdef _WIN32
        RECT rc{};
        if(IsIconic(handle)||!GetClientRect(handle,&rc)||rc.right<=0||rc.bottom<=0){
            rebuild=true;
            return false;
        }
        VkExtent2D client={uint32_t(rc.right),uint32_t(rc.bottom)};
#else
        int width=0,height=0;
        if(!SDL_GetWindowSizeInPixels(handle,&width,&height)||width<1||height<1){
            rebuild=true;
            return false;
        }
        VkExtent2D client={uint32_t(width),uint32_t(height)};
#endif
        if(swap&&!lost&&!rebuild&&lastClient.width==client.width&&lastClient.height==client.height)return true;
        rebuild=true;
        VK_CHECK(d.QueueWaitIdle(queue));
        releaseSwapchain();
        if(lost){
            if(window)destroyWindow(d.instance,window,nullptr);
            window=nullptr;
            createWindowSurface(handle);
            lost=false;
        }
        VkSurfaceCapabilitiesKHR limits{};
        auto capsResult=INST(GetPhysicalDeviceSurfaceCapabilitiesKHR)(d.gpu,window,&limits);
        if(capsResult==VK_ERROR_SURFACE_LOST_KHR){
            lost=true;return false;
        }
        VK_CHECK(capsResult);
        require(limits.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT,"No transfer to presentation surface");
        VkExtent2D actual=limits.currentExtent;
        if(actual.width==UINT32_MAX){
            actual.width=std::clamp(client.width,limits.minImageExtent.width,limits.maxImageExtent.width);
            actual.height=std::clamp(client.height,limits.minImageExtent.height,limits.maxImageExtent.height);
        }
        if(!actual.width||!actual.height)return false;
        uint32_t count=0;
        VK_CHECK(INST(GetPhysicalDeviceSurfaceFormatsKHR)(d.gpu,window,&count,nullptr));
        std::vector<VkSurfaceFormatKHR> formats(count);
        VK_CHECK(INST(GetPhysicalDeviceSurfaceFormatsKHR)(d.gpu,window,&count,formats.data()));
        VkFormat format=VK_FORMAT_UNDEFINED;
        hdrCapable=false;
        for(auto f:formats)if(colorSpaces&&f.colorSpace==VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT&&
                              f.format==VK_FORMAT_R16G16B16A16_SFLOAT){
            VkFormatProperties props{};INST(GetPhysicalDeviceFormatProperties)(d.gpu,f.format,&props);
            constexpr auto needed=VK_FORMAT_FEATURE_BLIT_DST_BIT|VK_FORMAT_FEATURE_BLIT_SRC_BIT|
                                  VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
            hdrCapable=(props.optimalTilingFeatures&needed)==needed;
        }
        for(auto candidate:formats)if(candidate.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR&&
            (candidate.format==VK_FORMAT_B8G8R8A8_UNORM||candidate.format==rgba)){
            VkFormatProperties props{};INST(GetPhysicalDeviceFormatProperties)(d.gpu,candidate.format,&props);
            if(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){format=candidate.format;break;}
        }
        require(format!=VK_FORMAT_UNDEFINED,"No SDR surface format");
        VkSwapchainCreateInfoKHR sw{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sw.surface=window;sw.minImageCount=limits.minImageCount+1;
        if(limits.maxImageCount)sw.minImageCount=std::min(sw.minImageCount,limits.maxImageCount);
#ifndef _WIN32
        blueFirst=format==VK_FORMAT_B8G8R8A8_UNORM;
#endif
        sw.imageFormat=format;sw.imageColorSpace=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        hdrActive=d.opt.hdr&&hdrCapable;
        if(hdrActive){
            try{
                displaySetup(true);
                sw.imageFormat=VK_FORMAT_R16G16B16A16_SFLOAT;
                sw.imageColorSpace=VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT;
            }catch(const std::exception& e){
                hdrActive=false;log("HDR unavailable, continuing in SDR: %s",e.what());
            }
        }
        sw.imageExtent=actual;sw.imageArrayLayers=1;sw.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sw.preTransform=limits.currentTransform;sw.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if(!(limits.supportedCompositeAlpha&sw.compositeAlpha))
            sw.compositeAlpha=VkCompositeAlphaFlagBitsKHR(limits.supportedCompositeAlpha&-limits.supportedCompositeAlpha);
        sw.presentMode=VK_PRESENT_MODE_FIFO_KHR;sw.clipped=VK_TRUE;
        // FIFO would pace every intermediate to a separate refresh (30
        // game ticks/s at 60 Hz with 2x FG). Mailbox preserves tear-free
        // scanout while allowing a newer frame to replace a queued one.
        // Keep FIFO for surfaces without Mailbox and for ordered captures.
        if(!std::getenv("UTVK_FIFO")){
            auto modes=INST(GetPhysicalDeviceSurfacePresentModesKHR);
            if(modes(d.gpu,window,&count,nullptr)==VK_SUCCESS&&count){
                std::vector<VkPresentModeKHR> supported(count);
                if(modes(d.gpu,window,&count,supported.data())==VK_SUCCESS&&
                   std::find(supported.begin(),supported.begin()+count,VK_PRESENT_MODE_MAILBOX_KHR)!=supported.begin()+count){
                    sw.presentMode=VK_PRESENT_MODE_MAILBOX_KHR;
                    sw.minImageCount=std::max(sw.minImageCount,4u);
                    if(limits.maxImageCount)sw.minImageCount=std::min(sw.minImageCount,limits.maxImageCount);
                }
            }
        }
        auto created=d.CreateSwapchainKHR(d.id,&sw,nullptr,&swap);
        if(created!=VK_SUCCESS&&sw.presentMode==VK_PRESENT_MODE_MAILBOX_KHR&&
           created!=VK_ERROR_SURFACE_LOST_KHR&&created!=VK_ERROR_OUT_OF_DATE_KHR){
            sw.presentMode=VK_PRESENT_MODE_FIFO_KHR;
            sw.minImageCount=limits.minImageCount;
            created=d.CreateSwapchainKHR(d.id,&sw,nullptr,&swap);
        }
        if(hdrActive&&created!=VK_SUCCESS&&created!=VK_ERROR_OUT_OF_DATE_KHR&&created!=VK_ERROR_SURFACE_LOST_KHR){
    #ifndef _WIN32
        blueFirst=format==VK_FORMAT_B8G8R8A8_UNORM;
#endif
        sw.imageFormat=format;sw.imageColorSpace=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            hdrActive=false;
            created=d.CreateSwapchainKHR(d.id,&sw,nullptr,&swap);
        }
        if(created==VK_ERROR_OUT_OF_DATE_KHR||created==VK_ERROR_SURFACE_LOST_KHR){
            lost=created==VK_ERROR_SURFACE_LOST_KHR;return false;
        }
        VK_CHECK(created);
        if(!hdrActive&&d.opt.hdr){d.opt.hdr=false;log("HDR unavailable, using SDR");}
        if(hdrActive)log("Presentation HDR scRGB 16F");
        VK_CHECK(d.GetSwapchainImagesKHR(d.id,swap,&count,nullptr));
        backbuffers.resize(count);ready.resize(count);
        VK_CHECK(d.GetSwapchainImagesKHR(d.id,swap,&count,backbuffers.data()));
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(auto& semaphore:acquired)VK_CHECK(d.CreateSemaphore(d.id,&sem,nullptr,&semaphore));
        for(auto& handle:ready)VK_CHECK(d.CreateSemaphore(d.id,&sem,nullptr,&handle));
        imageExtent=actual;lastClient=client;rebuild=false;
        ++swapchainBuilds;
        log("Vulkan swapchain %ux%u, %u images (generation %u)",actual.width,actual.height,count,swapchainBuilds);
        log("Presentation mode %s",sw.presentMode==VK_PRESENT_MODE_MAILBOX_KHR?"Mailbox":"FIFO");
        return true;
    }
#undef INST
    void configure(Options opts){
        d.opt=opts;
        useSR=opts.resolution!=Quality::Off;
        require(menu::supported(capsMenu,settings()),"Unsupported active settings");
        size={d.width,d.height,1};
#ifdef _WIN32
        if(useSR){
            begin();bool readySR=sr.setup(d,cmd);submit();require(readySR,"Temporal reconstruction initialization failed");
            if(opts.generation){
                begin();
                bool created=fg.setup(d,cmd,sr);
                submit();
                require(created,"Frame Generation initialization failed");
            }
            size=sr.low;
            require(surface(d,hudDepth,sr.full,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,zAspect)
                    &&surface(d,hudMotion,sr.full,motionFormat,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,colorAspect),"HUD targets");
        }
#else
        require(!useSR&&!opts.generation,"Reconstruction unavailable on this platform");
#endif
        constexpr auto input=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        require(surface(d,color,size,rgba,input|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_STORAGE_BIT,colorAspect)
            &&surface(d,z,size,depthFormat,depthUsage,zAspect)
            &&surface(d,motion,size,motionFormat,input|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
                      (d.motionStorage&&useSR?VK_IMAGE_USAGE_STORAGE_BIT:0),colorAspect),"Render targets");
        setupPipeline();
        if(uploaded)bindAtlas();
    }
