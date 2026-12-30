// SPDX-License-Identifier: MPL-2.0
// Included inside urgl. UE2 hands us baked poses without an actor ID. Track
// only consecutive, unambiguous instances, regardless of submission order.
class VertexHistory {
    struct Point { float x,y,z; };
    struct Pose {
        uint64_t texture,stream,topology;
        uint32_t first,count;
        size_t draw;
        utvk::Transform clip;
        Mat4 camera;
        Point center;
        float reach;
        // Only used while resolving the current frame. The camera points
        // into the preceding, fixed-size ViewHistory array until commit.
        const Mat4* previousCamera;
        int partner=-1;
    };
    struct Frame {
        std::vector<Point> positions;
        std::vector<Pose> poses;
        void clear(){positions.clear();poses.clear();}
    } before,now;
    bool enabled=false;
    static constexpr size_t maxPoses=256,maxVertices=196608;

    static bool compatible(const Pose& a,const Pose& b) {
        if(a.texture!=b.texture || a.stream!=b.stream || a.topology!=b.topology || a.count!=b.count)
            return false;
        const float x=a.center.x-b.center.x,y=a.center.y-b.center.y,z=a.center.z-b.center.z;
        const float limit=std::min(a.reach,b.reach);
        return x*x+y*y+z*z<limit*limit &&
               !std::memcmp(a.previousCamera->m,b.camera.m,sizeof(b.camera.m));
    }
    static void link(int& partner,int index) {
        // A second candidate invalidates the pair in BOTH directions.
        partner=partner==-1?index:-2;
    }
    static void encode(utvk::Vertex& v,Point old) {
        const float x=old.x-v.x,y=old.y-v.y,z=old.z-v.z;
        const float largest=std::max({std::abs(x),std::abs(y),std::abs(z)});
        if(largest==0)return;
        // Keep subpixel precision for small poses, allowing large old-style
        // VertMesh units. Powers of two make the common case exact.
        int scale=1;
        while(largest>31.f*scale && scale<16384)scale*=2;
        const float factor=1024.f/scale;
        v.motion[0]=int16_t(std::round(x*factor));
        v.motion[1]=int16_t(std::round(y*factor));
        v.motion[2]=int16_t(std::round(z*factor));
        v.motion[3]=int16_t(scale);
    }
public:
    void begin(bool temporal) {
        enabled=temporal;
        now.clear();
        if(!temporal)before.clear();
    }
    void commit() { std::swap(before,now); }
    void capture(const utvk::Draw& d,size_t draw,const utvk::Vertex* verts,const uint32_t* indices,
                 uint64_t stream,const Mat4& model,const Mat4& camera,const Mat4* previous) {
        if(!enabled || d.count<12 || d.count>65536 || d.indexCount>393216 ||
           !d.texture || d.ui || d.target || d.lightmap || d.blend || !d.zTest || !d.zWrite ||
           (d.layers&utvk::Draw::Projector))return;
        if(now.poses.size()>=maxPoses || now.positions.size()+d.count>maxVertices){
            // Incomplete lists could let a near-duplicate pass as unique.
            begin(false);
            return;
        }
        uint64_t hash=14695981039346656037ull;
        auto mix=[&](uint64_t x){hash=(hash^x)*1099511628211ull;};
        mix(d.indexCount);
        for(uint32_t i=0;i<d.indexCount;++i)mix(indices[i]);
        const uint32_t start=uint32_t(now.positions.size());
        Point lo{verts->x,verts->y,verts->z},hi=lo;
        for(uint32_t i=0;i<d.count;++i){
            const auto& v=verts[i];
            if(!(std::abs(v.x)<200000 && std::abs(v.y)<200000 && std::abs(v.z)<200000)){
                now.positions.resize(start);
                return;
            }
            lo={std::min(lo.x,v.x),std::min(lo.y,v.y),std::min(lo.z,v.z)};
            hi={std::max(hi.x,v.x),std::max(hi.y,v.y),std::max(hi.z,v.z)};
            now.positions.push_back({v.x,v.y,v.z});
            uint64_t uv;
            static_assert(offsetof(utvk::Vertex,v)==offsetof(utvk::Vertex,u)+4);
            std::memcpy(&uv,&v.u,sizeof(uv));
            mix(uv);
        }
        const auto& m=model.m;
        auto axis=[&](int i){
            return .5f*((lo.x+hi.x)*m[i]+(lo.y+hi.y)*m[i+4]+(lo.z+hi.z)*m[i+8])+m[12+i];
        };
        auto extent=[&](int i){
            return (hi.x-lo.x)*std::abs(m[i])+(hi.y-lo.y)*std::abs(m[i+4])+(hi.z-lo.z)*std::abs(m[i+8]);
        };
        const float size=std::max({extent(0),extent(1),extent(2)});
        now.poses.push_back({d.texture,stream,hash,start,d.count,draw,d.current,camera,
                             {axis(0),axis(1),axis(2)},std::clamp(size*.32f,3.f,24.f),previous});
    }

    size_t resolve(std::vector<utvk::Vertex>& verts,std::vector<utvk::Draw>& draws) {
        for(auto& b:before.poses)b.partner=-1;
        for(auto& a:now.poses){
            a.partner=-1;
            if(!a.previousCamera)continue;
            for(auto& b:before.poses)if(compatible(a,b)){
                link(a.partner,int(&b-before.poses.data()));
                link(b.partner,int(&a-now.poses.data()));
            }
        }
        size_t paired=0;
        for(auto& a:now.poses){
            a.previousCamera=nullptr;
            if(a.partner<0)continue;
            const auto& old=before.poses[a.partner];
            if(old.partner<0)continue;
            auto& d=draws[a.draw];
            d.previous=old.clip;
            for(uint32_t i=0;i<a.count;++i)encode(verts[d.first+i],before.positions[old.first+i]);
            ++paired;
        }
        return paired;
    }
};
