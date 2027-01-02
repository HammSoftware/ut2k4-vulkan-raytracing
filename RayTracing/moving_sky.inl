// SPDX-License-Identifier: MPL-2.0
// Included inside utvk::level. The worker sees only owned mesh and pixel
// data. No UE object, file mapping or Vulkan handle crosses the thread.
class MovingSky final:public RayMaterials::SkySource {
    using Point=meshes::Point;
    using Clock=std::chrono::steady_clock;
    struct Pose {
        Point p;
        float pitch,yaw,roll;
        bool active=true;
        bool same(const Pose& b)const{
            return active==b.active&&p.x==b.p.x&&p.y==b.p.y&&p.z==b.p.z&&
                   pitch==b.pitch&&yaw==b.yaw&&roll==b.roll;
        }
    };
    struct Object {
        std::wstring name;
        std::vector<RayVertex> vertices;
        std::vector<RayUV> uv;
    };
    struct Data {
        SkyProbe backdrop;
        std::vector<Object> objects;
        std::vector<uint32_t> atlas;
        size_t used=0;
        Data()=default;
        std::vector<uint32_t> render(const std::vector<Pose>& poses)const{
            SkyProbe sky=backdrop;
            sky.resetBudget();
            std::vector<RayVertex> verts;
            for(size_t i=0;i<objects.size();++i){
                const auto& a=poses[i];
                if(!a.active)continue;
                const auto& obj=objects[i];
                const float sp=std::sin(a.pitch),cp=std::cos(a.pitch),sy=std::sin(a.yaw),
                            cy=std::cos(a.yaw),sr=std::sin(a.roll),cr=std::cos(a.roll);
                const Point x{cp*cy,cp*sy,sp},y{sr*sp*cy-cr*sy,sr*sp*sy+cr*cy,-sr*cp},
                            z{-cr*sp*cy-sr*sy,cy*sr-cr*sp*sy,cr*cp};
                verts.clear();verts.reserve(obj.vertices.size());
                for(const auto& v:obj.vertices)
                    verts.push_back({a.p.x+x.x*v.x+y.x*v.y+z.x*v.z,
                                     a.p.y+x.y*v.x+y.y*v.y+z.y*v.z,
                                     a.p.z+x.z*v.x+y.z*v.y+z.z*v.z,v.color});
                sky.capture(verts,obj.uv,atlas);
            }
            RayMaterials result;
            sky.finish(result);
            return std::move(result.sky);
        }
    };
    std::shared_ptr<Data> data;
    std::vector<Pose> poses,submitted;
    std::vector<uint8_t> tracked;
    std::future<std::vector<uint32_t>> job;
    Clock::time_point next{};
    unsigned ticks=3;
    bool collecting=false,failed=false;
public:
    MovingSky():data(std::make_shared<Data>()){}
    void setBackdrop(SkyProbe base){data->backdrop=std::move(base);}
    void add(const std::string& name,const meshes::Placement& p,std::vector<RayVertex> vertices,
             std::vector<RayUV> uv){
        if(name.empty()||name.size()>63||data->objects.size()>=128||
           vertices.empty()||data->used+vertices.size()>262144||
           std::none_of(uv.begin(),uv.end(),[](auto& t){return t.shape!=0;}))return;
        data->used+=vertices.size();
        data->objects.push_back({{name.begin(),name.end()},std::move(vertices),std::move(uv)});
        poses.push_back({p.location,p.pitch,p.yaw,p.roll});
    }
    bool init(MaterialColors& colors,RayMaterials& m){
        if(poses.empty()){data->backdrop.finish(m);return false;}
        RayMaterials tiles;
        colors.finish(tiles);
        data->atlas=std::move(tiles.texels);
        tracked.resize(poses.size());
        submitted=poses;
        m.sky=data->render(poses);
        auto eye=data->backdrop.origin();
        m.skyEye[0]=eye.x;m.skyEye[1]=eye.y;m.skyEye[2]=eye.z;
        m.skyValid=true;
        return true;
    }
    bool start(RayMaterials& m)override{
        collecting=false;
        if(failed)return false;
        if(job.valid()){
            if(job.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return false;
            try{
                auto frame=job.get();
                if(frame!=m.sky){m.sky.swap(frame);++m.skyRevision;}
            }catch(...){failed=true;return false;}
        }
        auto now=Clock::now();
        if(++ticks<3||now<next)return false;
        // Limit pose traffic and work independently of the game's frame rate.
        next=now+std::chrono::milliseconds(50);
        ticks=0;
        for(size_t i=0;i<poses.size();++i)if(tracked[i])poses[i].active=false;
        return collecting=true;
    }
    void pose(const wchar_t* name,float x,float y,float z,int pitch,int yaw,int roll)override{
        if(!collecting)return;
        for(size_t i=0;i<poses.size();++i){
            if(_wcsicmp(name,data->objects[i].name.c_str()))continue;
            constexpr float unit=6.28318530718f/65536.f;
            poses[i]={{x,y,z},unit*(pitch&65535),unit*(yaw&65535),unit*(roll&65535)};
            tracked[i]=1;
            return;
        }
    }
    void commit()override{
        if(!collecting)return;
        collecting=false;
        if(std::equal(poses.begin(),poses.end(),submitted.begin(),[](auto& a,auto& b){return a.same(b);}))return;
        try{
            submitted=poses;
            job=std::async(std::launch::async,[scene=data,snapshot=submitted]{return scene->render(snapshot);});
        }catch(...){failed=true;}
    }
};
