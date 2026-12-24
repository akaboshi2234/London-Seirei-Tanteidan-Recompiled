    struct Touch { float x,y; int mask; const char* name; };
    static constexpr Touch touchButtons[]{
        {.14,.52,4096,"^"},{.14,.84,16384,"v"},{.06,.68,32768,"<"},{.22,.68,8192,">"},
        {.86,.52,16,"T"},{.86,.84,64,"X"},{.78,.68,128,"[]"},{.94,.68,32,"O"},
        {.42,.82,256,"SEL"},{.58,.82,2048,"START"},{.50,.12,0,"II"},
        {.07,.18,4,"L1"},{.2,.18,1,"L2"},{.8,.18,2,"R2"},{.93,.18,8,"R1"}};
    std::map<SDL_FingerID,int> fingers;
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
    void touchEvent(SDL_Event& e){
            if(e.type==SDL_EVENT_FINGER_UP || e.type==SDL_EVENT_FINGER_CANCELED) fingers.erase(e.tfinger.fingerID);
        if((playing||gameScreen) && (e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_FINGER_MOTION)){
            auto& mask=fingers[e.tfinger.fingerID];mask=0;
            SDL_FPoint pos{e.tfinger.x,e.tfinger.y};
            for(auto c:touchButtons){
                if(!touchVisible())continue;
                auto bounds=touchBox(c);
                if(!SDL_PointInRectFloat(&pos,&bounds))continue;
                if(c.mask)mask|=c.mask;
                else if(e.type==SDL_EVENT_FINGER_DOWN)pause();
                break;
            }
        }
        if(e.type==SDL_EVENT_WILL_ENTER_BACKGROUND && playing) pause();
                if(!playing && !gameScreen)fingers.clear();
    }
    void touchDraw(int ox,int oy,int w,int h){
            gameScreen=true;
            SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderScale(renderer,2,2);
        for(auto c:touchButtons){
            if(!touchVisible())continue;
            int alpha=useTouchAlpha?touchAlpha:82;
            auto area=touchBox(c);
            SDL_FRect box{(ox+w*area.x)/2.f,(oy+h*area.y)/2.f,w*area.w/2.f,h*area.h/2.f};
            SDL_SetRenderDrawColor(renderer,15,25,50,Uint8(160*alpha/100));
            SDL_RenderFillRect(renderer,&box);
            SDL_SetRenderDrawColor(renderer,255,255,255,Uint8(255*alpha/100));
            SDL_RenderRect(renderer,&box);
            SDL_RenderDebugText(renderer,(ox+w*c.x)/2.f-4*SDL_strlen(c.name),(oy+h*c.y)/2.f-4,c.name);
        }
        SDL_SetRenderScale(renderer,1,1);
    }

    void verifyTouch(){
        int oldSize=touchSize,oldY=touchY;
        bool oldOn=touchOn,oldSizeOn=useTouchSize,oldYOn=useTouchY;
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
                playing=true;
                SDL_Event e{};
                e.type=SDL_EVENT_FINGER_DOWN;
                e.tfinger.x=box.x+box.w*.5f;
                e.tfinger.y=box.y+box.h*.5f;
                touchEvent(e);
                if(c.mask ? fingers.at(0)!=c.mask : playing)
                    throw std::runtime_error("Touch mapping");
                e.type=SDL_EVENT_FINGER_UP;
                touchEvent(e);
                if(!fingers.empty())throw std::runtime_error("Touch release");
            }
        }
        playing=true;touchOn=false;useTouchSize=useTouchY=false;
                SDL_Event e{};e.type=SDL_EVENT_FINGER_DOWN;
                e.tfinger.x=.94f;e.tfinger.y=.68f;touchEvent(e);
                if(fingers[0])throw std::runtime_error("Hidden touch input");
                e.tfinger.x=.5f;e.tfinger.y=.12f;touchEvent(e);
                if(!playing)throw std::runtime_error("Hidden touch still paused");
                touchOn=oldOn;useTouchSize=oldSizeOn;useTouchY=oldYOn;
        playing=false;touchSize=oldSize;touchY=oldY;
        std::cout<<"PASS touch bounds, overlap, mapping and release\n";
    }
