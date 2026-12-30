// SPDX-License-Identifier: MPL-2.0
// The blind recess next to the Minigun in Alpha-2 is 4.88 UU deep.
// One immutable mesh supplies both the raster draw and the ray scene.
// No actor, collision or level package is created or modified.
static const std::shared_ptr<const utvk::RasterMesh>& paydorDoor(){
    static const std::shared_ptr<const utvk::RasterMesh> mesh=[]{
        std::vector<utvk::Vertex> verts;
        std::vector<uint32_t> indices;
        // Coordinates in the doorway: right, up, depth towards the street.
        auto box=[&](float l,float b,float r,float t,float back,float front,uint32_t rgb){
            auto corner=[&](float x,float z,float y,float brightness){
                auto channel=[&](unsigned shift){return unsigned(std::min(255.f,brightness*((rgb>>shift)&255)));};
                auto color=0xff000000u|channel(16)|(channel(8)<<8)|(channel(0)<<16);
                verts.push_back({-97.6f+y,-1590.88f-x,140.30f+z,0,0,color,0,0,.62f});
            };
            const auto first=uint32_t(verts.size());
            for(float y:{front,back}){
                float shade=y==front?1.f:.46f;
                corner(l,b,y,.8f*shade);corner(l,t,y,shade);
                corner(r,t,y,shade);corner(r,b,y,.8f*shade);
            }
            // Front and reveals. The wall or the underlying panel closes the back.
            for(unsigned k:{0,1,2,0,2,3, 0,4,5,0,5,1, 1,5,6,1,6,2,
                            2,6,7,2,7,3, 3,7,4,3,4,0})indices.push_back(first+k);
        };
        // Shadow gap, folded steel jamb, lintel and brushed threshold.
        box(.05f,.05f,90.23f,142.69f,0,.44f,0x15191e);
        box(.1f,.1f,4.2f,138.5f,.44f,4.7f,0x51565b);
        box(86.08f,.1f,90.18f,138.5f,.44f,4.7f,0x51565b);
        box(.1f,138.5f,90.18f,142.64f,.44f,4.7f,0x64686a);
        box(4.2f,.1f,86.08f,1.5f,.44f,4.6f,0x929699);
        box(5.5f,2.4f,84.78f,137.4f,.44f,1.4f,0x596c78);
        // Recessed fields with a narrow lower lip, kick plate and vent.
        auto panel=[&](float b,float t){
            box(13,b,77.28f,t,1.4f,1.7f,0x303e48);
            box(14,b+1,76.28f,t-1.6f,1.7f,2.f,0x4c606c);
            box(13,b,77.28f,b+.65f,1.7f,2.2f,0x86949a);
        };
        panel(73,129);panel(16,54);
        box(6,3,84.28f,11,1.4f,1.8f,0x8c9193);
        box(24,25,66.28f,45,2,2.25f,0x20272c);
        for(int i=0;i<6;++i)box(24.4f,26+i*3,65.88f,27.7f+i*3,2.25f,3,0x79878c);
        // Lock, lever and hinges are on the leaf, not the surrounding masonry.
        box(75,55.5f,80,70,1.4f,2.25f,0x292f33);
        box(75.5f,56,79.5f,69.5f,2.25f,2.65f,0xa9a59a);
        box(77,58,78,60.5f,2.65f,2.9f,0x27211c);
        box(76,64,79,67,2.65f,4,0x544e42);
        box(66,64.4f,79,66.6f,4,4.8f,0xe3ceb0);
        for(float z:{18.f,62.f,116.f})box(4.35f,z,6,z+8,1.4f,3,0x969da0);
        return std::make_shared<utvk::RasterMesh>(verts.data(),verts.size(),indices.data(),indices.size());
    }();
    return mesh;
}

void appendPaydorDoor(std::vector<utvk::RayVertex>& level,size_t limit){
    const auto& mesh=*paydorDoor();
    if(level.size()+mesh.indices.size()>limit)return;
    for(auto i:mesh.indices){
        const auto& a=mesh.verts[i];
        level.push_back({a.x,a.y,a.z,a.color});
    }
}

static void drawPaydorDoor(View& v,const RenderState& s,const Mat4& vp,const Mat4* previous){
    v.doorPending=false;
    const auto& view=s.view.m;
    const float eyeX=-(view[0]*view[12]+view[1]*view[13]+view[2]*view[14]);
    if(eyeX<=-97.6f)return;
    utvk::Draw door{};
    door.current=clip(Mat4::Identity(),vp);
    // Conservative frustum test of the recess, including the near plane.
    unsigned outside=63;
    const auto& m=door.current.column;
    for(float x:{-97.6f,-92.72f})for(float y:{-1681.16f,-1590.88f})for(float z:{140.30f,283.04f}){
        auto at=[&](int i){return x*m[i]+y*m[i+4]+z*m[i+8]+m[i+12];};
        const float u=at(0),b=at(1),d=at(2),w=at(3);
        outside&=(u<-w)|((u>w)<<1)|((b<-w)<<2)|((b>w)<<3)|((d<0)<<4)|((d>w)<<5);
    }
    if(outside)return;
    door.previous=previous?clip(Mat4::Identity(),*previous):door.current;
    door.w=s.mainViewport.w;door.h=s.mainViewport.h;
    door.mesh=paydorDoor();
    door.count=uint32_t(door.mesh->verts.size());
    door.indexCount=uint32_t(door.mesh->indices.size());
    door.opaqueCoverage=door.relight=true;
    door.surface=utvk::Draw::VertexAlbedo;
    v.memory.retainedVerts+=door.count;
    v.memory.retainedIndices+=door.indexCount;
    v.draws.push_back(door);
}
