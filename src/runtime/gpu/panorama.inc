// Passive second render target. Neither the mirror nor the decoder is serialized.
namespace {
constexpr int maxView=560;
constexpr int maxTall=800;
struct ExtraBlock {
    std::vector<uint8_t> source;
    uint16_t data[160*128];
};
struct MapView {
    Machine* owner=nullptr;
    int width=0,height=240,building=-1;
    bool ready[2]{};
    int strips=0,leftEdge[2]{},rightEdge[2]{};
    int mapTop[2]{},mapBottom[2]{};
    uint16_t frames[2][240*maxView]{};
    std::vector<uint16_t> tallFrames[2];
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
        if(y0<0||y0+240>rows*128)return false;
        // Keep the original camera fixed. Each edge runs out of tiles independently.
        int first=std::max(0,-x0),last=std::min(width,cols*160-x0);
        int margin=(width-320)/2;
        if(first>margin+15||last<margin+304)return false;
        leftEdge[page]=first;rightEdge[page]=last;
        if(int(m.packet[1]&1023)!=15-cx%16 || int(m.packet[2]>>16)!=128-cy%128)return false;
        if(!canvas)canvas=std::make_unique<Machine>();
        auto& target=*canvas;
        target.fault=0;target.used=0;target.pixels=0;
        // PSX image strips are 16 pixels wide in each 160 x 128 map block.
        for(int y=0;y<240;){
            int sy=y0+y,nrows=std::min(128-sy%128,240-y);
            for(int x=first;x<last;){
                int sx=x0+x,id=(sy/128)*cols+sx/160;
                const uint8_t* tile=nullptr;
                for(int i=0;i<9;i++)if(ring[i]==id && ring[i+10]<9){
                    tile=ring+24+40960*ring[i+10];break;
                }
                if(!tile)tile=reinterpret_cast<const uint8_t*>(extra(m,id,map,kind));
                if(!tile)return false;
                int stop=x+std::min(160-sx%160,last-x);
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
        if(height>240&&width==320){
            const int topExtra=(height-240)/2;
            const int bottomExtra=height-240-topExtra;
            auto& tall=tallFrames[page];
            if(tall.size()!=size_t(320)*height)tall.assign(size_t(320)*height,0);
            else std::fill(tall.begin(),tall.end(),0);
            // Rows above and below the original 240-line view come from the
            // same map blocks; rows outside the map stay empty for surroundV.
            auto fillRows=[&](int outStart,int count,int syStart){
                for(int y=0;y<count;){
                    int sy=syStart+y;
                    if(sy>=rows*128)break;
                    if(sy<0){y+=std::min(-sy,count-y);continue;}
                    int nrows=std::min(128-sy%128,count-y);
                    for(int x=first;x<last;){
                        int sx=x0+x,id=(sy/128)*cols+sx/160;
                        const uint8_t* tile=nullptr;
                        for(int i=0;i<9;i++)if(ring[i]==id && ring[i+10]<9){
                            tile=ring+24+40960*ring[i+10];break;
                        }
                        if(!tile)tile=reinterpret_cast<const uint8_t*>(extra(m,id,map,kind));
                        if(!tile)return false;
                        int stop=x+std::min(160-sx%160,last-x);
                        while(x<stop){
                            sx=x0+x;
                            int n=std::min(16-sx%16,stop-x);
                            int offset=2048*((sx%160)/16)+16*(sy%128)+sx%16;
                            for(int j=0;j<nrows;++j)
                                std::memcpy(tall.data()+size_t(outStart+y+j)*320+x,tile+2*(offset+j*16),2*n);
                            x+=n;
                        }
                    }
                    y+=nrows;
                }
                return true;
            };
            mapTop[page]=std::max(0,topExtra-y0);
            mapBottom[page]=std::min(height,topExtra+rows*128-y0);
            if(topExtra&&!fillRows(0,topExtra,y0-topExtra))return false;
            if(bottomExtra&&!fillRows(topExtra+240,bottomExtra,y0+240))return false;
        }
        building=page;strips=0;
        return true;
    }
    // Map NPCs/objects are submitted as GP0 textured sprites; the 240-line
    // drawing area clips the ones above/below the window. Mirror those pixels
    // into the tall strips using the guest VRAM texture and the same 15-bit
    // semi-transparency rules as paint().
    static uint16_t tallTexel(const uint16_t* tex,U u,U v,U page,U clut){
        U format=(page>>7)&3;
        U x=(page&15)*64,y=((page&16)*16+(v&255))&511;
        u&=255;
        if(format>=2)return tex[y*1024+((x+u)&1023)];
        U bits=format?8:4;
        U word=tex[y*1024+((x+u*bits/16)&1023)];
        U idx=(word>>((u*bits)&15))&((1u<<bits)-1);
        return tex[((clut&32767)*16+idx)&0x7ffff];
    }
    void tallSprite(const Machine& m,const U* p){
        if(height<=240||width!=320)return;
        U op=p[0]>>24;
        if(!(op&4)||op<0x60||op>=0x80)return;
        U packet[4]={p[0],p[1],p[2],p[3]};
        if(op>=0x68&&op<0x80){
            U size=(op&24)==8?1:(op&24)==16?8:16;
            packet[3]=size*0x10001;op&=~24u;
        }
        const I x=Machine::pos(packet[1])+Machine::pos(m.env[5]),y=Machine::pos(packet[1]>>16)+Machine::pos(m.env[5]>>11);
        const I w=I(packet[3]&1023),h=I((packet[3]>>16)&511);
        if(w<=0||h<=0)return;
        const int topExtra=(height-240)/2;
        const int pageTop=(m.env[3]>>10);
        const int page=pageTop/240;
        auto& tall=tallFrames[page];
        if(tall.size()!=size_t(320)*height)return;
        const int mode=(m.env[1]>>5)&3;
        for(I j=0;j<h;j++){
            const I ty=topExtra+(y+j)-pageTop;
            if(ty<mapTop[page]||ty>=mapBottom[page])continue;
            for(I i=0;i<w;i++){
                const I tx=x+i;
                if(tx<0||tx>=320)continue;
                uint16_t pixel=tallTexel(m.vram,(packet[2]&255)+i,((packet[2]>>8)&255)+j,m.env[1],packet[2]>>16);
                if(!pixel)continue;
                if(!(op&1)){
                    U out=pixel&0x8000;
                    for(U k=0;k<3;k++){
                        U c=((pixel>>(5*k))&31)*((packet[0]>>(8*k))&255)/128;
                        out|=(c>31?31:c)<<(5*k);
                    }
                    pixel=uint16_t(out);
                }
                uint16_t& dst=tall[size_t(ty)*320+tx];
                if((op&2)&&(pixel&0x8000)){
                    U out=pixel&0x8000;
                    for(U k=0;k<15;k+=5){
                        U b=(dst>>k)&31,f=(pixel>>k)&31;
                        U c=mode==0?(b/2+f/2):mode==1?b+f:mode==2?(b>f?b-f:0):b+f/4;
                        out|=(c>31?31:c)<<k;
                    }
                    dst=uint16_t(out);
                }else dst=pixel;
            }
        }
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
        if(height>240&&width==320&&(op&4))tallSprite(m,p);
        // The final four solid black rectangles mask the TV overscan area.
        // Omit only these exact masks in the mirror. Keep guest VRAM intact.
        if(p[0]==0x60010101 && p[2]==0x000f0140 &&
           (p[1]==0xff88ff60||p[1]==0x0069ff60))return;
        if(p[0]==0x60010101 && p[1]==0xff88ff5f && p[2]==0xf00010){
            building=-1;
            if(strips!=38&&strips!=57)return;
            for(int y=0;y<240;++y)
                std::memcpy(frames[page]+y*width,canvas->vram+y*1024,2*width);
            ready[page]=true;
            return;
        }
        if(p[0]==0x60010101 && p[1]==0xff880090 && p[2]==0xf00010)return;
        // Widen full-screen solid/alpha overlays, including battle flashes.
        // Partial shutters and panels keep their original geometry.
        int rectX=Machine::pos(p[1])+Machine::pos(m.env[5]);
        bool fullSpan=(op&0xfc)==0x60 && rectX<=0 && rectX+int(p[2]&1023)>=320;
        // Battle dimmer covers the active CRT region (290 x 217).
        bool dimmer=op==0x62 && p[1]==0xff94ff6f && p[2]==((217u<<16)|290u);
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
            if(fullSpan && i==1)v=(v&0xffff0000)|uint16_t(-Machine::pos(m.env[5])-margin);
            if(fullSpan && i==2)v=(v&0xffff0000)|U(width);
            if(dimmer && i==1)v=uint16_t(-Machine::pos(m.env[5])-margin)|
                (U(uint16_t(int(top)-Machine::pos(m.env[5]>>11)))<<16);
            if(dimmer && i==2)v=(240u<<16)|U(width);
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
        if(height>240){
            const int topExtra=(height-240)/2;
            const auto& tall=tallFrames[page];
            const bool tallOk=tall.size()==size_t(320)*height;
            for(int y=0;y<height;y++){
                const bool central=y>=topExtra&&y<topExtra+240;
                for(int x=0;x<width;x++){
                    U px;
                    if(central)px=view[(y-topExtra)*width+x];
                    else if(tallOk)px=tall[size_t(y)*320+x];
                    else px=0;
                    for(U k=0;k<15;k+=5)*dst++=uint8_t(((px>>k)&31)*255/31);
                }
            }
            return true;
        }
        for(int y=0;y<240;y++)for(int x=0;x<width;x++){
            U px=view[y*width+x];
            for(U k=0;k<15;k+=5)*dst++=uint8_t(((px>>k)&31)*255/31);
        }
        return true;
    }
};
// A quiet colour field for missing map columns and fixed artwork. Sample
// only this frame, never retain sprites or text from another scene.
static void surround(uint8_t* dst,int width,int first,int last){
    for(int side=0;side<2;++side){
        int span=side?width-last:first;
        if(!span)continue;
        int edge=side?last-1:first,step=side?1:-1;
        int sums[241][3]{};
        for(int y=0;y<240;++y){
            for(int k=0;k<3;++k){
                int sum=sums[y][k];
                for(int x=0;x<64;x+=4)sum+=dst[3*(y*width+edge-step*x)+k];
                sums[y+1][k]=sum;
            }
        }
        for(int y=0;y<240;++y){
            int a=std::max(0,y-30),b=std::min(240,y+31);
            int color[3];
            for(int k=0;k<3;++k)color[k]=(sums[b][k]-sums[a][k])/(16*(b-a));
            for(int d=1;d<=span;++d){
                auto* pixel=dst+3*(y*width+edge+step*d);
                int gain=188-84*d/span;
                for(int k=0;k<3;++k)pixel[k]=uint8_t(color[k]*gain/256);
            }
        }
    }
}
// Same muted fill for missing rows above and below a tall view.
static void surroundV(uint8_t* dst,int width,int height,int topStart,int bottomStart,
                      int topSrc0,int topSrc1,int botSrc0,int botSrc1){
    if(topStart>0){
        const int rows=std::max(1,topSrc1-topSrc0+1);
        std::vector<int> col(size_t(width)*3);
        for(int x=0;x<width;x++){
            int a=std::max(0,x-30),b=std::min(width,x+31);
            for(int k=0;k<3;k++){
                int sum=0;
                for(int yy=topSrc0;yy<=topSrc1;yy++)
                    for(int xx=a;xx<b;xx++)sum+=dst[3*(size_t(yy)*width+xx)+k];
                col[3*x+k]=sum/((b-a)*rows);
            }
        }
        for(int d=1;d<=topStart;d++){
            int gain=188-84*d/topStart;
            unsigned char* row=dst+size_t(topStart-d)*width*3;
            for(int x=0;x<width;x++)for(int k=0;k<3;k++)row[3*x+k]=uint8_t(col[3*x+k]*gain/256);
        }
    }
    if(bottomStart<height-1){
        int span=height-1-bottomStart;
        const int rows=std::max(1,botSrc1-botSrc0+1);
        std::vector<int> col(size_t(width)*3);
        for(int x=0;x<width;x++){
            int a=std::max(0,x-30),b=std::min(width,x+31);
            for(int k=0;k<3;k++){
                int sum=0;
                for(int yy=botSrc0;yy<=botSrc1;yy++)
                    for(int xx=a;xx<b;xx++)sum+=dst[3*(size_t(yy)*width+xx)+k];
                col[3*x+k]=sum/((b-a)*rows);
            }
        }
        for(int d=1;d<=span;d++){
            int gain=188-84*d/span;
            unsigned char* row=dst+size_t(bottomStart+d)*width*3;
            for(int x=0;x<width;x++)for(int k=0;k<3;k++)row[3*x+k]=uint8_t(col[3*x+k]*gain/256);
        }
    }
}
static MapView panorama;
}
static void observePacket(const Machine& m){
    if(panorama.owner==&m)panorama.observe(m);
}
EXPORT void view_begin(Machine* m,int width,int height){
    if(!((width>320&&width<=maxView&&height==240)||
         (width==320&&height>240&&height<=maxTall)))m=nullptr;
    if(panorama.owner!=m||panorama.width!=width||panorama.height!=height){
        panorama.owner=m;panorama.width=width;panorama.height=height;panorama.building=-1;
        panorama.ready[0]=panorama.ready[1]=false;
    }
}
EXPORT int view_rgb(Machine* m,uint8_t* dst,int width,int height){
    if(!m||!dst)return 0;
    if(height>240){
        if(width!=320||height>maxTall)return 0;
        const int topExtra=(height-240)/2;
        if(panorama.owner==m && panorama.width==width && panorama.height==height &&
           panorama.read(*m,dst)){
            int page=(m->display>>10)/240;
            int top=panorama.mapTop[page],bottom=panorama.mapBottom[page]-1;
            surroundV(dst,width,height,top,bottom,top,top,bottom,bottom);
            return 1;
        }
        std::vector<uint8_t> temp(size_t(320)*240*3);
        rgb(m,temp.data());
        std::memset(dst,0,size_t(width)*height*3);
        for(int y=0;y<240;y++)
            std::memcpy(dst+size_t(topExtra+y)*width*3,temp.data()+size_t(y)*320*3,320*3);
        surroundV(dst,width,height,topExtra,topExtra+239,
                  topExtra+15,topExtra+45,topExtra+195,topExtra+224);
        return 2;
    }
    if(width<=320||width>maxView)return 0;
    if(panorama.owner==m && panorama.width==width && panorama.height==240 && panorama.read(*m,dst)){
        int page=(m->display>>10)/240;
        surround(dst,width,panorama.leftEdge[page],panorama.rightEdge[page]);
        return 1;
    }
    // Fixed-size scenes (including video) retain every original pixel.
    int margin=(width-320)/2;
    rgb(m,dst);
    for(int y=239;y>=0;--y)
        std::memmove(dst+3*(y*width+margin),dst+3*y*320,320*3);
    surround(dst,width,margin,margin+320);
    return 2;
}
