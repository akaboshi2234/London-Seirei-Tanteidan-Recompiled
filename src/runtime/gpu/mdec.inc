// Synchronous 15-bit color macroblock path. Input words are consumed on DMA1.
U cursor,remaining,completion;
U token(){
    if(!remaining){fault=Address;bad=0x1f801820;return 0xfe00;}
    remaining--;
    U v=read(cursor&0x1ffffe,2);
    cursor+=2;
    return v;
}
void unpack(I* out,U qt){
    static constexpr unsigned char positions[64]={
        0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,
        12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
        35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
        58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
    U v=token();
    while(v==0xfe00 && !fault)v=token();
    if(fault)return;
    U scale=v>>10;
    for(U i=0;i<64;){
        I val=I(v<<22)>>22;
        I q=(table[qt+i/4]>>(8*(i%4)))&255;
        I coeff=!scale?val*2:!i?val*q:(val*q*I(scale)+4)>>3;
        out[scale?positions[i]:i]=coeff<-1024?-1024:coeff>1023?1023:coeff;
        v=token();
        i+=(v>>10)+1;
    }
    I tmp[64];
    for(I pass=0;pass<2;pass++){
        I *src=pass?tmp:out,*dst=pass?out:tmp;
        for(I y=0;y<8;y++)for(I x=0;x<8;x++){
            int64_t acc=0;
            for(I k=0;k<8;k++){
                I factor=int16_t(table[32+k*4+x/2]>>(16*(x%2)));
                acc+=int64_t(src[y+k*8])*factor;
            }
            dst[x+y*8]=I((acc+32767)>>16);
        }
    }
}
void decode(U mode){
    dma[6]=mode;
    if(!(mode&0x1000000))return;
    U words=(dma[5]&65535)*(dma[5]>>16);
    if((mdec>>27)!=7 || words%128 || words>0x80000){fault=Unknown;return;}
    U addr=dma[4];
    for(U i=0;i<words/128;i++){
        I data[6][64]={};
        for(U block=0;block<6;block++){
            unpack(data[block],block<2?16:0);
            if(fault)return;
        }
        for(I y=0;y<16;y++)for(I x=0;x<16;x++){
            I idx=y/2*8+x/2;
            I cr=data[0][idx],cb=data[1][idx];
            I luma=data[2+y/8*2+x/8][y%8*8+x%8];
            auto channel=[&](I offset)->U{
                I value=luma+128+(offset>>10);
                return value<0?0:value>255?31:value>>3;
            };
            U pixel=channel(1436*cr)|(channel(-352*cb-731*cr)<<5)|(channel(1815*cb)<<10);
            if(mdec&(1<<25))pixel|=32768;
            store(addr&0x1fffff,2,pixel);
            addr+=2;
        }
    }
    dma[6]&=~0x1000000;
    completion=count+64;
    if(dicr&(1u<<17))dicr|=1u<<25;
}
