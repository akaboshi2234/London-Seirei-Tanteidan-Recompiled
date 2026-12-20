// Included in Machine. GPU transfers are synchronous until IRQ timing is modeled.
uint16_t vram[1024*512];
U pixels, index;
static U color(U rgb){
    return ((rgb>>3)&31)|((rgb>>6)&0x3e0)|((rgb>>9)&0x7c00);
}
static I pos(U v){return I(v<<21)>>21;}
uint16_t texel(U u,U v,U page,U clut){
    auto* tex=textureSource?textureSource:vram;
    U format=(page>>7)&3;
    U x=(page&15)*64,y=((page&16)*16+(v&255))&511;
    u&=255;
    if(format>=2)return tex[y*1024+((x+u)&1023)];
    U bits=format?8:4;
    U word=tex[y*1024+((x+u*bits/16)&1023)];
    U idx=(word>>((u*bits)&15))&((1u<<bits)-1);
    return tex[((clut&32767)*16+idx)&0x7ffff];
}
void paint(I x,I y,U pixel,bool blend){
    if(x<I(env[3]&1023)||x>I(env[4]&1023)||y<I((env[3]>>10)&511)||y>I((env[4]>>10)&511))return;
    auto& dst=vram[y*1024+x];
    if(blend){
        U mode=(env[1]>>5)&3,out=pixel&0x8000;
        for(U k=0;k<15;k+=5){
            U b=(dst>>k)&31,f=(pixel>>k)&31;
            U c=mode==0?(b/2+f/2):mode==1?b+f:mode==2?(b>f?b-f:0):b+f/4;
            out|=(c>31?31:c)<<k;
        }
        pixel=out;
    }
    dst=uint16_t(pixel);
}
void triangle(I a,I b,I c,U page,U op){
    bool textured=op&4,gouraud=op&16;
    I stride=1+I(textured)+I(gouraud);
    struct Vertex {I x,y,u,v;U rgb;};
    auto vertex=[&](I i){
        U xy=packet[1+i*stride],uv=textured?packet[2+i*stride]:0;
        return Vertex{pos(xy)+pos(env[5]),pos(xy>>16)+pos(env[5]>>11),I(uv&255),I(uv>>8&255),packet[gouraud?i*stride:0]};
    };
    Vertex A=vertex(a),B=vertex(b),C=vertex(c);
    auto edge=[](Vertex p,Vertex q,I x,I y){return (q.x-p.x)*(y-p.y)-(q.y-p.y)*(x-p.x);};
    I area=edge(A,B,C.x,C.y);
    if(!area)return;
    if(area<0){Vertex temp=B;B=C;C=temp;area=-area;}
    auto top=[](Vertex p,Vertex q){return q.y<p.y||(q.y==p.y && q.x>p.x);};
    I left=I(env[4]&1023),right=I(env[3]&1023),up=I((env[4]>>10)&511),down=I((env[3]>>10)&511);
    for(auto p:{A,B,C}){
        if(p.x<left)left=p.x;
        if(p.x>right)right=p.x;
        if(p.y<up)up=p.y;
        if(p.y>down)down=p.y;
    }
    if(left<I(env[3]&1023))left=env[3]&1023;
    if(up<I((env[3]>>10)&511))up=(env[3]>>10)&511;
    if(right>1024)right=1024;
    if(down>512)down=512;
    for(I y=up;y<down;y++)for(I x=left;x<right;x++){
        I i=edge(B,C,x,y),j=edge(C,A,x,y),k=edge(A,B,x,y);
        if(i<0||j<0||k<0||(!i&&!top(B,C))||(!j&&!top(C,A))||(!k&&!top(A,B)))continue;
        I u=(i*A.u+j*B.u+k*C.u+area/2)/area;
        I v=(i*A.v+j*B.v+k*C.v+area/2)/area;
        U src=textured?texel(u,v,page,packet[2]>>16):0xffff;
        if(!src)continue;
        U pixel=src;
        if(!textured || !(op&1)){
            pixel=textured?src&0x8000:0;
            for(U n=0;n<3;n++){
                auto component=[&](U rgb){return (rgb>>(8*n))&255;};
                U shade=gouraud?(i*component(A.rgb)+j*component(B.rgb)+k*component(C.rgb))/area:component(A.rgb);
                U f=textured?((src>>(5*n))&31)*shade/128:shade>>3;
                pixel|=(f>31?31:f)<<(5*n);
            }
        }
        paint(x,y,pixel,(op&2)&&(src&0x8000));
    }
}
void gp0(U v){
    lastGP0=v;commands++;
    if(pixels){
        U width=((packet[2]-1)&1023)+1;
        for(U k=0;k<2 && pixels;k++){
            U x=(packet[1]+index%width)&1023;
            U y=((packet[1]>>16)+index/width)&511;
            vram[y*1024+x]=uint16_t(v>>(k*16));
            index++;pixels--;
        }
        return;
    }
    if(!used){
        U op=v>>24;
        if(op<=1)return;
        if(op>=0xe1 && op<=0xe6){env[op&7]=v&0xffffff;return;}
        if(op==2 || op==0xa0 || (op&0xfd)==0x40)needed=3;
        else if(op>=0x60 && op<0x80)needed=2+U(bool(op&4))+U(!(op&24));
        else if(op>=0x20 && op<0x40)needed=1+(op&8?4:3)*(1+U(bool(op&4)))+(op&16?(op&8?3:2):0);
        else if((op&0xfd)==0x50 || op==0x80)needed=4;
        else {fault=Address;bad=0x1f801810;return;}
    }
    packet[used++]=v;
    if(used!=needed)return;
    used=0;
    U op=packet[0]>>24;
    observePacket(*this);
#ifdef program_en_EXPORTS
    bool tr=false; long long tlo=0,thi=0;
    tr=traceFrameRange("LONDON_TRACE_GP0",tlo,thi);
#endif
    if(op==0xa0){
        pixels=(((packet[2]-1)&1023)+1)*((((packet[2]>>16)-1)&511)+1);
#ifdef program_en_EXPORTS
        if(tr)std::fprintf(stderr,"[GP0] f=%lld A0 vram=(%d,%d,%d,%d) env1=%08X pc=%08X ra=%08X\n",gTraceFrame,packet[1]&1023,(packet[1]>>16)&511,((packet[2]-1)&1023)+1,(((packet[2]>>16)-1)&511)+1,env[1],pc,r[31]);
#endif
        index=0;return;
    }
#ifdef program_en_EXPORTS
    if(tr && (op>=0x60 && op<0x80)){
        std::fprintf(stderr,"[GP0] f=%lld op=%02X p0=%08X p1=%08X p2=%08X p3=%08X env1=%08X env5=%08X pc=%08X ra=%08X\n",gTraceFrame,op,packet[0],packet[1],packet[2],packet[3],env[1],env[5],pc,r[31]);
    }
    if(tr && op==0x80)std::fprintf(stderr,"[GP0] f=%lld 80 src=%08X dst=%08X wh=%08X pc=%08X ra=%08X\n",gTraceFrame,packet[1],packet[2],packet[3],pc,r[31]);
#endif
    if((op&0xfd)==0x40){
        packet[3]=packet[2];
        packet[2]=packet[0];
        op|=0x10;
    }
    if((op&0xfd)==0x50){
        I x=pos(packet[1]),y=pos(packet[1]>>16),dx=pos(packet[3])-x,dy=pos(packet[3]>>16)-y;
        I n=dx<0?-dx:dx,ny=dy<0?-dy:dy;
        if(n<ny)n=ny;
        if(!n)n=1;
        for(I i=0;i<=n;i++){
            U rgb=0;
            for(U k=0;k<24;k+=8)
                rgb|=((((packet[0]>>k)&255)*(n-i)+((packet[2]>>k)&255)*i)/n)<<k;
            paint(x+pos(env[5])+i*dx/n,y+pos(env[5]>>11)+i*dy/n,color(rgb),op&2);
        }
        return;
    }
    if(op>=0x20 && op<0x40){
        U page=op&4?(packet[op&16?5:4]>>16)&0x1ff:env[1]&511;
        env[1]=(env[1]&~511u)|page;
        triangle(0,1,2,page,op);
        if(op&8)triangle(1,2,3,page,op);
        return;
    }
    if(op==0x80){
        U width=((packet[3]-1)&1023)+1,height=(((packet[3]>>16)-1)&511)+1;
        for(U row=0;row<height;row++)for(U col=0;col<width;col++){
            auto at=[&](U xy){return (((xy>>16)+row)&511)*1024+((xy+col)&1023);};
            vram[at(packet[2])]=vram[at(packet[1])];
        }
        return;
    }
    if(op>=0x68 && op<0x80){
        U size=(op&24)==8?1:(op&24)==16?8:16;
        packet[op&4?3:2]=size*0x10001;
        op&=~24u;
    }
    I x=pos(packet[1]),y=pos(packet[1]>>16);
    I w=packet[2]&1023,h=(packet[2]>>16)&511;
    if((op&0xfc)==0x64){w=packet[3]&1023;h=(packet[3]>>16)&511;}
    if(op==2){x&=0x3f0;w=(w+15)&~15;}
    else{x+=pos(env[5]);y+=pos(env[5]>>11);}
    for(I j=y;j<y+h;j++)for(I i=x;i<x+w;i++){
        if(op!=2 && (i<I(env[3]&1023)||i>I(env[4]&1023)||
            j<I((env[3]>>10)&511)||j>I((env[4]>>10)&511)))continue;
        uint16_t pixel=uint16_t(color(packet[0]));
        if((op&0xfc)==0x64){
            pixel=texel((packet[2]&255)+i-x,((packet[2]>>8)&255)+j-y,env[1],packet[2]>>16);
            if(!pixel)continue;
            if(!(op&1)){
                U out=pixel&0x8000;
                for(U k=0;k<3;k++){
                    U c=((pixel>>(5*k))&31)*((packet[0]>>(8*k))&255)/128;
                    out|=(c>31?31:c)<<(5*k);
                }
                pixel=uint16_t(out);
            }
        }
        if(op==2)vram[(j&511)*1024+(i&1023)]=pixel;
        else paint(i,j,pixel,(op&2) && (op==0x62 || (pixel&0x8000)));
    }
}
void transfer(U mode){
    dma[10]=mode;
    if(!(mode&0x1000000))return;
    U a=dma[8]&0x1ffffc;
    if((mode&0x601)==0x401){
        for(U nodes=0;nodes<0x80000;nodes++){
            U tag=read(a,4);
            for(U j=1;j<=tag>>24;j++){
                gp0(read((a+4*j)&0x1ffffc,4));
                if(fault)return;
            }
            if(tag&0x800000){dma[8]=0xffffff;break;}
            if(nodes==0x7ffff){fault=Address;bad=a;return;}
            a=tag&0x1ffffc;
        }
    }else if((mode&0x601)==0x201){
        U words=(dma[9]&65535)*(dma[9]>>16);
        if(!words || words>0x80000){fault=Address;bad=a;return;}
        for(U j=0;j<words;j++){
            gp0(read(a,4));
            if(fault)return;
            a=(a+4)&0x1ffffc;
        }
        dma[8]=a;
    }else{fault=Address;bad=0x1f8010a8;return;}
    dma[10]&=~0x11000000;
    if(dicr&(1u<<18))dicr|=1u<<26;
}
