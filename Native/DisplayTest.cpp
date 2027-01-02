// SPDX-License-Identifier: MPL-2.0
// Offscreen pixel checks. Build this translation unit instead of Renderer.obj.
#include "Renderer.cpp"
namespace utvk {
struct DisplayTest {
    static void run(){
        constexpr uint32_t w=257,h=145,n=w*h;
        Renderer renderer({w,h},Options{});
        auto& self=*renderer.impl;
        auto& d=self.d;
        auto& target=self.color;
        auto& staging=self.staging;
        auto& cmd=self.cmd;
        self.displaySetup(true);
        self.hdrActive=true;
        staging.ensure(d,n*16,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        auto pixels=static_cast<uint32_t*>(staging.mapped);
        std::fill_n(pixels,n*2,0xffffffffu);
        pixels[0]=0xff000000u;
        pixels[1]=0xff000000u;
        pixels[n+1]=0xff000000u;
        pixels[n+2]=0xfffefefeu;
        self.begin();
        auto from=discard;
        VkBufferImageCopy copy{};
        copy.imageSubresource={colorAspect,0,0,1};
        copy.imageExtent={w,h,1};
        auto fill=[&](unsigned offset){
            self.transition(target,from,upload);
            copy.bufferOffset=offset*4ull;
            d.CmdCopyBufferToImage(cmd,staging.id,target.img,upload,1,&copy);
            from=upload;
        };
        fill(0);
        self.grade(target,from);
        fill(n); // HUD white over black, black, 1/255 tint, unchanged white
        self.transition(target,from,transfer);
        self.encodeHdr(target,false);
        copy.bufferOffset=n*8ull;
        d.CmdCopyImageToBuffer(cmd,self.extended.img,transfer,staging.id,1,&copy);
        self.submit();
        auto result=reinterpret_cast<const uint16_t*>(pixels+2*n);
        for(unsigned c=0;c<3;c++){
            require(result[c]==0x4000,"scRGB HUD reference white"); // 2.0
            require(result[4+c]==0,"black level");
            require(result[8+c]>0x44c0&&result[8+c]<0x4500,"translucent overlay");
            require(result[(n-1)*4+c]==0x4500,"scRGB scene highlight"); // 5.0
        }
        self.begin();
        from=transfer;
        self.hdrActive=false;
        d.opt.autoExposure=true;
        self.deltaSeconds=.1f;
        std::fill_n(pixels,n,0xff303030u);
        fill(0);
        self.meter(target,from,false);
        self.grade(target,from);
        self.transition(target,from,transfer);
        copy.bufferOffset=n*8ull;
        d.CmdCopyImageToBuffer(cmd,target.img,transfer,staging.id,1,&copy);
        self.submit();
        const auto gain=*static_cast<float*>(self.meterState.mapped);
        require(gain>1.03f&&gain<1.04f,"meter adaptation");
        require(pixels[3*n-1]==0xff313131u,"exposure and alpha");
        std::printf("Display: scRGB, HUD, tint, edges, exposure %.4f OK\n",gain);
    }
};
}
int main(){
    try{utvk::DisplayTest::run();return 0;}
    catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
