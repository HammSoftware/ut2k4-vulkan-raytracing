// SPDX-License-Identifier: MPL-2.0
// Included in namespace rt. Tile masks affect primary pixels only. Secondary
// paths still see mirrors on the other side of a wall or behind the camera.
struct ReceiverTiles {
    static constexpr unsigned across=32,down=18,spots=32;
    uint32_t mirrors[across*down]{}, beams[across*down]{}, lights[spots]{};

    struct Rect { int left,top,right,bottom; };
    static bool project(const Transform& vp,const float* lo,const float* hi,Rect& r){
        const auto& m=vp.column;
        float lx=2,ly=2,hx=-2,hy=-2;
        bool front=false,behind=false;
        for(int k=0;k<8;++k){
            const float x=k&1?hi[0]:lo[0],y=k&2?hi[1]:lo[1],z=k&4?hi[2]:lo[2];
            auto axis=[&](int i){return x*m[i]+y*m[i+4]+z*m[i+8]+m[i+12];};
            const float w=axis(3);
            if(w<=.001f){behind=true;continue;}
            front=true;
            const float s=axis(0)/w,t=axis(1)/w;
            lx=std::min(lx,s);hx=std::max(hx,s);
            ly=std::min(ly,t);hy=std::max(hy,t);
        }
        if(!front)return false;
        // A projected box straddling the eye may cover the whole screen.
        // Fall back to the exact shader test rather than clipping corners.
        if(behind){r={0,0,int(across-1),int(down-1)};return true;}
        constexpr float margin=.02f; // includes jitter and sub-texel edge tolerance
        if(hx<-1-margin||hy<-1-margin||lx>1+margin||ly>1+margin)return false;
        auto tile=[](float f,unsigned n){return int(std::clamp(.5f*(f+1)*n,0.f,float(n-1)));};
        r={tile(lx-margin,across),tile(ly-margin,down),
           tile(hx+margin,across),tile(hy+margin,down)};
        return true;
    }
    static void mark(const Rect& r,uint32_t* mask,unsigned bit){
        for(int y=r.top;y<=r.bottom;++y)
            for(int x=r.left;x<=r.right;++x)mask[y*across+x]|=1u<<bit;
    }
    void panel(unsigned k,const Transform& vp,const RayMirror& p){
        Rect r;
        if(project(vp,p.lo,p.hi,r))mark(r,mirrors,k);
    }
    bool shafts(const Transform& vp,const std::vector<RayLight>& source){
        // Keep stable authored order and stable indices independent of the
        // light-bin sort. Skip omnidirectional, directional and fake emitters.
        unsigned count=0;
        for(uint32_t k=0;k<source.size()&&count<spots;++k){
            const auto& l=source[k];
            const float cosA=l.cone[3]>2?l.cone[3]-2:l.cone[3];
            if(!(cosA>.38f&&cosA<1.f&&l.radius>24.f&&l.strength>.001f))continue;
            const float ax=l.cone[0],ay=l.cone[1],az=l.cone[2];
            if(std::abs(ax*ax+ay*ay+az*az-1.f)>.002f)continue;
            // Bound the truncated cone from the apex to its far disc.
            const float height=std::min(l.radius,768.f);
            const float radius=height*std::sqrt(1.f-cosA*cosA);
            float lo[3],hi[3];
            for(int i=0;i<3;++i){
                float p=l.position[i],d=l.cone[i];
                float side=radius*std::sqrt(std::max(0.f,1.f-d*d));
                lo[i]=p+std::min(0.f,height*d)-side;
                hi[i]=p+std::max(0.f,height*d)+side;
            }
            Rect r;
            if(!project(vp,lo,hi,r))continue;
            mark(r,beams,count);
            lights[count++]=k;
        }
        return count!=0;
    }
};
