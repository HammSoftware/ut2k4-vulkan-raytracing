#define VK_NO_PROTOTYPES
#ifdef _WIN32
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#include <windows.h>
#include <ffx_api/vk/ffx_api_vk.h>
#include <ffx_api/ffx_upscale.h>
#include <ffx_api/ffx_framegeneration.h>
#include <xess/xess_vk.h>
#include <direct.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_helpers_dlssg_vk.h>
#else
#ifdef __APPLE__
#define VK_USE_PLATFORM_METAL_EXT
#endif
#include <vulkan/vulkan.h>
#include "Unix/Window.h"
#include "Bridge/Startup.h"
#include <unistd.h>
#include <dlfcn.h>
#endif
#include "Renderer.h"
#include "Profile.h"
#include "Menu/MenuProtocol.h"
#include <thread>
#include <string>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include <memory>
#include <map>
#include <mutex>
#include <atomic>
#include <future>
#include <utility>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace utvk {
std::mutex logLock;
void log(const char* fmt,...) {
    std::lock_guard<std::mutex> guard(logLock);
    // Keep the append handle for the CRT lifetime. Closing and reopening
    // it on each presentation/BLAS sample can stall the render thread.
    static FILE* const f=fopen(profileFile("VulkanBackend.log").c_str(),"a");
    if(!f) return;
    va_list ap; va_start(ap,fmt); vfprintf(f,fmt,ap); va_end(ap);
    fputc('\n',f); fflush(f);
}

// CPU-side startup timing, independent of GPU timestamp support.
struct StartupTimer {
    using Clock=std::chrono::steady_clock;
    bool enabled=std::getenv("UTVK_PROFILE")!=nullptr;
    Clock::time_point last=Clock::now();
    void step(const char* label){
        if(!enabled)return;
        const auto now=Clock::now();
        log("Startup %s %.2f ms",label,std::chrono::duration<double,std::milli>(now-last).count());
        last=Clock::now();
    }
};
#ifdef _WIN32
#include "../DLSS/extensions.inl"
#endif
struct Image { VkImage handle{}; VkFormat format{}; VkExtent3D size{}; VkImageView view{}; };
struct Surface;
struct Pass {
    Image color{},depth{};
    VkImageLayout cl{},dl{};
    uint32_t width{},height{};
    const RayScene* scene{};
    float jitterX{},jitterY{};
    bool mirrors{};
    Surface* velocity{};
    bool heat{};
    bool cut{};
    uint32_t frame{};
};
#define DEVICE_PROCS(F) \
 F(CreateQueryPool) F(DestroyQueryPool) F(CmdResetQueryPool) F(CmdWriteTimestamp) F(GetQueryPoolResults) \
 F(CmdSetDepthBias) F(CmdSetStencilReference) F(CmdSetStencilCompareMask) F(CmdSetStencilWriteMask) F(FreeDescriptorSets) F(CmdClearAttachments) \
 F(CreateSwapchainKHR) F(DestroySwapchainKHR) F(GetSwapchainImagesKHR) F(AcquireNextImageKHR) F(QueuePresentKHR) \
 F(CreatePipelineCache) F(DestroyPipelineCache) F(CreateGraphicsPipelines) F(CmdBindIndexBuffer) F(CmdBindVertexBuffers) F(CmdSetScissor) F(CmdCopyImageToBuffer) F(CmdCopyBufferToImage) \
 F(CmdBlitImage) F(CmdSetViewport) F(CmdBindVertexBuffers2) F(CmdSetCullMode) F(CmdSetFrontFace) \
 F(CmdSetDepthTestEnable) F(CmdSetDepthWriteEnable) F(CmdSetDepthCompareOp) F(CmdSetDepthBiasEnable) \
 F(CmdSetStencilOp) F(CmdSetStencilTestEnable) \
 F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(BindBufferMemory) F(GetBufferDeviceAddress) \
 F(MapMemory) F(UnmapMemory) F(CreateAccelerationStructureKHR) F(GetAccelerationStructureBuildSizesKHR) \
 F(DestroyAccelerationStructureKHR) F(CmdBuildAccelerationStructuresKHR) F(GetAccelerationStructureDeviceAddressKHR) \
 F(DestroyDevice) F(CreateImage) F(DestroyImage) F(CreateImageView) F(DestroyImageView) \
 F(BeginCommandBuffer) F(CmdBeginRendering) F(CmdEndRendering) F(CmdDrawIndexed) F(CmdDraw) \
 F(CmdBindPipeline) F(CmdBindDescriptorSets) \
 F(GetImageMemoryRequirements) F(AllocateMemory) F(FreeMemory) F(BindImageMemory) \
 F(CreateSampler) F(DestroySampler) F(CreateShaderModule) F(DestroyShaderModule) \
 F(CreateDescriptorSetLayout) F(DestroyDescriptorSetLayout) F(CreatePipelineLayout) \
 F(DestroyPipelineLayout) F(CreateComputePipelines) F(DestroyPipeline) \
 F(CreateDescriptorPool) F(DestroyDescriptorPool) F(AllocateDescriptorSets) F(UpdateDescriptorSets) \
 F(CmdPipelineBarrier) F(CmdCopyImage) F(CmdDispatch) \
 F(QueueWaitIdle) F(QueueSubmit) F(GetDeviceQueue) F(GetDeviceQueue2) \
 F(CreateFence) F(WaitForFences) F(DestroyFence) F(ResetFences) F(CreateSemaphore) F(DestroySemaphore) \
 F(ResetCommandPool) F(EndCommandBuffer) F(CmdPushConstants) \
 F(CreateCommandPool) F(DestroyCommandPool) F(AllocateCommandBuffers) F(FreeCommandBuffers)
struct Surface { VkImage img{}; VkImageView view{}; VkDeviceMemory mem{}; };
namespace rt {struct Scene;struct Buffer;}
struct Effect {
    rt::Scene* scene{};
    rt::Buffer* screenLights{};
    VkExtent3D size{}; VkFormat zFormat{},cFormat{};
    Surface dst,indirect;
    VkSampler sampler{};
    VkPipeline pipe{},tracePipe{};
    VkPipelineLayout layout{};
    VkDescriptorSetLayout setLayout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
};
struct LightingPipelines {
    VkPipeline light{},trace{};
};
#include "FrameTimes.inl"
struct Device {
    FrameTimes times;
    void stamp(VkCommandBuffer cmd,FrameTimes::Phase phase){times.mark(*this,cmd,phase);}
    VkInstance instance{};
    PFN_vkGetInstanceProcAddr gi{};
    VkPhysicalDevice gpu{};
    VkDevice id{};
    PFN_vkGetDeviceProcAddr get{};
#define DECLARE(n) PFN_vk##n n{};
    DEVICE_PROCS(DECLARE)
#undef DECLARE
    Options opt;
    VkPipelineCache pipelineCache{};
    uint32_t rtAlign{};
    float anisotropy=1.f;
    bool compressed=false;
    uint32_t queryFrames{};
    VkPhysicalDeviceMemoryProperties mem{};
    uint32_t width=0,height=0;
    bool reported=false,mirrorFailed=false,motionStorage=false,rayMaterials=false;
    std::vector<Effect> effects;
};
#include "../build/lighting.h"
#include "../build/display.h"
#include "../build/scrgb.h"
#include "../build/rays.h"
#include "../build/raysMotion.h"
#include "../RayTracing/query.inl"
#include "../Core/effects.inl"
#ifdef _WIN32
#include "../Upscaling/providers.inl"
#include "../DLSS/resolve.inl"
#include "../DLSS/generation.inl"
#endif
#include "../build/worldvert.h"
#include "../build/worldcoververt.h"
#include "../build/worldfrag.h"
#include "../build/worldray.h"
#include "../build/worldopaque.h"

namespace {
void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
#define VK_CHECK(call) do { VkResult result=(call); if(result!=VK_SUCCESS){log("%s: %d",#call,result); throw std::runtime_error(#call);} }while(0)
constexpr auto rgba=VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkImageAspectFlags depthStencil=VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT;
constexpr auto motionFormat=VK_FORMAT_R16G16_SFLOAT;
constexpr auto colorAspect=VK_IMAGE_ASPECT_COLOR_BIT;
constexpr auto zAspect=VK_IMAGE_ASPECT_DEPTH_BIT;
constexpr auto discard=VK_IMAGE_LAYOUT_UNDEFINED;
constexpr auto render=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
constexpr auto depthRender=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
constexpr auto sampled=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto transfer=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
constexpr auto upload=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
constexpr auto storage=VK_IMAGE_LAYOUT_GENERAL;
bool valid(Extent e){return e.width&&e.height&&e.width<=8192&&e.height<=8192;}
struct Buffer {
    VkBuffer id{};
    VkDeviceMemory mem{};
    // Keep host-coherent streams mapped until they grow or the device
    // closes. finishFrame() still fences CPU writes and readback.
    void* mapped{};
    size_t bytes{};
    void release(Device& d){
        if(mapped)d.UnmapMemory(d.id,mem);
        if(id)d.DestroyBuffer(d.id,id,nullptr);
        if(mem)d.FreeMemory(d.id,mem,nullptr);
        *this={};
    }
    void ensure(Device& d,size_t capacity,VkBufferUsageFlags usage,bool preferLocal=false){
        if(capacity<=bytes)return;
        // Leave headroom for variable visible terrain and particle counts.
        if(usage&(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
            capacity=(capacity+capacity/8+65535u)&~size_t(65535u);
        release(d);
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=capacity;info.usage=usage;
        VK_CHECK(d.CreateBuffer(d.id,&info,nullptr,&id));
        VkMemoryRequirements req{};d.GetBufferMemoryRequirements(d.id,id,&req);
        VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        a.allocationSize=req.size;
        constexpr auto desired=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        // Retained geometry is read on every draw and uploaded only on
        // cache misses. Prefer a coherent BAR mapping for that arena. A
        // missing or exhausted BAR must not prevent a host-memory fallback.
        for(unsigned pass=0;pass<(preferLocal?2u:1u)&&!mem;++pass){
            for(unsigned k=0;k<d.mem.memoryTypeCount;++k){
                const auto flags=d.mem.memoryTypes[k].propertyFlags;
                if(!(req.memoryTypeBits&(1u<<k))||(flags&desired)!=desired)continue;
                const bool local=(flags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)!=0;
                if(preferLocal&&local!=(pass==0))continue;
                a.memoryTypeIndex=k;
                VkDeviceMemory allocation{};
                if(d.AllocateMemory(d.id,&a,nullptr,&allocation)!=VK_SUCCESS)continue;
                void* ptr=nullptr;
                if(d.MapMemory(d.id,allocation,0,VK_WHOLE_SIZE,0,&ptr)!=VK_SUCCESS){
                    d.FreeMemory(d.id,allocation,nullptr);
                    continue;
                }
                mem=allocation;mapped=ptr;
                if(preferLocal&&std::getenv("UTVK_PROFILE"))
                    log("Retained raster memory: %zu KiB, type %u (%s)",capacity>>10,k,local?"device-local":"host");
                break;
            }
        }
        require(mem&&mapped,"No mapped coherent buffer memory");
        VK_CHECK(d.BindBufferMemory(d.id,id,mem,0));
        bytes=capacity;
    }
    void write(Device& d,const void* source,size_t size,VkBufferUsageFlags usage){
        ensure(d,size,usage);
        memcpy(mapped,source,size);
    }
};
}
struct Renderer::Impl {
    Device d;
#ifdef _WIN32
    // The Windows reconstruction SDKs use this specific depth resource.
    static constexpr auto depthFormat=VK_FORMAT_D32_SFLOAT_S8_UINT;
    HMODULE loader{};
#else
    VkFormat depthFormat{};
    void* loader{};
#endif
    PFN_vkDestroyInstance destroyInstance{};
    VkQueue queue{};
    VkSurfaceKHR window{};
    PFN_vkDestroySurfaceKHR destroyWindow{};
#ifdef _WIN32
    HWND handle{};
#else
    SDL_Window* handle{};
#ifdef __APPLE__
    void* metalView{};
#endif
#endif
    VkSwapchainKHR swap{};
    VkExtent2D imageExtent{},lastClient{};
    bool lost{},rebuild{};
    uint32_t presents{},swapchainBuilds{};
    static constexpr unsigned maxPresents=4; // up to three interpolated frames and the real one
    VkSemaphore acquired[maxPresents]{};
    std::vector<VkImage> backbuffers;
    std::vector<VkSemaphore> ready;
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkCommandBuffer commands[maxPresents]{};
    VkFence fences[maxPresents]{};
    // pipelineKey packs the blend into four bits and six boolean flags.
    std::array<VkPipeline,1u<<11> pipelines{};
    VkDescriptorSetLayout textures{};
    VkDescriptorPool descriptors{};
    VkDescriptorSet set{};
    VkPipelineLayout layout{};
    VkSampler sampler{};
    VkDescriptorSet impactDepth{};
    VkSampler impactSampler{};
    VkShaderModule vert{},coverVert{},frag{},rayFrag{},opaqueFrag{};
    VkDescriptorSetLayout rayLayout{};
    VkDescriptorSet raySet{};
    Buffer vertex,layerVertices,indices,staging;
    // Each draw gets a compact style. Only runs using the instanced shader
    // need the two additional transforms, stored after the regular styles.
    struct Style {uint32_t layers,surface,material;};
    struct CoverStyle {
        Style style;
        uint32_t color;
        float alpha;
        Transform current,previous;
    };
    struct StyleLayout {
        std::vector<InstanceRun> runs;
        VkDeviceSize matrixOffset{};
    } sceneLayout,overlayLayout;
    unsigned coverSubmitted{},coverCalls{};
    unsigned rigidSubmitted{},rigidCalls{};
    Buffer styles,overlayStyles;
    const Draw* styleOrigin{};
    void uploadStyles(Buffer& buffer,StyleLayout& stream,const Draw* draws,uint32_t count,uint32_t marks=0){
        const auto instances=planInstances(draws,count,stream.runs);
        stream.matrixOffset=sizeof(Style)*count;
        buffer.ensure(d,stream.matrixOffset+sizeof(CoverStyle)*instances,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        auto* dst=static_cast<uint8_t*>(buffer.mapped);
        for(uint32_t i=0;i<count;++i){
            const auto& b=draws[i];
            Style item{b.layers,i<marks?b.surface&Draw::GreenDecal:b.surface,
                       drawMaterial(b)|(uint32_t(b.ammo)<<2)|(uint32_t(b.finish)<<8)};
            if(instances&&stream.runs[i].count){
                CoverStyle record{item,b.coverColor,b.coverAlpha,b.current,b.previous};
                memcpy(dst+stream.matrixOffset+stream.runs[i].first*sizeof(record),&record,sizeof(record));
            }else memcpy(dst+i*sizeof(item),&item,sizeof(item));
        }
    }
    // One coherent arena for immutable, indexed draws. Offsets in the
    // same buffer let consecutive meshes share both Vulkan bindings.
    Buffer retained;
    Buffer terrain;
    struct VisibilityRange {
        std::weak_ptr<const TerrainIndices> owner;
        uint32_t first;
    };
    std::unordered_map<const TerrainIndices*,VisibilityRange> visibility;
    size_t terrainEnd=0;
    // Called after the previous fence. Keep changing visibility lists
    // separate so a camera turn never repacks the static raster meshes.
    void prepareTerrain(const Draw* draws,uint32_t batches){
        size_t active=0,missing=0;
        for(uint32_t i=0;i<batches;++i){
            const auto& draw=draws[i];
            const auto& list=draw.terrainIndices;
            if(!list)continue;
            active+=list->values.size();
            auto it=visibility.find(list.get());
            if(it==visibility.end()||it->second.owner.expired())missing+=list->values.size();
        }
        if(!missing)return;
        if(terrainEnd+missing>terrain.bytes/2){
            visibility.clear();terrainEnd=0;
            require(active<=size_t(INT32_MAX)/2,"Terrain index budget exceeded");
            terrain.ensure(d,std::max(active*2,size_t(8)<<20),VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        }
        // All lists are validated, including repeated uses of a single
        // list with different vertex counts.
        auto* mapped=static_cast<uint16_t*>(terrain.mapped);
        for(uint32_t i=0;i<batches;++i){
            const auto& draw=draws[i];
            const auto& list=draw.terrainIndices;
            if(!list)continue;
            auto& range=visibility[list.get()];
            if(range.owner.expired()){
                range={list,uint32_t(terrainEnd)};
                memcpy(mapped+terrainEnd,list->values.data(),list->values.size()*2);
                terrainEnd+=list->values.size();
            }
        }
    }
    struct Range {
        std::weak_ptr<const RasterMesh> owner;
        uint32_t first, firstIndex;
        size_t end;
        uint64_t seen;
    };
    std::unordered_map<const RasterMesh*,Range> ranges;
    size_t cursor=0;
    uint64_t rasterFrame=0;
    // Holes from expired meshes or recycled CPU addresses. Never move a
    // live mesh merely because the allocation at the end of the buffer ran out.
    std::multimap<size_t,size_t> gaps; // length -> byte offset
    void reclaimMeshes(){
        std::vector<std::pair<size_t,size_t>> occupied;
        occupied.reserve(ranges.size());
        for(auto i=ranges.begin();i!=ranges.end();){
            // The CPU cache can outlive the 72 MiB vertex stream. Drop
            // cold bindings first, preserving all current and recent draws.
            if(i->second.owner.expired()||rasterFrame-i->second.seen>24){i=ranges.erase(i);continue;}
            const auto& r=i->second;
            occupied.emplace_back(size_t(r.first)*sizeof(Vertex),r.end);
            ++i;
        }
        std::sort(occupied.begin(),occupied.end());
        cursor=0;
        gaps.clear();
        for(const auto& span:occupied){
            if(span.first>cursor)gaps.emplace(span.first-cursor,cursor);
            cursor=span.second;
        }
    }
    void prepareMeshes(const Draw* draws,uint32_t batches){
        ++rasterFrame;
        auto known=[&](const RasterMesh* m){
            const auto it=ranges.find(m);
            if(it==ranges.end()||it->second.owner.expired())return false;
            it->second.seen=rasterFrame;
            return true;
        };
        auto aligned=[](size_t n){return (n+sizeof(Vertex)-1)/sizeof(Vertex)*sizeof(Vertex);};
        auto bytes=[&](const RasterMesh* m){
            return m->verts.size()*sizeof(Vertex)+aligned(m->indices.size()*4);
        };
        size_t active=0,missing=0;
        const RasterMesh* last=nullptr;
        for(uint32_t i=0;i<batches;++i){
            const auto* m=draws[i].mesh.get();
            if(!m||m==last)continue;
            last=m;
            active+=bytes(m);
            if(known(m))continue;
            if(!m->indices.empty())require(*std::max_element(m->indices.begin(),m->indices.end())<m->verts.size(),"Index outside retained draw");
            missing+=bytes(m);
        }
        if(!missing)return;
        // finishFrame has fenced all reads. Try best-fit reuse, reclaim
        // once on pressure, then fall back to a compact current frame.
        auto uploadMissing=[&](){
            auto* dst=static_cast<uint8_t*>(retained.mapped);
            last=nullptr;
            for(uint32_t i=0;i<batches;++i){
                const auto& m=draws[i].mesh;
                if(!m||m.get()==last)continue;
                last=m.get();
                if(known(last))continue;
                const auto n=bytes(m.get());
                size_t start;
                auto hole=gaps.lower_bound(n);
                if(hole!=gaps.end()){
                    start=hole->second;
                    if(hole->first>n)gaps.emplace(hole->first-n,start+n);
                    gaps.erase(hole);
                }else{
                    if(cursor+n>retained.bytes)return false;
                    start=cursor;
                    cursor+=n;
                }
                const auto ix=start+m->verts.size()*sizeof(Vertex);
                memcpy(dst+start,m->verts.data(),ix-start);
                if(!m->indices.empty())memcpy(dst+ix,m->indices.data(),m->indices.size()*4);
                ranges[m.get()]={m,uint32_t(start/sizeof(Vertex)),uint32_t(ix/4),start+n,rasterFrame};
            }
            return true;
        };
        if(uploadMissing())return;
        if(retained.bytes){
            reclaimMeshes();
            if(uploadMissing())return;
        }
        // The cheap upper bound counts non-adjacent copies. A repack must
        // never grow an arena or reject a frame solely due to repeated use.
        if(active>(size_t(64)<<20)){
            std::unordered_set<const RasterMesh*> unique;
            active=0;
            for(uint32_t i=0;i<batches;++i){
                auto* m=draws[i].mesh.get();
                if(m&&unique.insert(m).second)active+=bytes(m);
            }
        }
        if(profiling&&retained.bytes)log("Raster repack frame %u, active %zu KiB, new %zu KiB",presents,active>>10,missing>>10);
        require(active<=size_t(INT32_MAX),"Retained mesh budget exceeded");
        ranges.clear();gaps.clear();cursor=0;
        // The opening scene first submits only a few thousand retained
        // vertices. Committing a full map arena there can stall the next
        // GPU fence. Grow to the regular arena on the first larger upload.
        const size_t initial=size_t(2)<<20;
        const size_t budget=!retained.bytes&&active<=initial?initial:size_t(64)<<20;
        retained.ensure(d,std::max(active,budget),
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT,true);
        require(uploadMissing(),"Retained mesh allocation failed");
    }
    std::vector<uint32_t> lastPresented;
    Surface color,z,motion,atlas,hudDepth,hudMotion;
    VkExtent3D size{};
#ifdef _WIN32
    sr::State sr;
    sr::Generator fg;
    std::future<void> preparing;
#else
    // The native-resolution path has no proprietary reconstruction SDK.
    struct { Surface output; float x{},y{}; uint32_t completed{}; bool history{}; } sr;
    struct { Surface output; uint32_t generated{}; bool history{}; } fg;
#endif
    uint32_t presentFamily{};
    bool discover{},fgAvailable{},background{};
    menu::Capabilities capsMenu{};
    bool useSR{},uploaded{},frameValid{},reportedImpacts{};
    uint32_t frames{},lit{};
    void clearPass(){
        clearDisplay();
#ifdef _WIN32
        fg.clear(d);
        if(useSR)sr.clear(d);
#endif
        for(auto& fx:d.effects)releaseEffect(d,fx);
        d.effects.clear();
        // Graphics layouts and pipelines have device lifetime. Render size
        // is per draw and the viewport and scissor are dynamic.
        // The mip bias follows the new internal resolution on APPLY.
        rebuildTextureSets=true;
        for(auto& item:images){
            auto& t=item.second;
            t.set=nullptr;
            if(t.sampler&&t.levels>1){
                d.DestroySampler(d.id,t.sampler,nullptr);
                t.sampler=nullptr;
            }
        }
        if(descriptors)d.DestroyDescriptorPool(d.id,descriptors,nullptr);
        if(sampler)d.DestroySampler(d.id,sampler,nullptr);
        impactTrace.buffer.release(d);
        if(impactSampler)d.DestroySampler(d.id,impactSampler,nullptr);
        impactDepth=nullptr;impactSampler=nullptr;
        raySet=nullptr;
        for(auto s:{&color,&z,&motion,&hudDepth,&hudMotion}){
            if(s->view)d.DestroyImageView(d.id,s->view,nullptr);
            if(s->img)d.DestroyImage(d.id,s->img,nullptr);
            if(s->mem)d.FreeMemory(d.id,s->mem,nullptr);
            *s={};
        }
        descriptors=nullptr;sampler=nullptr;set=nullptr;frameValid=false;reportedImpacts=false;
    }
    ~Impl(){
        // The worker borrows device handles and must finish before destruction.
#ifdef _WIN32
        if(preparing.valid())preparing.wait();
#endif
        if(d.id){
            stopWarmup();
            if(queue)d.QueueWaitIdle(queue);
            if(d.times.pool)d.DestroyQueryPool(d.id,d.times.pool,nullptr);
            graphPixels.release(d);
            pendingSubmissions=0;
            releaseSwapchain();
            if(pool)d.DestroyCommandPool(d.id,pool,nullptr);
            for(auto fence:fences)if(fence)d.DestroyFence(d.id,fence,nullptr);
            for(auto& item:images)forgetTexture(item.second);
            clearPass();
            for(auto pipeline:pipelines)if(pipeline)d.DestroyPipeline(d.id,pipeline,nullptr);
            for(auto s:{vert,coverVert,frag,rayFrag,opaqueFrag})if(s)d.DestroyShaderModule(d.id,s,nullptr);
            if(layout)d.DestroyPipelineLayout(d.id,layout,nullptr);
            if(rayLayout)d.DestroyDescriptorSetLayout(d.id,rayLayout,nullptr);
            if(textures)d.DestroyDescriptorSetLayout(d.id,textures,nullptr);
            if(d.pipelineCache)d.DestroyPipelineCache(d.id,d.pipelineCache,nullptr);
#ifdef _WIN32
            if(sr.initialized)sr.release(d);
#endif
            if(atlas.view)d.DestroyImageView(d.id,atlas.view,nullptr);
            if(atlas.img)d.DestroyImage(d.id,atlas.img,nullptr);
            if(atlas.mem)d.FreeMemory(d.id,atlas.mem,nullptr);
            styles.release(d);overlayStyles.release(d);
            vertex.release(d);layerVertices.release(d);indices.release(d);staging.release(d);retained.release(d);terrain.release(d);
            d.DestroyDevice(d.id,nullptr);
        }
        if(window&&destroyWindow)destroyWindow(d.instance,window,nullptr);
        if(d.instance&&destroyInstance)destroyInstance(d.instance,nullptr);
#ifdef _WIN32
        if(loader)FreeLibrary(loader);
#else
#ifdef __APPLE__
        if(metalView)SDL_Metal_DestroyView(metalView);
#endif
        if(loader)dlclose(loader);
#endif
    }
#include "Display.inl"
#include "Device.inl"
#include "Textures.inl"
#include "WorldPipeline.inl"
#include "PipelineWarmup.inl"
    void transition(Surface& target,VkImageLayout old,VkImageLayout next,VkImageAspectFlags mask=colorAspect){
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask=old==discard?0:VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
        barrier.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.oldLayout=old;barrier.newLayout=next;
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        barrier.image=target.img;barrier.subresourceRange={mask,0,VK_REMAINING_MIP_LEVELS,0,1};
        constexpr auto all=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        d.CmdPipelineBarrier(cmd,all,all,0,0,nullptr,0,nullptr,1,&barrier);
    }
    void load(Extent image,const uint32_t* pixels){
        require(!atlas.img&&valid(image)&&pixels,"Expected one RGBA atlas");
        VkExtent3D e{image.width,image.height,1};
        require(surface(d,atlas,e,rgba,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,colorAspect),"Texture");
        staging.write(d,pixels,size_t(e.width)*e.height*4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        begin();
        transition(atlas,discard,upload);
        VkBufferImageCopy copy{};copy.imageSubresource={colorAspect,0,0,1};copy.imageExtent=e;
        d.CmdCopyBufferToImage(cmd,staging.id,atlas.img,upload,1,&copy);
        transition(atlas,upload,sampled);submit();
        bindAtlas();uploaded=true;
    }
    void bindAtlas(){
        VkDescriptorImageInfo di{sampler,atlas.view,sampled};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=set;write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo=&di;
        d.UpdateDescriptorSets(d.id,1,&write,0,nullptr);
    }
    menu::Settings settings() const {
        menu::Settings active{};
        switch(d.opt.resolution){
            case Quality::Off:break;
            case Quality::DLAA:active.sr=menu::SR::dlaa;break;
            case Quality::Quality:active.sr=menu::SR::quality;break;
            case Quality::Balanced:active.sr=menu::SR::balanced;break;
            case Quality::Performance:active.sr=menu::SR::performance;break;
        }
        active.rtgi=d.opt.rtgi;active.rtao=d.opt.rtao;
        active.reflections=d.opt.reflections&&d.rtAlign&&!d.mirrorFailed;
        active.bounces=d.opt.bounces;
        active.fg=menu::FG(d.opt.generation);
        return active;
    }
    // Called at a frame boundary on the render thread. A change retains the
    // Win32 swapchain and atlas. Never acknowledge a rejected feature.
    std::string control(std::u16string_view command,bool startup=false){
        if(command.substr(0,15)==u"VULKANMENU LOOK")return lookCommand(command);
        auto request=menu::parse(command,capsMenu);
        if(request.action!=menu::Action::apply)return menu::reply(request,capsMenu,settings());
        return applyRequest(request,startup);
    }
    std::string applyRequest(menu::Request request,bool startup){
        if(!menu::supported(capsMenu,request.settings))return "VKM3 UNAVAILABLE";
        auto before=d.opt,desired=before;
        const auto next=request.settings;
        if(next==settings())return menu::reply(request,capsMenu,settings(),true);
        switch(next.sr){
            case menu::SR::off:desired.resolution=Quality::Off;break;
            case menu::SR::quality:desired.resolution=Quality::Quality;break;
            case menu::SR::balanced:desired.resolution=Quality::Balanced;break;
            case menu::SR::performance:desired.resolution=Quality::Performance;break;
            case menu::SR::dlaa:desired.resolution=Quality::DLAA;break;
            default:return menu::reply({menu::Action::unavailable,{},request.version},capsMenu,settings());
        }
        desired.rtao=next.rtao;desired.rtgi=next.rtgi;
        desired.reflections=next.reflections;
        desired.bounces=next.bounces;
        desired.generation=unsigned(next.fg);
#ifdef _WIN32
        // A pure FG toggle only adds or removes the interpolation feature.
        // Keep SR history, the last real image (SHOT) and the entire ray scene.
        // A direct 2x <-> 4x change still uses the full rollback path below.
        auto fgOnly=settings();
        fgOnly.fg=next.fg;
        if(useSR&&fgOnly==next&&(!before.generation||!desired.generation)){
            finishFrame();
            // A previous evaluation failure can leave a disabled NGX handle.
            sourcesDisplay[1]={};
            fg.clear(d);
            d.opt.generation=desired.generation;
            if(desired.generation){
                try {
                    beginPart();
                    const bool created=fg.setup(d,cmd,sr);
                    submit();
                    require(created,"Frame Generation initialization failed");
                }catch(const std::exception& e){
                    // This branch only enables FG from off. Leave the working
                    // SR profile intact. Never free an image after a failed wait.
                    d.opt.generation=0;
                    if(!pendingSubmissions)fg.clear(d);
                    log("Cannot enable Frame Generation: %s",e.what());
                    return menu::reply(request,capsMenu,settings(),false);
                }
            }
            if(profiling)log("Frame Generation %u -> %u: retained SR and scene",before.generation,desired.generation);
            return menu::reply(request,capsMenu,settings(),true);
        }
#endif
        if(next.sr==settings().sr&&next.fg==settings().fg&&next.rtao==before.rtao&&
           next.rtgi==before.rtgi&&(next.reflections==before.reflections||(before.rtgi&&!d.mirrorFailed))){
            // Bounce count is a per-frame field. With GI the same material
            // buffers and acceleration structures serve both reflection modes.
            if(before.reflections!=next.reflections)sr.history=fg.history=false;
            d.opt.reflections=next.reflections;
            d.opt.bounces=next.bounces;
            return menu::reply(request,capsMenu,settings(),true);
        }
        if(next.rtao)desired.ao=false;
        if(next.rtgi)desired.gi=false;
        VK_CHECK(d.QueueWaitIdle(queue));
        // SHOT can arrive from the UI in the same tick as APPLY. Retain the
        // old display image until the first frame with the new options.
        if(frameValid&&!startup){
            lastPresented.resize(size_t(d.width)*d.height);
            read(lastPresented.data(),lastPresented.size());
        }
        clearPass();
        try { configure(desired); }
        catch(const std::exception& e){
            log("Cannot apply options: %s",e.what());
            clearPass();configure(before);
            return menu::reply(request,capsMenu,settings(),false);
        }
        return menu::reply(request,capsMenu,settings(),true);
    }
    enum class BatchPass { world, mirrorBase, mirrorOverlay, hud, menu };
    std::vector<Draw> displayDraws;
#include "ImpactTrace.inl"
#include "FrameGraph.inl"
    bool isImpact(const Draw& b)const{
        // Both UE2 modulation and straight-alpha impact projectors use
        // pre-clipped triangles. Keep clears, depth and stencil writes in place.
        if(!b.staticProjector||b.target||b.ui||b.lightmap||!b.zTest||b.zWrite||
           b.clearColor||b.clearDepth||b.clearStencil||b.compare!=7||
           b.failOp||b.zFailOp||b.passOp)return false;
        const bool modulated=b.blend==1&&b.layers==(Draw::Projector|Draw::ModulateDecal);
        const bool alpha=b.blend==2&&b.layers==Draw::Projector;
        if(!modulated&&!alpha)return false;
        // UE2 can pre-clip a moving shadow as well. Keep render-target
        // projectors in the original scene with the object casting them.
        const auto tex=images.find(b.texture);
        return tex==images.end()||!tex->second.target;
    }
    void record(Surface& outColor,Surface& outMotion,Surface& outZ,VkExtent3D areaSize,
                const Draw* draws,uint32_t batches,uint64_t target,
                BatchPass pass=BatchPass::world,uint32_t impactCount=0,float phase=1.f){
        const bool decalsOnly=pass==BatchPass::mirrorOverlay;
        const bool deferDecals=pass==BatchPass::mirrorBase;
        const bool hud=pass==BatchPass::hud;
        if(decalsOnly){
            transition(outColor,render,render);
            transition(outMotion,render,render);
            transition(outZ,depthRender,depthRender,depthStencil);
        }else{
            if(!hud)transition(outColor,target?sampled:discard,render);
            transition(outMotion,discard,render);transition(outZ,discard,depthRender,depthStencil);
        }
        VkRenderingAttachmentInfo targets[3]{};
        for(auto& a:targets){
            a.sType=VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            a.loadOp=decalsOnly?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_CLEAR;a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;a.imageLayout=render;
        }
        if(hud||target)targets[0].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
        targets[0].imageView=outColor.view;targets[1].imageView=outMotion.view;
        targets[2].imageView=outZ.view;targets[2].imageLayout=depthRender;targets[2].clearValue.depthStencil.depth=1.f;
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent={areaSize.width,areaSize.height};info.layerCount=1;
        info.colorAttachmentCount=2;info.pColorAttachments=targets;info.pDepthAttachment=info.pStencilAttachment=&targets[2];
        d.CmdBeginRendering(cmd,&info);
        if(raySet)d.CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,4,1,&raySet,0,nullptr);
        const bool jitter=!target&&!hud&&pass!=BatchPass::menu;
        const float jx=jitter?sr.x:0,jy=jitter?sr.y:0;
        VkViewport vp{jx,jy,float(areaSize.width),float(areaSize.height),0,1};
        d.CmdSetViewport(cmd,0,1,&vp);d.CmdSetScissor(cmd,0,1,&info.renderArea);
        bool extraBound=false,meshBound=false;
        VkBuffer boundIndex=indices.id;
        const VkBuffer defaults[]={vertex.id,vertex.id};
        const VkDeviceSize zeroOffsets[]={0,0};
        const VkDeviceSize single[]={sizeof(Vertex),0};
        const VkDeviceSize multi[]={sizeof(Vertex),sizeof(LayerVertex)};
        d.CmdBindVertexBuffers2(cmd,0,2,defaults,zeroOffsets,nullptr,single);
        const bool overlay=hud&&impactCount;
        const auto& stream=overlay?overlayLayout:sceneLayout;
        const size_t origin=overlay?0:size_t(draws-styleOrigin);
        const VkDeviceSize stride=sizeof(Style),base=stride*origin;
        const VkBuffer style=overlay?overlayStyles.id:styles.id;
        d.CmdBindVertexBuffers2(cmd,2,1,&style,&base,nullptr,&stride);
        bool matrixStream=false;
        unsigned previousState=~0u;
        if(indices.id)d.CmdBindIndexBuffer(cmd,indices.id,0,VK_INDEX_TYPE_UINT32);
        static_assert(offsetof(Draw,first)==128);
        VkPipeline bound{};
        VkDescriptorSet boundSets[4]{};
        // Scope each cache to one pass. Texture descriptors can change on
        // upload, render-target resize or a settings change between frames.
        uint64_t cachedIds[4]{};
        VkDescriptorSet cachedSets[4]{set,set,set,set};
        auto textureSet=[&](unsigned slot,uint64_t id){
            if(!id||id==target)return set;
            if(cachedIds[slot]!=id){
                cachedIds[slot]=id;
                cachedSets[slot]=getSet(id);
            }
            return cachedSets[slot];
        };
        float bias=0;
        const Draw* stencil=nullptr;
        const Draw* transform=nullptr;
        const float sx=target?1:float(areaSize.width)/d.width,sy=target?1:float(areaSize.height)/d.height;
        for(uint32_t i=0;i<batches;++i){
            auto& draw=draws[i];
            if(draw.target!=target)continue;
            if(raySet&&d.opt.rtgi&&draw.bakedShadow)continue;
            if(!hud&&impactCount&&isImpact(draw))continue;
            const bool impacts=hud&&i<impactCount;
            if(deferDecals||decalsOnly){
                const bool additive=draw.blend==4||draw.blend==6||draw.blend==9;
                const bool decal=((draw.layers&Draw::Projector)||additive)&&draw.zTest&&!draw.ui&&
                    !draw.clearColor&&!draw.clearStencil&&!draw.clearDepth&&!draw.zWrite;
                if(decal!=decalsOnly)continue;
            }
            if(draw.clearColor){
                VkClearAttachment clear{};
                clear.aspectMask=colorAspect;
                for(unsigned channel=0;channel<4;++channel)
                    clear.clearValue.color.float32[channel]=float((draw.clearRGBA>>(8*channel))&255)/255.f;
                VkClearRect area{info.renderArea,0,1};d.CmdClearAttachments(cmd,1,&clear,1,&area);
            }
            if(draw.clearDepth||draw.clearStencil){
                VkClearAttachment clear{};
                clear.aspectMask=(draw.clearDepth?zAspect:0)|(draw.clearStencil?VK_IMAGE_ASPECT_STENCIL_BIT:0);
                clear.clearValue.depthStencil={draw.depth,draw.stencilClear};
                VkClearRect area{info.renderArea,0,1};d.CmdClearAttachments(cmd,1,&clear,1,&area);
            }
            if(!draw.count)continue;
            float x=draw.x*sx+jx,y=draw.y*sy+jy;
            float w=draw.w>0?draw.w*sx:float(areaSize.width),h=draw.h>0?draw.h*sy:float(areaSize.height);
            if(x!=vp.x||y!=vp.y||w!=vp.width||h!=vp.height){
                vp={x,y,w,h,0,1};
                d.CmdSetViewport(cmd,0,1,&vp);
            }
            const auto run=stream.runs.empty()?InstanceRun{}:stream.runs[origin+i];
            if(matrixStream!=bool(run.count)){
                matrixStream=run.count!=0;
                const VkDeviceSize offset=matrixStream?stream.matrixOffset:base;
                const VkDeviceSize step=matrixStream?sizeof(CoverStyle):stride;
                d.CmdBindVertexBuffers2(cmd,2,1,&style,&offset,nullptr,&step);
            }
            auto pipeline=selectPipeline(draw,impacts,matrixStream&&!draw.coverInstance);
            if(pipeline!=bound){
                bound=pipeline;
                d.CmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,bound);
            }
            // Vulkan 1.3 exposes these states dynamically. A new combination
            // of portal, decal and material no longer needs a new pipeline.
            const bool water=raySet&&d.opt.reflections&&draw.environment&&(draw.surface&Draw::ReflectWater);
            const bool write=draw.zWrite&&(!water||((draw.surface&Draw::IceMaterial)&&(draw.surface&Draw::RiverWater)));
            const bool enableBias=draw.depthBias!=0.f;
            const unsigned state=draw.cull|(write<<2)|(draw.zTest<<3)|(enableBias<<4)|
                                 (draw.compare<<5)|(draw.failOp<<8)|(draw.zFailOp<<11)|(draw.passOp<<14);
            const unsigned changed=previousState==~0u?~0u:state^previousState;
            if(changed){
                if(changed&3){
                    d.CmdSetCullMode(cmd,draw.cull==2?VK_CULL_MODE_NONE:VK_CULL_MODE_BACK_BIT);
                    d.CmdSetFrontFace(cmd,draw.cull==0?VK_FRONT_FACE_COUNTER_CLOCKWISE:VK_FRONT_FACE_CLOCKWISE);
                }
                if(changed&12){
                    d.CmdSetDepthTestEnable(cmd,draw.zTest||write);
                    d.CmdSetDepthWriteEnable(cmd,write);
                    d.CmdSetDepthCompareOp(cmd,draw.zTest?VK_COMPARE_OP_LESS_OR_EQUAL:VK_COMPARE_OP_ALWAYS);
                }
                if(changed&16)d.CmdSetDepthBiasEnable(cmd,enableBias);
                if(changed>>5){
                    d.CmdSetStencilTestEnable(cmd,draw.compare!=7||draw.failOp||draw.passOp||draw.zFailOp);
                    d.CmdSetStencilOp(cmd,VK_STENCIL_FACE_FRONT_AND_BACK,VkStencilOp(draw.failOp),
                                      VkStencilOp(draw.passOp),VkStencilOp(draw.zFailOp),VkCompareOp(draw.compare));
                }
                previousState=state;
            }
            if(draw.depthBias && draw.depthBias!=bias){
                bias=draw.depthBias;
                d.CmdSetDepthBias(cmd,-bias,0.f,-1.f);
            }
            if((draw.compare!=7||draw.failOp||draw.zFailOp||draw.passOp)&&
               (!stencil||stencil->stencilMask!=draw.stencilMask||stencil->stencilWrite!=draw.stencilWrite||
                stencil->stencilRef!=draw.stencilRef)){
                stencil=&draw;
                d.CmdSetStencilCompareMask(cmd,VK_STENCIL_FACE_FRONT_AND_BACK,draw.stencilMask);
                d.CmdSetStencilWriteMask(cmd,VK_STENCIL_FACE_FRONT_AND_BACK,draw.stencilWrite);
                d.CmdSetStencilReference(cmd,VK_STENCIL_FACE_FRONT_AND_BACK,draw.stencilRef);
            }
            // All graphics pipelines in this pass use the same layout.
            // Keep unchanged descriptors bound, including the ray set at 4.
            const VkDescriptorSet sets[]={textureSet(0,draw.texture),
                impacts?impactDepth:textureSet(1,draw.lightmap),textureSet(2,draw.opacity),textureSet(3,draw.specular)};
            uint32_t firstSet=0,endSet=uint32_t(std::size(sets));
            while(firstSet<endSet&&sets[firstSet]==boundSets[firstSet])++firstSet;
            if(firstSet<endSet){
                while(sets[endSet-1]==boundSets[endSet-1])--endSet;
                d.CmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,firstSet,endSet-firstSet,sets+firstSet,0,nullptr);
                memcpy(boundSets,sets,sizeof(sets));
            }
            if(impacts){
                // Place the mark at the intermediate camera position. Its
                // second matrix projects back to the current, jittered
                // depth buffer in texel units (there is no FG depth).
                Transform matrices[]={draw.current,draw.current};
                if(phase<1.f)for(int j=0;j<16;++j)
                    matrices[0].column[j]=draw.previous.column[j]*(1.f-phase)+draw.current.column[j]*phase;
                const float rx=float(size.width)/d.width,ry=float(size.height)/d.height;
                auto* t=matrices[1].column;
                for(int j=0;j<16;j+=4){
                    t[j]=t[j]*(w*.5f*rx)+t[j+3]*((x+w*.5f)*rx+sr.x);
                    t[j+1]=t[j+1]*(h*.5f*ry)+t[j+3]*((y+h*.5f)*ry+sr.y);
                }
                d.CmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,128,matrices);
                transform=nullptr;
            }else if(!transform||memcmp(transform,&draw,128)!=0||transform->fog!=draw.fog){
                // Motion only needs previous X, Y and W. Use the Z row
                // for fog and pixel scale. Both dimensions are 1..8192.
                // Offset the blend code so the bit pattern is a normal float.
                // Native projectors need Z and use the separate path above.
                Transform matrices[]={draw.current,draw.previous};
                auto* t=matrices[1].column;
                t[2]=draw.fog.start;t[6]=draw.fog.invRange;t[10]=draw.fog.rgb;
                const uint32_t packed=(size.width-1)|((size.height-1)<<13)|((unsigned(draw.fog.blend)+1)<<26);
                memcpy(t+14,&packed,sizeof(packed));
                d.CmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,128,matrices);
                transform=&draw;
            }
            const bool fixedIndices=draw.mesh&&!draw.mesh->indices.empty();
            const auto indexBuffer=draw.terrainIndices?terrain.id:fixedIndices?retained.id:indices.id;
            if(draw.indexCount&&indexBuffer!=boundIndex){
                d.CmdBindIndexBuffer(cmd,indexBuffer,0,draw.terrainIndices?VK_INDEX_TYPE_UINT16:VK_INDEX_TYPE_UINT32);
                boundIndex=indexBuffer;
            }
            if(draw.mesh){
                if(!meshBound){
                    const VkBuffer buffers[]={retained.id,vertex.id};
                    d.CmdBindVertexBuffers2(cmd,0,2,buffers,zeroOffsets,nullptr,single);
                    meshBound=extraBound=true;
                }
                const auto& r=ranges.at(draw.mesh.get());
                const auto start=draw.terrainIndices?visibility.at(draw.terrainIndices.get()).first:
                                 fixedIndices?r.firstIndex:draw.firstIndex;
                const uint32_t instances=run.count?std::min(run.count,batches-i):1;
                if(draw.coverInstance){
                    coverSubmitted+=instances;
                    ++coverCalls;
                }else if(run.count){
                    rigidSubmitted+=instances;
                    ++rigidCalls;
                }
                d.CmdDrawIndexed(cmd,draw.indexCount,instances,start,int32_t(r.first),run.count?run.first:i);
                i+=instances-1;
                continue;
            }
            meshBound=false;
            uint32_t first=draw.first;
            if(draw.layers&Draw::LayerMode){
                // Both streams are rebased together. Indices remain local.
                const VkBuffer buffers[]={vertex.id,layerVertices.id};
                const VkDeviceSize offsets[]={sizeof(Vertex)*first,sizeof(LayerVertex)*draw.firstLayer};
                d.CmdBindVertexBuffers2(cmd,0,2,buffers,offsets,nullptr,multi);
                first=0;extraBound=true;
            }else if(extraBound){
                d.CmdBindVertexBuffers2(cmd,0,2,defaults,zeroOffsets,nullptr,single);
                extraBound=false;
            }
            if(draw.indexCount)d.CmdDrawIndexed(cmd,draw.indexCount,1,draw.firstIndex,int32_t(first),i);
            else d.CmdDraw(cmd,draw.count,1,first,i);
        }
        d.CmdEndRendering(cmd);
    }
    void draw(const Vertex* data,uint32_t count,const Draw* draws,uint32_t batches,bool cut,
              const uint32_t* ix,uint32_t nIndices,const RayScene* scene,const std::vector<LayerVertex>* layers){
        require(uploaded&&(!count||data)&&draws&&batches,"Incomplete geometry");
        bool hasMeshes=false,hasTerrain=false;
        for(uint32_t i=0;i<batches;++i){
            auto& b=draws[i];
            require(b.blend<16u,"Invalid graphics pipeline blend");
            if(b.coverInstance)
                require(b.mesh&&!b.mesh->indices.empty()&&!b.terrainIndices&&!b.layers&&
                        !b.ui&&!b.target&&b.blend==2,"Invalid terrain instance");
            if(b.terrainIndices){
                require(b.mesh&&b.mesh->indices.empty()&&!b.firstIndex&&
                    b.indexCount==b.terrainIndices->values.size(),"Invalid terrain visibility");
                require(b.terrainIndices->largest<b.count,"Terrain index outside draw");
            }
            if(b.mesh){
                require(!b.first&&b.count&&b.count==b.mesh->verts.size()&&
                    b.indexCount&&b.indexCount%3==0&&
                    !(b.layers&(Draw::LayerMode|Draw::Projector))&&!b.staticProjector,"Invalid retained draw");
                hasMeshes=true;
                if(b.terrainIndices){hasTerrain=true;continue;}
                if(!b.mesh->indices.empty()){
                    require(!b.firstIndex&&b.indexCount==b.mesh->indices.size(),"Invalid retained indices");
                    continue;
                }
            }
            if(b.target&&!b.count&&!b.indexCount&&(b.clearColor||b.clearDepth||b.clearStencil))continue;
            require(b.mesh||(b.first<=count&&b.count&&b.count<=count-b.first),"Invalid vertex range");
            if(b.layers&Draw::LayerMode)
                require(layers&&b.firstLayer<=layers->size()&&b.count<=layers->size()-b.firstLayer,"Invalid material vertex range");
            if(b.indexCount){
                require(ix&&b.first<=INT32_MAX&&b.firstIndex<=nIndices&&b.indexCount<=nIndices-b.firstIndex&&
                    b.indexCount%3==0,"Invalid index range");
                // Validate before submission, independent of the UE2 stream adapter.
                uint32_t last=0;
                for(uint32_t j=0;j<b.indexCount;++j)last=std::max(last,ix[b.firstIndex+j]);
                require(last<b.count,"Index outside draw");
            }else require(b.count%3==0,"Invalid triangle range");
        }
        require(count||hasMeshes,"Empty geometry");
        if(handle){
            auto generation=swapchainBuilds;
            if(!prepareSwapchain()){std::this_thread::sleep_for(std::chrono::milliseconds(12));return;}
            cut|=generation!=swapchainBuilds;
        }
        finishFrame();
#ifndef _WIN32
        if(!frames)showStartup(splash::Stage::Frame);
#endif
        if(d.opt.autoExposure||hdrActive){
            try{displaySetup(hdrActive);}
            catch(const std::exception& e){
                log("Display processing unavailable: %s",e.what());
                d.opt.autoExposure=d.opt.hdr=false;
                if(hdrActive){rebuild=true;return;}
            }
        }
        sampleCpu(5);
        styleOrigin=draws;
        uploadStyles(styles,sceneLayout,draws,batches);
        coverSubmitted=coverCalls=rigidSubmitted=rigidCalls=0;
        if(hasTerrain)prepareTerrain(draws,batches);
        if(hasMeshes)prepareMeshes(draws,batches);
        if(count)vertex.write(d,data,size_t(count)*sizeof(Vertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        else vertex.ensure(d,sizeof(Vertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        if(layers&&!layers->empty())
            layerVertices.write(d,layers->data(),layers->size()*sizeof(LayerVertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        if(nIndices){
            require(ix!=nullptr,"Missing indices");
            indices.write(d,ix,size_t(nIndices)*sizeof(uint32_t),VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        }
        begin();
        d.times.begin(d,cmd,profiling||d.opt.frameGraph);
        sampleCpu(0);
        uploadPending(draws,batches);
        d.stamp(cmd,FrameTimes::upload);
        raySet=nullptr;
        // Preserve producer/consumer order, including ping-pong passes.
        // A shadow's blur target must sample this frame's silhouette.
        for(uint32_t i=0;i<batches;){
            const auto first=i++;
            const auto id=draws[first].target;
            if(!id)continue;
            while(i<batches&&draws[i].target==id)++i;
            auto it=images.find(id);
            if(it==images.end()||!it->second.target)continue;
            auto& t=it->second;
            record(t.surface,t.velocity,t.depth,{t.dim.width,t.dim.height,1},draws+first,i-first,id);
            transition(t.surface,render,sampled);
        }
        d.stamp(cmd,FrameTimes::targets);
        sampleCpu(1);
        auto split=batches;
        const bool heat=std::any_of(draws,draws+batches,[](const Draw& b){
            return (b.surface&Draw::HotSurface)&&!b.ui&&!b.target;
        });
        const bool mirrors=d.opt.reflections&&d.rtAlign&&!d.mirrorFailed&&scene&&rt::panelInView(*scene);
        const bool illuminate=d.opt.enabled()||mirrors||heat||(scene&&scene->pickupLights());
        if(useSR||illuminate||d.opt.autoExposure||d.opt.hdr){
            // A settings screen can draw a Canvas panel, a 3D player or
            // weapon preview in a sub-viewport, then a drop-down on top.
            // Keep the entire sequence together at display resolution.
            // A subsequent full-screen world view still starts a scene.
            bool canvasStarted=false;
            split=0;
            for(uint32_t i=0;i<batches;++i){
                const auto& b=draws[i];
                if(b.target)continue;
                if(b.ui){
                    const auto* m=b.current.column;
                    if(m[3]==0&&m[7]==0&&m[11]==0&&
                       (b.blend==0||b.blend==2||b.blend==3||b.blend==8))canvasStarted=true;
                    continue;
                }
                const bool preview=b.x>0||b.y>0||(b.w>0&&unsigned(b.w)<d.width)||(b.h>0&&unsigned(b.h)<d.height);
                if(canvasStarted&&preview)continue;
                split=i+1;
                canvasStarted=false;
            }
        }
        if(!split){
            // Pure menus need neither temporal reconstruction nor synthetic
            // frames. Discard history before returning to the 3D camera.
            sr.history=fg.history=false;
            resetMeter=true;
            auto& out=useSR?sr.output:color;
            record(out,useSR?hudMotion:motion,useSR?hudDepth:z,
                   {d.width,d.height,1},draws,batches,0,BatchPass::menu);
            transition(out,render,transfer);
            d.stamp(cmd,FrameTimes::hud);
            sampleCpu(2);sampleCpu(3);sampleCpu(4);
            if(swap)present(out,true);else submit();
            ++frames;frameValid=true;
            if(!lastPresented.empty())std::vector<uint32_t>().swap(lastPresented);
            return;
        }
#ifdef _WIN32
        if(useSR)sr.begin();
#endif
        const bool env=d.opt.reflections&&d.rtAlign&&!d.mirrorFailed&&scene&&rayFrag&&
            std::any_of(draws,draws+batches,[](const Draw& b){return b.environment;});
        Pass p{{color.img,rgba,size,color.view},{z.img,depthFormat,size,z.view},render,depthRender,size.width,size.height,scene,sr.x,sr.y,mirrors||env,
               d.motionStorage&&useSR?&motion:nullptr,heat,cut,frames};
        Effect* fx=(illuminate||env)?prepareEffect(d,cmd,p):nullptr;
        if(fx)d.stamp(cmd,FrameTimes::acceleration);
        sampleCpu(2);
        if(fx&&fx->scene&&scene&&(scene->worldToClip.column[3]!=0||scene->worldToClip.column[7]!=0||scene->worldToClip.column[11]!=0)&&rayFrag)raySet=fx->set;
        // Keep thin impact marks out of both temporal filters. Draw them
        // before the weapon and HUD on every displayed image. They never
        // write depth, motion or stencil, so one overlay pass suffices.
        displayDraws.clear();
        if(useSR)std::copy_if(draws,draws+split,std::back_inserter(displayDraws),
                                 [this](const Draw& b){return isImpact(b);});
        const auto impacts=uint32_t(displayDraws.size());
        // Other projectors still need to cover ray-traced mirror surfaces.
        const bool decals=mirrors&&std::any_of(draws,draws+split,[&](const Draw& b){
            return !b.target&&!(impacts&&isImpact(b))&&
                ((b.layers&Draw::Projector)||b.blend==4||b.blend==6||b.blend==9);
        });
        record(color,motion,z,size,draws,split,0,decals?BatchPass::mirrorBase:BatchPass::world,impacts);
        d.stamp(cmd,FrameTimes::world);
        sampleCpu(3);
        if(illuminate){
            if(fx&&applyEffect(d,cmd,p,*fx))++lit;
            d.stamp(cmd,FrameTimes::lighting);
            if(decals)record(color,motion,z,size,draws,split,0,BatchPass::mirrorOverlay,impacts);
            if(decals)d.stamp(cmd,FrameTimes::decals);
        }
#ifdef _WIN32
        if(useSR){
            transition(color,render,sampled);transition(z,depthRender,sampled,depthStencil);
            transition(motion,render,sampled);transition(sr.output,discard,storage);
            require(sr.evaluate(d,cmd,color,z,motion,cut,scene),"Temporal reconstruction failed");
            d.stamp(cmd,FrameTimes::dlss);
        }
#endif
        auto& finalColor=useSR?sr.output:color;
        auto finalLayout=useSR?storage:render;
        const Draw* overlays=draws+split;
        if(impacts){
            displayDraws.insert(displayDraws.end(),draws+split,draws+batches);
            overlays=displayDraws.data();
            uploadStyles(overlayStyles,overlayLayout,overlays,uint32_t(displayDraws.size()),impacts);
            if(!reportedImpacts){
                log("Native impact decals: %ux%u receiver depth, %ux%u colour",size.width,size.height,d.width,d.height);
                reportedImpacts=true;
            }
        }
        if(impactTrace.enabled){
            impactTrace.samples.clear();
            unsigned submitted=0,vertices=0;
            for(unsigned i=0;i<batches;++i)if(draws[i].staticProjector&&!draws[i].target){
                ++submitted;vertices+=draws[i].count;
            }
            log("Impact frame %u submitted %u vertices %u native %u",frames,submitted,vertices,impacts);
        }
        prepareGraph();
        if(d.opt.autoExposure)meter(finalColor,finalLayout,cut);
        auto composite=[&](Surface& output,VkImageLayout from,float phase){
            if(d.opt.autoExposure||hdrActive)grade(output,from);
            const size_t sample=impactTrace.samples.size();
            if(impactTrace.enabled){
                for(unsigned i=0;i<impacts;++i)impactTrace.locate(overlays[i],data,ix,phase,d);
                if(sample!=impactTrace.samples.size()){
                    transition(output,from,transfer);
                    impactTrace.copy(d,cmd,output,sample,false);
                    from=transfer;
                }
            }
            if(impacts||split<batches){
                transition(output,from,render);
                record(output,useSR?hudMotion:motion,useSR?hudDepth:z,{d.width,d.height,1},
                       overlays,impacts+batches-split,0,BatchPass::hud,impacts,phase);
                from=render;
            }
            transition(output,from,transfer);
            if(d.opt.frameGraph)drawGraph(output);
            d.stamp(cmd,FrameTimes::hud);
            if(sample!=impactTrace.samples.size())impactTrace.copy(d,cmd,output,sample,true);
        };
#ifdef _WIN32
        if(d.opt.generation&&(fg.feature||sr.other.generation)){
            if(!scene||scene->projection.column[11]==0){
                fg.history=false;
            }else{
                transition(finalColor,finalLayout,sampled);
                finalLayout=sampled;
                const bool reset=sr.resetFrame||!fg.history;
                for(unsigned i=1;i<d.opt.generation;++i){
                    transition(fg.output,discard,storage);
                    if(!fg.evaluate(d,cmd,sr,*scene,z,motion,i,reset)){
                        // Keep the real resolved frame and report the disabled mode.
                        log("Frame Generation disabled after evaluation failure");
                        d.opt.generation=0;fg.history=false;
                        break;
                    }
                    d.stamp(cmd,FrameTimes::interpolation);
                    if(reset)continue;
                    composite(fg.output,storage,float(i)/d.opt.generation);
                    if(swap)present(fg.output);else submit({}, {}, true);
                    ++fg.generated;
                    beginPart();
                    d.stamp(cmd,FrameTimes::start);
                    if(rebuild||lost){fg.history=false;break;}
                }
            }
        }
#endif
        composite(finalColor,finalLayout,1.f);
        if(!impactTrace.samples.empty()){
            transition(z,sampled,transfer,depthStencil);
            impactTrace.depth(d,cmd,z,size,sr.x,sr.y);
            transition(z,transfer,sampled,depthStencil);
        }
        sampleCpu(4);
        if(swap&&!lost&&!rebuild)present(finalColor);
        else submit();
        if(!impactTrace.samples.empty()){
            finishFrame();
            impactTrace.report(d,frames);
        }
        if(profiling&&coverSubmitted&&frames%24==23)
            log("Cover frame %u: %u instances in %u indexed draws",frames+1,coverSubmitted,coverCalls);
        if(profiling&&rigidSubmitted&&frames%24==23)
            log("Rigid frame %u: %u instances in %u indexed draws",frames+1,rigidSubmitted,rigidCalls);
        ++frames;frameValid=true;
        if(!lastPresented.empty())std::vector<uint32_t>().swap(lastPresented);
    }
    // Record the swapchain waits separately. An inactive Windows desktop
    // can throttle FIFO presentation independently of shader execution.
    using Tick=std::chrono::steady_clock;
    Tick::time_point cpuStamp{};
    Tick::duration cpuPhase[5]{};
    unsigned cpuFrames{};
    void sampleCpu(unsigned i){
        if(!profiling)return;
        const auto now=Tick::now();
        if(i<5)cpuPhase[i]+=now-cpuStamp;
        cpuStamp=now;
        if(i==4&&++cpuFrames==24){
            auto ms=[&](unsigned j){return std::chrono::duration<double,std::milli>(cpuPhase[j]).count()/24.;};
            log("Render CPU (24 frames) ms streams %.3f targets %.3f scene %.3f raster %.3f post %.3f",
                ms(0),ms(1),ms(2),ms(3),ms(4));
            cpuFrames=0;
            std::fill_n(cpuPhase,5,Tick::duration{});
        }
    }
    const bool profiling=std::getenv("UTVK_PROFILE")!=nullptr;
    Tick::duration acquireTime{},presentTime{},fenceTime{};
    void present(Surface& source,bool menuOnly=false){
        if(hdrActive)encodeHdr(source,menuOnly);
        uint32_t index{};
        auto start=profiling?Tick::now():Tick::time_point{};
        // A failed acquire must still submit recorded texture uploads and
        // lighting transitions. They cannot silently disappear on the next reset.
        const auto available=acquired[pendingSubmissions];
        auto result=d.AcquireNextImageKHR(d.id,swap,100'000'000ull,available,VK_NULL_HANDLE,&index);
        if(profiling){
            const auto elapsed=Tick::now()-start;
            acquireTime+=elapsed;
            if(elapsed>=std::chrono::milliseconds(4))log("Slow acquire %u: %.2f ms",presents+1,std::chrono::duration<double,std::milli>(elapsed).count());
        }
        if(result!=VK_SUCCESS&&result!=VK_SUBOPTIMAL_KHR){
            submit();
            if(result==VK_TIMEOUT||result==VK_NOT_READY)return;
            invalidateSwapchain(result);
            return;
        }
        rebuild=result==VK_SUBOPTIMAL_KHR;
        Surface back{};back.img=backbuffers.at(index);
        transition(back,discard,upload);
        VkImageBlit copy{};
        copy.srcSubresource=copy.dstSubresource={colorAspect,0,0,1};
        copy.srcOffsets[1]={int(d.width),int(d.height),1};
        copy.dstOffsets[1]={int(imageExtent.width),int(imageExtent.height),1};
        d.CmdBlitImage(cmd,hdrActive?extended.img:source.img,transfer,back.img,upload,1,&copy,VK_FILTER_NEAREST);
        transition(back,upload,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        d.stamp(cmd,FrameTimes::presentation);
        submit(available,ready.at(index));
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount=1;info.pWaitSemaphores=&ready[index];
        info.swapchainCount=1;info.pSwapchains=&swap;info.pImageIndices=&index;
        if(profiling)start=Tick::now();
        result=d.QueuePresentKHR(queue,&info);
        if(profiling){
            const auto elapsed=Tick::now()-start;
            presentTime+=elapsed;
            if(elapsed>=std::chrono::milliseconds(4))log("Slow present %u: %.2f ms",presents+1,std::chrono::duration<double,std::milli>(elapsed).count());
            if(presents%24==23){
                auto avg=[](Tick::duration t){return std::chrono::duration<double,std::milli>(t).count()/24.;};
                log("Presentation %u: fence %.2f acquire %.2f present %.2f ms",presents+1,avg(fenceTime),avg(acquireTime),avg(presentTime));
                acquireTime=presentTime=fenceTime=Tick::duration{};
            }
        }
        if(result==VK_SUCCESS||result==VK_SUBOPTIMAL_KHR){
            ++presents;rebuild|=result==VK_SUBOPTIMAL_KHR;
        }else invalidateSwapchain(result);
    }
    void invalidateSwapchain(VkResult failure){
        rebuild=true;
        lost=failure==VK_ERROR_SURFACE_LOST_KHR;
        if(!lost&&failure!=VK_ERROR_OUT_OF_DATE_KHR)VK_CHECK(failure);
        log("Vulkan surface changed (%d), rebuilding before the next frame",int(failure));
    }
    void read(uint32_t* output,size_t pixels,bool generated=false){
        if(generated)require(frameValid&&fg.generated&&fg.output.img,"No generated frame");
        auto expected=size_t(d.width)*d.height;
        if(!frameValid&&lastPresented.size()==expected&&output&&pixels>=expected){
            std::copy(lastPresented.begin(),lastPresented.end(),output);
            return;
        }
        require(frameValid&&output&&pixels>=expected,"Invalid readback");
        finishFrame();
        staging.ensure(d,expected*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        begin();
        VkBufferImageCopy copy{};copy.imageSubresource={colorAspect,0,0,1};copy.imageExtent={d.width,d.height,1};
        d.CmdCopyImageToBuffer(cmd,generated?fg.output.img:useSR?sr.output.img:color.img,transfer,staging.id,1,&copy);
        submit();
        memcpy(output,staging.mapped,expected*4);
    }
};
Renderer::Renderer():impl(std::make_unique<Impl>()){
#ifdef _WIN32
    auto* p=impl.get();
    p->preparing=std::async(std::launch::async,[p]{p->prepare(nullptr,true);});
}
static HWND presentationWindow(void* hwnd){
    // Image regression runs can use the probe's offscreen path on a
    // private test desktop. Keep real windows and presentation tests intact.
    if(hwnd&&std::getenv("UTVK_TEST_OFFSCREEN")){
        wchar_t name[128]{};
        DWORD bytes{};
        if(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,name,sizeof(name),&bytes)&&
           (std::wcsncmp(name,L"HammTest_",9)==0||std::wcsncmp(name,L"PaydorTest_",11)==0)){
            log("Offscreen capture on isolated test desktop");
            hwnd=nullptr;
        }
    }
    return static_cast<HWND>(hwnd);
}
void Renderer::attach(Extent output,void* hwnd,const char* profile){
    require(hwnd&&impl->preparing.valid(),"Expected prepared Win32 device");
    impl->preparing.get();
    auto window=presentationWindow(hwnd);
    if(window&&!impl->attachWindow(window)){
        // A hybrid system may need a different GPU for this actual surface.
        impl=std::make_unique<Impl>();
        impl->prepare(window,false);
    }
#else
}
static SDL_Window* presentationWindow(void* window){return static_cast<SDL_Window*>(window);}
void Renderer::attach(Extent output,void* hwnd,const char* profile){
    require(hwnd&&!impl->d.instance,"Expected a new SDL window");
    // SDL owns the loader and must create the surface on the video thread.
    impl->prepare(presentationWindow(hwnd),false);
#endif
    impl->loadLook();
    impl->setupOutput(output,profile);
}
Renderer::Renderer(Extent output,Options settings,void* hwnd):impl(std::make_unique<Impl>()){
    impl->d.opt=settings;
    impl->prepare(presentationWindow(hwnd),false);
    impl->setupOutput(output,nullptr);
}
Renderer::~Renderer()=default;
void Renderer::atlas(Extent size,const uint32_t* pixels){impl->load(size,pixels);}
void Renderer::texture(uint64_t id,Extent e,const uint32_t* p,bool u,bool v){
    require(p&&valid(e),"Invalid texture");
    texture(id,e,std::vector<uint32_t>(p,p+size_t(e.width)*e.height),u,v);
}
bool Renderer::supportsBC() const{return impl->d.compressed;}
void Renderer::texture(uint64_t id,Extent e,std::vector<uint32_t> p,bool u,bool v,BlockFormat fmt){
    impl->newTexture(id,e,std::move(p),u,v,fmt);
}
void Renderer::target(uint64_t id,Extent e){impl->newTarget(id,e);}
void Renderer::forget(uint64_t id){
    auto it=impl->images.find(id);
    if(it!=impl->images.end()){impl->forgetTexture(it->second);impl->images.erase(it);}
}
void Renderer::frame(const Vertex* v,uint32_t count,const Draw* d,uint32_t batches,bool cut,
                     const uint32_t* ix,uint32_t nIndices,const RayScene* scene,const std::vector<LayerVertex>* layers){
    impl->draw(v,count,d,batches,cut,ix,nIndices,scene,layers);
}
Stats Renderer::stats()const{
    const auto& i=*impl;
    return {{i.size.width,i.size.height},{i.d.width,i.d.height},i.frames,i.sr.completed,i.lit,i.d.opt.rt(),
            i.presents,i.swapchainBuilds,i.d.opt.generation,i.fg.generated,
            i.d.rtAlign&&!i.d.mirrorFailed,i.d.queryFrames,i.settings().reflections,i.d.opt.rtgi};
}
std::string Renderer::control(std::u16string_view command){
    if(command==u"VULKANMENU IMPACT"&&std::getenv("UTVK_IMPACT_TRACE")){
        impl->impactTrace.enabled=true;
        return std::to_string(impl->frames);
    }
    return impl->control(command);
}
void Renderer::readback(uint32_t* pixels,uint32_t count){impl->read(pixels,count);}
void Renderer::readGenerated(uint32_t* pixels,uint32_t count){impl->read(pixels,count,true);}
}
