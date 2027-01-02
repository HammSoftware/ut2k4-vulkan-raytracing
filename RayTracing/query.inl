// World-space Vulkan ray queries for UE2 level geometry and live objects.
namespace rt {
struct Features {
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    std::vector<const char*> names;
    uint32_t alignment=0;
    bool request(VkInstance inst,PFN_vkGetInstanceProcAddr get,VkPhysicalDevice gpu,VkDeviceCreateInfo& ci){
        bool bda=false;
        for(auto p=static_cast<const VkBaseInStructure*>(ci.pNext);p;p=p->pNext){
            if(p->sType==query.sType||p->sType==as.sType)return false;
            if(p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
                bda=reinterpret_cast<const VkPhysicalDeviceVulkan12Features*>(p)->bufferDeviceAddress!=0;
            if(p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES)
                bda=reinterpret_cast<const VkPhysicalDeviceBufferDeviceAddressFeatures*>(p)->bufferDeviceAddress!=0;
        }
        if(!bda){log("Vulkan bufferDeviceAddress disabled");return false;}
        auto list=(PFN_vkEnumerateDeviceExtensionProperties)get(inst,"vkEnumerateDeviceExtensionProperties");
        auto features=(PFN_vkGetPhysicalDeviceFeatures2)get(inst,"vkGetPhysicalDeviceFeatures2");
        auto properties=(PFN_vkGetPhysicalDeviceProperties2)get(inst,"vkGetPhysicalDeviceProperties2");
        auto formats=(PFN_vkGetPhysicalDeviceFormatProperties)get(inst,"vkGetPhysicalDeviceFormatProperties");
        if(!list||!features||!properties||!formats)return false;
        uint32_t count=0;
        if(list(gpu,nullptr,&count,nullptr)!=VK_SUCCESS||!count)return false;
        std::vector<VkExtensionProperties> exts(count);
        if(list(gpu,nullptr,&count,exts.data())!=VK_SUCCESS)return false;
        for(uint32_t n=0;n<ci.enabledExtensionCount;++n)names.push_back(ci.ppEnabledExtensionNames[n]);
        for(auto name:{VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,VK_KHR_RAY_QUERY_EXTENSION_NAME}){
            if(!std::any_of(exts.begin(),exts.end(),[&](const auto& e){return !strcmp(name,e.extensionName);}))return false;
            if(!std::any_of(names.begin(),names.end(),[&](const auto& e){return !strcmp(name,e);}))names.push_back(name);
        }
        VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        f.pNext=&as;as.pNext=&query;features(gpu,&f);
        if(!as.accelerationStructure || !query.rayQuery)return false;
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
        VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};properties(gpu,&props);
        VkFormatProperties format{};formats(gpu,VK_FORMAT_R32G32B32_SFLOAT,&format);
        if(!(format.bufferFeatures&VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR))return false;
        alignment=limits.minAccelerationStructureScratchOffsetAlignment;
        if(!alignment||props.properties.apiVersion<VK_API_VERSION_1_3)return false;
        as={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
        as.accelerationStructure=VK_TRUE;as.pNext=&query;query.pNext=const_cast<void*>(ci.pNext);
        ci.pNext=&as;ci.enabledExtensionCount=uint32_t(names.size());ci.ppEnabledExtensionNames=names.data();
        return true;
    }
};
struct Buffer {
    VkBuffer buf{};VkDeviceMemory mem{};VkDeviceAddress addr{};
    void* mapped{};
    bool create(Device& d,VkDeviceSize bytes,VkBufferUsageFlags usage,bool host=false,bool address=true) {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=bytes;info.usage=usage|(address?VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT:0);
        if(!bytes||d.CreateBuffer(d.id,&info,nullptr,&buf)!=VK_SUCCESS)return false;
        VkMemoryRequirements req{};d.GetBufferMemoryRequirements(d.id,buf,&req);
        VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,address?&flags:nullptr};a.allocationSize=req.size;
        VkMemoryPropertyFlags need=host ? VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        // The AS builder and hit shaders repeatedly read the same vertices and
        // texels. Prefer mapped device memory, falling back on small BARs.
        for(int pass=0;pass<(host?2:1)&&!mem;++pass){
            for(unsigned k=0;k<d.mem.memoryTypeCount;++k){
                auto flags=d.mem.memoryTypes[k].propertyFlags;
                if(!(req.memoryTypeBits&(1u<<k))||(flags&need)!=need)continue;
                if(host&&bool(flags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)!=(pass==0))continue;
                a.memoryTypeIndex=k;
                VkDeviceMemory allocation{};
                if(d.AllocateMemory(d.id,&a,nullptr,&allocation)!=VK_SUCCESS)continue;
                // Map coherent uploads once. A failed BAR mapping can
                // still fall back to another compatible host heap.
                void* ptr=nullptr;
                if(host&&d.MapMemory(d.id,allocation,0,VK_WHOLE_SIZE,0,&ptr)!=VK_SUCCESS){
                    d.FreeMemory(d.id,allocation,nullptr);
                    continue;
                }
                mem=allocation;mapped=ptr;
                break;
            }
        }
        if(!mem||d.BindBufferMemory(d.id,buf,mem,0)!=VK_SUCCESS)return false;
        if(!address)return true;
        VkBufferDeviceAddressInfo id{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};id.buffer=buf;
        addr=d.GetBufferDeviceAddress(d.id,&id);return addr!=0;
    }
    void release(Device& d){
        if(mapped)d.UnmapMemory(d.id,mem);
        if(buf)d.DestroyBuffer(d.id,buf,nullptr);
        if(mem)d.FreeMemory(d.id,mem,nullptr);
        *this={};
    }
};
struct Accel {
    Buffer storage;
    VkAccelerationStructureGeometryKHR geom{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    VkAccelerationStructureBuildRangeInfoKHR range{};
    bool create(Device& d,VkAccelerationStructureTypeKHR type,uint32_t count,VkDeviceSize& scratch,bool persistent=false){
        range.primitiveCount=count;
        info.type=type;info.geometryCount=1;info.pGeometries=&geom;
        info.flags=persistent?VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR:
                              VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
        VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        d.GetAccelerationStructureBuildSizesKHR(d.id,VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,&info,&count,&sizes);
        scratch=std::max(scratch,sizes.buildScratchSize);
        // A live-buffer resize does not invalidate the built static BLAS.
        // Its build input address and scratch allocations can change.
        if(info.dstAccelerationStructure)return persistent;
        if(!storage.create(d,sizes.accelerationStructureSize,VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR))return false;
        VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
        ci.buffer=storage.buf;ci.size=sizes.accelerationStructureSize;ci.type=type;
        return d.CreateAccelerationStructureKHR(d.id,&ci,nullptr,&info.dstAccelerationStructure)==VK_SUCCESS;
    }
    void build(Device& d,VkCommandBuffer cmd)const{
        auto p=&range;d.CmdBuildAccelerationStructuresKHR(cmd,1,&info,&p);
    }
    void release(Device& d){
        if(info.dstAccelerationStructure)d.DestroyAccelerationStructureKHR(d.id,info.dstAccelerationStructure,nullptr);
        storage.release(d);
    }
};
// Static map triangles and changing draws share a storage buffer. The TLAS
// instance's custom index is the first triangle in that buffer. All positions
// use UE units. No geometry is reconstructed from depth.
// When only mirrors need queries, skip all GPU builds and dispatches if
// the panel bounds are outside the frustum. Keep a margin for DLSS jitter.
bool panelInView(const RayScene& scene){
    const auto& v=scene.worldToClip.column;
    for(const auto& p:scene.surfaces.mirrors){
        unsigned outside=63;
        for(unsigned corner=0;corner<8&&outside;++corner){
            float x=corner&1?p.hi[0]:p.lo[0],y=corner&2?p.hi[1]:p.lo[1],z=corner&4?p.hi[2]:p.lo[2];
            auto axis=[&](int i){return x*v[i]+y*v[i+4]+z*v[i+8]+v[i+12];};
            const float X=axis(0),Y=axis(1),Z=axis(2),W=axis(3),edge=W*1.01f;
            outside&=(X < -edge?1u:0u)|(X > edge?2u:0u)|(Y < -edge?4u:0u)|
                     (Y > edge?8u:0u)|(Z<0?16u:0u)|(Z>W||W<=0?32u:0u);
        }
        if(!outside)return true;
    }
    return false;
}

// A single read-only storage buffer keeps the layout independent of the
// number of UE2 materials. A fixed header precedes UV and RGBA8 arrays.
Transform receiverFrame(Transform vp);
#include "receivers.inl"
#include "poses.inl"
constexpr size_t panelCapacity=16; // Match PanelMaterials in reflections.glsl.
struct MirrorData {
    struct Panel { float plane[4],lo[4],hi[4]; };
    Transform current{},previous{},rays{};
    uint32_t count{},coords{},texels{},lightCount{};
    uint32_t liveFirst{},liveCoords{},skinCount{},effectFirst{};
    uint32_t bounces=1,flags=0;
    float previousJitter[2]{};
    Panel panels[panelCapacity]{};
    int32_t origin[4]{};
    uint32_t flameLights[68]{};
    HealthLights health{};
    FireflyLights fireflies{};
    // Reflected hits need off-screen pickups too. Intersect three 1-D
    // bin masks instead of looping over 128 lights per reflected pixel.
    uint32_t pickupBins[3][64][4]{};
    ReceiverTiles tiles{};
    Transform skyRotation{};
};
static_assert(sizeof(ReceiverTiles)==(32*18*2+32)*4&&panelCapacity<=32);
static_assert(sizeof(MirrorData)==656+48*panelCapacity+sizeof(FireflyLights)+3*64*16+sizeof(ReceiverTiles)+sizeof(Transform)&&sizeof(RayUV)==16&&sizeof(RayLight)==48);
// Fixed offsets keep the UV and skin payload valid when a runtime lamp
// appears. Only the active lights and words in each tile are uploaded.
constexpr size_t lightCapacity=RayMaterials::maxLights+64;
constexpr size_t gridOffset=sizeof(MirrorData)+lightCapacity*sizeof(RayLight);
constexpr size_t skyOffset=gridOffset+32*32*(lightCapacity/32)*sizeof(uint32_t);
constexpr size_t skyPixels=6*RayMaterials::skyEdge*RayMaterials::skyEdge;
constexpr size_t payloadOffset=skyOffset+skyPixels*sizeof(uint32_t);
static_assert(payloadOffset<=(1u<<20)); // Budgeted by playerRoom in the bridge.
static_assert(lightCapacity==2112); // PanelMaterials in reflections.glsl
// Three one-dimensional masks form the conservative 3D light list at a
// receiver. Use the same power-of-two grid in lighting(). Clamping both
// ends keeps even lamps and receivers far outside the grid in its edge bins.
static void packLightBins(const std::vector<RayLight>& lights,const int32_t* origin,
                          std::vector<uint32_t>& bins){
    constexpr int cells=320;
    static_assert(3*cells<=1024);
    const auto words=(lights.size()+31)/32;
    bins.assign(3*cells*words,0u);
    for(size_t k=0;k<lights.size();++k){
        const auto& l=lights[k];
        const auto bit=1u<<(k%32);
        for(int axis=0;axis<3;++axis){
            int low=0,high=cells-1;
            if(l.radius>0.f && !(axis==2&&l.cone[3]==-2.f)){
                const float extent=l.radius+(axis<2&&l.cone[3]==-3.f?l.cone[axis]:0.f);
                auto cell=[&](float x){
                    const float t=std::floor(x/128.f)-float(origin[axis]);
                    return int(std::clamp(t,0.f,float(cells-1)));
                };
                low=cell(l.position[axis]-extent);
                high=cell(l.position[axis]+extent);
            }
            auto index=(axis*cells+low)*words+k/32;
            for(int i=low;i<=high;++i,index+=words)bins[index]|=bit;
        }
    }
}
struct Scene {
    ReflectionPoses poses;
    std::vector<RayLight> lights;
    std::vector<uint32_t> bins;
    std::vector<std::weak_ptr<const std::vector<RayUV>>> levelSkins;
    Accel level,resident,live,particles,top;
    VkAccelerationStructureInstanceKHR objects[4]{};
    unsigned movingSlot=0;
    uint32_t particleCount=0;
    Buffer vertices,instance,scratch,surfaces;
    size_t materialBytes{};
    uint64_t uploadedSkins{};
    uint64_t uploadedSky{};
    uint32_t uploadedTexels{};
    Transform lastView{};
    float jitterX{},jitterY{};
    uint32_t historyFrame{},nextFrame{};
    uint64_t nextMirrorFrame{};
    bool mirrorHistory=false;
    size_t staticCount{},capacity{},particleCapacity{};
    uint64_t revision{};
    uint64_t residentRevision{};
    size_t unchangedVertices{};
    bool rebuildResident=true,rebuildLive=true,rebuildParticles=true;
    unsigned profileFrames=0,profileReused=0,profileBuilds=0;
    bool dirty=true,hadHealth=false,levelBuilt=false,materialDirty=true;
    static constexpr unsigned limit=2700000; // 123.6 MiB, below Vulkan's 128 MiB SSBO minimum
    static_assert(sizeof(RayVertex)==16);
    bool create(Device& d,size_t mapCount,size_t movingCount,size_t bytesForMaterials,bool withParticles){
        staticCount=mapCount;
        materialBytes=bytesForMaterials;
        if(!surfaces.create(d,materialBytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true))return false;
        particleCapacity=withParticles?32768:0;
        if(mapCount+particleCapacity>=limit)return false;
        // Starting in a small room gives a poor estimate for an outdoor
        // view. Reserve a bounded fraction of the imported geometry.
        const auto reserve=std::clamp<size_t>(mapCount/2,4096,262144);
        capacity=std::min<size_t>(limit-mapCount-particleCapacity,std::max(reserve,movingCount+movingCount/2));
        if(movingCount>capacity)return false;
        constexpr auto input=VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        if(!vertices.create(d,VkDeviceSize(staticCount+capacity+particleCapacity)*48,input|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true)||
           !instance.create(d,sizeof(objects),input,true))return false;
        VkDeviceSize bytes=0;
        unsigned n=0;
        auto add=[&](Accel& a,uint32_t offset,uint32_t count){
            a.geom.geometryType=VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            a.geom.flags=VK_GEOMETRY_OPAQUE_BIT_KHR;
            auto& tri=a.geom.geometry.triangles;
            tri={VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
            tri.vertexFormat=VK_FORMAT_R32G32B32_SFLOAT;
            tri.vertexData.deviceAddress=vertices.addr+VkDeviceSize(offset)*48;
            tri.vertexStride=16;tri.maxVertex=3*count-1;tri.indexType=VK_INDEX_TYPE_NONE_KHR;
            if(!a.create(d,VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,count,bytes,&a==&level))return false;
            VkAccelerationStructureDeviceAddressInfoKHR address{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
            address.accelerationStructure=a.info.dstAccelerationStructure;
            auto& inst=objects[n++];
            for(int i=0;i<3;i++)inst.transform.matrix[i][i]=1.0f;
            inst.mask=(&a==&level)?1:(&a==&particles)?4:2;inst.instanceCustomIndex=offset;
            inst.flags=VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
            inst.accelerationStructureReference=d.GetAccelerationStructureDeviceAddressKHR(d.id,&address);
            return inst.accelerationStructureReference!=0;
        };
        if(mapCount&&!add(level,0,uint32_t(staticCount)))return false;
        if(!add(resident,uint32_t(staticCount),uint32_t(capacity)))return false;
        movingSlot=n;
        if(!add(live,uint32_t(staticCount),uint32_t(capacity)))return false;
        if(particleCapacity&&!add(particles,uint32_t(staticCount+capacity),uint32_t(particleCapacity)))return false;
        memcpy(instance.mapped,objects,sizeof(objects));
        top.geom.geometryType=VK_GEOMETRY_TYPE_INSTANCES_KHR;
        top.geom.geometry.instances={VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
        top.geom.geometry.instances.data.deviceAddress=instance.addr;
        if(!top.create(d,VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,n,bytes))return false;
        const VkDeviceSize mask=d.rtAlign-1;
        if(!scratch.create(d,bytes+mask,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT))return false;
        top.info.scratchData.deviceAddress=level.info.scratchData.deviceAddress=resident.info.scratchData.deviceAddress=
            particles.info.scratchData.deviceAddress=live.info.scratchData.deviceAddress=(scratch.addr+mask)&~mask;
        log("Ray queries active: %zu level triangles, capacity %zu live triangles, RTAO %d RTGI %d",
            staticCount,capacity,d.opt.rtao,d.opt.rtgi);
        return true;
    }
    void bind(Device& d,const Effect& fx){
        VkDescriptorBufferInfo buffer{vertices.buf,0,VK_WHOLE_SIZE};
        VkWriteDescriptorSetAccelerationStructureKHR as{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
        as.accelerationStructureCount=1;as.pAccelerationStructures=&top.info.dstAccelerationStructure;
        VkDescriptorBufferInfo materials{surfaces.buf,0,VK_WHOLE_SIZE};
        VkWriteDescriptorSet writes[3]{};
        for(unsigned n=0;n<3;n++){
            writes[n].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[n].dstSet=fx.set;
            writes[n].dstBinding=n+3;writes[n].descriptorCount=1;
        }
        writes[0].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[0].pBufferInfo=&buffer;
        writes[1].descriptorType=VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;writes[1].pNext=&as;
        writes[2].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[2].pBufferInfo=&materials;
        d.UpdateDescriptorSets(d.id,3,writes,0,nullptr);
    }
    bool uploadMaterials(Device& d,const RayMaterials* m,const RayScene* scene,const Pass& pass) {
        MirrorData header;
        header.bounces=std::clamp(d.opt.bounces,1u,4u);
        header.flags=(d.opt.reflections?1u:0u)|(d.opt.rtgi?2u:0u)|(pass.velocity?4u:0u)|(pass.heat?8u:0u);
        if(d.opt.bloom)header.flags|=128u;
        if(scene){
            header.current=header.previous=scene->worldToClip;
            if(mirrorHistory)header.previous=lastView;
            header.previousJitter[0]=jitterX;
            header.previousJitter[1]=jitterY;
            header.origin[3]=historyFrame;
            header.health=scene->health;
            header.fireflies=scene->fireflies;
            header.fireflies.pickupUp.w=scene->lightTime;
            if(d.opt.reflections)for(unsigned k=0;k<FireflyLights::pickups;++k){
                const auto& l=header.fireflies.pickupSources[k];
                if(!l.w)break;
                const float xyz[]={l.x,l.y,l.z};
                auto cell=[](float v){return int(std::clamp(v/128.f+32.f,0.f,63.f));};
                for(int axis=0;axis<3;++axis)
                    for(int t=cell(xyz[axis]-l.w);t<=cell(xyz[axis]+l.w);++t)
                        header.pickupBins[axis][t][k/32]|=1u<<(k%32);
            }
        }
        if(m){
            header.rays=receiverFrame(header.current);
            header.liveFirst=uint32_t(scene->level.size());
            header.liveCoords=uint32_t(scene->residentUV.size()+scene->liveUV.size());
            if(!scene->effects.empty())header.effectFirst=uint32_t((staticCount+capacity)*3);
            header.skinCount=uint32_t(scene->skinTexels.size());
            if(d.opt.reflections)header.count=uint32_t(std::min(panelCapacity,m->mirrors.size()));
            header.coords=uint32_t(m->coordCount());
            header.texels=uint32_t(m->texels.size());
            // Select by distance to the shaded point in lighting(), never
            // distance to the eye. A moving camera must not evict a lamp.
            const auto& v=scene->view.column;
            // SetLight is scaled for a specific visible mesh. It must not
            // override the stable colour, cone or strength of a level lamp.
            const size_t steady=std::min<size_t>(RayMaterials::maxLights,m->lights.size());
            lights.reserve(steady+64);
            lights.assign(m->lights.begin(),m->lights.begin()+steady);
            for(uint32_t k:m->embers)if(k<steady){
                auto& l=lights[k];
                const float phase=l.position[1]*.031f;
                const float t=scene->lightTime;
                l.strength*=1.f+.15f*std::sin(8.7f*t+phase)+.095f*std::sin(18.9f*t-2.f*phase)
                               +.055f*std::sin(31.f*t+phase);
            }
            // Encode the projected ring in an unused cone range, without
            // changing the light stride or reclassifying authored cones.
            for(uint32_t k:m->weaponSpots)if(k<steady)lights[k].cone[3]+=2.f;
            for(size_t k=0;k<std::min(steady,m->flameLights.size());++k)
                if(m->flameLights[k])header.flameLights[k/32]|=1u<<(k%32);
            for(const auto& l:scene->frameLights){
                if(lights.size()>=lightCapacity)break;
                const std::array<float,3> pos{l.position[0],l.position[1],l.position[2]};
                if(std::find(m->specialLights.begin(),m->specialLights.end(),pos)!=m->specialLights.end())continue;
                const auto end=lights.begin()+steady;
                if(std::none_of(lights.begin(),end,[&](const RayLight& a){
                    return a.radius>0.f && a.position[0]==l.position[0] &&
                           a.position[1]==l.position[1] && a.position[2]==l.position[2];
                }))lights.push_back(l);
            }
            header.lightCount=uint32_t(lights.size());
            for(int axis=0;axis<3;++axis){
                float eye=0;
                for(int j=0;j<3;++j)eye-=v[axis*4+j]*v[12+j];
                header.origin[axis]=int32_t(std::floor(eye/128.f))-160;
            }
            packLightBins(lights,header.origin,bins);
            if(d.opt.volumetrics&&d.opt.rtgi&&header.tiles.shafts(header.current,lights))header.flags|=16u;
            if(d.opt.reflections&&m->sky.size()==skyPixels){
                header.flags|=32u;
                header.skyRotation=m->skyRotation;
            }
            for(unsigned k=0;k<header.count;++k){
                auto& panel=header.panels[k];
                const auto& src=m->mirrors[k];
                header.tiles.panel(k,header.current,src);
                memcpy(panel.plane,src.normal,sizeof(src.normal));
                panel.plane[3]=src.d;
                memcpy(panel.lo,src.lo,sizeof(src.lo));
                memcpy(panel.hi,src.hi,sizeof(src.hi));
                panel.lo[3]=src.finish;
            }
        }
        auto* dst=static_cast<char*>(surfaces.mapped);
        if(m&&(dirty||materialDirty||uploadedSky!=m->skyRevision)&&m->sky.size()==skyPixels){
            memcpy(dst+skyOffset,m->sky.data(),skyPixels*sizeof(uint32_t));
            uploadedSky=m->skyRevision;
        }
        memcpy(dst,&header,sizeof(header));
        if(header.lightCount){
            memcpy(dst+sizeof(header),lights.data(),lights.size()*sizeof(RayLight));
            memcpy(dst+gridOffset,bins.data(),bins.size()*sizeof(uint32_t));
        }
        auto* payload=dst+payloadOffset;
        const size_t uvBytes=sizeof(RayUV)*header.coords;
        if((dirty||materialDirty)&&uvBytes){
            const auto used=m->coords.size()*sizeof(RayUV);
            if(used)memcpy(payload,m->coords.data(),used);
            if(used<uvBytes)memset(payload+used,0,uvBytes-used);
            levelSkins.clear();
        }
        if(m&&!m->sections.empty()){
            // Live skins can override authored UVs. Restore the original tile
            // on the first frame out of view, even if the CPU cache expired.
            levelSkins.resize(m->sections.size());
            for(size_t k=0;k<m->sections.size();++k){
                const auto& part=m->sections[k];
                auto& last=levelSkins[k];
                if(!last.owner_before(part.skin)&&!part.skin.owner_before(last))continue;
                if(part.first>header.coords||part.count>header.coords-part.first||
                   (part.skin&&part.skin->size()!=part.count))return false;
                auto* slot=payload+size_t(part.first)*sizeof(RayUV);
                if(part.skin)memcpy(slot,part.skin->data(),part.count*sizeof(RayUV));
                else if(part.first+part.count<=m->coords.size())
                    memcpy(slot,m->coords.data()+part.first,part.count*sizeof(RayUV));
                else memset(slot,0,part.count*sizeof(RayUV));
                last=part.skin;
            }
        }
        if((dirty||materialDirty)&&header.texels)memcpy(payload+uvBytes,m->texels.data(),header.texels*4u);
        if(m){
            payload+=uvBytes+header.texels*4u;
            // Live textures append during play. A newly seen effect needs
            // only its own texels, not another copy of the full atlas.
            const bool replace=dirty||materialDirty||uploadedSkins!=scene->skinRevision||
                               header.skinCount<uploadedTexels;
            const auto first=replace?0u:uploadedTexels;
            const bool skinsChanged=replace||first!=header.skinCount;
            if(header.skinCount>first)
                memcpy(payload+first*4u,scene->skinTexels.data()+first,(header.skinCount-first)*4u);
            uploadedTexels=header.skinCount;
            uploadedSkins=scene->skinRevision;
            payload+=header.skinCount*4u;
            // Growth of the skin atlas shifts the entire following UV stream.
            if((skinsChanged||rebuildResident)&&!scene->residentUV.empty()){
                const auto prefix=skinsChanged?0:unchangedVertices;
                if(prefix<scene->residentUV.size())
                    memcpy(payload+prefix*sizeof(RayUV),scene->residentUV.data()+prefix,
                           sizeof(RayUV)*(scene->residentUV.size()-prefix));
            }
            auto* liveUV=payload+sizeof(RayUV)*scene->residentUV.size();
            if(!scene->liveUV.empty())memcpy(liveUV,scene->liveUV.data(),sizeof(RayUV)*scene->liveUV.size());
            if(!mirrorHistory)poses.clear();
            if(header.count&&pass.velocity){
                if(poses.write(*scene,liveUV)){
                    header.flags|=64u;
                    memcpy(dst+offsetof(MirrorData,flags),&header.flags,sizeof(header.flags));
                }
            }else poses.clear();
            if(header.effectFirst)memcpy(payload+sizeof(RayUV)*header.liveCoords,
                scene->effectUV.data(),scene->effectUV.size()*sizeof(RayUV));
        }
        materialDirty=false;
        return true;
    }
    bool prepare(Device& d,const Effect& fx,const Pass& pass){
        const auto* scene=pass.scene;
        const size_t count=scene?scene->level.size()/3:0;
        const size_t fixed=scene?scene->resident.size()/3:0;
        const size_t moving=scene?scene->transient.size()/3:0;
        const size_t dynamic=fixed+moving;
        if(scene&&scene->resident.size()!=fixed*3)return false;
        if(count>=limit||dynamic>limit-count)return false;
        const auto* m=(d.opt.reflections||d.opt.rtgi)&&scene?&scene->surfaces:nullptr;
        if(m&&(m->coordCount()>count*3||m->texels.size()>4194304))return false;
        if(m&&(scene->liveUV.size()>moving*3||scene->residentUV.size()>fixed*3||
               (!scene->liveUV.empty()&&scene->residentUV.size()!=fixed*3)||
               scene->skinTexels.size()>RayScene::baseSkinLimit+RayScene::playerSkinLimit))return false;
        const size_t particlesNow=m?scene->effects.size()/3:0;
        if(m&&(particlesNow>32768||scene->effects.size()!=particlesNow*3||scene->effectUV.size()!=particlesNow*3))return false;
        const size_t bytes=payloadOffset+(m?(m->coordCount()+scene->residentUV.size()+scene->liveUV.size()+scene->effectUV.size())*sizeof(RayUV)
                                                   +(m->texels.size()+scene->skinTexels.size())*4:0);
        constexpr size_t maxBytes=RayScene::maxMaterialBytes;
        if(bytes>maxBytes)return false;
        // The native renderer waits on the frame fence before vertex uploads.
        // No earlier submissions can still refer to the replaced descriptors.
        if(!capacity||count!=staticCount||dynamic>capacity||particlesNow>particleCapacity){
            const bool reuse=levelBuilt&&count&&count==staticCount&&revision==scene->revision;
            auto saved=reuse?std::exchange(level,Accel{}):Accel{};
            release(d);
            *this=Scene{};
            if(reuse){
                level=saved;
                levelBuilt=true;
                revision=scene->revision;
            }
            // Leave room for new poses/skins without rebuilding the level BLAS per draw.
            if(!create(d,count,dynamic,m?std::min(maxBytes,bytes+(4u<<20)):bytes,m!=nullptr)){release(d);*this=Scene{};return false;}
            bind(d,fx);
        }else if(bytes>materialBytes){
            // Material growth is independent of geometry. Replace only
            // the storage buffer and refresh its constant prefix once.
            Buffer replacement;
            const auto grown=std::min(maxBytes,bytes+(4u<<20));
            if(!replacement.create(d,grown,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,true)){
                replacement.release(d);
                return false;
            }
            surfaces.release(d);
            surfaces=replacement;materialBytes=grown;materialDirty=true;
            bind(d,fx);
        }
        if((scene?scene->revision:0)!=revision){dirty=true;levelBuilt=false;}
        // Both live BLASes use mask 2. A single packed live vertex/UV
        // stream preserves the shader's custom-index and skin addressing.
        rebuildResident=dirty||resident.range.primitiveCount!=fixed||
            residentRevision!=(scene?scene->residentRevision:0);
        // A visibility change still rebuilds the exact BLAS. The mapped
        // prefix is valid only when the previous submission really built it.
        unchangedVertices=(!dirty&&scene&&scene->residentBase==residentRevision)?
            std::min({scene->residentPrefix,fixed*3,size_t(resident.range.primitiveCount)*3}):0;
        rebuildLive=dirty||moving||live.range.primitiveCount!=0;
        rebuildParticles=particleCapacity&&(dirty||particlesNow||particles.range.primitiveCount!=0);
        particleCount=uint32_t(particlesNow);
        if(objects[movingSlot].instanceCustomIndex!=count+fixed){
            objects[movingSlot].instanceCustomIndex=uint32_t(count+fixed);
            memcpy(instance.mapped,objects,sizeof(objects));
        }
        // Never reproject across a camera cut, a menu, or a new level.
        // A reflections-only profile does not run the GI history pass.
        mirrorHistory=!dirty&&!pass.cut&&scene&&pass.frame==nextMirrorFrame;
        nextMirrorFrame=scene?uint64_t(pass.frame)+1:0;
        if(dirty||pass.cut||pass.frame!=nextFrame||!scene)historyFrame=0;
        const bool health=scene&&scene->pickupLights();
        if((dirty||m||health||hadHealth||d.opt.rt())&&!uploadMaterials(d,m,scene,pass))return false;
        jitterX=pass.jitterX;jitterY=pass.jitterY;
        hadHealth=health;
        lastView=scene?scene->worldToClip:Transform{};
        if(!moving&&!(fixed&&rebuildResident)&&!particlesNow&&!(dirty&&count))return true;
        auto* ptr=static_cast<char*>(vertices.mapped);
        if(dirty&&count)memcpy(ptr,scene->level.data(),count*48);
        if(rebuildResident&&unchangedVertices<fixed*3)
            memcpy(ptr+count*48+unchangedVertices*sizeof(RayVertex),scene->resident.data()+unchangedVertices,
                   (fixed*3-unchangedVertices)*sizeof(RayVertex));
        if(moving)memcpy(ptr+(count+fixed)*48,scene->transient.data(),moving*48);
        if(particlesNow)memcpy(ptr+(count+capacity)*48,scene->effects.data(),particlesNow*48);
        return true;
    }
    void build(Device& d,VkCommandBuffer cmd,const RayScene* scene){
        constexpr auto build=VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
        constexpr VkPipelineStageFlags compute=VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        constexpr VkAccessFlags read=VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,write=VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        auto sync=[&](VkPipelineStageFlags src,VkPipelineStageFlags dst,VkAccessFlags before,VkAccessFlags after){
            VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=before;b.dstAccessMask=after;
            d.CmdPipelineBarrier(cmd,src,dst,0,1,&b,0,nullptr,0,nullptr);
        };
        sync(VK_PIPELINE_STAGE_HOST_BIT,build|compute,VK_ACCESS_HOST_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT|read);
        ++profileFrames;
        if(rebuildResident)++profileBuilds;
        else if(resident.range.primitiveCount)++profileReused;
        if(profileFrames==24){
            if(std::getenv("UTVK_PROFILE"))
                log("Resident GPU: %u frames reused, %u BLAS builds (24 ray frames)",profileReused,profileBuilds);
            profileFrames=profileReused=profileBuilds=0;
        }
        if(!dirty&&!rebuildResident&&!rebuildLive&&!rebuildParticles)return;
        resident.range.primitiveCount=scene?uint32_t(scene->resident.size()/3):0;
        live.range.primitiveCount=scene?uint32_t(scene->transient.size()/3):0;
        live.range.primitiveOffset=live.range.primitiveCount?resident.range.primitiveCount*48u:0;
        particles.range.primitiveCount=particleCount;
        if(dirty&&staticCount&&!levelBuilt){
            level.build(d,cmd);
            levelBuilt=true;
            sync(build,build,write,read|write);
            log("World BLAS built: revision %llu, %zu level, %u live",scene->revision,staticCount,
                live.range.primitiveCount+resident.range.primitiveCount);
        }
        if(dirty&&d.opt.reflections&&scene&&!scene->surfaces.mirrors.empty())
            log("Ray-traced mirrors active: %zu panel(s), %zu BSP vertices, %zu texels, %zu lights",
                std::min(panelCapacity,scene->surfaces.mirrors.size()),scene->surfaces.coords.size(),
                scene->surfaces.texels.size(),scene->surfaces.lights.size());
        revision=scene?scene->revision:0;
        dirty=false;
        if(rebuildResident){
            resident.build(d,cmd);
            residentRevision=scene?scene->residentRevision:0;
            sync(build,build,write,read|write);
        }
        if(rebuildLive){
            live.build(d,cmd);
            sync(build,build,write,read|write);
        }
        if(rebuildParticles){
            particles.build(d,cmd);
            sync(build,build,write,read|write);
        }
        top.build(d,cmd);
        sync(build,compute,write,read);
    }
    void release(Device& d){
        top.release(d);level.release(d);resident.release(d);live.release(d);particles.release(d);
        vertices.release(d);instance.release(d);scratch.release(d);surfaces.release(d);
    }
};

// Invert once per frame in double precision. This also handles off-axis and
// zoomed UE projections, and keeps the DLSS sample shift out of world positions.
struct Camera {
    Transform vp{},inverse{};
    explicit Camera(const Pass& p) : Camera(p.scene?p.scene->worldToClip:Transform{},
                                            2*p.jitterX/p.width,2*p.jitterY/p.height) {
        inverse=receiverFrame(vp);
    }
    explicit Camera(Transform m,float dx=0,float dy=0){
        double a[4][8]{};
        for(int i=0;i<4;i++){
            m.column[i*4]+=dx*m.column[i*4+3];
            m.column[i*4+1]+=dy*m.column[i*4+3];
            for(int j=0;j<4;j++)a[j][i]=m.column[i*4+j];
            a[i][i+4]=1;
        }
        for(int i=0;i<4;++i){
            int pivot=i;
            for(int r=i+1;r<4;++r)if(std::abs(a[r][i])>std::abs(a[pivot][i]))pivot=r;
            if(!(std::abs(a[pivot][i])>1.e-10))return;
            if(i!=pivot)std::swap(a[i],a[pivot]);
            double divisor=a[i][i];
            for(auto& x:a[i])x/=divisor;
            for(int r=0;r<4;++r)if(r!=i){
                double k=a[r][i];
                for(int c=0;c<8;c++)a[r][c]-=k*a[i][c];
            }
        }
        for(int r=0;r<4;r++)for(int c=0;c<4;c++)inverse.column[c*4+r]=float(a[r][c+4]);
        vp=m;
    }
};
// Invert just the affine map from world to (clip X, clip Y, clip W, 1).
// Its translation is the eye and its axes recover camera-relative positions
// without subtracting nearly identical clip Z and W. The spare row stores
// clip Z-W in that basis for unprojection from the conventional depth buffer.
Transform receiverFrame(Transform vp){
    auto affine=vp;
    for(unsigned i=0;i<16;i+=4){
        affine.column[i+2]=vp.column[i+3];
        affine.column[i+3]=i==12?1.f:0.f;
    }
    auto result=Camera(affine).inverse;
    for(unsigned col=0;col<16;col+=4){
        double delta=0;
        for(unsigned j=0;j<4;++j)
            delta+=(double(vp.column[4*j+2])-vp.column[4*j+3])*result.column[col+j];
        result.column[col+3]=float(delta);
    }
    return result;
}
}
