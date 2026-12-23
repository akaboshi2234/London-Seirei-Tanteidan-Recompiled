// 24 ADPCM voices. Interpolation and envelope timing are approximations.
struct Voice {
    U addr, phase, flags, stage, wait;
    I history, older, level, samples[28];
} voices[24];

U soundReg(U n) const {return spu[n]|(U(spu[n+1])<<8);}
void setSoundReg(U n,U v){spu[n]=uint8_t(v);spu[n+1]=uint8_t(v>>8);}
static I clip(I v){return v<-32768?-32768:v>32767?32767:v;}
void adpcm(Voice& v,U base){
    static constexpr I coeff[5][2]={{0,0},{60,0},{115,-52},{98,-55},{122,-60}};
    U a=v.addr&0x7fff0;
    U shift=audioRam[a]&15, filter=audioRam[a]>>4;
    if(shift>12)shift=9;
    if(filter>4)filter=0;
    v.flags=audioRam[a+1];
    if(v.flags&4)setSoundReg(base+14,a>>3);
    for(U i=0;i<28;i++){
        U nibble=audioRam[a+2+i/2]>>(4*(i%2));
        I raw=(I(nibble<<28)>>28)*4096;
        I predicted=(v.history*coeff[filter][0]+v.older*coeff[filter][1]+32)>>6;
        v.older=v.history;
        v.history=clip((raw>>shift)+predicted);
        v.samples[i]=v.history;
    }
}
void key(U reg,U mask){
    U first=reg&2?16:0;
    for(U i=first;i<first+16 && i<24;i++){
        if(!(mask&(1u<<(i-first))))continue;
        Voice& v=voices[i];
        if(reg&4){
            if(v.stage){v.stage=4;v.wait=0;}
        }else{
            v={};v.stage=1;v.addr=soundReg(i*16+6)*8;
            adpcm(v,i*16);
        }
    }
}
void envelope(Voice& v,U lo,U hi){
    if(v.wait){v.wait--;return;}
    U shift=0,step=0;bool down=false,exp=false;
    switch(v.stage){
        case 1:shift=(lo>>10)&31;step=(lo>>8)&3;exp=lo&0x8000;break;
        case 2:shift=(lo>>4)&15;down=exp=true;break;
        case 3:shift=(hi>>8)&31;step=(hi>>6)&3;down=hi&0x4000;exp=hi&0x8000;break;
        case 4:shift=hi&31;exp=hi&32;down=true;break;
        default:return;
    }
    U delay=shift>11?1u<<(shift-11):1u;
    I delta=(down?I(step)-8:7-I(step))*I(shift<11?1u<<(11-shift):1u);
    if(exp && down)delta=(delta*v.level)>>15;
    if(exp && !down && v.level>0x6000)delay*=4;
    v.wait=delay-1;
    v.level+=delta;
    if(v.level>=32767){v.level=32767;if(v.stage==1)v.stage=2;}
    if(v.level<=0){v.level=0;if(v.stage==4)v.stage=0;}
    if(v.stage==2 && U(v.level)<=((lo&15)+1)*2048)v.stage=3;
}
void mix(int16_t* stereo,U frames){
    // Guest code does not run while a frame is mixed, so SPU registers
    // (ADSR, volume, pitch) and the active voice list are constant for the
    // whole call; write back the current-level register once per voice.
    U lo[24],hi[24],pitch[24],lastLevel[24];
    I vol[24][2];
    int active[24],activeN=0;
    I master[2]={
        I(soundReg(0x180)<<17)>>17,
        I(soundReg(0x182)<<17)>>17,
    };
    for(U i=0;i<24;i++){
        Voice& v=voices[i];
        if(!v.stage)continue;
        U base=i*16;
        active[activeN++]=int(i);
        lo[i]=soundReg(base+8);hi[i]=soundReg(base+10);
        vol[i][0]=I(soundReg(base)<<17)>>17;
        vol[i][1]=I(soundReg(base+2)<<17)>>17;
        pitch[i]=soundReg(base+4)&0x3fff;
        lastLevel[i]=U(v.level);
    }
    for(U j=0;j<frames;j++){
        I channels[2]={};
        for(int ai=0;ai<activeN;ai++){
            U i=U(active[ai]);
            Voice& v=voices[i];
            if(!v.stage)continue;
            U base=i*16;
            if(v.phase>=28*4096){
                v.phase-=28*4096;
                if(v.flags&1){
                    if(!(v.flags&2)){v.stage=0;lastLevel[i]=0;continue;}
                    v.addr=soundReg(base+14)*8;
                }else v.addr+=16;
                adpcm(v,base);
            }
            envelope(v,lo[i],hi[i]);
            lastLevel[i]=U(v.level);
            U k=v.phase>>12, frac=v.phase&4095;
            I sample=v.samples[k];
            if(k<27)sample+=((v.samples[k+1]-sample)*I(frac))>>12;
            sample=(sample*v.level)>>15;
            channels[0]+=(sample*vol[i][0])>>14;
            channels[1]+=(sample*vol[i][1])>>14;
            v.phase+=pitch[i];
        }
        *stereo++=int16_t(clip(I((int64_t(channels[0])*master[0])>>16)));
        *stereo++=int16_t(clip(I((int64_t(channels[1])*master[1])>>16)));
    }
    for(int ai=0;ai<activeN;ai++){
        U i=U(active[ai]);
        setSoundReg(i*16+12,lastLevel[i]);
    }
}
