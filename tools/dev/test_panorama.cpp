// c++ -std=c++20 -O1 -Ibuild-linux/private/generated tools/dev/test_panorama.cpp -o test_panorama
// The test uses only the GPU. A program.inc containing "int step(){return Missing;}"
// on the include path also works; no disc, game data or save is required.
#include "../../src/runtime/cpu/program.cpp"
#include <cassert>

static void testPage(int page,int height){
    auto m=std::make_unique<Machine>();
    view_begin(m.get(),320,height);
    // Nine resident, black blocks. Camera (239,200) leaves 72 map rows on
    // either side of the original view. Start at the first strip transfer.
    auto put=[&](int a,U v){std::memcpy(m->ram+a,&v,4);};
    constexpr U map=0x13d628;
    put(0xaa8b0,0x80000000|map);put(0xaa8b4,0x80010000);
    put(0x10004,3|(3<<16));put(map+20,239|(200<<16));
    for(int i=0;i<9;i++)m->ram[map+i]=m->ram[map+10+i]=i;
    m->packet[1]=U(page*240)<<16;m->packet[2]=(56<<16)|16;
    assert(panorama.background(*m,page));
    panorama.strips=38;
    m->display=page*240<<10;
    m->env[3]=m->display;m->env[4]=m->display+(239<<10)+319;
    m->env[5]=160|((page*240+120)<<11);
    auto xy=[](int x,int y)->U{return uint16_t(x-160)|(U(uint16_t(y-120))<<16);};
    // The field characters are layered POLY_FT4s, including mirrored quads.
    auto quad=[&](U color,U tpage,int x,int y,int w){
        for(U v:{color,xy(x,y),0x78000000u,xy(x+w,y),tpage<<16,
                 xy(x,y+12),0u,xy(x+w,y+12),0u})m->gp0(v);
    };
    m->vram[320]=1;m->vram[0x78001]=31; // 4-bit indexed red
    m->vram[512]=0x83e0;                 // direct green, semi-transparent bit
    quad(0x2c808080,5,20,-40,12);
    quad(0x2d000000,0x108,44,270,-12);
    quad(0x2c808080,5,54,-6,12);
    quad(0x2e808080,0x108,54,235,12);
    m->env[1]=0x108;
    for(U v:{0x65000000u,xy(70,240),0u,0x10001u})m->gp0(v);
    for(U v:{0x60010101u,0xff88ff5fu,0x00f00010u})m->gp0(v); // final mask
    std::vector<uint8_t> rgb(320*height*3);
    assert(view_rgb(m.get(),rgb.data(),320,height)==1);
    int top=(height-240)/2;
    auto pixel=[&](int x,int y,int k){return rgb[3*((top+y)*320+x)+k];};
    assert(pixel(60,0,0)==255 && pixel(60,239,1)==15*255/31);
    if(top>=40){
        assert(pixel(24,-36,0)==255 && pixel(24,-36,1)==0);
        assert(pixel(36,274,1)==255 && pixel(36,274,0)==0);
        assert(pixel(60,-1,0)==255);
    }
    assert(pixel(60,240,1)==15*255/31 && pixel(70,240,1)==255);
    view_begin(nullptr,0,0);
}
int main(){
    for(int h:{711,800,241})for(int page:{0,1})testPage(page,h);
    std::puts("PASS portrait map quads, seams, blending and sprites on both pages");
}
