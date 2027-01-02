    static VkFormat textureFormat(BlockFormat fmt){
        switch(fmt){
        case BlockFormat::RGBA:return rgba;
        case BlockFormat::BC1:return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
        case BlockFormat::BC2:return VK_FORMAT_BC2_UNORM_BLOCK;
        case BlockFormat::BC3:return VK_FORMAT_BC3_UNORM_BLOCK;
        }
        return VK_FORMAT_UNDEFINED;
    }
    static size_t blockBytes(VkFormat format){
        return format==rgba?4u:format==VK_FORMAT_BC1_RGBA_UNORM_BLOCK?8u:16u;
    }
    static size_t mipBytes(VkFormat format,uint32_t w,uint32_t h){
        // Even a 1x1 compressed mip occupies a complete 4x4 block.
        if(format!=rgba){w=(w+3)/4;h=(h+3)/4;}
        return size_t(w)*h*blockBytes(format);
    }
    struct Texture {
        Surface surface{},depth{},velocity{};
        bool target{};
        VkDescriptorSet set{};
        VkSampler sampler{};
        Extent dim{};
        VkFormat format=rgba;
        uint32_t levels=1;
        std::vector<uint32_t> pending;
        size_t pendingSlot=SIZE_MAX;
        bool clampU{},clampV{},needed{};
        size_t uploadOffset(size_t at) const {
            // Vulkan requires a multiple of the destination block size.
            // The previous image may end on a 4- or 8-byte boundary.
            const size_t mask=blockBytes(format)-1;
            return (at+mask)&~mask;
        }
        size_t uploadEnd(size_t at) const {
            return pending.empty()?at:uploadOffset(at)+pending.size()*sizeof(uint32_t);
        }
    };
    std::unordered_map<uint64_t,Texture> images;
    // Rehashing images preserves references to its values. Erasing a texture
    // always goes through forgetTexture, including a target/format change.
    // Keep an O(1) removal slot for the common case of flushing a whole map.
    std::vector<Texture*> dirtyTextures;
    bool rebuildTextureSets=false;
    void queueTexture(Texture& t){
        if(t.pendingSlot!=SIZE_MAX)return;
        dirtyTextures.push_back(&t);
        t.pendingSlot=dirtyTextures.size()-1;
    }
    void forgetTexture(Texture& t){
        if(t.surface.img||t.set)finishFrame();
        if(t.pendingSlot!=SIZE_MAX){
            auto* last=dirtyTextures.back();
            dirtyTextures[t.pendingSlot]=last;
            last->pendingSlot=t.pendingSlot;
            dirtyTextures.pop_back();
        }
        if(t.set)d.FreeDescriptorSets(d.id,descriptors,1,&t.set);
        if(t.sampler)d.DestroySampler(d.id,t.sampler,nullptr);
        for(auto& part:{&t.surface,&t.depth,&t.velocity}){
            if(part->view)d.DestroyImageView(d.id,part->view,nullptr);
            if(part->img)d.DestroyImage(d.id,part->img,nullptr);
            if(part->mem)d.FreeMemory(d.id,part->mem,nullptr);
        }
        t={};
    }
    void newTexture(uint64_t id,Extent dim,std::vector<uint32_t>&& pixels,bool u,bool v,BlockFormat fmt){
        require(id&&valid(dim),"Invalid texture");
        const auto format=textureFormat(fmt);
        require(format!=VK_FORMAT_UNDEFINED&&(format==rgba||d.compressed),"Unsupported game texture format");
        uint32_t levels=1;
        const size_t bytes=pixels.size()*sizeof(uint32_t);
        size_t count=mipBytes(format,dim.width,dim.height);
        for(auto w=dim.width,h=dim.height;count<bytes&&(w>1||h>1);++levels){
            w=std::max(1u,w/2);h=std::max(1u,h/2);
            count+=mipBytes(format,w,h);
        }
        require(count==bytes,"Incomplete texture mip level");
        auto& t=images[id];
        if(t.target||(t.surface.img&&(dim.width!=t.dim.width||dim.height!=t.dim.height||
           t.format!=format||t.levels!=levels||t.clampU!=u||t.clampV!=v)))forgetTexture(t);
        t.dim=dim;t.format=format;t.levels=levels;t.clampU=u;t.clampV=v;t.pending=std::move(pixels);
        queueTexture(t);
    }
    void newTarget(uint64_t id,Extent dim){
        require(id&&valid(dim),"Invalid render target");
        auto& t=images[id];
        if(t.target&&dim.width==t.dim.width&&dim.height==t.dim.height)return;
        forgetTexture(t);
        t.dim=dim;t.clampU=t.clampV=t.target=true;
        t.pending.assign(size_t(dim.width)*dim.height,0xff000000);
        queueTexture(t);
    }
    void prepareTexture(Texture& t){
        if(t.target&&!t.depth.img){
            VkExtent3D area={t.dim.width,t.dim.height,1};
            require(surface(d,t.depth,area,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,zAspect)
                &&surface(d,t.velocity,area,motionFormat,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,colorAspect),"Portal depth and motion");
        }
        if(!t.surface.img)require(surface(d,t.surface,{t.dim.width,t.dim.height,1},t.format,
            VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|(t.target?VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT:0),colorAspect,t.levels),"Game texture");
        if(!t.sampler){
            VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            si.magFilter=si.minFilter=VK_FILTER_LINEAR;
            si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;
            si.maxLod=float(t.levels-1);
            if(t.levels>1){
                // Preserve grazing floor detail and account for the difference
                // between DLSS raster pixels and display pixels.
                si.anisotropyEnable=d.anisotropy>1.f;
                si.maxAnisotropy=d.anisotropy;
                si.mipLodBias=std::log2(float(size.width)/d.width);
            }
            if(t.clampU)si.addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            if(t.clampV)si.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            VK_CHECK(d.CreateSampler(d.id,&si,nullptr,&t.sampler));
        }
        if(!t.set){
            VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            alloc.descriptorPool=descriptors;alloc.descriptorSetCount=1;alloc.pSetLayouts=&textures;
            VK_CHECK(d.AllocateDescriptorSets(d.id,&alloc,&t.set));
            VkDescriptorImageInfo image{t.sampler,t.surface.view,sampled};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=t.set;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo=&image;
            d.UpdateDescriptorSets(d.id,1,&write,0,nullptr);
        }
    }
    void uploadPending(const Draw* draws,uint32_t batches){
        if(rebuildTextureSets){
            for(auto& entry:images)queueTexture(entry.second);
            rebuildTextureSets=false;
        }
        if(dirtyTextures.empty())return;
        // A map can preload hundreds of materials before its first draw.
        // Prioritize visible and auxiliary inputs. Drain a few unused
        // precached textures each frame before a turn reveals them.
        size_t bytes=0;
        for(const auto* t:dirtyTextures)bytes=t->uploadEnd(bytes);
        const bool selective=bytes>1024u*1024;
        if(selective){
            for(uint32_t n=0;n<batches;++n){
                const auto& b=draws[n];
                for(auto id:{b.target,b.texture,b.lightmap,b.opacity,b.specular}){
                    if(!id)continue;
                    auto it=images.find(id);
                    if(it!=images.end()&&it->second.pendingSlot!=SIZE_MAX)it->second.needed=true;
                }
            }
        }
        const auto total=bytes;
        // Account for visible inputs first. Only use quiet frames for a
        // larger preload. Otherwise a 2K BC chain permanently exceeds the
        // spare budget and is uploaded on the first fast turn into view.
        constexpr size_t budget=1024u*1024;
        size_t visible=0;
        if(selective)for(const auto* t:dirtyTextures)
            if(t->needed)visible=t->uploadEnd(visible);
        size_t spare=visible<budget?budget-visible:0;
        unsigned extra=4;
        bytes=0;
        for(auto* entry:dirtyTextures){
            auto& t=*entry;
            if(selective&&!t.needed){
                if(!extra||t.pending.empty()||t.target)continue;
                const auto cost=t.pending.size()*sizeof(uint32_t);
                if(cost>spare){
                    // Keep the entire mip chain in one transfer. Never add
                    // a second large allocation on a frame with other work.
                    if(visible||extra!=4||cost>6*budget)continue;
                    spare=0;extra=0;
                }else{spare-=cost;--extra;}
                t.needed=true;
            }
            if(!t.set)prepareTexture(t);
            bytes=t.uploadEnd(bytes);
            if(t.pending.empty())t.needed=false;
        }
        if(profiling&&!frames)log("Startup textures %zu of %zu KiB",bytes/1024,total/1024);
        if(bytes)staging.ensure(d,(bytes+budget-1)&~(budget-1),VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        auto* p=static_cast<unsigned char*>(staging.mapped);
        size_t at=0,kept=0;
        for(auto* entry:dirtyTextures){
            auto& t=*entry;
            if(!t.set||(selective&&!t.needed&&!t.pending.empty())){
                t.pendingSlot=kept;
                dirtyTextures[kept++]=entry;
                continue;
            }
            t.pendingSlot=SIZE_MAX;
            t.needed=false;
            if(t.pending.empty())continue;
            at=t.uploadOffset(at);
            memcpy(p+at,t.pending.data(),t.pending.size()*sizeof(uint32_t));
            transition(t.surface,discard,upload);
            // valid() permits at most 8192x8192, i.e. 14 levels through 1x1.
            VkBufferImageCopy copies[14]{};
            for(uint32_t level=0;level<t.levels;++level){
                auto& copy=copies[level];
                copy.bufferOffset=at;copy.imageSubresource={colorAspect,level,0,1};
                copy.imageExtent={std::max(1u,t.dim.width>>level),std::max(1u,t.dim.height>>level),1};
                // Keep the true texel extent, including partial edge blocks.
                // Each tightly packed mip also aligns the next one.
                at+=mipBytes(t.format,copy.imageExtent.width,copy.imageExtent.height);
            }
            d.CmdCopyBufferToImage(cmd,staging.id,t.surface.img,upload,t.levels,copies);
            transition(t.surface,upload,sampled);
            std::vector<uint32_t>().swap(t.pending);
        }
        dirtyTextures.resize(kept);
    }
    VkDescriptorSet getSet(uint64_t id){
        auto it=images.find(id);
        return it==images.end()?set:it->second.set;
    }
