// Optional readback for the isolated rifle test. Sample the colour under
// each submitted UV centre on both sides of the real/FG overlay. No PNG,
// simulation pause, retained geometry or extra draw during the burst.
struct ImpactTrace {
    static constexpr unsigned side=24,pixels=side*side,words=pixels*2+1,limit=32*maxPresents;
    struct Sample { float x,y,z,phase; int px,py; unsigned alpha; float depth; };
    std::vector<Sample> samples;
    Buffer buffer;
    bool enabled=false;
    void locate(const Draw& b,const Vertex* vertices,const uint32_t* indices,float phase,Device& d){
        const auto count=b.indexCount?b.indexCount:b.count;
        // A UE2 batch can contain several clipped, independently faded
        // projectors. Locate UV=(.5,.5) in the homogeneous triangle stream.
        for(unsigned j=0;j+2<count&&samples.size()<limit;j+=3){
            const Vertex* v[3];
            float u[3],w[3];
            for(unsigned k=0;k<3;++k){
                v[k]=vertices+b.first+(b.indexCount?indices[b.firstIndex+j+k]:j+k);
                u[k]=v[k]->u-.5f*v[k]->lightScale;
                w[k]=v[k]->v-.5f*v[k]->lightScale;
            }
            float a=u[1]*w[2]-u[2]*w[1],c=u[2]*w[0]-u[0]*w[2],e=u[0]*w[1]-u[1]*w[0];
            const float area=a+c+e;
            if(std::abs(area)<1.e-10f)continue;
            a/=area;c/=area;e/=area;
            if(std::min({a,c,e})<-.00001f)continue;
            Sample s{a*v[0]->x+c*v[1]->x+e*v[2]->x,a*v[0]->y+c*v[1]->y+e*v[2]->y,
                a*v[0]->z+c*v[1]->z+e*v[2]->z,phase,0,0,v[0]->color>>24};
            auto apply=[&](int i,const float* m){return s.x*m[i]+s.y*m[i+4]+s.z*m[i+8]+m[i+12];};
            auto project=[&](int i){
                return apply(i,b.current.column)*phase+apply(i,b.previous.column)*(1.f-phase);
            };
            const auto q=project(3);
            if(!(q>0))continue;
            const float x=b.x+(1+project(0)/q)*.5f*(b.w>0?float(b.w):float(d.width));
            const float y=b.y+(1+project(1)/q)*.5f*(b.h>0?float(b.h):float(d.height));
            if(!(x>=side/2&&x<d.width-side/2.f&&y>=side/2&&y<d.height-side/2.f))continue;
            s.px=int(x);s.py=int(y);s.depth=project(2)/q;
            // Adjacent triangles may both contain the centre. The park
            // terrain and the floor beneath it can also map to the same
            // pixel, but the hit matcher needs their separate positions.
            if(std::none_of(samples.begin(),samples.end(),[&](const Sample& p){
                const float dx=s.x-p.x,dy=s.y-p.y,dz=s.z-p.z;
                return s.phase==p.phase&&dx*dx+dy*dy+dz*dz<=.1f*.1f;
            }))samples.push_back(s);
        }
    }
    void copy(Device& d,VkCommandBuffer cmd,Surface& out,size_t first,bool after){
        buffer.ensure(d,limit*words*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        for(size_t i=first;i<samples.size();++i){
            const auto& s=samples[i];
            VkBufferImageCopy region{};
            region.imageSubresource={colorAspect,0,0,1};
            region.imageExtent={side,side,1};
            region.imageOffset={s.px-int(side/2),s.py-int(side/2),0};
            region.bufferOffset=(words*i+unsigned(after)*pixels)*4;
            d.CmdCopyImageToBuffer(cmd,out.img,transfer,buffer.id,1,&region);
        }
    }
    // Both phases test against the current real depth. Measure it once at
    // the real centre so the test can identify a nearer temporary blocker.
    void depth(Device& d,VkCommandBuffer cmd,Surface& z,VkExtent3D area,float jx,float jy){
        for(size_t i=0;i<samples.size();++i){
            const auto& s=samples[i];
            if(s.phase!=1.f)continue;
            VkBufferImageCopy r{};
            r.imageSubresource={zAspect,0,0,1};
            r.imageExtent={1,1,1};
            r.imageOffset={int((s.px+.5f)*area.width/d.width+jx),int((s.py+.5f)*area.height/d.height+jy),0};
            r.bufferOffset=(words*i+pixels*2)*4;
            d.CmdCopyImageToBuffer(cmd,z.img,transfer,buffer.id,1,&r);
        }
    }
    void report(Device& d,unsigned frame){
        auto* p=static_cast<const uint32_t*>(buffer.mapped);
        for(const auto& s:samples){
            unsigned dark=0,changed=0,brightness=0,dimmed=0,totalDrop=0,peakDrop=0;
            auto sum=[](uint32_t x){return (x&255)+((x>>8)&255)+((x>>16)&255);};
            for(unsigned i=0;i<pixels;++i){
                const auto before=sum(p[i]),after=sum(p[i+pixels]);
                brightness+=before;
                if(after+12<before)++changed;
                if(before>45&&after*4<before*3)++dark;
                // A new decal at 9% opacity over RGB(47,47,47) can
                // change all channels by four without exceeding 12.
                if(after<before){
                    const unsigned drop=before-after;
                    totalDrop+=drop;
                    peakDrop=std::max(peakDrop,drop);
                    if((p[i]&255)>(p[i+pixels]&255)&&
                       ((p[i]>>8)&255)>((p[i+pixels]>>8)&255)&&
                       ((p[i]>>16)&255)>((p[i+pixels]>>16)&255))++dimmed;
                }
            }
            float z=0;
            if(s.phase==1.f)memcpy(&z,p+pixels*2,4);
            log("Impact sample %u %.2f %.2f,%.2f,%.2f %d,%d %u %u %u %u %.8f %.8f %u %u %u",frame,s.phase,
                s.x,s.y,s.z,s.px,s.py,s.alpha,dark,changed,brightness/(3*pixels),s.depth,z,
                dimmed,totalDrop,peakDrop);
            p+=words;
        }
        samples.clear();
    }
} impactTrace;
