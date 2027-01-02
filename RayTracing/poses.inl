// SPDX-License-Identifier: MPL-2.0
// Included in namespace rt. Match the expanded mirror triangles, not raster
// draw order: a body rendered solely via DrawActor has no raster history.
class ReflectionPoses {
    struct Point {float x,y,z,u,v;};
    struct Part {
        RayScene::Pose source;
        uint32_t first;
        int partner=-1;
    };
    struct Frame {
        std::vector<Point> points;
        std::vector<Part> parts;
        void clear(){ points.clear(); parts.clear(); }
    } now,before;
    static constexpr unsigned limit=384*1024;
    static void link(int& part,int candidate) {part=part==-1?candidate:-2;}
    static bool close(const Point& a,const Point& b,float range){
        if(a.u!=b.u||a.v!=b.v)return false;
        const float dx=a.x-b.x,dy=a.y-b.y,dz=a.z-b.z;
        return dx*dx+dy*dy+dz*dz<range*range;
    }
    static uint32_t pack(const Point& a,const Point& b){
        // Three signed 10-bit components. At most 1/16 UU rounding. A pose
        // with a larger movement is rejected in its entirety before writing.
        // The range check keeps the biased value positive. Round by
        // truncation and invert the sign bit to undo the +512 bias.
        auto axis=[](float d){return uint32_t(d*8.f+512.5f)^512u;};
        return axis(b.x-a.x)|(axis(b.y-a.y)<<10)|(axis(b.z-a.z)<<20);
    }
public:
    void clear(){now.clear();before.clear();}
    bool write(const RayScene& scene,char* uv){
        now.clear();
        // Missing sections could turn an ambiguous correspondence into
        // an apparently good one. Treat an over-budget frame as a cut.
        if(scene.poses.size()>=512){clear();return false;}
        for(auto s:scene.poses){
            const auto start=size_t(s.first);
            if(!s.count||s.first%3||s.count%3||start+s.count>scene.liveUV.size()||
               start+s.count>scene.transient.size()||now.points.size()+s.count>limit){
                clear();return false;
            }
            now.parts.push_back({s,uint32_t(now.points.size())});
            for(size_t i=start;i<start+s.count;++i){
                auto& v=scene.transient[i];
                auto& t=scene.liveUV[i];
                now.points.push_back({v.x,v.y,v.z,t.u,t.v});
            }
        }
        for(auto& b:before.parts)b.partner=-1;
        for(auto& a:now.parts){
            const auto& s=a.source;
            const auto* p=now.points.data()+a.first;
            for(auto& b:before.parts){
                if(s.actor!=b.source.actor||s.texture!=b.source.texture||s.count!=b.source.count)continue;
                const auto* q=before.points.data()+b.first;
                const float range=s.actor?63.f:24.f;
                if(!close(p[0],q[0],range)||!close(p[s.count/2],q[s.count/2],range)||
                   !close(p[s.count-1],q[s.count-1],range))continue;
                link(a.partner,int(&b-before.parts.data()));
                link(b.partner,int(&a-now.parts.data()));
            }
        }
        bool paired=false;
        for(auto& a:now.parts)if(a.partner>=0){
            auto& b=before.parts[a.partner];
            if(b.partner<0)continue;
            const auto* p=now.points.data()+a.first;
            const auto* q=before.points.data()+b.first;
            uint32_t i=0;
            for(;i<a.source.count;++i)if(!close(p[i],q[i],63.f))break;
            if(i!=a.source.count)continue;
            // Each live opaque triangle reads material fields only at its
            // first corner. Preserve all UVs and the immutable CPU copy.
            for(i=0;i<a.source.count;i+=3){
                const uint32_t motion[4]={pack(p[i],q[i]),pack(p[i+1],q[i+1]),
                                          pack(p[i+2],q[i+2]),0x4d565254u};
                auto* first=uv+sizeof(RayUV)*(a.source.first+i);
                memcpy(first+sizeof(RayUV)+offsetof(RayUV,offset),motion,8);
                memcpy(first+2*sizeof(RayUV)+offsetof(RayUV,offset),motion+2,8);
            }
            paired=true;
        }
        std::swap(now,before);
        return paired;
    }
};
