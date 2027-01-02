// SPDX-License-Identifier: MPL-2.0
// Sky geometry lives outside the solid acceleration structure. Reuse the
// stationary depth layer and rasterize moving actors at their live poses.
#include <chrono>
#include <future>
namespace utvk::level {
class SkyProbe {
    using Point=meshes::Point;
    static constexpr int side=RayMaterials::skyEdge;
    static constexpr size_t pixels=6*side*side;
    Point eye;
    std::vector<float> depths;
    std::vector<uint32_t> image;
    size_t textured=0,work=0;
    static constexpr size_t maxWork=12*1024*1024;
    static Point cross(Point a,Point b){
        return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    }
    static float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static float axis(Point v,int i){return i==0?v.x:i==1?v.y:v.z;}
    // For a direction (u,v,1), the three signed subtriangle areas are
    // barycentrics divided by depth. This handles cube edges without
    // duplicating or clipping triangles and preserves perspective in UVs.
    void draw(const RayVertex* v,const RayUV* tex,const std::vector<uint32_t>& atlas){
        Point p[3];
        for(int i=0;i<3;++i)p[i]={v[i].x-eye.x,v[i].y-eye.y,v[i].z-eye.z};
        for(int i=0;i<3;++i){
            float a=axis(p[0],i),b=axis(p[1],i),c=axis(p[2],i);
            if(std::min({a,b,c})>8192.f||std::max({a,b,c})<-8192.f)return;
        }
        Point areas[]={cross(p[1],p[2]),cross(p[2],p[0]),cross(p[0],p[1])};
        float determinant=dot(areas[0],p[0]);
        if(!std::isfinite(determinant)||std::abs(determinant)<.00001f)return;
        const float inv=1.f/determinant;
        for(auto& a:areas)a={a.x*inv,a.y*inv,a.z*inv};
        uint32_t w=0,h=0,first=0;
        if(tex){
            w=tex->shape&65535u;h=tex->shape>>16;first=tex->offset&0xffffffu;
            if(w>1024||h>1024||first+size_t(w)*h>atlas.size())w=0;
        }
        if(!w||!h)return;
        for(int face=0;face<6;++face){
            int d=face/2,u=(d+1)%3,t=(d+2)%3;
            float sign=face&1?-1.f:1.f;
            bool crosses=false;
            unsigned out=31u;
            float lx=1,ly=1,hx=-1,hy=-1;
            for(auto q:p){
                float x=axis(q,u),y=axis(q,t),z=axis(q,d)*sign;
                out&=(x>z?1u:0u)|(x<-z?2u:0u)|(y>z?4u:0u)|(y<-z?8u:0u)|(z<.01f?16u:0u);
                if(z<.01f){crosses=true;continue;}
                x/=z;y/=z;
                lx=std::min(lx,x);ly=std::min(ly,y);
                hx=std::max(hx,x);hy=std::max(hy,y);
            }
            if(out)continue;
            auto cell=[](float f){return int(std::clamp(.5f*(f+1)*side,0.f,float(side-1)));};
            int x0=crosses?0:cell(lx),x1=crosses?side-1:cell(hx);
            int y0=crosses?0:cell(ly),y1=crosses?side-1:cell(hy);
            work+=size_t(x1-x0+1)*(y1-y0+1);
            if(work>maxWork)return;
            Point a[3];
            for(int i=0;i<3;++i)a[i]={axis(areas[i],u),axis(areas[i],t),axis(areas[i],d)*sign};
            for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
                Point r{(x+.5f)*2/side-1,(y+.5f)*2/side-1,1};
                float f=dot(a[0],r),g=dot(a[1],r),k=dot(a[2],r);
                float z=f+g+k;
                if(std::min({f,g,k})<-.00001f*z||!(z>1.f/8192.f&&z<10.f))continue;
                int index=side*(face*side+y)+x;
                if(z<=depths[index])continue;
                float s=(f*tex[0].u+g*tex[1].u+k*tex[2].u)/z;
                float b=(f*tex[0].v+g*tex[1].v+k*tex[2].v)/z;
                if(!std::isfinite(s)||!std::isfinite(b))continue;
                const auto col=std::min(w-1,uint32_t((s-std::floor(s))*w));
                const auto row=std::min(h-1,uint32_t((b-std::floor(b))*h));
                if(!depths[index])++textured;
                depths[index]=z;
                image[index]=atlas[first+row*w+col]|0xff000000u;
            }
        }
    }
public:
    int zone=0;
    SkyProbe()=default;
    Point origin()const{return eye;}
    void resetBudget(){work=0;}
    explicit SkyProbe(const LevelPackage& map,bool enabled){
        if(!enabled)return;
        for(size_t i=0;i<map.exports.size();++i){
            try{
                const auto& kind=map.className(int(i+1));
                if(kind!="SkyZoneInfo"&&kind!="RockingSkyZoneInfo")continue;
                // Multiple portals can refer to different skies. Without
                // knowing which portal was hit, keep the neutral fallback.
                if(zone){zone=0;return;}
                auto actor=meshes::placement(map,map.exports[i]);
                eye=actor.location;
                zone=int(i+1);
            }catch(const std::exception&){}
        }
        if(zone){depths.resize(pixels);image.resize(pixels);}
    }
    void capture(const std::vector<RayVertex>& verts,const std::vector<RayUV>& uv,
                 const std::vector<uint32_t>& atlas){
        if(zone)for(size_t i=0;i+2<std::min(verts.size(),uv.size())&&work<maxWork;i+=3)
            if(uv[i].shape)draw(verts.data()+i,uv.data()+i,atlas);
    }
    void finish(RayMaterials& m){
        if(!zone)return;
        m.skyEye[0]=eye.x;m.skyEye[1]=eye.y;m.skyEye[2]=eye.z;
        m.skyValid=true;
        if(textured>=pixels/8)m.sky=std::move(image);
    }
};
#include "moving_sky.inl"
} // namespace utvk::level
