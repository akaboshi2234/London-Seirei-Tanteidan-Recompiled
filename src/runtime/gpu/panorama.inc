// Passive second render target. Neither the mirror nor the decoder is serialized.
namespace {
constexpr int maxView=560;
struct ExtraBlock {
    std::vector<uint8_t> source;
    uint16_t data[160*128];
};
struct MapView {
    Machine* owner=nullptr;
    int width=0,building=-1;
    bool ready[2]{};
    int strips=0,inset[2]{};
    uint16_t frames[2][240*maxView]{};
    std::unique_ptr<Machine> canvas,decoder;
    ExtraBlock cache[12];
    unsigned hand=0;
    static U rd(const uint8_t* p){U v;std::memcpy(&v,p,4);return v;}
    // Run just the resident block decoder in a copy, with its own DMA interrupt.
    // There is no CD, input, audio or save callback on this path.
    const uint16_t* extra(const Machine& src,U id,U map,U kind){
        const U stride=4032+kind*2016;
        U bank=kind==1?8:kind==2?4:0;
        U base=rd(src.ram+0xaa8b4+bank)&0x1fffff;
        U pos=base+8+id*stride;
        if(!base||pos+stride>sizeof src.ram||!src.hook)return nullptr;
        const auto* bytes=src.ram+pos;
        for(auto& block:cache)
            if(block.source.size()==stride && !std::memcmp(block.source.data(),bytes,stride))
                return block.data;
        if(!decoder)decoder=std::make_unique<Machine>();
        Machine& d=*decoder;
        d=src;
        d.r[4]=id;d.r[5]=0;d.r[31]=0xfffffff0;
        d.pc=0x8002743c;d.next=d.pc+4;d.pending=0;
        d.mask|=8;d.enabled=1;d.dicr&=~((1u<<28)|(1u<<25));
        for(int round=0;round<12;++round){
            int status=d.run(600000,0xfffffff0);
            if(status==Stop){
                if(d.r[2])return nullptr;
                auto& block=cache[hand++%12];
                block.source.assign(bytes,bytes+stride);
                std::memcpy(block.data,d.ram+map+24,sizeof block.data);
                return block.data;
            }
            if(status!=10 || !(d.dicr&(1u<<25)))return nullptr;
            d.dicr&=~(1u<<25);
            U before[39];std::memcpy(before,&d,sizeof before);
            d.pc=rd(d.ram+0xa9b74);d.next=d.pc+4;d.pending=0;
            d.r[31]=0xfffffff0;d.enabled=0;
            U stack=(d.hook&0x1fffff)+4;
            if(stack+4>sizeof d.ram)return nullptr;
            d.r[29]=rd(d.ram+stack);
            if(d.run(300000,0xfffffff0)!=Stop)return nullptr;
            std::memcpy(&d,before,sizeof before);d.enabled=1;
        }
        return nullptr;
    }
    bool background(const Machine& m,int page){
        U map=rd(m.ram+0xaa8b0)&0x1fffff;
        U header=rd(m.ram+0xaa8b4)&0x1fffff;
        if(map!=0x13d628||!header||header+8>sizeof m.ram)return false;
        const uint8_t* ring=m.ram+map;
        U camera=rd(ring+20),kind=rd(m.ram+header),dims=rd(m.ram+header+4);
        int cx=camera&65535,cy=camera>>16,cols=dims&65535,rows=dims>>16;
        if(kind>2||cols<3||rows<3||cols>85||rows>85||cols*rows>256)return false;
        int x0=cx-160+1-(width-320)/2,y0=cy-128;
        if(cols*160<width||y0<0||y0+240>rows*128)return false;
        // Follow the nearest map boundary without shifting the camera.
        int pad=std::max({0,-x0,x0+width-cols*160});
        if(pad>(width-320)/2)return false;
        inset[page]=pad;
        if(int(m.packet[1]&1023)!=15-cx%16 || int(m.packet[2]>>16)!=128-cy%128)return false;
        if(!canvas)canvas=std::make_unique<Machine>();
        auto& target=*canvas;
        target.fault=0;target.used=0;target.pixels=0;
        // PSX image strips are 16 pixels wide in each 160 x 128 map block.
        for(int y=0;y<240;){
            int sy=y0+y,nrows=std::min(128-sy%128,240-y);
            for(int x=pad;x<width-pad;){
                int sx=x0+x,id=(sy/128)*cols+sx/160;
                const uint8_t* tile=nullptr;
                for(int i=0;i<9;i++)if(ring[i]==id && ring[i+10]<9){
                    tile=ring+24+40960*ring[i+10];break;
                }
                if(!tile)tile=reinterpret_cast<const uint8_t*>(extra(m,id,map,kind));
                if(!tile)return false;
                int stop=x+std::min(160-sx%160,width-pad-x);
                while(x<stop){
                    sx=x0+x;
                    int n=std::min(16-sx%16,stop-x);
                    int offset=2048*((sx%160)/16)+16*(sy%128)+sx%16;
                    for(int j=0;j<nrows;++j)
                        std::memcpy(target.vram+(y+j)*1024+x,tile+2*(offset+j*16),2*n);
                    x+=n;
                }
            }
            y+=nrows;
        }
        building=page;strips=0;
        return true;
    }
    void observe(const Machine& m){
        const U* p=m.packet;
        U op=p[0]>>24;
        if(op==0xa0||op==2||op==0x80){
            U xy=p[op==0x80?2:1];
            if((xy&1023)>=320 || (xy>>16)>=480)return;
            int page=(xy>>16)/240;
            if(op==0x80 && p[1]==p[2])return;
            ready[page]=false;
            if(op==0xa0 && m.pc==0x800772f4 && (p[2]&65535)==16){
                if((xy&1023)<16 && (xy>>16)%240==0){
                    building=-1;
                    if(!background(m,page))return;
                }
                if(page==building)++strips;
            }else if(building==page)building=-1;
            return;
        }
        if(op<0x20||op>=0x80)return;
        U top=(m.env[3]>>10)&511;
        if(top!=0&&top!=240)return;
        int page=top/240;
        ready[page]=false;
        if(page!=building)return;
        // The final four solid black rectangles mask the TV overscan area.
        // Move their sides to the new edges, leaving the guest masks intact.
        if(p[0]==0x60010101 && p[1]==0xff88ff5f && p[2]==0xf00010){
            building=-1;
            if(strips!=38&&strips!=57)return;
            for(int y=0;y<240;++y)
                std::memcpy(frames[page]+y*width,canvas->vram+y*1024,2*width);
            ready[page]=true;
            return;
        }
        if(p[0]==0x60010101 && p[1]==0xff880090 && p[2]==0xf00010)return;
        // A battle flash or shutter uses a solid rectangle. Keep it 4:3.
        if((op&0xfc)==0x60 && (p[2]&1023)>=280 && (p[2]>>16)>=200){
            building=-1;return;
        }
        Machine& target=*canvas;
        std::memcpy(target.env,m.env,sizeof m.env);
        const int margin=(width-320)/2;
        int left=m.env[3]&1023,right=m.env[4]&1023;
        int bottom=int((m.env[4]>>10)&511)-int(top);
        if(right>319||bottom<0||bottom>239){building=-1;return;}
        target.env[3]=left?left+margin:0;
        target.env[4]=(bottom<<10)|(right==319?width-1:right+margin);
        target.env[5]=((Machine::pos(m.env[5])+margin)&2047)|
            (((Machine::pos(m.env[5]>>11)-int(top))&2047)<<11);
        // Texture pages and CLUTs always come from the pristine guest VRAM.
        textureSource=m.vram;
        for(U i=0;i<m.needed;i++){
            U v=p[i];
            if(op==0x2a && p[1]==0xff88ff60 && p[2]==0xff8800a0 &&
               p[3]==0x0078ff60 && p[4]==0x007800a0 && i)
                v=(v&0xffff0000)|uint16_t(i%2?-160-margin:width-160-margin);
            target.gp0(v);
        }
        textureSource=nullptr;
        if(target.fault||target.used)building=-1;
    }
    bool read(const Machine& m,uint8_t* dst){
        if(m.display!=0 && m.display!=(240u<<10))return false;
        int page=(m.display>>10)/240;
        if(!ready[page])return false;
        auto* view=frames[page];
        int margin=(width-320)/2;
        auto* original=m.vram+page*240*1024;
        // Only expose a mirror synchronized with the displayed PSX page.
        for(int y=15;y<225;y++)
            if(std::memcmp(original+y*1024+15,view+y*width+15+margin,289*2))return false;
        for(int y=0;y<240;y++)for(int x=0;x<width;x++){
            U px=(x<15+inset[page]||x>=width-16-inset[page]||y<15||y>=225)?0:view[y*width+x];
            for(U k=0;k<15;k+=5)*dst++=uint8_t(((px>>k)&31)*255/31);
        }
        return true;
    }
};
static MapView panorama;
}
static void observePacket(const Machine& m){
    if(panorama.owner==&m)panorama.observe(m);
}
EXPORT void view_begin(Machine* m,int width){
    if(width<=320||width>maxView)m=nullptr;
    if(panorama.owner!=m||panorama.width!=width){
        panorama.owner=m;panorama.width=width;panorama.building=-1;
        panorama.ready[0]=panorama.ready[1]=false;
    }
}
EXPORT int view_rgb(Machine* m,uint8_t* dst,int width){
    return m && panorama.owner==m && panorama.width==width && panorama.read(*m,dst);
}

