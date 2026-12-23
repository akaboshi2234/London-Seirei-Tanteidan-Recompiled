#pragma once
// Optional 60 fps presentation ("60 fps" in Settings -> Display).
//
// The emulated game keeps its own timing: one 60 Hz tick per host frame, with
// the picture redrawn every second tick (30 fps) in field and menu scenes and
// less often for some battle effects. This class never touches the emulated
// machine, the audio stream or the RGB buffer owned by the host. It only turns
// the sequence of pictures handed to the launcher into a 60 Hz display stream:
//
//   raw ticks:  A A B B C C ...
//   shown:      A A M(A,B) B M(B,C) C ...
//
// M(A,B) is the midpoint of a global camera pan/scroll. The pan vector is
// found by block matching the two frames; the midpoint is sampled from both
// frames at half the displacement (bilinear for odd shifts), which produces a
// real in-between position instead of a cross-fade ghost. Frames whose motion
// is not a global translation (dialogue text, static menus, sprite-only
// animation, scene cuts, fades) are passed through unchanged, so those scenes
// keep their original look and timing. When every tick brings a new picture the
// stream passes through untouched as well.
//
// Trade-off: while a pan is being interpolated the newest real frame is shown
// one tick later (16.7 ms), because the midpoint needs the next picture. The
// option is off by default; the raw frame stream (the host's RGB output) is
// identical whether the option is on or off.
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

namespace london60 {
struct Motion {
    int dx=0, dy=0;       // B(x,y) ~= A(x - dx, y - dy): content moved by (dx,dy)
    int best=0, zero=0;   // average luma error (0..255) at best vector / at (0,0)
    bool ok=false;
};

struct Smooth60 {
    static constexpr int height=240, maxWidth=560;
    static constexpr int kMaxX=12, kMaxY=8;
    int width=0;
    bool havePrev=false, lastWasNew=false, havePending=false;
    int holdRun=0;
    std::vector<unsigned char> prevRaw, pendingReal, out, lumA, lumB;

    void reset(){
        havePrev=false; havePending=false; lastWasNew=false; holdRun=0;
    }
    void prepare(int w){
        if(w==width)return;
        width=w;
        const size_t n=size_t(w)*height*3;
        prevRaw.resize(n); pendingReal.resize(n); out.resize(n);
        lumA.resize(size_t(w)*height); lumB.resize(size_t(w)*height);
        reset();
    }
    static void luma(const unsigned char* rgb,int w,std::vector<unsigned char>& lum){
        const int n=w*height;
        for(int i=0;i<n;i++){
            const unsigned char* p=rgb+size_t(i)*3;
            lum[i]=static_cast<unsigned char>((2*p[0]+5*p[1]+p[2])>>3);
        }
    }
    // Average absolute luma error on a sampling grid for vector (dx,dy).
    // Tenths of a luma level are returned to avoid divisions in the search.
    template<int step>
    static int sad(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,
                   int w,int dx,int dy){
        int total=0, count=0;
        for(int y=12;y<height-12;y+=step){
            const unsigned char* ra=&a[size_t(y)*w];
            const unsigned char* rb=&b[size_t(y+dy)*w];
            for(int x=16;x<w-16;x+=step){
                int d=int(ra[x])-int(rb[x+dx]);
                total+=d<0?-d:d;
                ++count;
            }
        }
        return count?int(total*10/count):0;
    }
    Motion detect(const unsigned char* frameA,const unsigned char* frameB,int w){
        Motion m;
        prepare(w);
        luma(frameA,w,lumA);
        luma(frameB,w,lumB);
        const int zero=sad<4>(lumA,lumB,w,0,0);
        // Full integer search on a subsampled grid (odd pan steps included),
        // then a fine pass around the winner with the denser grid.
        int best=0x7fffffff,bx=0,by=0;
        for(int dy=-kMaxY;dy<=kMaxY;dy++)
            for(int dx=-kMaxX;dx<=kMaxX;dx++){
                const int v=sad<8>(lumA,lumB,w,dx,dy);
                if(v<best || (v==best && (std::abs(dx)+std::abs(dy))<(std::abs(bx)+std::abs(by)))){
                    best=v;bx=dx;by=dy;
                }
            }
        const int cx=bx,cy=by;
        for(int dy=std::max(-kMaxY,cy-1);dy<=std::min(kMaxY,cy+1);dy++)
            for(int dx=std::max(-kMaxX,cx-1);dx<=std::min(kMaxX,cx+1);dx++){
                const int v=sad<4>(lumA,lumB,w,dx,dy);
                if(v<best || (v==best && (std::abs(dx)+std::abs(dy))<(std::abs(bx)+std::abs(by)))){
                    best=v;bx=dx;by=dy;
                }
            }
        m.dx=bx;m.dy=by;m.best=best;m.zero=zero;
        // A genuine pan matches tightly in the new position and is clearly
        // better than leaving the frame in place. Scene cuts, fades and
        // local sprite animation fail one of the two checks.
        m.ok=(bx||by) && best<=80 /* <=8.0 avg */ &&
             (zero-best)>=10 /* >=1.0 avg */ && (zero-best)*4>=zero;
        return m;
    }
    static inline int tap(const unsigned char* src,int w,int x,int y,int c){
        return src[(size_t(y)*w+size_t(x))*3+size_t(c)];
    }
    static inline int floorHalf(int v){return v>=0?v/2:-((-v+1)/2);}
    static inline int lerpH(const unsigned char* src,int w,int sx2,int y,int c){
        const int x0=floorHalf(sx2), fx=sx2-2*x0;
        const int x1=std::min(x0+1,w-1);
        const unsigned char* p=src+(size_t(y)*w+size_t(x0))*3+c;
        return fx?((int(p[0])+int(src[(size_t(y)*w+size_t(x1))*3+c])+1)>>1):int(p[0]);
    }
    static inline int bilinear(const unsigned char* src,int w,int sx2,int sy2,int c){
        const int y0=floorHalf(sy2), fy=sy2-2*y0;
        const int y1=std::min(y0+1,height-1);
        const int a=lerpH(src,w,sx2,y0,c), b=lerpH(src,w,sx2,y1,c);
        return fy?((a+b+1)>>1):a;
    }
    // out(X,Y) = midpoint between A and B for the pan vector (dx,dy):
    //   A sampled at (X - dx/2, Y - dy/2); B sampled at (X + dx/2, Y + dy/2).
    // Both samples describe the same in-between position; averaging them
    // hides temporal dither and covers the border where one frame runs out.
    // Even shifts (the common 2/4 px scroll) copy two exact pixels; odd
    // shifts interpolate along the axis that is fractional.
    void midpoint(const unsigned char* A,const unsigned char* B,int w,int dx,int dy,
                  unsigned char* dst){
        const int maxX2=2*(w-1), maxY2=2*(height-1);
        const bool xEven=(dx&1)==0, yEven=(dy&1)==0;
        for(int y=0;y<height;y++){
            const int ay2=2*y-dy, by2=2*y+dy;
            const bool ayOk=ay2>=0 && ay2<=maxY2;
            const bool byOk=by2>=0 && by2<=maxY2;
            const int ay0=floorHalf(ay2), by0=floorHalf(by2);
            for(int x=0;x<w;x++){
                const int ax2=2*x-dx, bx2=2*x+dx;
                const bool aOk=ayOk && ax2>=0 && ax2<=maxX2;
                const bool bOk=byOk && bx2>=0 && bx2<=maxX2;
                unsigned char* p=dst+(size_t(y)*w+size_t(x))*3;
                if(xEven && yEven){
                    const int ax=floorHalf(ax2), bx=floorHalf(bx2);
                    if(aOk&&bOk){
                        const unsigned char* pa=A+(size_t(ay0)*w+size_t(ax))*3;
                        const unsigned char* pb=B+(size_t(by0)*w+size_t(bx))*3;
                        p[0]=static_cast<unsigned char>((pa[0]+pb[0]+1)>>1);
                        p[1]=static_cast<unsigned char>((pa[1]+pb[1]+1)>>1);
                        p[2]=static_cast<unsigned char>((pa[2]+pb[2]+1)>>1);
                    }else if(aOk){
                        memcpy(p,A+(size_t(ay0)*w+size_t(ax))*3,3);
                    }else if(bOk){
                        memcpy(p,B+(size_t(by0)*w+size_t(bx))*3,3);
                    }else{
                        const int nx=std::clamp(ax,0,w-1), ny=std::clamp(ay0,0,height-1);
                        for(int c=0;c<3;c++)p[c]=static_cast<unsigned char>(tap(A,w,nx,ny,c));
                    }
                }else if(aOk&&bOk){
                    for(int c=0;c<3;c++)
                        p[c]=static_cast<unsigned char>((bilinear(A,w,ax2,ay2,c)+bilinear(B,w,bx2,by2,c)+1)>>1);
                }else if(aOk){
                    for(int c=0;c<3;c++)p[c]=static_cast<unsigned char>(bilinear(A,w,ax2,ay2,c));
                }else if(bOk){
                    for(int c=0;c<3;c++)p[c]=static_cast<unsigned char>(bilinear(B,w,bx2,by2,c));
                }else{
                    const int nx=std::clamp(floorHalf(ax2),0,w-1), ny=std::clamp(ay0,0,height-1);
                    for(int c=0;c<3;c++)p[c]=static_cast<unsigned char>(tap(A,w,nx,ny,c));
                }
            }
        }
    }
    // Feed one raw host picture for the current tick. Returns the picture to
    // display; it is either `frame` itself or the internal midpoint buffer,
    // which stays valid until the next call.
    const unsigned char* push(const unsigned char* frame,int w){
        if(w<320 || w>maxWidth){ reset(); return frame; }
        prepare(w);
        const size_t bytes=size_t(w)*height*3;
        if(!havePrev){
            memcpy(prevRaw.data(),frame,bytes);
            havePrev=true; lastWasNew=true; holdRun=0; havePending=false;
            return frame;
        }
        const bool same=!memcmp(prevRaw.data(),frame,bytes);
        const unsigned char* result=frame;
        if(same){
            if(havePending){
                memcpy(out.data(),pendingReal.data(),bytes);
                havePending=false; result=out.data();
            }
            ++holdRun; lastWasNew=false;
        }else{
            bool interpolated=false;
            if(!lastWasNew && holdRun==1){
                Motion m=detect(prevRaw.data(),frame,w);
                if(m.ok){
                    midpoint(prevRaw.data(),frame,w,m.dx,m.dy,out.data());
                    memcpy(pendingReal.data(),frame,bytes);
                    havePending=true; interpolated=true; result=out.data();
                }
            }
            if(!interpolated)havePending=false;
            holdRun=0; lastWasNew=true;
        }
        memcpy(prevRaw.data(),frame,bytes);
        return result;
    }
};
} // namespace london60
