    int crtStrength=25;
    int touchSize=100,touchAlpha=82,touchY=0;
    void readDisplay(){
        auto number=[&](const char* key,int def,int low,int high){
            return std::clamp(cfg.value(key,def),low,high);
        };
        loadPicture(cfg);
        viewMode=ViewMode(std::clamp(cfg.value("viewMode",0),0,2));
        if(cfg.contains("manualView") && cfg["manualView"].is_object()){
            loadPicture(cfg["manualView"]);
            manualView=picture();
            loadPicture(cfg);
        }else manualView=picture();
        if(viewMode!=Manual)aspect=viewMode==Modern?4:0;
        eco=cfg.value("eco",true);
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
    static float pixelScale(float scale){
        return scale>1?floorf(scale):scale;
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
        if(!crt||crtStrength!=32||pixelScale(4.5f)!=4||pixelScale(.75f)!=.75f)
            throw std::runtime_error("Display settings");
        SDL_ScaleMode scaleMode{};
        for(auto texture:{screen,preview})
            if(!SDL_GetTextureScaleMode(texture,&scaleMode)||scaleMode!=SDL_SCALEMODE_NEAREST)
                throw std::runtime_error("Texture scaling");
        std::cout<<"PASS display settings and nearest pixel scaling\n";
    }
