    // Queue all presentations of one simulation tick on the same queue.
    // Barriers order image reuse between parts. Only the next CPU write,
    // pool reset or readback needs to wait for the whole group.
    unsigned pendingSubmissions=0;
    void finishFrame(){
        if(!pendingSubmissions)return;
        auto start=profiling?Tick::now():Tick::time_point{};
        VK_CHECK(d.WaitForFences(d.id,pendingSubmissions,fences,VK_TRUE,15'000'000'000ull));
        if(profiling)fenceTime+=Tick::now()-start;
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
    void prepare(HWND hwnd,bool early){
        StartupTimer startup;
        useDLSS=d.opt.resolution!=Quality::Off;
        loader=LoadLibraryExW(L"vulkan-1.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        require(loader!=nullptr,"System Vulkan loader missing");
        d.gi=reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(loader,"vkGetInstanceProcAddr"));
        require(d.gi!=nullptr,"Missing Vulkan instance loader");
#define INST(name) reinterpret_cast<PFN_vk##name>(d.gi(d.instance,"vk"#name))
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="UT2K4 Vulkan";app.apiVersion=VK_API_VERSION_1_3;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
        const char* platform[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        if(hwnd||early){ci.enabledExtensionCount=2;ci.ppEnabledExtensionNames=platform;}
        sr::Extensions instanceExt,deviceExt;
        startup.step("system loader");
        discover=(useDLSS||GetFileAttributesW(L"nvngx_dlss.dll")!=INVALID_FILE_ATTRIBUTES)
            &&instanceExt.instance(ci,d.gi);
        startup.step("SR instance requirements");
        if(useDLSS)require(discover,"DLSS instance extensions");
        sr::Extensions fgInstance,fgDevice;
        fgAvailable=discover&&GetFileAttributesW(L"nvngx_dlssg.dll")!=INVALID_FILE_ATTRIBUTES
            &&fgInstance.instance(ci,d.gi,true);
        startup.step("FG instance requirements");
        VK_CHECK(INST(CreateInstance)(&ci,nullptr,&d.instance));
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
            if(props.apiVersion<VK_API_VERSION_1_3||(useDLSS&&props.vendorID!=0x10de))continue;
            uint32_t count=0;INST(GetPhysicalDeviceQueueFamilyProperties)(gpu,&count,nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            INST(GetPhysicalDeviceQueueFamilyProperties)(gpu,&count,families.data());
            constexpr auto mask=VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT;
            int rank=props.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?2:1;
            for(uint32_t f=0;f<count;++f)if((families[f].queueFlags&mask)==mask&&rank>best){
                VkBool32 supported=VK_FALSE;
                if(early&&!INST(GetPhysicalDeviceWin32PresentationSupportKHR)(gpu,f))continue;
                if(window && (INST(GetPhysicalDeviceSurfaceSupportKHR)(gpu,f,window,&supported)!=VK_SUCCESS||!supported))continue;
                best=rank;d.gpu=gpu;family=f;
            }
        }
        require(d.gpu!=VK_NULL_HANDLE,"No compatible Vulkan 1.3 adapter");
        VkPhysicalDeviceProperties props{};INST(GetPhysicalDeviceProperties)(d.gpu,&props);
        log("Vulkan adapter: %s",props.deviceName);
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
        capsMenu.vendor=props.vendorID;
        startup.step("instance and adapter");
        discover=discover&&props.vendorID==menu::nvidiaVendor;
        background=discover&&early&&deviceExt.reserve(dc,d.instance,d.gpu,d.gi);
        discover=discover&&(background||deviceExt.device(dc,d.instance,d.gpu,d.gi));
        startup.step("SR device requirements");
        if(useDLSS)require(discover,"DLSS device extensions");
        fgAvailable=discover&&fgAvailable&&(background||fgDevice.device(dc,d.instance,d.gpu,d.gi,true));
        startup.step("FG device requirements");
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
        VK_CHECK(INST(CreateDevice)(d.gpu,&dc,nullptr,&d.id));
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
    void createWindowSurface(HWND hwnd){
        VkWin32SurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        surfaceInfo.hwnd=hwnd;surfaceInfo.hinstance=GetModuleHandleW(nullptr);
        destroyWindow=INST(DestroySurfaceKHR);
        VK_CHECK(INST(CreateWin32SurfaceKHR)(d.instance,&surfaceInfo,nullptr,&window));
        handle=hwnd;
    }
    bool attachWindow(HWND hwnd){
        createWindowSurface(hwnd);
        VkBool32 supported=VK_FALSE;
        VK_CHECK(INST(GetPhysicalDeviceSurfaceSupportKHR)(d.gpu,presentFamily,window,&supported));
        return supported!=VK_FALSE;
    }
    void setupOutput(Extent target,const char* profile){
        StartupTimer startup;
        require(valid(target),"Invalid render size");
        d.width=target.width;d.height=target.height;
        if(profile)pendingProfile.assign(profile,profile+std::strlen(profile));
        if(window)prepareSwapchain();
        startup.step("swapchain");
        if(!background&&discover)capsMenu.features|=discoverFeatures(fgAvailable);
        startup.step("synchronous discovery");
        configure(d.opt);
        // Native profiles, including disabling RT, need no NVIDIA features.
        const bool deferred=background&&
            menu::parse(std::u16string_view(pendingProfile),capsMenu).action==menu::Action::unavailable;
        if(profile||window)startWarmup(deferred);
        if(!deferred)restoreProfile();
        startup.step("render targets");
    }
    unsigned discoverFeatures(bool fgAvailable,bool verify=false){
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
            if(fg&&!update)features|=menu::NVIDIA2x|(maxFrames>=3?menu::NVIDIA4x:0);
        }
        return features;
    }
    void restoreProfile(){
        if(pendingProfile.empty())return;
        auto profile=std::exchange(pendingProfile,{});
        if(menu::parse(std::u16string_view(profile),capsMenu).action==menu::Action::apply)
            log("Startup restored %s",control(profile,true).c_str());
        else log("Saved Vulkan options unavailable on current device");
    }
    void pollStartup(bool wait){
        // Let the first game image through before the SDK starts loading
        // libraries. Never access a command pool, queue or HWND on the worker.
        if(background&&(frames||wait)){
            background=false;
            try{
                discovery=std::async(std::launch::async,[this]{return discoverFeatures(fgAvailable,true);});
            }catch(const std::exception& e){
                log("NGX worker unavailable: %s",e.what());
                restoreProfile();
            }
        }
        if(!discovery.valid()||(!wait&&discovery.wait_for(std::chrono::seconds(0))!=std::future_status::ready))return;
        try{capsMenu.features|=discovery.get();}
        catch(const std::exception& e){log("NGX discovery unavailable: %s",e.what());}
        restoreProfile();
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
        RECT rc{};
        if(IsIconic(handle)||!GetClientRect(handle,&rc)||rc.right<=0||rc.bottom<=0){
            rebuild=true;
            return false;
        }
        VkExtent2D client={uint32_t(rc.right),uint32_t(rc.bottom)};
        if(swap&&!lost&&!rebuild&&lastClient.width==client.width&&lastClient.height==client.height)return true;
        rebuild=true;
        VK_CHECK(d.QueueWaitIdle(queue));
        releaseSwapchain();
        if(lost){
            if(window)destroyWindow(d.instance,window,nullptr);
            window=nullptr;
            VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
            ci.hwnd=handle;ci.hinstance=GetModuleHandleW(nullptr);
            VK_CHECK(INST(CreateWin32SurfaceKHR)(d.instance,&ci,nullptr,&window));
            lost=false;
        }
        VkSurfaceCapabilitiesKHR limits{};
        auto capsResult=INST(GetPhysicalDeviceSurfaceCapabilitiesKHR)(d.gpu,window,&limits);
        if(capsResult==VK_ERROR_SURFACE_LOST_KHR){
            lost=true;return false;
        }
        VK_CHECK(capsResult);
        require(limits.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT,"No transfer to Win32 surface");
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
        for(auto candidate:formats)if(candidate.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR&&
            (candidate.format==VK_FORMAT_B8G8R8A8_UNORM||candidate.format==rgba)){
            VkFormatProperties props{};INST(GetPhysicalDeviceFormatProperties)(d.gpu,candidate.format,&props);
            if(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){format=candidate.format;break;}
        }
        require(format!=VK_FORMAT_UNDEFINED,"No SDR surface format");
        VkSwapchainCreateInfoKHR sw{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sw.surface=window;sw.minImageCount=limits.minImageCount+1;
        if(limits.maxImageCount)sw.minImageCount=std::min(sw.minImageCount,limits.maxImageCount);
        sw.imageFormat=format;sw.imageColorSpace=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        sw.imageExtent=actual;sw.imageArrayLayers=1;sw.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sw.preTransform=limits.currentTransform;sw.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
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
        if(created==VK_ERROR_OUT_OF_DATE_KHR||created==VK_ERROR_SURFACE_LOST_KHR){
            lost=created==VK_ERROR_SURFACE_LOST_KHR;return false;
        }
        VK_CHECK(created);
        VK_CHECK(d.GetSwapchainImagesKHR(d.id,swap,&count,nullptr));
        backbuffers.resize(count);ready.resize(count);
        VK_CHECK(d.GetSwapchainImagesKHR(d.id,swap,&count,backbuffers.data()));
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(auto& semaphore:acquired)VK_CHECK(d.CreateSemaphore(d.id,&sem,nullptr,&semaphore));
        for(auto& handle:ready)VK_CHECK(d.CreateSemaphore(d.id,&sem,nullptr,&handle));
        imageExtent=actual;lastClient=client;rebuild=false;
        ++swapchainBuilds;
        log("Win32 Vulkan swapchain %ux%u, %u images (generation %u)",actual.width,actual.height,count,swapchainBuilds);
        log("Presentation mode %s",sw.presentMode==VK_PRESENT_MODE_MAILBOX_KHR?"Mailbox":"FIFO");
        return true;
    }
#undef INST
    void configure(Options opts){
        d.opt=opts;
        useDLSS=opts.resolution!=Quality::Off;
        require(menu::supported(capsMenu,settings()),"Unsupported active settings");
        size={d.width,d.height,1};
        if(useDLSS){
            begin();require(sr.setup(d,cmd),"DLSS initialization failed");submit();
            if(opts.generation){
                begin();
                bool created=fg.setup(d,cmd,sr);
                submit();
                require(created,"NVIDIA Frame Generation initialization failed");
            }
            size=sr.low;
            require(surface(d,hudDepth,sr.full,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,zAspect)
                    &&surface(d,hudMotion,sr.full,motionFormat,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,colorAspect),"HUD targets");
        }
        constexpr auto input=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        require(surface(d,color,size,rgba,input|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,colorAspect)
            &&surface(d,z,size,depthFormat,input|VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,zAspect)
            &&surface(d,motion,size,motionFormat,input|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|
                      (d.motionStorage&&useDLSS?VK_IMAGE_USAGE_STORAGE_BIT:0),colorAspect),"Render targets");
        setupPipeline();
        if(uploaded)bindAtlas();
    }
