// Private images persist until the renderer changes settings or shuts down.
// No changes to application descriptors or graphics pipeline state.
struct alignas(16) ScreenLighting {
    FireflyLights lights;
    uint32_t heat;
};
static_assert(offsetof(ScreenLighting,heat)==sizeof(FireflyLights));
void releaseEffect(Device& d,Effect& fx){
    VkDevice h=d.id;
    if(fx.scene){fx.scene->release(d);delete fx.scene;}
    if(fx.screenLights){fx.screenLights->release(d);delete fx.screenLights;}
    if(fx.pipe)d.DestroyPipeline(h,fx.pipe,nullptr);
    if(fx.tracePipe)d.DestroyPipeline(h,fx.tracePipe,nullptr);
    if(fx.pool)d.DestroyDescriptorPool(h,fx.pool,nullptr);
    if(fx.layout)d.DestroyPipelineLayout(h,fx.layout,nullptr);
    if(fx.setLayout)d.DestroyDescriptorSetLayout(h,fx.setLayout,nullptr);
    if(fx.sampler)d.DestroySampler(h,fx.sampler,nullptr);
    if(fx.dst.view)d.DestroyImageView(h,fx.dst.view,nullptr);
    if(fx.dst.img)d.DestroyImage(h,fx.dst.img,nullptr);
    if(fx.dst.mem)d.FreeMemory(h,fx.dst.mem,nullptr);
    if(fx.indirect.view)d.DestroyImageView(h,fx.indirect.view,nullptr);
    if(fx.indirect.img)d.DestroyImage(h,fx.indirect.img,nullptr);
    if(fx.indirect.mem)d.FreeMemory(h,fx.indirect.mem,nullptr);
    fx={};
}
bool surface(Device& d,Surface& v,VkExtent3D size,VkFormat format,VkImageUsageFlags use,VkImageAspectFlags aspect,
             uint32_t levels=1,uint32_t layers=1){
    VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    i.imageType=VK_IMAGE_TYPE_2D;i.format=format;i.extent=size;i.mipLevels=levels;i.arrayLayers=layers;
    i.samples=VK_SAMPLE_COUNT_1_BIT;i.tiling=VK_IMAGE_TILING_OPTIMAL;i.usage=use;
    if(d.CreateImage(d.id,&i,nullptr,&v.img)!=VK_SUCCESS)return false;
    VkMemoryRequirements req{};d.GetImageMemoryRequirements(d.id,v.img,&req);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    a.allocationSize=req.size;
    for(;a.memoryTypeIndex<d.mem.memoryTypeCount;++a.memoryTypeIndex)
        if((req.memoryTypeBits&(1u<<a.memoryTypeIndex)) &&
           (d.mem.memoryTypes[a.memoryTypeIndex].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))break;
    if(a.memoryTypeIndex>=d.mem.memoryTypeCount || d.AllocateMemory(d.id,&a,nullptr,&v.mem)!=VK_SUCCESS)return false;
    if(d.BindImageMemory(d.id,v.img,v.mem,0)!=VK_SUCCESS)return false;
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image=v.img;view.viewType=layers>1?VK_IMAGE_VIEW_TYPE_2D_ARRAY:VK_IMAGE_VIEW_TYPE_2D;view.format=format;
    view.subresourceRange={aspect,0,levels,0,layers};
    return d.CreateImageView(d.id,&view,nullptr,&v.view)==VK_SUCCESS;
}
// The ray scene is built once, then shared by material and compute shaders.
// Use an identical layout even when the optional velocity image is unused.
void effectBindings(VkDescriptorSetLayoutBinding (&bindings)[8]){
    for(unsigned n=0;n<3;n++)bindings[n]={n,n==2?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    bindings[3]={3,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[4]={4,VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[5]={5,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    bindings[6]={6,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    bindings[7]={7,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
}
bool makeEffect(Device& d,Effect& fx,const Pass& p){
    const auto h=d.id;
    fx.size=p.color.size; fx.cFormat=p.color.format; fx.zFormat=p.depth.format;
    if(!surface(d,fx.dst,fx.size,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT))return false;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if(d.CreateSampler(h,&si,nullptr,&fx.sampler)!=VK_SUCCESS)return false;
    const bool queries=d.opt.rt()||p.mirrors;
    VkDescriptorSetLayoutBinding bindings[8]{};
    effectBindings(bindings);
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount=queries?8:4;li.pBindings=bindings;
    if(d.CreateDescriptorSetLayout(h,&li,nullptr,&fx.setLayout)!=VK_SUCCESS)return false;
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkPushConstantRange camera{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(rt::Camera)};
    static_assert(sizeof(HealthLights)<=sizeof(rt::Camera));
    pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&camera;
    pl.setLayoutCount=1;pl.pSetLayouts=&fx.setLayout;
    if(d.CreatePipelineLayout(h,&pl,nullptr,&fx.layout)!=VK_SUCCESS)return false;
    VkDescriptorPoolSize counts[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,2},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,3},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2},{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,1}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets=1;pi.poolSizeCount=queries?4:3;pi.pPoolSizes=counts;
    if(d.CreateDescriptorPool(h,&pi,nullptr,&fx.pool)!=VK_SUCCESS)return false;
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool=fx.pool;alloc.descriptorSetCount=1;alloc.pSetLayouts=&fx.setLayout;
    if(d.AllocateDescriptorSets(h,&alloc,&fx.set)!=VK_SUCCESS)return false;
    // Both scene attachments are sampled already for reconstruction.
    // clearPass releases all effects before replacing these views.
    VkDescriptorImageInfo images[]={{fx.sampler,p.color.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {fx.sampler,p.depth.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},{VK_NULL_HANDLE,fx.dst.view,VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet writes[5]{};
    for(unsigned n=0;n<3;n++){
        writes[n].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[n].dstSet=fx.set;writes[n].dstBinding=n;
        writes[n].descriptorCount=1;writes[n].descriptorType=bindings[n].descriptorType;writes[n].pImageInfo=&images[n];
    }
    if(queries){
        fx.scene=new rt::Scene{};
        if(!fx.scene->prepare(d,fx,p))return false;
        {
            // Mirror-only and depth variants specialize out all accesses,
            // but still provide a valid storage descriptor for the module.
            const auto extent=d.opt.rt()&&!d.opt.depth?fx.size:VkExtent3D{1,1,1};
            // Layer zero holds the horizontal pass. Layers one and two
            // alternate as read-only history and this frame's new estimate.
            if(!surface(d,fx.indirect,extent,VK_FORMAT_R32G32B32A32_UINT,VK_IMAGE_USAGE_STORAGE_BIT,VK_IMAGE_ASPECT_COLOR_BIT,1,3))return false;
            VkDescriptorImageInfo info{VK_NULL_HANDLE,fx.indirect.view,VK_IMAGE_LAYOUT_GENERAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=fx.set;write.dstBinding=7;write.descriptorCount=1;
            write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;write.pImageInfo=&info;
            d.UpdateDescriptorSets(h,1,&write,0,nullptr);
        }
        if(p.velocity){
            VkDescriptorImageInfo velocity{VK_NULL_HANDLE,p.velocity->view,VK_IMAGE_LAYOUT_GENERAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=fx.set;write.dstBinding=6;write.descriptorCount=1;
            write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;write.pImageInfo=&velocity;
            d.UpdateDescriptorSets(h,1,&write,0,nullptr);
        }
    }else{
        // The screen shader has no BLAS. Reuse its first storage binding
        // without requiring device addresses or enlarging push constants.
        fx.screenLights=new rt::Buffer{};
        if(!fx.screenLights->create(d,sizeof(ScreenLighting),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true,false))return false;
        VkDescriptorBufferInfo info{fx.screenLights->buf,0,sizeof(ScreenLighting)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=fx.set;write.dstBinding=3;write.descriptorCount=1;
        write.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;write.pBufferInfo=&info;
        d.UpdateDescriptorSets(h,1,&write,0,nullptr);
    }
    d.UpdateDescriptorSets(h,3,writes,0,nullptr);
    return true;
}
// Visibility can change mid-frame as the camera moves. Keep heat in the
// per-frame scene data to avoid compiling another pipeline on that turn.
unsigned lightingFlags(const Options& opt){
    return (opt.ao?1:0)|(opt.gi?2:0)|(opt.depth?8:0)|(opt.rtao?16:0)|(opt.rtgi?32:0);
}
LightingPipelines compileLighting(Device& d,VkPipelineLayout layout,bool ray,bool motion,uint32_t flags){
    LightingPipelines pair{};
    const auto h=d.id;
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize=sizeof(LightingSPV);mi.pCode=LightingSPV;
    if(ray){mi.codeSize=sizeof(raysSPV);mi.pCode=raysSPV;}
    if(ray&&motion){mi.codeSize=sizeof(raysMotionSPV);mi.pCode=raysMotionSPV;}
    VkShaderModule module{};
    if(d.CreateShaderModule(h,&mi,nullptr,&module)!=VK_SUCCESS)return {};
    VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pc.layout=layout;pc.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pc.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pc.stage.module=module;pc.stage.pName="main";
    VkSpecializationMapEntry entry{0,0,sizeof(flags)};
    VkSpecializationInfo spec{1,&entry,sizeof(flags),&flags};
    pc.stage.pSpecializationInfo=&spec;
    auto start=std::chrono::steady_clock::now();
    auto result=d.CreateComputePipelines(h,d.pipelineCache,1,&pc,nullptr,&pair.light);
    if(result==VK_SUCCESS&&ray&&(flags&48u)&&!(flags&8u)){
        // The horizontal trace is independent of the molten bloom variant.
        const uint32_t traceFlags=(flags&48u)|128u;
        spec.pData=&traceFlags;
        result=d.CreateComputePipelines(h,d.pipelineCache,1,&pc,nullptr,&pair.trace);
    }
    if(std::getenv("UTVK_PROFILE"))
        log("Lighting pipeline flags %u %.2f ms",flags,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    d.DestroyShaderModule(h,module,nullptr);
    if(result!=VK_SUCCESS){
        if(pair.light)d.DestroyPipeline(h,pair.light,nullptr);
        if(pair.trace)d.DestroyPipeline(h,pair.trace,nullptr);
        return {};
    }
    return pair;
}
bool effectPipeline(Device& d,Effect& fx,const Pass& p){
    if(fx.pipe)return true;
    const unsigned flags=lightingFlags(d.opt);
    const auto pair=compileLighting(d,fx.layout,fx.scene!=nullptr,p.velocity!=nullptr,flags);
    fx.pipe=pair.light;
    fx.tracePipe=pair.trace;
    return fx.pipe!=VK_NULL_HANDLE;
}
Effect* prepareEffect(Device& d,VkCommandBuffer cmd,const Pass& p){
    // The renderer passes its opaque attachments before reconstruction and HUD.
    Effect* selected=nullptr;
    for(auto& e:d.effects)
        if(e.size.width==p.width && e.size.height==p.height && e.zFormat==p.depth.format &&
           bool(e.scene)==(d.opt.rt()||p.mirrors))selected=&e;
    const bool reuse=selected!=nullptr;
    if(!selected){
        // Keep resize history bounded and avoid destroying objects still in flight.
        uint64_t pixels=uint64_t(p.width)*p.height;
        for(auto& e:d.effects)pixels+=uint64_t(e.size.width)*e.size.height;
        if(pixels>31000000 || d.effects.size()>=8){
            if(!d.reported)log("Effect cache limit reached. Restart after changing resolution.");
            d.reported=true;return nullptr;
        }
        auto& fx=d.effects.emplace_back();
        bool ready=makeEffect(d,fx,p)&&effectPipeline(d,fx,p);
        if(!ready && (d.opt.rt()||p.mirrors)){
            log("Ray resources unavailable, falling back to screen space");
            releaseEffect(d,fx);d.opt.fallback();
            d.mirrorFailed=true;
            auto fallback=p;fallback.mirrors=false;
            ready=makeEffect(d,fx,fallback)&&effectPipeline(d,fx,fallback);
        }
        if(!ready){
            releaseEffect(d,fx); d.effects.pop_back();
            log("No compatible lighting resources. Falling back to passthrough.");
            d.opt={false,false,false,false,false,false,false};return nullptr;
        }
        selected=&fx;log("Lighting pass active: %ux%u z=%d",p.width,p.height,p.depth.format);
    }
    auto& fx=*selected;
    if(reuse&&fx.scene&&!fx.scene->prepare(d,fx,p)){
        log("Ray scene unavailable. Skipping lighting pass.");
        return nullptr;
    }
    if(fx.scene)fx.scene->build(d,cmd,p.scene);
    if(fx.screenLights){
        auto* data=static_cast<ScreenLighting*>(fx.screenLights->mapped);
        if(p.scene&&p.scene->fireflies.active())memcpy(&data->lights,&p.scene->fireflies,sizeof(FireflyLights));
        else std::memset(&data->lights,0,sizeof(FireflyLights));
        // Bloom can change without recompiling the pipeline or the ray scene.
        data->heat=(p.heat?1u:0u)|(d.opt.bloom?2u:0u);
    }
    return selected;
}
bool applyEffect(Device& d,VkCommandBuffer cmd,const Pass& p,Effect& fx){
    const VkImageAspectFlags zMask=VK_IMAGE_ASPECT_DEPTH_BIT|(p.depth.format==VK_FORMAT_D32_SFLOAT?0:VK_IMAGE_ASPECT_STENCIL_BIT);
    constexpr auto color=VK_IMAGE_ASPECT_COLOR_BIT;
    constexpr auto src=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   shader=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, general=VK_IMAGE_LAYOUT_GENERAL, undef=VK_IMAGE_LAYOUT_UNDEFINED;
    constexpr auto all=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, trans=VK_PIPELINE_STAGE_TRANSFER_BIT, comp=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    constexpr auto read=VK_ACCESS_TRANSFER_READ_BIT,write=VK_ACCESS_TRANSFER_WRITE_BIT,
                   accessR=VK_ACCESS_SHADER_READ_BIT, accessW=VK_ACCESS_SHADER_WRITE_BIT;
    constexpr VkAccessFlags rw=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    auto change=[](VkImage img,VkImageAspectFlags a,VkImageLayout from,VkImageLayout to,VkAccessFlags before,VkAccessFlags after){
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask=before;b.dstAccessMask=after;b.oldLayout=from;b.newLayout=to;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=img;b.subresourceRange={a,0,1,0,1};return b;
    };
    auto barriers=[&](VkPipelineStageFlags a,VkPipelineStageFlags b,std::initializer_list<VkImageMemoryBarrier> bs){
        d.CmdPipelineBarrier(cmd,a,b,0,0,nullptr,0,nullptr,uint32_t(bs.size()),bs.begin());
    };
    barriers(all,comp,{change(p.color.handle,color,p.cl,shader,rw,accessR),
        change(p.depth.handle,zMask,p.dl,shader,rw,accessR),
        change(fx.dst.img,color,undef,general,0,accessW)});
    if(fx.scene){
        if(p.velocity)barriers(all,comp,{change(p.velocity->img,color,p.cl,general,rw,accessW)});
        const rt::Camera camera(p);
        d.CmdPushConstants(cmd,fx.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(camera),&camera);
    }else{
        const HealthLights empty{};
        const auto& lights=p.scene?p.scene->health:empty;
        d.CmdPushConstants(cmd,fx.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(lights),&lights);
    }
    d.CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,fx.layout,0,1,&fx.set,0,nullptr);
    if(fx.indirect.img){
        const bool valid=fx.scene->historyFrame!=0;
        auto b=change(fx.indirect.img,color,valid?general:undef,general,valid?accessW:0,accessR|accessW);
        b.subresourceRange.layerCount=3;
        barriers(all,comp,{b});
    }
    if(fx.tracePipe){
        d.CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,fx.tracePipe);
        d.CmdDispatch(cmd,(p.width+255)/256,p.height,1);
        d.stamp(cmd,FrameTimes::indirect);
        barriers(comp,comp,{change(fx.indirect.img,color,general,general,accessW,accessR)});
    }
    d.CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,fx.pipe);
    const uint32_t height=fx.scene?32:8;
    d.CmdDispatch(cmd,(p.width+7)/8,(p.height+height-1)/height,1);
    if(fx.tracePipe){
        fx.scene->nextFrame=p.frame+1;
        fx.scene->historyFrame=(fx.scene->historyFrame+1)&0x7fffffffu;
    }
    if(fx.scene)++d.queryFrames;
    if(fx.scene&&p.velocity)barriers(comp,all,{change(p.velocity->img,color,general,p.cl,accessW,rw)});
    barriers(comp,trans,{change(fx.dst.img,color,general,src,accessW,read),
                         change(p.color.handle,color,shader,dst,accessR,write)});
    VkImageCopy region{};region.srcSubresource=region.dstSubresource={color,0,0,1};region.extent=fx.size;
    d.CmdCopyImage(cmd,fx.dst.img,src,p.color.handle,dst,1,&region);
    barriers(trans|comp,all,{change(p.color.handle,color,dst,p.cl,write,rw),
                             change(p.depth.handle,zMask,shader,p.dl,accessR,rw)});
    return true;
}
