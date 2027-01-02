// SPDX-License-Identifier: MPL-2.0
// Render one small HUD tile per game tick. All generated images copy the
// same tile, so interpolation never changes the sample rate of the graph.
    Buffer graphPixels;
    struct Sample { float frame,gpu; };
    static constexpr unsigned historyLength=144;
    Sample history[historyLength]{};
    unsigned graphCursor{},historyCount{};
    std::chrono::steady_clock::time_point lastTick{};
    float deltaSeconds=0.f;
    static constexpr unsigned graphWidth=320,graphHeight=104;
    bool graphVisible=false;
    void prepareGraph(){
        const auto now=std::chrono::steady_clock::now();
        deltaSeconds=std::chrono::duration<float>(now-lastTick).count();
        lastTick=now;
        graphVisible=d.opt.frameGraph&&d.width>=graphWidth+32&&d.height>=graphHeight+180;
        if(!graphVisible||deltaSeconds>.75f){
            historyCount=graphCursor=0;
            if(!graphVisible)return;
        }else{
            history[graphCursor]={1000.f*deltaSeconds,d.times.lastGpu};
            graphCursor=(graphCursor+1)%historyLength;
            historyCount=std::min(historyCount+1,historyLength);
        }
        graphPixels.ensure(d,graphWidth*graphHeight*4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        auto* pixels=static_cast<uint32_t*>(graphPixels.mapped);
        std::fill_n(pixels,graphWidth*graphHeight,0xff21170f);
        constexpr uint32_t mint=0xffc7ea57, gold=0xff62bdff,orange=0xff5164ff,grid=0xff564133;
        auto rect=[&](int x,int y,int w,int h,uint32_t color){
            for(int j=0;j<h;++j)std::fill_n(pixels+(y+j)*graphWidth+x,w,color);
        };
        // 3 x 5 glyphs for the numerical readout, independent of engine fonts.
        auto label=[&](int x,int y,const char* s,uint32_t tint,int scale=2){
            static constexpr char codes[]="0123456789.FRAMGEPUS-";
            static constexpr unsigned glyphs[]={
                075557,026227,071747,071717,055711,074717,074757,071111,075757,075717,
                000002,074644,065655,025755,057755,074557,074647,075744,055557,074717,000700};
            static_assert(std::size(glyphs)+1==std::size(codes));
            for(;*s;++s,x+=4*scale){
                const auto* code=std::strchr(codes,*s);
                if(!code)continue;
                const auto mask=glyphs[code-codes];
                for(int bit=0;bit<15;++bit)if(mask&(1u<<(14-bit)))
                    rect(x+bit%3*scale,y+bit/3*scale,scale,scale,tint);
            }
        };
        rect(0,0,graphWidth,2,mint);
        for(int i=1;i<=3;++i)rect(10,94-22*i,288,1,grid);
        label(302,70,"17",0xffc8b7a4,1);
        label(302,48,"33",0xffc8b7a4,1);
        label(302,26,"50",0xffc8b7a4,1);
        float frameSum=0,gpuSum=0;
        for(unsigned i=0;i<historyCount;++i){
            const auto v=history[(graphCursor+historyLength-i-1)%historyLength];
            const int x=296-2*i;
            auto height=[](float ms){return int(std::clamp(ms*1.32f,.0f,68.f));};
            int y=height(v.frame);
            rect(x,95-y,2,y,v.frame>33.34f?orange:0xff908339);
            if(y)rect(x,95-y,2,2,v.frame>33.34f?orange:mint);
            if(v.gpu>0)rect(x,95-height(v.gpu),2,2,gold);
            if(i<12){frameSum+=v.frame;gpuSum+=v.gpu;}
        }
        const unsigned n=std::max(1u,std::min(12u,historyCount));
        char line[32];
        std::snprintf(line,sizeof(line),"FRAME %5.1f MS",std::min(999.f,frameSum/n));
        label(10,10,line,mint);
        if(gpuSum>0)std::snprintf(line,sizeof(line),"GPU %5.1f MS",std::min(999.f,gpuSum/n));
        else std::strcpy(line,"GPU --");
        label(193,10,line,gold);
    }
    void drawGraph(Surface& target){
        if(!graphVisible)return;
        transition(target,transfer,upload);
        VkBufferImageCopy copy{};
        copy.imageSubresource={colorAspect,0,0,1};
        copy.imageOffset={int(d.width-graphWidth-16),int(d.height-graphHeight-104),0};
        copy.imageExtent={graphWidth,graphHeight,1};
        d.CmdCopyBufferToImage(cmd,graphPixels.id,target.img,upload,1,&copy);
        transition(target,upload,transfer);
    }
