// SPDX-License-Identifier: MPL-2.0
// DLSS-G on the same Vulkan device as Super Resolution. Interpolate the
// resolved scene before re-drawing the weapon and HUD at output resolution.
namespace sr {
struct Generator {
    NVSDK_NGX_Parameter* params{};
    NVSDK_NGX_Handle* feature{};
    Providers* provider{};
    Surface output;
    unsigned generated=0;
    Transform previous{};
    bool history=false;
    void clear(Device& d){
        std::lock_guard<std::mutex> guard(apiLock);
        if(provider)provider->clearFG();
        if(feature){
            log("NGX Frame Generation: %u interpolated frames",generated);
            NVSDK_NGX_VULKAN_ReleaseFeature(feature);
        }
        if(params)NVSDK_NGX_VULKAN_DestroyParameters(params);
        if(output.view)d.DestroyImageView(d.id,output.view,nullptr);
        if(output.img)d.DestroyImage(d.id,output.img,nullptr);
        if(output.mem)d.FreeMemory(d.id,output.mem,nullptr);
        *this=Generator{};
    }
    bool setup(Device& d,VkCommandBuffer cmd,State& sr){
        if(!surface(d,output,sr.full,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
                    VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT))return false;
        std::lock_guard<std::mutex> guard(apiLock);
        if(sr.other.amd||sr.other.intel){
            provider=&sr.other;
            return d.opt.generation==2&&provider->createFG(d,sr.full,sr.low);
        }
        if(!sr.ok(NVSDK_NGX_VULKAN_GetCapabilityParameters(&params),"FG parameters")||!params)return false;
        NVSDK_NGX_DLSSG_Create_Params cp{sr.full.width,sr.full.height,VK_FORMAT_R8G8B8A8_UNORM,
                                        sr.low.width,sr.low.height,false};
        if(!sr.ok(NGX_VK_CREATE_DLSSG(cmd,1,1,&feature,params,&cp),"FG create")||!feature)return false;
        log("NGX Frame Generation: %ux at %ux%u",d.opt.generation,sr.full.width,sr.full.height);
        return true;
    }
    static void product(float (&r)[4][4],const Transform& a,const Transform& b){
        for(int i=0;i<4;i++)for(int j=0;j<4;j++){
            double sum=0;
            for(int k=0;k<4;k++)sum+=double(a.column[4*i+k])*b.column[4*k+j];
            r[i][j]=float(sum);
        }
    }
    bool evaluate(Device& d,VkCommandBuffer cmd,State& sr,const RayScene& scene,
                  Surface& depth,Surface& motion,unsigned index,bool reset){
        if(provider){
            history=provider->interpolate(cmd,sr.output,depth,motion,output,sr.full,sr.low,sr.x,sr.y,scene,reset);
            return history;
        }
        auto resource=[](Surface& a,VkFormat format,VkExtent3D size,VkImageAspectFlags mask,bool write){
            return NVSDK_NGX_Create_ImageView_Resource_VK(a.view,a.img,{mask,0,1,0,1},format,size.width,size.height,write);
        };
        auto in=resource(sr.output,VK_FORMAT_R8G8B8A8_UNORM,sr.full,VK_IMAGE_ASPECT_COLOR_BIT,false);
        auto out=resource(output,VK_FORMAT_R8G8B8A8_UNORM,sr.full,VK_IMAGE_ASPECT_COLOR_BIT,true);
        auto z=resource(depth,VK_FORMAT_D32_SFLOAT_S8_UINT,sr.low,VK_IMAGE_ASPECT_DEPTH_BIT,false);
        auto mv=resource(motion,VK_FORMAT_R16G16_SFLOAT,sr.low,VK_IMAGE_ASPECT_COLOR_BIT,false);
        NVSDK_NGX_VK_DLSSG_Eval_Params e{};
        e.pBackbuffer=&in;e.pOutputInterpFrame=&out;e.pDepth=&z;e.pMVecs=&mv;
        NVSDK_NGX_DLSSG_Opt_Eval_Params c{};
        c.multiFrameCount=d.opt.generation-1;c.multiFrameIndex=index;
        c.reset=reset;c.cameraMotionIncluded=true;
        c.mvecScale[0]=1.f/sr.low.width;c.mvecScale[1]=1.f/sr.low.height;
        c.jitterOffset[0]=sr.x;c.jitterOffset[1]=sr.y;
        c.motionVectorsInvalidValue=-65504.f;
        c.mvecsSubrectSize=c.depthSubrectSize={sr.low.width,sr.low.height};
        c.backbufferSubrectSize=c.outputInterpSubrectSize={sr.full.width,sr.full.height};
        // NGX uses row vectors and positive Y up in clip space. The engine's
        // raw matrices have that convention before the Vulkan viewport flip.
        auto now=scene.worldToClip;
        for(int i=1;i<16;i+=4)now.column[i]*=-1;
        if(reset)previous=now;
        const auto& m=scene.projection.column;
        memcpy(c.cameraViewToClip,m,sizeof(m));
        auto inv=rt::Camera(scene.projection).inverse;
        memcpy(c.clipToCameraView,inv.column,sizeof(inv.column));
        product(c.clipToPrevClip,rt::Camera(now).inverse,previous);
        product(c.prevClipToClip,rt::Camera(previous).inverse,now);
        for(int i=0;i<4;i++)c.clipToLensClip[i][i]=1;
        const auto& v=scene.view.column;
        for(int k=0;k<3;k++){
            c.cameraRight[k]=v[4*k];c.cameraUp[k]=v[4*k+1];c.cameraFwd[k]=v[4*k+2];
            c.cameraPos[k]=-v[12]*v[4*k]-v[13]*v[4*k+1]-v[14]*v[4*k+2];
        }
        c.cameraNear=std::abs(m[14]/m[10]);
        c.cameraFar=m[10]>1.f?std::abs(m[14]/(m[10]-1.f)):1000000.f;
        c.cameraFOV=2.f*std::atan(1.f/std::abs(m[5]));
        c.cameraAspectRatio=float(sr.full.width)/sr.full.height;
        std::lock_guard<std::mutex> guard(apiLock);
        if(!sr.ok(NGX_VK_EVALUATE_DLSSG(cmd,feature,params,&e,&c),"FG evaluate"))return false;
        if(index==c.multiFrameCount){previous=now;history=true;}
        return true;
    }
};
}
