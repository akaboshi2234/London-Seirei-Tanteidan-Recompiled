    struct Touch { float x,y; int mask; const char* name; int action; float w,h; };
    static constexpr Touch touchPortrait[]{
        {.11,.10,0,"REW",2,.167,.093},{.37,.10,2048,"START",0,.167,.093},
        {.63,.10,0,"PAUSE",1,.167,.093},{.89,.10,0,"FF",3,.167,.093},
        {.833,.733,16,"T",0,.148,.148},{.685,.8125,64,"X",0,.148,.148},
        {.88,.8625,32,"O",0,.198,.198}};
    static constexpr Touch touchLandscape[]{
        {.11,.10,0,"REW",2,.167,.093},{.37,.10,2048,"START",0,.167,.093},
        {.63,.10,0,"PAUSE",1,.167,.093},{.89,.10,0,"FF",3,.167,.093},
        {.84,.40,16,"T",0,.148,.148},{.76,.65,64,"X",0,.148,.148},
        {.88,.83,32,"O",0,.198,.198}};
    struct TouchSet { const Touch* items; int count; };
    TouchSet touchLayout(){ return touchAspect<1.f ? TouchSet{touchPortrait,int(std::size(touchPortrait))}
                                                  : TouchSet{touchLandscape,int(std::size(touchLandscape))}; }
    std::map<SDL_FingerID,int> fingers;
    SDL_FingerID stickFinger=0;
    bool stickActive=false;
    float stickOriginX=0,stickOriginY=0,stickX=0,stickY=0;
    bool gameScreen=false; // The game screen, including the title/attract loop.
    bool touchRewind=false,touchFast=false;
    float touchAspect=.45f;
    bool touchVisibleFor(bool padConnected){ return touchOn && !padConnected; }
    // A connected controller owns the input: the touch overlay disappears.
    bool touchVisible(){ return touchVisibleFor(pad!=nullptr); }
    SDL_FRect touchBox(Touch c){
        float scale=useTouchSize?touchSize/100.f:1.f;
        const float ux=std::min(1.f,1.f/std::max(.01f,touchAspect));
        const float uy=std::min(1.f,std::max(.01f,touchAspect));
        float halfW=c.w*scale*ux*.5f,halfH=c.h*scale*uy*.5f;
        float cy=std::clamp(c.y+(useTouchY?touchY:0)*.01f,halfH+.01f,1-halfH-.01f);
        return {c.x-halfW,cy-halfH,2*halfW,2*halfH};
    }
    // The left half is a floating analog stick: it appears where the finger
    // touches and maps the drag to the eight directional bits (with the same
    // dead zone setting used by real gamepads).
    void stickMask(float dx,float dy,int& mask){
        mask=0;
        const float radius=.16f*(useTouchSize?touchSize/100.f:1.f);
        const float dz=radius*dead/100.f;
        if(dx<-dz)mask|=32768; else if(dx>dz)mask|=8192;
        if(dy<-dz)mask|=4096; else if(dy>dz)mask|=16384;
    }
    void touchEvent(SDL_Event& e){
        if(e.type==SDL_EVENT_FINGER_UP || e.type==SDL_EVENT_FINGER_CANCELED){
            if(stickActive && e.tfinger.fingerID==stickFinger){stickActive=false;stickFinger=0;}
            fingers.erase(e.tfinger.fingerID);
        }
        if((playing||gameScreen) && (e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_FINGER_MOTION)){
            SDL_FPoint pos{e.tfinger.x,e.tfinger.y};
            if(stickActive && e.tfinger.fingerID==stickFinger){
                stickX=pos.x;stickY=pos.y;
                int mask=0;stickMask(stickX-stickOriginX,stickY-stickOriginY,mask);
                fingers[stickFinger]=mask;
                return;
            }
            auto& mask=fingers[e.tfinger.fingerID];mask=0;
            auto set=touchLayout();
            for(int bi=0;bi<set.count;bi++){
                const auto& c=set.items[bi];
                if(!touchVisible())continue;
                auto bounds=touchBox(c);
                if(!SDL_PointInRectFloat(&pos,&bounds))continue;
                if(c.mask)mask|=c.mask;
                else if(e.type==SDL_EVENT_FINGER_DOWN){
                    if(c.action==2)touchRewind=!touchRewind;
                    else if(c.action==3)touchFast=!touchFast;
                    else if(c.action==1)pause();
                }
                return;
            }
            if(e.type==SDL_EVENT_FINGER_DOWN && touchVisible() && pos.x<.5f){
                stickFinger=e.tfinger.fingerID;stickActive=true;
                stickOriginX=stickX=pos.x;stickOriginY=stickY=pos.y;
                mask=0;
            }
        }
        if(e.type==SDL_EVENT_WILL_ENTER_BACKGROUND && playing)pause();
        if(!playing && !gameScreen){fingers.clear();stickActive=false;stickFinger=0;touchRewind=false;touchFast=false;}
    }
    void fillCircle(float cx,float cy,float r,Uint8 rr,Uint8 gg,Uint8 bb,Uint8 aa){
        const int n=24;
        SDL_Vertex v[25];int idx[24*3];
        auto color=[&](Uint8 r,Uint8 g,Uint8 b,Uint8 a){return SDL_FColor{r/255.f,g/255.f,b/255.f,a/255.f};};
        v[0]={{cx,cy},color(rr,gg,bb,aa),{0,0}};
        for(int i=0;i<n;++i){
            const float a=6.2831853f*i/n;
            v[i+1]={{cx+cosf(a)*r,cy+sinf(a)*r},color(rr,gg,bb,aa),{0,0}};
        }
        for(int i=0;i<n;++i){idx[i*3]=0;idx[i*3+1]=i+1;idx[i*3+2]=(i+1)%n+1;}
        SDL_RenderGeometry(renderer,nullptr,v,n+1,idx,n*3);
    }
    void touchDraw(int ox,int oy,int w,int h){
        gameScreen=true;
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderScale(renderer,2,2);
        const int alpha=useTouchAlpha?touchAlpha:82;
        const float a=alpha/100.f;
        auto circle=[&](float cx,float cy,float r,Uint8 R,Uint8 G,Uint8 B,float A){
            fillCircle(cx,cy,r,R,G,B,Uint8(std::clamp(A,0.f,1.f)*255.f));
        };
        auto line=[&](float x0,float y0,float x1,float y1,Uint8 R,Uint8 G,Uint8 B,float A){
            SDL_SetRenderDrawColor(renderer,R,G,B,Uint8(std::clamp(A,0.f,1.f)*255.f));
            SDL_RenderLine(renderer,x0,y0,x1,y1);
            SDL_RenderLine(renderer,x0,y0+1,x1,y1+1);
        };
        auto set=touchLayout();
        for(int bi=0;bi<set.count;bi++){
            const auto& c=set.items[bi];
            if(!touchVisible())continue;
            auto area=touchBox(c);
            SDL_FRect box{(ox+w*area.x)/2.f,(oy+h*area.y)/2.f,w*area.w/2.f,h*area.h/2.f};
            const float cx=box.x+box.w*.5f,cy=box.y+box.h*.5f;
            const bool on=(c.action==2&&touchRewind)||(c.action==3&&touchFast);
            const bool gold=(c.mask==32);
            const Uint8 lr=gold?255:(on?255:240),lg=gold?216:(on?214:230),lb=gold?150:(on?150:210);
            const bool pill=c.w>c.h*1.15f;
            const float r=pill?box.h*.5f:std::min(box.w,box.h)*.5f;
            if(pill){
                const float x0=box.x+box.h*.5f,x1=box.x+box.w-box.h*.5f;
                SDL_SetRenderDrawColor(renderer,lr,lg,lb,Uint8(std::clamp(.62f*a,0.f,1.f)*255.f));
                SDL_FRect mid{x0,cy-r,x1-x0,r*2.f};SDL_RenderFillRect(renderer,&mid);
                circle(x0,cy,r,lr,lg,lb,.62f*a);circle(x1,cy,r,lr,lg,lb,.62f*a);
                SDL_SetRenderDrawColor(renderer,15,28,42,Uint8(std::clamp(.72f*a,0.f,1.f)*255.f));
                SDL_FRect im{x0,cy-r*.93f,x1-x0,r*1.86f};SDL_RenderFillRect(renderer,&im);
                circle(x0,cy,r*.93f,15,28,42,.72f*a);circle(x1,cy,r*.93f,15,28,42,.72f*a);
            }else{
                circle(cx,cy,r,lr,lg,lb,.62f*a);
                circle(cx,cy,r*.93f,15,28,42,.72f*a);
            }
            const float ir=r*(pill?.46f:.42f);
            if(c.mask==2048){ // START
                const float lh=r*.56f,lw=lh*.62f,gap=lw*.28f;
                const float total=5*lw+4*gap;
                float x=cx-total*.5f;
                const float y0=cy-lh*.5f;
                for(char ch:std::string_view("START")){
                    auto L=[&](float ax,float ay,float bx,float by){line(x+ax*lw,y0+ay*lh,x+bx*lw,y0+by*lh,lr,lg,lb,1.f);};
                    if(ch=='S'){L(1,0,0,0);L(0,0,0,.5f);L(0,.5f,1,.5f);L(1,.5f,1,1);L(1,1,0,1);}
                    else if(ch=='T'){L(0,0,1,0);L(.5f,0,.5f,1);}
                    else if(ch=='A'){L(0,1,.5f,0);L(.5f,0,1,1);L(.2f,.62f,.8f,.62f);}
                    else if(ch=='R'){L(0,1,0,0);L(0,0,1,0);L(1,0,1,.5f);L(1,.5f,0,.5f);L(.5f,.5f,1,1);}
                    x+=lw+gap;
                }
            }else if(c.action==2||c.action==3){
                const float dir=c.action==2?-1.f:1.f;
                const float aw=ir*.62f,ah=ir*.82f,gap=aw*.28f;
                for(float k:{-.5f,.5f}){
                    const float tx=cx+k*(aw+gap)+dir*aw*.5f;
                    const float bx=cx+k*(aw+gap)-dir*aw*.5f;
                    SDL_Vertex v[3]={{{tx,cy},{lr/255.f,lg/255.f,lb/255.f,1}},
                                     {{bx,cy-ah},{lr/255.f,lg/255.f,lb/255.f,1}},
                                     {{bx,cy+ah},{lr/255.f,lg/255.f,lb/255.f,1}}};
                    SDL_RenderGeometry(renderer,nullptr,v,3,nullptr,0);
                }
                const float barx=cx-dir*(aw+gap)*.64f;
                const float barw=std::max(1.5f,ir*.16f);
                SDL_SetRenderDrawColor(renderer,lr,lg,lb,Uint8(255*a));
                SDL_FRect bar{barx-barw*.5f,cy-ah,barw,ah*2.f};
                SDL_RenderFillRect(renderer,&bar);
            }else if(c.action==1){ // Pause
                SDL_SetRenderDrawColor(renderer,lr,lg,lb,Uint8(255*a));
                const float bw=std::max(2.5f,ir*.30f),bh=ir*.95f;
                SDL_FRect b1{cx-ir*.52f-bw*.5f,cy-bh,bw,bh*2.f};
                SDL_FRect b2{cx+ir*.52f-bw*.5f,cy-bh,bw,bh*2.f};
                SDL_RenderFillRect(renderer,&b1);SDL_RenderFillRect(renderer,&b2);
            }else if(c.mask==32){ // Circle
                circle(cx,cy,ir,lr,lg,lb,.95f);
                circle(cx,cy,ir*.68f,15,28,42,.95f);
            }else if(c.mask==64){ // Cross
                const float d=ir*.72f;
                line(cx-d,cy-d,cx+d,cy+d,lr,lg,lb,1.f);
                line(cx+d,cy-d,cx-d,cy+d,lr,lg,lb,1.f);
            }else if(c.mask==16){ // Triangle
                auto tri=[&](float s,Uint8 R,Uint8 G,Uint8 B){
                    SDL_Vertex v[3]={{{cx,cy-s},{R/255.f,G/255.f,B/255.f,1}},
                                     {{cx+s*.95f,cy+s*.72f},{R/255.f,G/255.f,B/255.f,1}},
                                     {{cx-s*.95f,cy+s*.72f},{R/255.f,G/255.f,B/255.f,1}}};
                    SDL_RenderGeometry(renderer,nullptr,v,3,nullptr,0);
                };
                tri(ir*1.1f,lr,lg,lb);
                tri(ir*.62f,15,28,42);
            }
        }
        if(touchVisible() && stickActive){
            const float radius=.16f*h*(useTouchSize?touchSize/100.f:1.f);
            float dx=stickX-stickOriginX,dy=stickY-stickOriginY;
            const float len=sqrtf(dx*dx+dy*dy);
            if(len>radius*.999f){dx*=radius/len;dy*=radius/len;}
            const float cx=(ox+w*stickOriginX)/2.f,cy=(oy+h*stickOriginY)/2.f;
            const float kx=(ox+w*(stickOriginX+dx))/2.f,ky=(oy+h*(stickOriginY+dy))/2.f;
            circle(cx,cy,radius/2.f,15,28,42,.55f*a);
            circle(cx,cy,radius*.42f/2.f,240,230,210,.55f*a);
            circle(kx,ky,radius*.42f/2.f,255,245,220,.85f*a);
        }
        SDL_SetRenderScale(renderer,1,1);
    }

    void verifyTouch(){
        int oldSize=touchSize,oldY=touchY,oldDead=dead;
        bool oldOn=touchOn,oldSizeOn=useTouchSize,oldAlphaOn=useTouchAlpha,oldYOn=useTouchY;
        float oldAspect=touchAspect;touchAspect=.45f;
        SDL_Gamepad* oldPad=pad;pad=nullptr;
        touchOn=useTouchSize=useTouchY=true;
        if(touchVisibleFor(true))throw std::runtime_error("Touch visible with pad");
        if(!touchVisibleFor(false))throw std::runtime_error("Touch hidden without pad");
        for(float aspect:{.45f,2.22f}){
            touchAspect=aspect;
            for(int sizePct:{65,100,105})for(int shift:{-12,0,7}){
                touchSize=sizePct;touchY=shift;
                auto set=touchLayout();
                for(int bi=0;bi<set.count;bi++){
                    const auto& c=set.items[bi];
                    auto box=touchBox(c);
                    if(box.x<0 || box.y<0 || box.x+box.w>1 || box.y+box.h>1)
                        throw std::runtime_error("Touch bounds");
                    for(int bj=0;bj<set.count;bj++){
                        const auto& d=set.items[bj];
                        auto other=touchBox(d);
                        if(c.mask!=d.mask && SDL_HasRectIntersectionFloat(&box,&other))
                            throw std::runtime_error("Touch overlap");
                    }
                    playing=true;fingers.clear();stickActive=false;stickFinger=0;
                    SDL_Event e{};
                    e.type=SDL_EVENT_FINGER_DOWN;
                    e.tfinger.fingerID=0;e.tfinger.x=box.x+box.w*.5f;e.tfinger.y=box.y+box.h*.5f;
                    touchEvent(e);
                    if(c.mask ? fingers.at(0)!=c.mask : (c.action==1 ? playing : !playing))
                        throw std::runtime_error("Touch mapping");
                    if(c.action==2)touchRewind=false;
                    if(c.action==3)touchFast=false;
                    e.type=SDL_EVENT_FINGER_UP;
                    touchEvent(e);
                    if(!fingers.empty())throw std::runtime_error("Touch release");
                }
            }
        }
        for(float aspect:{.45f,2.22f}){
            touchAspect=aspect;
            touchSize=100;useTouchSize=useTouchY=useTouchAlpha=false;dead=15;touchOn=true;playing=true;
            fingers.clear();stickActive=false;stickFinger=0;
            auto finger=[&](SDL_EventType type,float x,float y,SDL_FingerID id=7){
                SDL_Event e{};e.type=type;e.tfinger.fingerID=id;e.tfinger.x=x;e.tfinger.y=y;touchEvent(e);
            };
            finger(SDL_EVENT_FINGER_DOWN,.25f,.75f);
            if(!stickActive||!fingers.contains(7))throw std::runtime_error("Touch stick start");
            finger(SDL_EVENT_FINGER_MOTION,.40f,.75f);
            if(fingers.at(7)!=8192)throw std::runtime_error("Touch stick right");
            finger(SDL_EVENT_FINGER_MOTION,.10f,.75f);
            if(fingers.at(7)!=32768)throw std::runtime_error("Touch stick left");
            finger(SDL_EVENT_FINGER_MOTION,.40f,.60f);
            if(fingers.at(7)!=(8192|4096))throw std::runtime_error("Touch stick diagonal");
            finger(SDL_EVENT_FINGER_UP,.40f,.60f);
            if(stickActive||!fingers.empty())throw std::runtime_error("Touch stick release");
            finger(SDL_EVENT_FINGER_DOWN,.65f,.45f);
            if(stickActive||fingers[7]!=0)throw std::runtime_error("Touch stick outside left half");
            finger(SDL_EVENT_FINGER_UP,.65f,.45f);
            playing=true;touchOn=false;
            finger(SDL_EVENT_FINGER_DOWN,.25f,.75f);
            if(stickActive||fingers[7]!=0)throw std::runtime_error("Hidden touch stick");
            finger(SDL_EVENT_FINGER_DOWN,.5f,.12f);
            if(!playing)throw std::runtime_error("Hidden touch still paused");
            finger(SDL_EVENT_FINGER_UP,.5f,.12f);
            touchOn=true;
        }
        touchOn=oldOn;useTouchSize=oldSizeOn;useTouchAlpha=oldAlphaOn;useTouchY=oldYOn;
        playing=false;touchSize=oldSize;touchY=oldY;dead=oldDead;touchAspect=oldAspect;pad=oldPad;
        std::cout<<"PASS touch buttons, floating stick, bounds, mapping and release\n";
    }
