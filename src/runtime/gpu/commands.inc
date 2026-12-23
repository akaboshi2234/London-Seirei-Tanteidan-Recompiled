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
// Exact division by a fixed positive divisor for numerators up to 2^34-1
// (barycentric weight * 255 + area/2, with the PS1 coordinate range). The
// magic multiplier is built once per triangle; inside the pixel loop the
// interpolated value is advanced incrementally instead of dividing per pixel.
struct FastDiv { uint64_t m; unsigned s; };
static inline FastDiv fastDivFor(U d){
    unsigned l=0;
    while((1u<<l)<d)++l;
    unsigned s=34u+l;
    unsigned __int128 p=(unsigned __int128)1<<s;
    return {uint64_t(p/d)+1u,s};
}
static inline U fastDiv(uint64_t n,const FastDiv& f){
    return U(((unsigned __int128)n*f.m)>>f.s);
}
static inline I floorDivPos(I a,I b){I q=a/b,r=a%b;if(r<0)--q;return q;}
static inline I ceilDivPos(I a,I b){return -floorDivPos(-a,b);}
// Linear barycentric numerator N(x) = N(L) + step*(x-L), evaluated as
// floor((N(x)+area/2)/area) with a quotient/remainder pair (exact, no division
// in the loop).
struct TriLinear {
    I q=0,qstep=0;
    U r=0,rstep=0,d=1;
    inline void init(uint64_t n,I step,I area,const FastDiv& fd,U bias){
        uint64_t t=n+uint64_t(bias);
        U qq=fastDiv(t,fd);
        q=I(qq);
        r=U(t-uint64_t(qq)*uint64_t(U(area)));
        I qs=step/area,rs=step%area;
        if(rs<0){rs+=area;--qs;}
        qstep=qs;rstep=U(rs);d=U(area);
    }
    inline U val()const{return U(q);}
    inline void adv(){q+=qstep;r+=rstep;if(r>=d){r-=d;++q;}}
};
struct TriVertex {I x,y,u,v;U rgb;};
struct TriRaster {
    const TriVertex *A=nullptr,*B=nullptr,*C=nullptr;
    uint16_t* vram=nullptr;
    I area=0,xStart=0,xEnd=0,yStart=0,yEnd=0;
    bool topBC=false,topCA=false,topAB=false;
    const uint16_t* tex=nullptr;
    U format=0,texX=0,texYBase=0,clutBase=0,blendMode=0;
    FastDiv div{};
    static I edge(const TriVertex& p,const TriVertex& q,I x,I y){
        return (q.x-p.x)*(y-p.y)-(q.y-p.y)*(x-p.x);
    }
    template<bool Textured,bool Gouraud,bool Unmod,int Mode>
    void run(){
        const TriVertex& a=*A;const TriVertex& b=*B;const TriVertex& c=*C;
        const U ar=a.rgb&255,ag=(a.rgb>>8)&255,ab=(a.rgb>>16)&255;
        const U br=b.rgb&255,bg=(b.rgb>>8)&255,bb=(b.rgb>>16)&255;
        const U cr=c.rgb&255,cg=(c.rgb>>8)&255,cb=(c.rgb>>16)&255;
        const I dRowI=c.x-b.x,dRowJ=a.x-c.x,dRowK=b.x-a.x;
        const I dColI=b.y-c.y,dColJ=c.y-a.y,dColK=a.y-b.y;
        I rowI=edge(b,c,xStart,yStart),rowJ=edge(c,a,xStart,yStart),rowK=edge(a,b,xStart,yStart);
        const bool direct=format>=2;
        const unsigned uShift=format?1u:2u,uBitShift=format?3u:2u;
        const U idxMask=format?255u:15u;
        constexpr bool needShade=!Textured || !Unmod;
        const U flatPixel=Textured?0u:((ar>>3)|((ag>>3)<<5)|((ab>>3)<<10));
        for(I y=yStart;y<yEnd;++y,rowI+=dRowI,rowJ+=dRowJ,rowK+=dRowK){
            I L=xStart,R=xEnd-1;
            auto bound=[&](I v,I s,I t){
                if(s>0){I lo=xStart+ceilDivPos(t-v,s);if(lo>L)L=lo;}
                else if(s<0){I hi=xStart+floorDivPos(v-t,-s);if(hi<R)R=hi;}
                else if(v<t){L=1;R=0;}
            };
            bound(rowI,dColI,topBC?0:1);
            if(L<=R)bound(rowJ,dColJ,topCA?0:1);
            if(L<=R)bound(rowK,dColK,topAB?0:1);
            if(L>R)continue;
            I i=rowI+dColI*(L-xStart);
            I j=rowJ+dColJ*(L-xStart);
            I k=rowK+dColK*(L-xStart);
            TriLinear uL,vL,rL,gL,bL;
            if constexpr(Textured){
                uL.init(uint64_t(i)*U(a.u)+uint64_t(j)*U(b.u)+uint64_t(k)*U(c.u),
                        dColI*a.u+dColJ*b.u+dColK*c.u,area,div,U(area/2));
                vL.init(uint64_t(i)*U(a.v)+uint64_t(j)*U(b.v)+uint64_t(k)*U(c.v),
                        dColI*a.v+dColJ*b.v+dColK*c.v,area,div,U(area/2));
            }
            if constexpr(Gouraud && needShade){
                // Shading has no rounding bias in the original rasteriser.
                rL.init(uint64_t(i)*ar+uint64_t(j)*br+uint64_t(k)*cr,
                        dColI*I(ar)+dColJ*I(br)+dColK*I(cr),area,div,0);
                gL.init(uint64_t(i)*ag+uint64_t(j)*bg+uint64_t(k)*cg,
                        dColI*I(ag)+dColJ*I(bg)+dColK*I(cg),area,div,0);
                bL.init(uint64_t(i)*ab+uint64_t(j)*bb+uint64_t(k)*cb,
                        dColI*I(ab)+dColJ*I(bb)+dColK*I(cb),area,div,0);
            }
            uint16_t* row=vram+y*1024;
            for(I x=L;x<=R;++x){
                U src=0xffff;
                bool draw=true;
                if constexpr(Textured){
                    U uu=uL.val(),vv=vL.val();
                    U ty=(texYBase+vv)&511;
                    if(direct){
                        src=tex[ty*1024+((texX+uu)&1023)];
                    }else{
                        U word=tex[ty*1024+((texX+(uu>>uShift))&1023)];
                        U idx=(word>>((uu<<uBitShift)&15u))&idxMask;
                        src=tex[(clutBase+idx)&0x7ffff];
                    }
                    if(!src)draw=false;
                }
                if(draw){
                    U pixel;
                    if constexpr(!Textured){
                        if constexpr(Gouraud){
                            U sr=rL.val(),sg=gL.val(),sb=bL.val();
                            U fr=sr>>3,fg=sg>>3,fb=sb>>3;
                            pixel=(fr>31?31:fr)|((fg>31?31:fg)<<5)|((fb>31?31:fb)<<10);
                        }else pixel=flatPixel;
                    }else{
                        if constexpr(Unmod){
                            pixel=src;
                        }else{
                            pixel=src&0x8000;
                            U sr,sg,sb;
                            if constexpr(Gouraud && needShade){sr=rL.val();sg=gL.val();sb=bL.val();}
                            else{sr=ar;sg=ag;sb=ab;}
                            U f0=((src&31)*sr)/128,f1=(((src>>5)&31)*sg)/128,f2=(((src>>10)&31)*sb)/128;
                            pixel|=(f0>31?31:f0)|((f1>31?31:f1)<<5)|((f2>31?31:f2)<<10);
                        }
                    }
                    bool doBlend=false;
                    if constexpr(Mode>=0){
                        if constexpr(Textured)doBlend=(src&0x8000)!=0;
                        else doBlend=true;
                    }
                    if(!doBlend){
                        row[x]=uint16_t(pixel);
                    }else{
                        U dst=row[x],out=pixel&0x8000;
                        U b0=dst&31,f0=pixel&31,c0;
                        if constexpr(Mode==0)c0=b0/2+f0/2;
                        else if constexpr(Mode==1)c0=b0+f0;
                        else if constexpr(Mode==2)c0=b0>f0?b0-f0:0;
                        else c0=b0+f0/4;
                        out|=(c0>31?31:c0);
                        U b1=(dst>>5)&31,f1=(pixel>>5)&31,c1;
                        if constexpr(Mode==0)c1=b1/2+f1/2;
                        else if constexpr(Mode==1)c1=b1+f1;
                        else if constexpr(Mode==2)c1=b1>f1?b1-f1:0;
                        else c1=b1+f1/4;
                        out|=(c1>31?31:c1)<<5;
                        U b2=(dst>>10)&31,f2=(pixel>>10)&31,c2;
                        if constexpr(Mode==0)c2=b2/2+f2/2;
                        else if constexpr(Mode==1)c2=b2+f2;
                        else if constexpr(Mode==2)c2=b2>f2?b2-f2:0;
                        else c2=b2+f2/4;
                        out|=(c2>31?31:c2)<<10;
                        row[x]=uint16_t(out);
                    }
                }
                if constexpr(Textured){uL.adv();vL.adv();}
                if constexpr(Gouraud && needShade){rL.adv();gL.adv();bL.adv();}
            }
        }
    }
    template<int Mode>
    void render(bool textured,bool gouraud,bool unmod){
        if(textured){
            if(gouraud){
                if(unmod)run<true,true,true,Mode>();
                else run<true,true,false,Mode>();
            }else{
                if(unmod)run<true,false,true,Mode>();
                else run<true,false,false,Mode>();
            }
        }else{
            if(gouraud)run<false,true,false,Mode>();
            else run<false,false,false,Mode>();
        }
    }
    void start(bool textured,bool gouraud,bool unmod,bool blendOn){
        if(blendOn){
            switch(blendMode){
                case 0:render<0>(textured,gouraud,unmod);break;
                case 1:render<1>(textured,gouraud,unmod);break;
                case 2:render<2>(textured,gouraud,unmod);break;
                default:render<3>(textured,gouraud,unmod);break;
            }
        }else render<-1>(textured,gouraud,unmod);
    }
};
void triangle(I a,I b,I c,U page,U op){
    bool textured=op&4,gouraud=op&16;
    I stride=1+I(textured)+I(gouraud);
    auto vertex=[&](I i){
        U xy=packet[1+i*stride],uv=textured?packet[2+i*stride]:0;
        return TriVertex{pos(xy)+pos(env[5]),pos(xy>>16)+pos(env[5]>>11),I(uv&255),I(uv>>8&255),packet[gouraud?i*stride:0]};
    };
    TriVertex A=vertex(a),B=vertex(b),C=vertex(c);
    I area=TriRaster::edge(A,B,C.x,C.y);
    if(!area)return;
    if(area<0){TriVertex temp=B;B=C;C=temp;area=-area;}
    auto top=[](const TriVertex& p,const TriVertex& q){return q.y<p.y||(q.y==p.y && q.x>p.x);};
    // Restrict the scan box to the drawing clip: paint() would reject any
    // pixel outside it anyway.
    const I clipX0=I(env[3]&1023),clipX1=I(env[4]&1023);
    const I clipY0=I((env[3]>>10)&511),clipY1=I((env[4]>>10)&511);
    I left=clipX1,right=clipX0,up=clipY1,down=clipY0;
    for(auto& p:{A,B,C}){
        if(p.x<left)left=p.x;
        if(p.x>right)right=p.x;
        if(p.y<up)up=p.y;
        if(p.y>down)down=p.y;
    }
    if(left<clipX0)left=clipX0;
    if(up<clipY0)up=clipY0;
    if(right>clipX1+1)right=clipX1+1;
    if(down>clipY1+1)down=clipY1+1;
    if(right<=left||down<=up)return;
    TriRaster tr;
    tr.A=&A;tr.B=&B;tr.C=&C;tr.vram=vram;
    tr.area=area;tr.xStart=left;tr.xEnd=right;tr.yStart=up;tr.yEnd=down;
    tr.topBC=top(B,C);tr.topCA=top(C,A);tr.topAB=top(A,B);
    tr.tex=textureSource?textureSource:vram;
    tr.format=(page>>7)&3;
    tr.texX=(page&15)*64;
    tr.texYBase=(page&16)*16;
    tr.clutBase=(U(packet[2]>>16)&32767u)*16u;
    tr.blendMode=(env[1]>>5)&3;
    tr.div=fastDivFor(U(area));
    tr.start(textured,gouraud,(op&1)!=0,(op&2)!=0);
}
void gp0(U v){
    lastGP0=v;commands++;
    if(pixels){
        U width=((packet[2]-1)&1023)+1;
        // Two pixels per call: one division gives both the row and column;
        // afterwards step the cursor (column/row wrap) without dividing.
        U q=index/width, r=index-q*width;
        U x=(packet[1]+r)&1023;
        U y=((packet[1]>>16)+q)&511;
        const U startX=packet[1]&1023;
        for(U k=0;k<2 && pixels;k++){
            vram[y*1024+x]=uint16_t(v>>(k*16));
            index++;pixels--;
            if(++r==width){r=0;x=startX;y=(y+1)&511;}
            else x=(x+1)&1023;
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
    if(op==0xa0){
        pixels=(((packet[2]-1)&1023)+1)*((((packet[2]>>16)-1)&511)+1);
        index=0;return;
    }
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
    const uint16_t flat=uint16_t(color(packet[0]));
    if(op==2){
        // Untextured fill with VRAM wrap; row runs are contiguous.
        const U startX=U(x)&1023u;
        for(I j=y;j<y+h;j++){
            uint16_t* row=vram+(U(j&511)<<10);
            U remain=U(w),px=startX;
            while(remain){
                U n=remain<1024u-px?remain:1024u-px;
                uint16_t* dst=row+px;
                for(U k=0;k<n;k++)dst[k]=flat;
                remain-=n;px=0;
            }
        }
        return;
    }
    if((op&0xfc)!=0x64){
        // Untextured sprite/fill: intersect with the drawing clip once.
        const I cx0=I(env[3]&1023),cx1=I(env[4]&1023);
        const I cy0=I((env[3]>>10)&511),cy1=I((env[4]>>10)&511);
        const I iStart=std::max(x,cx0),iEnd=std::min(x+w-1,cx1);
        const I jStart=std::max(y,cy0),jEnd=std::min(y+h-1,cy1);
        if(iStart>iEnd||jStart>jEnd)return;
        if(op==0x62){
            // Semi-transparent fill: paint() blends with env[1] mode.
            const U mode=(env[1]>>5)&3;
            const U f0=flat&31u,f1=(flat>>5)&31u,f2=(flat>>10)&31u;
            for(I j=jStart;j<=jEnd;j++){
                uint16_t* row=vram+j*1024;
                for(I i=iStart;i<=iEnd;i++){
                    U dst=row[i],out=0;
                    U b0=dst&31,c0;
                    if(mode==0)c0=b0/2+f0/2;else if(mode==1)c0=b0+f0;
                    else if(mode==2)c0=b0>f0?b0-f0:0;else c0=b0+f0/4;
                    out|=(c0>31?31:c0);
                    U b1=(dst>>5)&31,c1;
                    if(mode==0)c1=b1/2+f1/2;else if(mode==1)c1=b1+f1;
                    else if(mode==2)c1=b1>f1?b1-f1:0;else c1=b1+f1/4;
                    out|=(c1>31?31:c1)<<5;
                    U b2=(dst>>10)&31,c2;
                    if(mode==0)c2=b2/2+f2/2;else if(mode==1)c2=b2+f2;
                    else if(mode==2)c2=b2>f2?b2-f2:0;else c2=b2+f2/4;
                    out|=(c2>31?31:c2)<<10;
                    row[i]=uint16_t(out);
                }
            }
        }else{
            for(I j=jStart;j<=jEnd;j++){
                uint16_t* row=vram+j*1024;
                for(I i=iStart;i<=iEnd;i++)row[i]=flat;
            }
        }
        return;
    }
    for(I j=y;j<y+h;j++)for(I i=x;i<x+w;i++){
        if(op!=2 && (i<I(env[3]&1023)||i>I(env[4]&1023)||
            j<I((env[3]>>10)&511)||j>I((env[4]>>10)&511)))continue;
        uint16_t pixel=flat;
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
