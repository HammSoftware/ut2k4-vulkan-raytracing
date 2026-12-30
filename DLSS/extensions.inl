// Query the runtime before creating the Vulkan instance and logical device.
namespace sr {
constexpr auto project="2fd5f214-175a-4e03-9589-62e221982fc2";
constexpr auto engine="UT2004-Vulkan-1";
std::mutex apiLock;
struct Info {
    wchar_t path[4096]{};
    const wchar_t* folder=path;
    NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};
    Info(){
        _wgetcwd(path,4096);
        common.PathListInfo={&folder,1};
        discovery.SDKVersion=NVSDK_NGX_Version_API;
        discovery.FeatureID=NVSDK_NGX_Feature_SuperSampling;
        discovery.Identifier.IdentifierType=NVSDK_NGX_Application_Identifier_Type_Project_Id;
        discovery.Identifier.v.ProjectDesc={project,NVSDK_NGX_ENGINE_TYPE_CUSTOM,engine};
        discovery.ApplicationDataPath=path;discovery.FeatureInfo=&common;
    }
};
struct Extensions {
    std::vector<std::string> storage;
    std::vector<const char*> names;
    template<class CI>
    bool merge(CI& ci,uint32_t count,VkExtensionProperties* needed,const std::vector<VkExtensionProperties>& supported){
        for(uint32_t n=0;n<ci.enabledExtensionCount;++n)names.push_back(ci.ppEnabledExtensionNames[n]);
        for(uint32_t n=0;n<count;++n){
            auto name=needed[n].extensionName;
            if(std::any_of(names.begin(),names.end(),[&](auto v){return !strcmp(v,name);}))continue;
            if(!std::any_of(supported.begin(),supported.end(),[&](const auto& v){return !strcmp(v.extensionName,name);})){
                log("DLSS extension unavailable: %s",name);return false;
            }
            storage.emplace_back(name);
        }
        for(const auto& ext:storage)names.push_back(ext.c_str());
        ci.enabledExtensionCount=uint32_t(names.size());ci.ppEnabledExtensionNames=names.data();
        return true;
    }
    bool instance(VkInstanceCreateInfo& ci,PFN_vkGetInstanceProcAddr get,bool fg=false){
        std::lock_guard<std::mutex> guard(apiLock);
        Info info;uint32_t n=0,count=0;VkExtensionProperties* needed=nullptr;
        if(fg)info.discovery.FeatureID=NVSDK_NGX_Feature_FrameGeneration;
        auto r=NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&info.discovery,&count,&needed);
        if(NVSDK_NGX_FAILED(r)){log("DLSS instance query failed 0x%x",r);return false;}
        if(!count)return true;
        auto list=(PFN_vkEnumerateInstanceExtensionProperties)get(nullptr,"vkEnumerateInstanceExtensionProperties");
        if(!list||list(nullptr,&n,nullptr)!=VK_SUCCESS)return false;
        std::vector<VkExtensionProperties> exts(n);
        return list(nullptr,&n,exts.data())==VK_SUCCESS && merge(ci,count,needed,exts);
    }
    // Both packaged Win64 NGX features currently request this set.
    // Only reserve extensions exposed by the selected adapter. The live
    // runtime must still confirm its requirements and capabilities before
    // we enable or advertise either feature.
    static constexpr const char* reserved[]={
        "VK_NVX_binary_import","VK_NVX_image_view_handle",
        VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME,VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME
    };
    bool reserve(VkDeviceCreateInfo& ci,VkInstance inst,VkPhysicalDevice gpu,PFN_vkGetInstanceProcAddr get){
        auto list=(PFN_vkEnumerateDeviceExtensionProperties)get(inst,"vkEnumerateDeviceExtensionProperties");
        uint32_t n=0;
        if(!list||list(gpu,nullptr,&n,nullptr)!=VK_SUCCESS||!n)return false;
        std::vector<VkExtensionProperties> exts(n);
        if(list(gpu,nullptr,&n,exts.data())!=VK_SUCCESS)return false;
        for(auto name:reserved)
            if(std::none_of(exts.begin(),exts.end(),[&](const auto& e){return !strcmp(name,e.extensionName);}))return false;
        for(uint32_t i=0;i<ci.enabledExtensionCount;++i)names.push_back(ci.ppEnabledExtensionNames[i]);
        for(auto name:reserved)names.push_back(name);
        ci.enabledExtensionCount=uint32_t(names.size());ci.ppEnabledExtensionNames=names.data();
        return true;
    }
    bool device(VkDeviceCreateInfo& ci,VkInstance instance,VkPhysicalDevice gpu,PFN_vkGetInstanceProcAddr get,bool fg=false,bool verify=false){
        VkPhysicalDeviceProperties props{};
        ((PFN_vkGetPhysicalDeviceProperties)get(instance,"vkGetPhysicalDeviceProperties"))(gpu,&props);
        if(props.vendorID!=0x10de){log("DLSS requires a supported NVIDIA GPU");return false;}
        std::lock_guard<std::mutex> guard(apiLock);
        Info info;uint32_t count=0,n=0;VkExtensionProperties* needed=nullptr;
        if(fg)info.discovery.FeatureID=NVSDK_NGX_Feature_FrameGeneration;
        auto r=NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance,gpu,&info.discovery,&count,&needed);
        if(NVSDK_NGX_FAILED(r)){log("NGX device discovery failed 0x%x",r);return false;}
        if(!count)return true;
        if(verify){
            for(uint32_t i=0;i<count;++i){
                if(std::none_of(std::begin(reserved),std::end(reserved),[&](auto v){return !strcmp(v,needed[i].extensionName);})){
                    log("NGX requires an additional device extension: %s",needed[i].extensionName);
                    return false;
                }
            }
            return true;
        }
        auto list=(PFN_vkEnumerateDeviceExtensionProperties)get(instance,"vkEnumerateDeviceExtensionProperties");
        if(!list||list(gpu,nullptr,&n,nullptr)!=VK_SUCCESS)return false;
        std::vector<VkExtensionProperties> exts(n);
        return list(gpu,nullptr,&n,exts.data())==VK_SUCCESS && merge(ci,count,needed,exts);
    }
};
}
