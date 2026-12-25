    struct Touch { float x,y; int mask; const char* name; };
    static constexpr Touch touchButtons[]{
        {.86,.52,16,"T"},{.86,.84,64,"X"},{.78,.68,128,"[]"},{.94,.68,32,"O"},
        {.42,.82,256,"SEL"},{.58,.82,2048,"START"},{.50,.12,0,"II"},
        {.07,.18,4,"L1"},{.2,.18,1,"L2"},{.8,.18,2,"R2"},{.93,.18,8,"R1"}};
    std::map<SDL_FingerID,int> fingers;
    SDL_FingerID stickFinger=0;
    bool stickActive=false;
    float stickOriginX=0,stickOriginY=0,stickX=0,stickY=0;
    bool gameScreen=false; // The game screen, including the title/attract loop.
    bool touchVisibleFor(bool padConnected){ return touchOn && !padConnected; }
    // A connected controller owns the input: the touch overlay disappears.
    bool touchVisible(){ return touchVisibleFor(pad!=nullptr); }
    SDL_FRect touchBox(Touch c){
        float scale=useTouchSize?touchSize/100.f:1.f;
        float halfW=.038f*scale,halfH=.07f*scale;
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
            for(auto c:touchButtons){
                if(!touchVisible())continue;
                auto bounds=touchBox(c);
                if(!SDL_PointInRectFloat(&pos,&bounds))continue;
                if(c.mask)mask|=c.mask;
                else if(e.type==SDL_EVENT_FINGER_DOWN)pause();
                return;
            }
            if(e.type==SDL_EVENT_FINGER_DOWN && touchVisible() && pos.x<.5f){
                stickFinger=e.tfinger.fingerID;stickActive=true;
                stickOriginX=stickX=pos.x;stickOriginY=stickY=pos.y;
                mask=0;
            }
        }
        if(e.type==SDL_EVENT_WILL_ENTER_BACKGROUND && playing)pause();
        if(!playing && !gameScreen){fingers.clear();stickActive=false;stickFinger=0;}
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
        for(auto c:touchButtons){
            if(!touchVisible())continue;
            auto area=touchBox(c);
            SDL_FRect box{(ox+w*area.x)/2.f,(oy+h*area.y)/2.f,w*area.w/2.f,h*area.h/2.f};
            SDL_SetRenderDrawColor(renderer,15,25,50,Uint8(160*alpha/100));
            SDL_RenderFillRect(renderer,&box);
            SDL_SetRenderDrawColor(renderer,255,255,255,Uint8(255*alpha/100));
            SDL_RenderRect(renderer,&box);
            SDL_RenderDebugText(renderer,(ox+w*c.x)/2.f-4*SDL_strlen(c.name),(oy+h*c.y)/2.f-4,c.name);
        }
        if(stickActive && touchVisible()){
            const float radius=.16f*h*(useTouchSize?touchSize/100.f:1.f);
            float dx=stickX-stickOriginX,dy=stickY-stickOriginY;
            const float len=sqrtf(dx*dx+dy*dy);
            if(len>radius*.999f){dx*=radius/len;dy*=radius/len;}
            const float cx=(ox+w*stickOriginX)/2.f,cy=(oy+h*stickOriginY)/2.f;
            const float kx=(ox+w*(stickOriginX+dx))/2.f,ky=(oy+h*(stickOriginY+dy))/2.f;
            fillCircle(cx,cy,radius/2.f,15,25,50,Uint8(120*alpha/100));
            fillCircle(kx,ky,radius*.42f/2.f,255,255,255,Uint8(220*alpha/100));
        }
        SDL_SetRenderScale(renderer,1,1);
    }

    void verifyTouch(){
        int oldSize=touchSize,oldY=touchY,oldDead=dead;
        bool oldOn=touchOn,oldSizeOn=useTouchSize,oldAlphaOn=useTouchAlpha,oldYOn=useTouchY;
        touchOn=useTouchSize=useTouchY=true;
        if(touchVisibleFor(true))throw std::runtime_error("Touch visible with pad");
        if(!touchVisibleFor(false))throw std::runtime_error("Touch hidden without pad");
        for(int sizePct:{65,100,105})for(int shift:{-12,0,7}){
            touchSize=sizePct;touchY=shift;
            for(auto c:touchButtons){
                auto box=touchBox(c);
                if(box.x<0 || box.y<0 || box.x+box.w>1 || box.y+box.h>1)
                    throw std::runtime_error("Touch bounds");
                for(auto d:touchButtons){
                    auto other=touchBox(d);
                    if(c.mask!=d.mask && SDL_HasRectIntersectionFloat(&box,&other))
                        throw std::runtime_error("Touch overlap");
                }
                playing=true;fingers.clear();stickActive=false;stickFinger=0;
                SDL_Event e{};
                e.type=SDL_EVENT_FINGER_DOWN;
                e.tfinger.fingerID=0;e.tfinger.x=box.x+box.w*.5f;e.tfinger.y=box.y+box.h*.5f;
                touchEvent(e);
                if(c.mask ? fingers.at(0)!=c.mask : playing)
                    throw std::runtime_error("Touch mapping");
                e.type=SDL_EVENT_FINGER_UP;
                touchEvent(e);
                if(!fingers.empty())throw std::runtime_error("Touch release");
            }
        }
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
        finger(SDL_EVENT_FINGER_DOWN,.75f,.75f);
        if(stickActive||!fingers.empty())throw std::runtime_error("Touch stick outside left half");
        finger(SDL_EVENT_FINGER_UP,.75f,.75f);
        playing=true;touchOn=false;
        finger(SDL_EVENT_FINGER_DOWN,.25f,.75f);
        if(stickActive||!fingers.empty())throw std::runtime_error("Hidden touch stick");
        finger(SDL_EVENT_FINGER_DOWN,.5f,.12f);
        if(!playing)throw std::runtime_error("Hidden touch still paused");
        finger(SDL_EVENT_FINGER_UP,.5f,.12f);
        touchOn=oldOn;useTouchSize=oldSizeOn;useTouchAlpha=oldAlphaOn;useTouchY=oldYOn;
        playing=false;touchSize=oldSize;touchY=oldY;dead=oldDead;
        std::cout<<"PASS touch buttons, floating stick, bounds, mapping and release\n";
    }
