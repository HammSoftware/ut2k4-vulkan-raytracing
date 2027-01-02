// SPDX-License-Identifier: MPL-2.0
// Extra presentation controls are deliberately independent of VKM1..3.
// An existing renderer profile remains usable when downgrading the driver.
    bool colorSpaces{},hdrCapable{},hdrActive{},resetMeter=true;
    Surface extended;
    Buffer meterState;
    VkDescriptorSetLayout displaySetLayout{};
    VkPipelineLayout displayLayout{};
    VkPipeline meterPipeline{},hdrPipeline{};
    VkDescriptorPool displayPool{};
    VkDescriptorSet setsDisplay[2]{};
    VkImageView sourcesDisplay[2]{};

    unsigned lookMask() const {
        return (d.opt.bloom?1u:0)|(d.opt.autoExposure?2u:0)|(d.opt.volumetrics?4u:0)|
               (d.opt.frameGraph?8u:0)|(d.opt.hdr?16u:0);
    }
    void setLook(unsigned value){
        d.opt.bloom=value&1;
        d.opt.autoExposure=value&2;
        d.opt.volumetrics=value&4;
        d.opt.frameGraph=value&8;
        d.opt.hdr=value&16;
        resetMeter=true;
    }
    void loadLook(){
        if(auto f=std::fopen(profileFile("VulkanLook.ini").c_str(),"rb")){
            char data[32]{};
            const auto n=std::fread(data,1,sizeof(data),f);
            std::fclose(f);
            std::string line(data,n);
            if(line.size()>=2&&line.compare(line.size()-2,2,"\r\n")==0)line.erase(line.size()-2,1);
            for(unsigned i=0;i<32;++i)
                if(line=="LOOK1 "+std::to_string(i)+"\n"){setLook(i);break;}
        }
    }
    bool storeLook(unsigned value){
#ifdef _WIN32
        const std::string tmp="VulkanLook.ini."+std::to_string(GetCurrentProcessId())+".tmp";
#else
        const auto path=profileFile("VulkanLook.ini");
        const std::string tmp=path+"."+std::to_string(getpid())+".tmp";
#endif
        const auto text="LOOK1 "+std::to_string(value)+"\n";
        auto file=std::fopen(tmp.c_str(),"wb");
        if(!file)return false;
        const bool ok=std::fwrite(text.data(),1,text.size(),file)==text.size();
#ifdef _WIN32
        if(std::fclose(file)||!ok||!MoveFileExA(tmp.c_str(),"VulkanLook.ini",MOVEFILE_REPLACE_EXISTING)){
            DeleteFileA(tmp.c_str());return false;
#else
        if(std::fclose(file)||!ok||std::rename(tmp.c_str(),path.c_str())){
            std::remove(tmp.c_str());return false;
#endif
        }
        return true;
    }
    std::string lookCommand(std::u16string_view command){
        if(command==u"VULKANMENU LOOK")
            return std::string("LOOK1 ")+std::to_string(lookMask())+(hdrCapable?" 1":" 0");
        unsigned mask=0;
        for(;mask<32;++mask){
            const std::string expected="VULKANMENU LOOK "+std::to_string(mask);
            if(std::u16string(expected.begin(),expected.end())==command)break;
        }
        if(mask>=32||((mask&16)&&!hdrCapable))return "LOOK1 INVALID";
        const auto before=lookMask();
        const auto change=mask^before;
        if(!change)return "LOOK1 OK";
        finishFrame();
        // Confirm the requested surface before committing the preference.
        if(change&16){
            d.opt.hdr=bool(mask&16);
            rebuild=true;
            try{
                if(!prepareSwapchain()||hdrActive!=bool(mask&16)){
                    setLook(before);rebuild=true;
                    return "LOOK1 ERROR";
                }
            }catch(const std::exception& e){
                log("Cannot switch HDR output: %s",e.what());
                setLook(before);rebuild=true;
                return "LOOK1 ERROR";
            }
        }
        if(!storeLook(mask)){
            if(change&16){setLook(before);rebuild=true;}
            return "LOOK1 ERROR";
        }
        if(change&8)historyCount=graphCursor=0;
        setLook(mask);
        return "LOOK1 OK";
    }
    void clearDisplay(){
        if(displayPool)d.DestroyDescriptorPool(d.id,displayPool,nullptr);
        for(auto p:{meterPipeline,hdrPipeline})if(p)d.DestroyPipeline(d.id,p,nullptr);
        if(displayLayout)d.DestroyPipelineLayout(d.id,displayLayout,nullptr);
        if(displaySetLayout)d.DestroyDescriptorSetLayout(d.id,displaySetLayout,nullptr);
        if(extended.view)d.DestroyImageView(d.id,extended.view,nullptr);
        if(extended.img)d.DestroyImage(d.id,extended.img,nullptr);
        if(extended.mem)d.FreeMemory(d.id,extended.mem,nullptr);
        extended={};
        meterState.release(d);
        displayPool={};displayLayout={};displaySetLayout={};meterPipeline=hdrPipeline={};
        sourcesDisplay[0]=sourcesDisplay[1]={};
        resetMeter=true;
    }
    void displaySetup(bool hdr){
        if(displayLayout&&(!hdr||hdrPipeline))return;
        clearDisplay();
        try{
            if(hdr)require(surface(d,extended,{d.width,d.height,1},VK_FORMAT_R16G16B16A16_SFLOAT,
                 VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,colorAspect),"HDR surface");
            float neutral=1;
            meterState.write(d,&neutral,sizeof(neutral),VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
            constexpr auto stage=VK_SHADER_STAGE_COMPUTE_BIT;
            VkDescriptorSetLayoutBinding bindings[]={
                {0,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage,nullptr},
                {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,stage,nullptr},
                {2,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,stage,nullptr}};
            VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            li.pBindings=bindings;li.bindingCount=hdr?3:2;
            VK_CHECK(d.CreateDescriptorSetLayout(d.id,&li,nullptr,&displaySetLayout));
            VkPushConstantRange range{stage,0,8};
            VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pi.pSetLayouts=&displaySetLayout;pi.setLayoutCount=1;
            pi.pPushConstantRanges=&range;pi.pushConstantRangeCount=1;
            VK_CHECK(d.CreatePipelineLayout(d.id,&pi,nullptr,&displayLayout));
            VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,4},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2}};
            VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            poolInfo.pPoolSizes=sizes;poolInfo.poolSizeCount=2;poolInfo.maxSets=2;
            VK_CHECK(d.CreateDescriptorPool(d.id,&poolInfo,nullptr,&displayPool));
            VkDescriptorSetLayout layouts[]={displaySetLayout,displaySetLayout};
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool=displayPool;alloc.descriptorSetCount=2;alloc.pSetLayouts=layouts;
            VK_CHECK(d.AllocateDescriptorSets(d.id,&alloc,setsDisplay));
            auto make=[&](auto& code,VkPipeline& result){
                VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
                mi.codeSize=sizeof(code);mi.pCode=code;
                VkShaderModule module{};
                VK_CHECK(d.CreateShaderModule(d.id,&mi,nullptr,&module));
                VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
                pc.layout=displayLayout;pc.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
                pc.stage.stage=stage;pc.stage.module=module;pc.stage.pName="main";
                const auto status=d.CreateComputePipelines(d.id,d.pipelineCache,1,&pc,nullptr,&result);
                d.DestroyShaderModule(d.id,module,nullptr);
                VK_CHECK(status);
            };
            make(displaySPV,meterPipeline);
            if(hdr)make(scRGBSPV,hdrPipeline);
        }catch(...){clearDisplay();throw;}
    }
    void displayDispatch(Surface& target,unsigned mode,float seconds=0){
        const unsigned slot=target.img==fg.output.img?1u:0u;
        auto& descriptor=setsDisplay[slot];
        if(sourcesDisplay[slot]!=target.view){
            VkDescriptorImageInfo image{{},target.view,storage},ext{{},extended.view,storage};
            VkDescriptorBufferInfo state{meterState.id,0,sizeof(float)};
            VkWriteDescriptorSet write[3]{};
            for(unsigned j=0;j<3;++j){
                write[j].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                write[j].dstSet=descriptor;write[j].dstBinding=j;write[j].descriptorCount=1;
                write[j].descriptorType=j==1?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            }
            write[0].pImageInfo=&image;write[1].pBufferInfo=&state;write[2].pImageInfo=&ext;
            d.UpdateDescriptorSets(d.id,extended.view?3:2,write,0,nullptr);
            sourcesDisplay[slot]=target.view;
        }
        struct {uint32_t mode;float seconds;} args{mode,seconds};
        d.CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,mode>=2?hdrPipeline:meterPipeline);
        d.CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,displayLayout,0,1,&descriptor,0,nullptr);
        d.CmdPushConstants(cmd,displayLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(args),&args);
        d.CmdDispatch(cmd,mode?(d.width+15)/16:1,mode?(d.height+15)/16:1,1);
    }
    void meter(Surface& target,VkImageLayout& from,bool cut){
        if(resetMeter||cut||deltaSeconds>.75f){
            *static_cast<float*>(meterState.mapped)=1.f;
            resetMeter=false;
        }
        transition(target,from,storage);
        displayDispatch(target,0,deltaSeconds);
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        b.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
        d.CmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0,1,&b,0,nullptr,0,nullptr);
        from=storage;
        d.stamp(cmd,FrameTimes::exposure);
    }
    void grade(Surface& target,VkImageLayout& from){
        transition(target,from,storage);
        if(d.opt.autoExposure)displayDispatch(target,1);
        if(hdrActive){
            if(d.opt.autoExposure)transition(target,storage,storage);
            transition(extended,discard,storage);
            displayDispatch(target,2);
        }
        from=storage;
        d.stamp(cmd,FrameTimes::exposure);
    }
    void encodeHdr(Surface& target,bool menu){
        transition(target,transfer,storage);
        transition(extended,menu?discard:storage,storage);
        displayDispatch(target,menu?4:3);
        transition(extended,storage,transfer);
        transition(target,storage,transfer);
        d.stamp(cmd,FrameTimes::output);
    }
