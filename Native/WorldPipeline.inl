    void setupPipeline(){
        VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT};
        VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sc.bindingCount=1;sc.pBindings=&binding;
        if(!textures)VK_CHECK(d.CreateDescriptorSetLayout(d.id,&sc,nullptr,&textures));
        VkDescriptorPoolSize ps{binding.descriptorType,8192};
        VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pc.maxSets=8192;pc.flags=VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;pc.poolSizeCount=1;pc.pPoolSizes=&ps;
        VK_CHECK(d.CreateDescriptorPool(d.id,&pc,nullptr,&descriptors));
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=descriptors;alloc.descriptorSetCount=1;alloc.pSetLayouts=&textures;
        VK_CHECK(d.AllocateDescriptorSets(d.id,&alloc,&set));
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter=si.minFilter=VK_FILTER_LINEAR;
        VK_CHECK(d.CreateSampler(d.id,&si,nullptr,&sampler));
        if(useSR){
            // The same depth-only view provided to NGX. Do not require
            // linear filtering support on D32_SFLOAT_S8_UINT.
            si.magFilter=si.minFilter=VK_FILTER_NEAREST;
            VK_CHECK(d.CreateSampler(d.id,&si,nullptr,&impactSampler));
            VK_CHECK(d.AllocateDescriptorSets(d.id,&alloc,&impactDepth));
            const VkDescriptorImageInfo image{impactSampler,z.view,sampled};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=impactDepth;write.descriptorCount=1;
            write.descriptorType=binding.descriptorType;write.pImageInfo=&image;
            d.UpdateDescriptorSets(d.id,1,&write,0,nullptr);
        }
        if(layout)return;
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT,0,128};
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lc.pushConstantRangeCount=1;lc.pPushConstantRanges=&range;
        VkDescriptorSetLayout sets[]={textures,textures,textures,textures,VK_NULL_HANDLE};
        if(d.rayMaterials){
            VkDescriptorSetLayoutBinding bindings[8]{};
            effectBindings(bindings);
            sc.bindingCount=8;sc.pBindings=bindings;
            VK_CHECK(d.CreateDescriptorSetLayout(d.id,&sc,nullptr,&rayLayout));
            sets[4]=rayLayout;
        }
        lc.setLayoutCount=rayLayout?5:4;lc.pSetLayouts=sets;
        VK_CHECK(d.CreatePipelineLayout(d.id,&lc,nullptr,&layout));
        VkShaderModuleCreateInfo mod{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mod.codeSize=sizeof(worldVert);mod.pCode=worldVert;
        VK_CHECK(d.CreateShaderModule(d.id,&mod,nullptr,&vert));
        mod.codeSize=sizeof(worldCoverVert);mod.pCode=worldCoverVert;
        VK_CHECK(d.CreateShaderModule(d.id,&mod,nullptr,&coverVert));
        mod.codeSize=sizeof(worldFrag);mod.pCode=worldFrag;
        VK_CHECK(d.CreateShaderModule(d.id,&mod,nullptr,&frag));
        if(rayLayout){
            mod.codeSize=sizeof(worldRayFrag);mod.pCode=worldRayFrag;
            VK_CHECK(d.CreateShaderModule(d.id,&mod,nullptr,&rayFrag));
            mod.codeSize=sizeof(worldOpaqueFrag);mod.pCode=worldOpaqueFrag;
            VK_CHECK(d.CreateShaderModule(d.id,&mod,nullptr,&opaqueFrag));
        }
    }
    static bool simpleStyle(const Draw& draw,unsigned material){
        return !draw.layers&&!draw.surface&&draw.ammo==AmmoMask::None&&draw.blend==0&&
               (material==0||(material==2&&draw.opaqueCoverage));
    }
    static uint64_t pipelineKey(const Draw& draw,unsigned material,bool canvas=false,bool nativeMark=false,bool rigid=false){
        const bool water=(material&1u)&&(draw.surface&Draw::ReflectWater);
        const unsigned blend=water?2u:draw.blend==8?3u:draw.blend;
        const bool early=material&&draw.opaqueCoverage&&!water;
        return blend|(canvas<<4)|(nativeMark<<5)|((material!=0)<<6)|(early<<7)|
               (simpleStyle(draw,material)<<8)|(draw.coverInstance<<9)|(rigid<<10);
    }
    unsigned drawMaterial(const Draw& draw) const {
        return (draw.environment&&d.opt.reflections?1u:0u)|(draw.relight&&d.opt.rtgi?2u:0u);
    }
    VkPipeline selectPipeline(const Draw& draw,bool nativeMark=false,bool rigid=false){
        const auto* m=draw.current.column;
        const bool canvas=draw.ui&&!draw.target&&!draw.layers&&(draw.blend==2||draw.blend==6)&&
                          m[3]==0.f&&m[7]==0.f&&m[11]==0.f;
        const unsigned material=raySet?drawMaterial(draw):0u;
        auto key=pipelineKey(draw,material,canvas,nativeMark,rigid);
        auto& current=pipelines[key];
        if(current)return current;
        if((current=takeWarmPipeline(key)))return current;
        auto start=std::chrono::steady_clock::now();
        current=createGraphics(draw,material,canvas,nativeMark,rigid);
        if(profilePipelines){
            double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            ++syncPipelines;pipelineTime+=elapsed;peakPipeline=std::max(peakPipeline,elapsed);
            if(elapsed>=5.)log("Pipeline stall frame %u key %llx %.3f ms",frames,key,elapsed);
        }
        return current;
    }
    VkPipeline createGraphics(const Draw& draw,unsigned material,bool canvas=false,bool nativeMark=false,bool rigid=false){
        // The fluid's original additive/opaque blend stays intact whenever
        // the hardware ray scene is unavailable, including profile changes.
        const bool water=(material&1u)&&(draw.surface&Draw::ReflectWater);
        const bool early=material&&draw.opaqueCoverage&&!water;
        VkPipeline current{};
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(auto& stage:stages){stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;stage.pName="main";}
        const bool instancing=draw.coverInstance||rigid;
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=instancing?coverVert:vert;
        const VkBool32 rigidVertex=rigid;
        const VkSpecializationMapEntry rigidEntry{0,0,sizeof(rigidVertex)};
        const VkSpecializationInfo vsSpec{1,&rigidEntry,sizeof(rigidVertex),&rigidVertex};
        if(instancing)stages[0].pSpecializationInfo=&vsSpec;
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=early?opaqueFrag:material?rayFrag:frag;
        VkSpecializationMapEntry entries[]={{3,0,4},{4,4,4},{5,8,4}};
        struct { unsigned canvas,nativeMark,simple; }
            specData{canvas,nativeMark,simpleStyle(draw,material)};
        VkSpecializationInfo spec{uint32_t(std::size(entries)),entries,sizeof(specData),&specData};
        stages[1].pSpecializationInfo=&spec;
        VkVertexInputBindingDescription vb[]={{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},
            {1,sizeof(LayerVertex),VK_VERTEX_INPUT_RATE_VERTEX},{2,sizeof(Style),VK_VERTEX_INPUT_RATE_INSTANCE}};
        VkVertexInputAttributeDescription attribs[]={{0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,x)},
            {1,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,u)},{2,0,rgba,offsetof(Vertex,color)},{3,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(Vertex,lu)},
            {4,0,VK_FORMAT_R16G16B16A16_SINT,offsetof(Vertex,motion)},
            {5,1,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(LayerVertex,a)},
            {6,1,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(LayerVertex,b)},
            {7,1,VK_FORMAT_R32G32B32_SFLOAT,offsetof(LayerVertex,reflection)},
            {8,0,VK_FORMAT_R8G8B8A8_SNORM,offsetof(Vertex,worldNormal)},
            {9,2,VK_FORMAT_R32G32B32_UINT,0}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount=uint32_t(std::size(vb));vi.pVertexBindingDescriptions=vb;
        vi.vertexAttributeDescriptionCount=uint32_t(sizeof(attribs)/sizeof(attribs[0]));vi.pVertexAttributeDescriptions=attribs;
        VkVertexInputAttributeDescription instanced[15]{};
        if(instancing){
            vb[2].stride=sizeof(CoverStyle);
            for(unsigned k:{0u,1u,3u,9u})instanced[k]=attribs[k];
            instanced[2]={2,2,rgba,offsetof(CoverStyle,color)};
            instanced[8]={8,2,VK_FORMAT_R32_SFLOAT,offsetof(CoverStyle,alpha)};
            if(rigid){
                instanced[2]=attribs[2];
                instanced[8]=attribs[8];
            }
            instanced[14]=attribs[4];
            instanced[14].location=14;
            for(uint32_t k=0;k<4;++k){
                instanced[4+k]={4+k,2,VK_FORMAT_R32G32B32A32_SFLOAT,uint32_t(offsetof(CoverStyle,current))+16*k};
                instanced[10+k]={10+k,2,VK_FORMAT_R32G32B32A32_SFLOAT,uint32_t(offsetof(CoverStyle,previous))+16*k};
            }
            vi.vertexAttributeDescriptionCount=uint32_t(std::size(instanced));
            vi.pVertexAttributeDescriptions=instanced;
        }
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth=1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState blends[2]{};
        for(auto& b:blends)b.colorWriteMask=15;
        auto& b=blends[0];
        auto blend=[&](VkBlendFactor src,VkBlendFactor dst){
            b.blendEnable=VK_TRUE;b.srcColorBlendFactor=src;b.dstColorBlendFactor=dst;
            b.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;b.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blends[1].colorWriteMask=0;
        };
        switch(water?2u:draw.blend){
        case 1:blend(VK_BLEND_FACTOR_DST_COLOR,VK_BLEND_FACTOR_SRC_COLOR);break;
        case 2:blend(VK_BLEND_FACTOR_SRC_ALPHA,VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);break;
        case 3:blend(VK_BLEND_FACTOR_ONE,VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);break;
        case 4:blend(VK_BLEND_FACTOR_ONE,VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR);break;
        case 5:blend(VK_BLEND_FACTOR_ZERO,VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR);break;
        case 6:blend(VK_BLEND_FACTOR_SRC_ALPHA,VK_BLEND_FACTOR_ONE);break;
        case 7:b.colorWriteMask=blends[1].colorWriteMask=0;break;
        case 8:blend(VK_BLEND_FACTOR_ONE,VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);break;
        case 9:blend(VK_BLEND_FACTOR_ONE,VK_BLEND_FACTOR_ONE);break;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount=2;cb.pAttachments=blends;
        VkDynamicState dyn[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR,VK_DYNAMIC_STATE_DEPTH_BIAS,
            VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,VK_DYNAMIC_STATE_STENCIL_REFERENCE,
            VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE,VK_DYNAMIC_STATE_CULL_MODE,VK_DYNAMIC_STATE_FRONT_FACE,
            VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
            VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,VK_DYNAMIC_STATE_STENCIL_OP,VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE};
        VkPipelineDynamicStateCreateInfo dc{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dc.dynamicStateCount=uint32_t(std::size(dyn));dc.pDynamicStates=dyn;
        VkPipelineViewportStateCreateInfo views{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        views.viewportCount=views.scissorCount=1;
        VkFormat formats[]={rgba,motionFormat};
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount=2;ri.pColorAttachmentFormats=formats;ri.depthAttachmentFormat=ri.stencilAttachmentFormat=depthFormat;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,&ri};
        gp.stageCount=2;gp.pStages=stages;gp.pVertexInputState=&vi;gp.pInputAssemblyState=&ia;gp.pViewportState=&views;
        gp.pRasterizationState=&raster;gp.pMultisampleState=&ms;gp.pDepthStencilState=&depth;
        gp.pColorBlendState=&cb;gp.pDynamicState=&dc;gp.layout=layout;
        VK_CHECK(d.CreateGraphicsPipelines(d.id,d.pipelineCache,1,&gp,nullptr,&current));
        return current;
    }
