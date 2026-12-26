    struct Touch {
        float x,y; int mask; const char* name; int action; float diameter;
        bool top()const{return mask==2048 || (action>=1 && action<=3);}
    };
    static constexpr Touch touchPortrait[]{
        {.11,.10,0,"REW",2,.148},{.37,.10,2048,"PLAY",0,.148},
        {.63,.10,0,"PAUSE",1,.148},{.89,.10,0,"FF",3,.148},
        {.833,.733,16,"T",0,.148},{.685,.8125,64,"X",0,.148},
        {.88,.8625,32,"O",0,.198},{.24,.78,0,"PAD",4,.42}};
    static constexpr Touch touchLandscape[]{
        {.11,.10,0,"REW",2,.148},{.37,.10,2048,"PLAY",0,.148},
        {.63,.10,0,"PAUSE",1,.148},{.89,.10,0,"FF",3,.148},
        {.84,.40,16,"T",0,.148},{.76,.65,64,"X",0,.148},
        {.88,.83,32,"O",0,.198},{.16,.78,0,"PAD",4,.30}};
    struct TouchSet { const Touch* items; int count; };
    TouchSet touchLayout(){ return touchAspect<1.f ? TouchSet{touchPortrait,int(std::size(touchPortrait))}
                                                  : TouchSet{touchLandscape,int(std::size(touchLandscape))}; }
    std::map<SDL_FingerID,int> fingers;
    bool gameScreen=false; // The game screen, including the title/attract loop.
    bool touchRewind=false,touchFast=false;
    float touchAspect=.45f;
    bool touchVisibleFor(bool padConnected){ return touchOn && !padConnected; }
    // A connected controller owns the input: the touch overlay disappears.
    bool touchVisible(){ return touchVisibleFor(pad!=nullptr); }
    SDL_FRect touchBox(Touch c,bool originalHit=false){
        const float scale=useTouchSize?touchSize/100.f:1.f;
        const float ux=std::min(1.f,1.f/std::max(.01f,touchAspect));
        const float uy=std::min(1.f,std::max(.01f,touchAspect));
        auto place=[&](Touch b){
            const bool old=originalHit && b.top();
            const float w=(old ? .167f : b.diameter)*scale*ux,h=(old ? .093f : b.diameter)*scale*uy;
            const float y=b.y+(useTouchY?touchY:0)*.01f;
            return SDL_FRect{b.x-w*.5f,std::clamp(y-h*.5f,.01f,.99f-h),w,h};
        };
        auto box=place(c);
        // On squarer displays keep the face buttons full-sized, moving the
        // upper one only if it would overlap the hit box below it.
        if(c.mask==16 || c.mask==64){
            auto set=touchLayout();
            for(int i=0;i<set.count;i++){
                auto other=set.items[i];
                if(!other.mask || other.y<=c.y)continue;
                auto below=place(other);
                if(SDL_HasRectIntersectionFloat(&box,&below))box.y=below.y-box.h-.01f*uy;
            }
        }
        return box;
    }
    void touchEvent(SDL_Event& e){
        if(e.type==SDL_EVENT_FINGER_UP || e.type==SDL_EVENT_FINGER_CANCELED){
            fingers.erase(e.tfinger.fingerID);
        }
        if((playing||gameScreen) && (e.type==SDL_EVENT_FINGER_DOWN || e.type==SDL_EVENT_FINGER_MOTION)){
            SDL_FPoint pos{e.tfinger.x,e.tfinger.y};
            auto& mask=fingers[e.tfinger.fingerID];mask=0;
            auto set=touchLayout();
            for(int bi=0;bi<set.count;bi++){
                const auto& c=set.items[bi];
                if(!touchVisible())continue;
                auto bounds=touchBox(c);
                if(!SDL_PointInRectFloat(&pos,&bounds)){
                    // Keep the previous top-row hit targets as well as the new circles.
                    if(!c.top())continue;
                    const auto original=touchBox(c,true);
                    if(!SDL_PointInRectFloat(&pos,&original))continue;
                }
                if(c.action==4){
                    const float padX=bounds.x+bounds.w*.5f,padY=bounds.y+bounds.h*.5f;
                    const float dx=pos.x-padX,dy=(pos.y-padY)/std::max(.01f,touchAspect);
                    const float half=bounds.w*.5f;
                    const float dz=half*std::clamp(.15f+dead/100.f*.9f,.22f,.55f);
                    int pad=0;
                    if(dx<-dz)pad|=32768; else if(dx>dz)pad|=8192;
                    if(dy<-dz)pad|=4096; else if(dy>dz)pad|=16384;
                    mask=pad;
                    return;
                }
                if(c.mask)mask|=c.mask;
                else if(e.type==SDL_EVENT_FINGER_DOWN){
                    if(c.action==2)touchRewind=!touchRewind;
                    else if(c.action==3)touchFast=!touchFast;
                    else if(c.action==1)pause();
                }
                return;
            }
        }
        if(e.type==SDL_EVENT_WILL_ENTER_BACKGROUND && playing)pause();
        if(!playing && !gameScreen){fingers.clear();touchRewind=false;touchFast=false;}
    }
    void touchDraw(int ox,int oy,int w,int h){
        // Share the caption overlay frame: antialiased geometry at the
        // native display scale, with no font glyphs or extra textures.
        auto* draw=GetBackgroundDrawList();
        const float alpha=(useTouchAlpha?touchAlpha:82)/100.f;
        auto color=[&](int r,int g,int b,float opacity){
            return IM_COL32(r,g,b,int(255*opacity*alpha));
        };
        int held=0;
        for(const auto& finger:fingers)held|=finger.second;
        const auto set=touchLayout();
        for(int i=0;i<set.count;i++){
            const auto& c=set.items[i];
            const auto box=touchBox(c);
            const ImVec2 center{ox+w*(box.x+box.w*.5f),oy+h*(box.y+box.h*.5f)};
            const float r=std::min(w*box.w,h*box.h)*.5f;
            auto pt=[&](float x,float y){return ImVec2{center.x+r*x,center.y+r*y};};
            const bool active=(held&c.mask)||(c.action==2&&touchRewind)||(c.action==3&&touchFast);
            const bool gold=active||c.mask==32;
            const ImU32 ivory=color(255,250,233,1.f),amber=color(255,216,133,1.f);
            const ImU32 ink=gold?amber:ivory;
            const float rim=std::max(1.3f,r*(c.action==4 ? .019f : .040f));
            // Smoked glass with a shaded lower edge and a fine reflected arc.
            draw->AddCircleFilled(pt(0,.038f),r,color(0,7,17,.22f));
            int first=draw->VtxBuffer.Size;
            draw->AddCircleFilled(center,r,color(0,0,0,active ? .86f : .69f));
            ShadeVertsLinearColorGradientKeepAlpha(draw,first,draw->VtxBuffer.Size,
                pt(-.25f,-1),pt(.20f,.64f),active?IM_COL32(160,112,40,255):IM_COL32(77,105,124,255),
                IM_COL32(10,23,36,255));
            first=draw->VtxBuffer.Size;
            draw->AddCircle(center,r-rim*.5f,color(255,255,255,.87f),0,rim);
            ShadeVertsLinearColorGradientKeepAlpha(draw,first,draw->VtxBuffer.Size,
                pt(-.45f,-.7f),pt(.45f,.68f),active?amber:ivory,
                active?IM_COL32(239,161,65,255):IM_COL32(138,169,192,255));
            draw->PathArcTo(center,r-rim*1.8f,3.66f,5.06f);
            draw->PathStroke(color(255,255,255,.53f),0,std::max(1.f,rim*.57f));
            if(c.action==4){
                // Separate the eight compass points and light only the held one.
                constexpr int directions[]={4096,4096|8192,8192,8192|16384,16384,16384|32768,32768,32768|4096};
                for(int k=0;k<8;k++){
                    const float angle=k*IM_PI/4.f,dx=std::sin(angle),dy=-std::cos(angle);
                    auto polar=[&](float d,float s){return pt(d*dx-s*dy,d*dy+s*dx);};
                    const bool diag=(k&1)!=0,on=(held&0xf000)==directions[k];
                    const float half=diag ? .109f : .155f,tip=diag ? .685f : .75f;
                    if(on){
                        draw->PathArcTo(center,r*.87f,angle-IM_PI*.59f,angle-IM_PI*.41f);
                        draw->PathStroke(amber,0,rim*1.8f);
                    }
                    const ImU32 col=on ? amber : diag ? color(230,242,249,.91f) : ivory;
                    draw->AddTriangleFilled(polar(tip,0),polar(.48f,half),polar(.48f,-half),col);
                }
                draw->AddCircle(center,r*.245f,color(232,245,255,.50f),0,rim);
                draw->AddCircleFilled(center,r*.085f,(held&0xf000)?amber:ivory);
            }else if(c.action==1){
                for(float x:{-.20f,.20f})draw->AddRectFilled(pt(x-.098f,-.405f),pt(x+.098f,.405f),ink,r*.052f);
            }else if(c.top()){
                // One play triangle for Start, two for rewind/fast-forward.
                const float dir=c.action==2?-1.f:1.f;
                auto arrow=[&](float left,float right,float half){
                    draw->AddTriangleFilled(pt(dir*right,0),pt(dir*left,dir*half),pt(dir*left,-dir*half),ink);
                };
                if(c.mask==2048)arrow(-.27f,.48f,.455f);
                else{arrow(-.46f,-.015f,.375f);arrow(.04f,.485f,.375f);}
            }else if(c.mask==32){
                draw->AddCircle(center,r*.398f,ink,0,r*.118f);
            }else if(c.mask==64){
                for(float slope:{-1.f,1.f}){
                    ImVec2 a=pt(-.32f,-.32f*slope),b=pt(.32f,.32f*slope);
                    draw->AddLine(a,b,ink,r*.14f);
                    draw->AddCircleFilled(a,r*.07f,ink);draw->AddCircleFilled(b,r*.07f,ink);
                }
            }else if(c.mask==16){
                draw->AddTriangle(pt(0,-.46f),pt(.438f,.31f),pt(-.438f,.31f),ink,r*.125f);
            }
        }
    }

    void verifyTouch(){
        int oldSize=touchSize,oldY=touchY,oldDead=dead;
        bool oldOn=touchOn,oldSizeOn=useTouchSize,oldAlphaOn=useTouchAlpha,oldYOn=useTouchY;
        float oldAspect=touchAspect;touchAspect=.45f;
        SDL_Gamepad* oldPad=pad;pad=nullptr;
        touchOn=useTouchSize=useTouchY=true;
        if(touchVisibleFor(true))throw std::runtime_error("Touch visible with pad");
        if(!touchVisibleFor(false))throw std::runtime_error("Touch hidden without pad");
        for(float aspect:{.30f,.45f,.5625f,.75f,.99f,1.f,1.33f,1.78f,2.22f,3.f}){
            touchAspect=aspect;
            for(int sizePct:{65,100,105})for(int shift:{-12,0,7}){
                touchSize=sizePct;touchY=shift;
                auto set=touchLayout();
                if(set.count!=8 || set.items[0].action!=2 || set.items[1].mask!=2048 ||
                   set.items[2].action!=1 || set.items[3].action!=3)
                    throw std::runtime_error("Touch transport layout");
                for(int bi=0;bi<set.count;bi++){
                    const auto& c=set.items[bi];
                    auto box=touchBox(c);
                    if(std::abs(box.w*aspect-box.h)>.0001f)
                        throw std::runtime_error("Touch buttons not round");
                    if(box.x<0 || box.y<0 || box.x+box.w>1 || box.y+box.h>1)
                        throw std::runtime_error("Touch bounds");
                    for(int bj=0;bj<set.count;bj++){
                        const auto& d=set.items[bj];
                        auto other=touchBox(d);
                        if(bi!=bj && SDL_HasRectIntersectionFloat(&box,&other))
                            throw std::runtime_error("Touch overlap");
                    }
                    if(c.action==4 || (aspect!=.45f && aspect!=2.22f))continue;
                    playing=true;fingers.clear();
                    SDL_Event e{};
                    e.type=SDL_EVENT_FINGER_DOWN;
                    e.tfinger.fingerID=0;e.tfinger.x=box.x+box.w*.5f;e.tfinger.y=box.y+box.h*.5f;
                    touchEvent(e);
                    if(c.mask ? fingers.at(0)!=c.mask : (c.action==1 ? playing : !playing))
                        throw std::runtime_error("Touch mapping");
                    if((c.action==2&&!touchRewind)||(c.action==3&&!touchFast))
                        throw std::runtime_error("Touch speed toggle");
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
            fingers.clear();
            const Touch* padItem=nullptr;
            auto set=touchLayout();
            for(int bi=0;bi<set.count;bi++)if(set.items[bi].action==4)padItem=&set.items[bi];
            if(!padItem)throw std::runtime_error("Touch pad missing");
            auto b=touchBox(*padItem);
            auto finger=[&](SDL_EventType type,float x,float y,SDL_FingerID id=7){
                SDL_Event e{};e.type=type;e.tfinger.fingerID=id;e.tfinger.x=x;e.tfinger.y=y;touchEvent(e);
            };
            const float cx=b.x+b.w*.5f,cy=b.y+b.h*.5f;
            finger(SDL_EVENT_FINGER_DOWN,cx,cy);
            if(fingers[7]!=0)throw std::runtime_error("Touch pad center");
            finger(SDL_EVENT_FINGER_MOTION,cx+b.w*.40f,cy);
            if(fingers[7]!=8192)throw std::runtime_error("Touch pad right");
            finger(SDL_EVENT_FINGER_MOTION,cx-b.w*.40f,cy);
            if(fingers[7]!=32768)throw std::runtime_error("Touch pad left");
            finger(SDL_EVENT_FINGER_MOTION,cx,cy-b.h*.40f);
            if(fingers[7]!=4096)throw std::runtime_error("Touch pad up");
            finger(SDL_EVENT_FINGER_MOTION,cx,cy+b.h*.40f);
            if(fingers[7]!=16384)throw std::runtime_error("Touch pad down");
            finger(SDL_EVENT_FINGER_MOTION,cx+b.w*.40f,cy-b.h*.40f);
            if(fingers[7]!=(8192|4096))throw std::runtime_error("Touch pad diagonal");
            finger(SDL_EVENT_FINGER_MOTION,cx-b.w*.40f,cy+b.h*.40f);
            if(fingers[7]!=(32768|16384))throw std::runtime_error("Touch pad diagonal 2");
            finger(SDL_EVENT_FINGER_MOTION,cx+b.w*.40f,cy+b.h*.40f);
            if(fingers[7]!=(8192|16384))throw std::runtime_error("Touch pad diagonal 3");
            finger(SDL_EVENT_FINGER_MOTION,cx-b.w*.40f,cy-b.h*.40f);
            if(fingers[7]!=(32768|4096))throw std::runtime_error("Touch pad diagonal 4");
            finger(SDL_EVENT_FINGER_UP,cx,cy);
            if(!fingers.empty())throw std::runtime_error("Touch pad release");
            finger(SDL_EVENT_FINGER_DOWN,.5f,.5f);
            if(fingers[7]!=0)throw std::runtime_error("Touch pad outside");
            finger(SDL_EVENT_FINGER_UP,.5f,.5f);
            playing=true;touchOn=false;
            finger(SDL_EVENT_FINGER_DOWN,cx,cy);
            if(fingers[7]!=0)throw std::runtime_error("Hidden touch pad");
            finger(SDL_EVENT_FINGER_DOWN,.5f,.12f);
            if(!playing)throw std::runtime_error("Hidden touch still paused");
            finger(SDL_EVENT_FINGER_UP,.5f,.12f);
            touchOn=true;
        }
        touchOn=oldOn;useTouchSize=oldSizeOn;useTouchAlpha=oldAlphaOn;useTouchY=oldYOn;
        playing=false;touchSize=oldSize;touchY=oldY;dead=oldDead;touchAspect=oldAspect;pad=oldPad;
        std::cout<<"PASS touch buttons, static pad, bounds, mapping and release\n";
    }
