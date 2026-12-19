// Rotation and perspective paths observed in the SLPS-01787 executable.
static I saturate(int64_t v,I low,I high){
    return v<low?low:v>high?high:I(v);
}
void transform(U command){
    const U fn=command&63;
    control[31]=0;
    for(U vertex=0;vertex<(fn==48?3u:1u);vertex++){
        I xyz[3]={int16_t(gte[vertex*2]),int16_t(gte[vertex*2]>>16),int16_t(gte[vertex*2+1])};
        int64_t z=0;
        for(U row=0;row<3;row++){
            int64_t sum=fn==18?0:int64_t(I(control[5+row]))*4096;
            for(U col=0;col<3;col++){
                U i=row*3+col;
                I factor=int16_t(control[i/2]>>(16*(i%2)));
                sum+=int64_t(factor)*xyz[col];
            }
            z=sum>>12;
            gte[25+row]=U(z);
            gte[9+row]=U(saturate(z,-32768,32767));
            if(I(gte[9+row])!=z)control[31]|=1u<<(24-row);
        }
        if(fn==18)break;
        gte[16]=gte[17];gte[17]=gte[18];gte[18]=gte[19];
        U depth=gte[19]=saturate(z,0,65535);
        if(z!=depth)control[31]|=1u<<18;
        U h=control[26]&65535,scale=0x1ffff;
        if(h<2*depth){
            U shift=std::countl_zero(depth)-16;
            U d=depth<<shift;
            I index=I((d-0x7fc0)>>7);
            I estimate=0x101+saturate(((0x40000/(index+0x100)+1)/2)-0x101,0,255);
            I correction=(0x2000080-I(d)*estimate)>>8;
            U reciprocal=(0x80+correction*estimate)>>8;
            U q=U((uint64_t(h<<shift)*reciprocal+0x8000)>>16);
            if(q<scale)scale=q;
        }else control[31]|=1u<<17;
        U pair=0;
        for(U i=0;i<2;i++){
            int64_t xy=(int64_t(I(gte[9+i]))*scale+I(control[24+i]))>>16;
            I screen=saturate(xy,-1024,1023);
            if(xy!=screen)control[31]|=1u<<(14-i);
            pair|=U(uint16_t(screen))<<(16*i);
        }
        gte[12]=gte[13];gte[13]=gte[14];gte[14]=gte[15]=pair;
        int64_t cue=int64_t(int16_t(control[27]))*scale+I(control[28]);
        gte[24]=U(cue);
        gte[8]=saturate(cue>>12,0,4096);
        if((cue>>12)!=gte[8])control[31]|=1u<<12;
    }
    if(control[31]&0x7f87e000)control[31]|=0x80000000;
}
