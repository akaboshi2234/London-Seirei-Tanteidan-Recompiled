    int crtStrength=25;
    int touchSize=100,touchAlpha=82,touchY=0;
    void readDisplay(){
        auto number=[&](const char* key,int def,int low,int high){
            return std::clamp(cfg.value(key,def),low,high);
        };
        loadPicture(cfg);
        viewMode=ViewMode(std::clamp(cfg.value("viewMode",1),0,2));
        if(cfg.contains("manualView") && cfg["manualView"].is_object()){
            loadPicture(cfg["manualView"]);
            manualView=picture();
            loadPicture(cfg);
        }else manualView=picture();
        if(viewMode!=Manual)applyPreset(viewMode);
#ifdef __ANDROID__
        aspect=4;
#endif
        eco=cfg.value("eco",true);
        lowLatency=cfg.value("lowLatency",true);
        touchOn=cfg.value("touchOn",true);
        touchSize=number("touchSize",100,65,105);
        touchAlpha=number("touchAlpha",82,20,100);
        touchY=number("touchY",0,-12,7);
        useTouchSize=cfg.value("useTouchSize",touchSize!=100);
        useTouchAlpha=cfg.value("useTouchAlpha",touchAlpha!=82);
        useTouchY=cfg.value("useTouchY",touchY!=0);
    }
    void scanlines(SDL_FRect dest,float scale){
        if(!crt || !crtStrength || scale<2)return;
        std::array<SDL_FRect,240> lines;
        for(int y=0;y<240;++y)
            lines[y]={dest.x,roundf(dest.y+y*scale),dest.w,std::max(1.f,floorf(scale/3))};
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer,0,0,0,Uint8(crtStrength*255/100));
        SDL_RenderFillRects(renderer,lines.data(),int(lines.size()));
    }
    static SDL_FRect fitGame(SDL_Rect area,int width){
        // A 16:9 frame is 426.67 pixels wide at 240p. Undo the source
        // rounding when the viewport matches, without cropping the edges.
        if(area.w<=0||area.h<=0)return {};
        int w=area.w,h=area.h;
        const double ideal=240.0*w/h;
        if(std::lround(ideal)!=width){
            if(ideal>width)w=int(std::lround(h*double(width)/240));
            else h=int(std::lround(w*240.0/width));
        }
        return {float(area.x+(area.w-w)/2),float(area.y+(area.h-h)/2),float(w),float(h)};
    }
    bool percent(const char* key,int& value,int low,int high){
        TextUnformatted(tr(key));
        SetNextItemWidth(-1);
        Str id=Str("##")+key;
        return SliderInt(id.c_str(),&value,low,high,"%d%%",ImGuiSliderFlags_AlwaysClamp);
    }
    void verifyDisplay(){
#ifndef __ANDROID__
        auto previousSize=size;
        auto previousCustom=custom;
        int oldMode=mode;
        mode=0;size=6;custom={960,720};video();
        int width=0,height=0;
        SDL_GetWindowSize(win,&width,&height);
        if(width!=960||height!=720)throw std::runtime_error("Custom window size");
        mode=oldMode;size=previousSize;custom=previousCustom;video();
#endif
        crt=true;crtStrength=32;
        editPicture();
        if(!command("init"))throw std::runtime_error(error);
        cfg=state["config"];readDisplay();
        for(SDL_Rect area: {SDL_Rect{0,0,1920,1080},SDL_Rect{0,0,1366,768},
            SDL_Rect{0,0,1920,1200},SDL_Rect{0,0,2520,1080},SDL_Rect{0,0,3840,2160},
            SDL_Rect{0,0,1440,1080},SDL_Rect{0,0,160,120}}){
            auto r=fitGame(area,viewWidth(4,area.w,area.h));
            if(r.x||r.y||r.w!=area.w||r.h!=area.h)throw std::runtime_error("Game viewport");
        }
        auto classic=fitGame({0,0,1920,1080},320);
        auto narrow=fitGame({0,0,800,800},320);
        if(classic.x!=240||classic.y||classic.w!=1440||classic.h!=1080||
           narrow.y!=100||narrow.h!=600||narrow.w!=800)throw std::runtime_error("4:3 fit");
        std::cout<<"PASS full viewport and proportional 4:3 fallback\n";
        if(!crt||crtStrength!=32)
            throw std::runtime_error("Display settings");
        SDL_ScaleMode scaleMode{};
        for(auto texture:{screen,preview})
            if(!SDL_GetTextureScaleMode(texture,&scaleMode)||scaleMode!=SDL_SCALEMODE_NEAREST)
                throw std::runtime_error("Texture scaling");
        std::cout<<"PASS display settings and nearest pixel scaling\n";
    }
